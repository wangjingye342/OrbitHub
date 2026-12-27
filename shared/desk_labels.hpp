#pragma once
#include <algorithm>
#include <cstdint>
#include <istream>
#include <map>
#include <ostream>
#include <string>
#include <tuple>
#include <utility>

namespace desk {

// One paired display. Code zero names the monitor. An input's full and
// abbreviated names form one value, so a merge cannot mix them up.
struct Labels {
private:
    static constexpr int limit=16;
    static constexpr uint64_t maxVersion=(uint64_t(1)<<60)-1;
    struct Entry {
        uint64_t clock;
        int writer;
        std::string title,shortName;
        auto rank() const { return std::tie(clock,writer,title,shortName); }
        auto priority(int code) const { return std::make_tuple(clock,writer,code); }
    };
    std::map<int,Entry> rows;
    int inputs() const { return int(rows.size()-rows.count(0)); }

public:
    std::string screen;

    static bool validScreen(const std::string& key) {
        if (key.size()!=7) return false;
        for (int i=0;i<3;++i) if (key[i]<'A' || key[i]>'Z') return false;
        return key.find_first_not_of("0123456789ABCDEF",3)==std::string::npos;
    }

    bool set(const std::string& key,int code,const std::string& title,
             const std::string& shortName,int writerSlot) {
        if (!validScreen(key) || (!screen.empty() && key!=screen) ||
            writerSlot<0 || writerSlot>=3 || !valid(code,title,shortName)) return false;
        auto it=rows.find(code);
        if (it!=rows.end()) {
            if (it->second.title==title && it->second.shortName==shortName) return true;
        } else if (code && inputs()>=limit) return false;
        uint64_t clock=0;
        for (const auto& r:rows) clock=std::max(clock,r.second.clock);
        if (clock>=maxVersion) return false;
        screen=key;
        rows[code]={clock+1,writerSlot,title,shortName};
        return true;
    }

    bool get(const std::string& key,int code,std::string& title,std::string& shortName) const {
        auto it=rows.find(code);
        if (key!=screen || it==rows.end()) return false;
        title=it->second.title;
        shortName=it->second.shortName;
        return true;
    }

    bool merge(const Labels& remote) {
        if (!validScreen(remote.screen) || (!screen.empty() && screen!=remote.screen)) return false;
        bool changed=screen.empty();
        if (changed) screen=remote.screen;
        for (const auto& [code,value]:remote.rows) {
            auto current=rows.find(code);
            if (current!=rows.end() && current->second.rank()>=value.rank()) continue;
            if (current==rows.end() && code && inputs()>=limit) {
                // Independent offline discoveries can exceed the input cap.
                // Retain the same newest 16 on every replica, never evicting
                // the monitor's own label or failing the whole profile.
                auto first=rows.upper_bound(0);
                auto oldest=std::min_element(first,rows.end(),[](const auto& a,const auto& b) {
                    return a.second.priority(a.first)<b.second.priority(b.first);
                });
                if (oldest->second.priority(oldest->first)>=value.priority(code)) continue;
                rows.erase(oldest);
            }
            rows[code]=value;
            changed=true;
        }
        return changed;
    }

    // Byte lengths make spaces, backslashes and quotes unambiguous. UTF-8
    // uses at most three bytes per UTF-16 unit. Even with 17 maximum stamps
    // and all names at their limits this section stays under 4.3 KiB.
    void write(std::ostream& out) const {
        out<<" L1 "<<(screen.empty()?"-":screen)<<' '<<rows.size();
        for (const auto& [code,item]:rows) {
            out<<' '<<code<<' '<<item.clock<<' '<<item.writer
               <<' '<<item.title.size()<<':'<<item.title
               <<' '<<item.shortName.size()<<':'<<item.shortName;
        }
    }

    // Read a single section transactionally. The caller owns following
    // extensions and the end-of-stream check.
    bool read(std::istream& in,int members) {
        Labels next;
        std::string tag;
        int count;
        if (members<1 || members>3 || !(in>>tag>>next.screen>>count) ||
            tag!="L1" || count<0 || count>limit+1) return false;
        if (next.screen=="-" && !count) next.screen.clear();
        else if (!validScreen(next.screen)) return false;
        for (int i=0;i<count;++i) {
            int code;
            Entry r{};
            if (!(in>>code>>std::ws) || in.peek()=='-' || !(in>>r.clock>>r.writer) ||
                !r.clock || r.clock>maxVersion ||
                r.writer<0 || r.writer>=members || !text(in,r.title,code?47:63) ||
                !text(in,r.shortName,23) || !valid(code,r.title,r.shortName) ||
                !next.rows.emplace(code,std::move(r)).second) return false;
        }
        if (next.inputs()>limit) return false;
        *this=std::move(next);
        return true;
    }

private:
    static bool text(std::istream& in,std::string& s,int units) {
        int n;
        if (!(in>>n) || n<0 || n>units*3 || in.get()!=':') return false;
        s.resize(n);
        return n==0 || bool(in.read(s.data(),n));
    }
    static bool valid(int code,const std::string& title,const std::string& abbr) {
        if (code==0) return abbr.empty() && clean(title,63);
        return code>0 && code<=255 && title.find('|')==std::string::npos &&
               abbr.find('|')==std::string::npos && clean(title,abbr.empty()?23:47) &&
               (abbr.empty() || clean(abbr,23));
    }
    // Native storage uses the same UTF-16 limits on both platforms. Reject
    // invalid scalars, line separators, control codes and bidi overrides.
    static bool clean(const std::string& s,int units) {
        if (s.empty() || s.size()>size_t(units*3) || s.front()==' ' || s.back()==' ') return false;
        for (size_t i=0;i<s.size();) {
            unsigned c=static_cast<unsigned char>(s[i++]);
            if (c<32 || c==127) return false;
            if (c>=128) {
                if (c<0xc2 || c>0xf4) return false;
                unsigned n=c<0xe0?1:c<0xf0?2:3;
                if (s.size()-i<n) return false;
                c&=0x3f>>n;
                for (unsigned j=0;j<n;++j) {
                    unsigned b=static_cast<unsigned char>(s[i++]);
                    if ((b&0xc0)!=0x80) return false;
                    c=(c<<6)|(b&63);
                }
                if (c<160 || (n==2 && c<0x800) || (n==3 && c<0x10000) ||
                    (c>=0xd800 && c<=0xdfff) || c>0x10ffff ||
                    (c>=0x2028 && c<=0x202e) || (c>=0x2066 && c<=0x2069)) return false;
            }
            units-=c>=0x10000?2:1;
            if (units<0) return false;
        }
        return true;
    }
};
} // namespace desk
