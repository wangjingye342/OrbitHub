#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif
#include "desk_model.hpp"
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

namespace desk {
namespace fs=std::filesystem;
using Lock=std::lock_guard<std::mutex>;
using namespace std::chrono_literals;

// Keep the incoming value separate from the last native value. In particular
// a platform which cannot represent a binding must not echo its fallback.
struct Mirror {
    Value previous{},requested{};
    bool started=false,pending=false;
    Stamp applied{};
    bool poll(Model& m,Field f,Value& native){
        if(!m.editable())return false;
        const auto& stamp=m.cfg.stamps[f];
        if(valid(f,native) && (!stamp.first || (started && previous!=native && !(pending && requested==native))))
            m.set(f,native);
        previous=native;started=true;
        if(pending && native==requested)pending=false;
        if(!stamp.first || stamp==applied)return false;
        applied=stamp;
        requested=m.cfg.values[f];
        pending=native!=requested;
        if(pending)native=requested;
        return pending;
    }
};

struct Engine {
    std::mutex lock;
    std::condition_variable cv;
    std::thread worker;
    std::atomic<uint64_t> generation{0};
    bool stopping=false,prompted=false,bound=false,saveError=false;
    string key,hint,peer,peerScope;
    bool clipShared(const char* binding)const{
        return binding && !peer.empty() && peer==binding && m.sharing() && m.editable()
            && !m.trust.empty() && m.clipScope==peerScope;
    }
    fs::path file;
    Model m;
    std::array<Mirror,Fields> mirrors{};
    int onlineMask=0;
    Clock::time_point retrySave{};
    ~Engine(){stop();}
    void stop(){
        {Lock l(lock);stopping=true;++generation;cv.notify_all();}
        if(worker.joinable())worker.join();
        Lock l(lock);flush(true);key.clear();hint.clear();m=Model{};mirrors={};retrySave={};
        peer.clear();peerScope.clear();
        stopping=false;bound=false;prompted=false;onlineMask=0;saveError=false;
    }
    // Only validated preferences and display geometry go to this file.
    // No clipboard data, file paths, pairing secrets or system permissions.
    bool save(){
        std::error_code error;
        fs::create_directories(file.parent_path(),error);
        if(error)return false;
        auto tmp=file;
        tmp+="."+shelf::randomId()+".tmp";
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        if(!out)return false;
#ifndef _WIN32
        chmod(tmp.c_str(),0600);
#endif
        out.imbue(std::locale::classic());
        out<<"OrbitDesk1 "<<m.role<<' '<<std::quoted(m.trust)<<' '<<m.conflict;
        m.own.write(out);
        auto doc=m.cfg;
        if(m.waiting())doc.ids[0]=m.own.id;
        doc.write(out);
        for(auto& peer:m.peers){
            out<<' '<<!peer.id.empty();
            if(!peer.id.empty())peer.write(out);
        }
        if(!m.rivals.empty()){
            out<<" R1 "<<m.rivals.size();
            for(const auto& id:m.rivals)out<<' '<<id;
        }
        if(!m.clipScope.empty())out<<" C1 "<<m.clipScope;
        out.close();
        if(out.good()){
#ifdef _WIN32
            if(MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
#else
            fs::rename(tmp,file,error);
            if(!error)return true;
#endif
        }
        fs::remove(tmp,error);
        return false;
    }
    void flush(bool force=false){
        if(!m.dirty || !m.initialized)return;
        // A read-only directory must not cause every pointer sample and
        // every status query to attempt a new filesystem write.
        if(!force && Clock::now()<retrySave)return;
        bool failed=saveError;
        try{saveError=!save();}catch(...){saveError=true;}
        m.dirty=saveError;
        retrySave=saveError?Clock::now()+3s:Clock::time_point{};
        if(failed!=saveError)++m.revision;
    }

    // Explicit edits must either be durable or leave the previous desktop
    // intact. Hold the engine lock until persistence succeeds, so a failed
    // channel change can never drive HID or be announced to a peer.
    template<class Fn> bool edit(Fn change){
        auto before=m;
        if(!change()){
            m=std::move(before);
            return false;
        }
        if(!m.dirty && saveError)m.dirty=true;
        flush(true);
        if(!saveError)return true;
        m=std::move(before);
        ++m.revision;
        return false;
    }
    bool load(){
        std::error_code error;
        if(fs::file_size(file,error)>32768 || error)return false;
        std::ifstream in(file,std::ios::binary);
        in.imbue(std::locale::classic());
        Model next;
        string version;
        if(!(in>>version>>next.role>>std::quoted(next.trust)>>next.conflict) || version!="OrbitDesk1" ||
           !range(next.role,0,3) || (!next.trust.empty() && !shelf::hexId(next.trust)) ||
           !next.own.read(in) || !next.cfg.read(in))return false;
        for(int i=0;i<3;i++){
            bool cached;
            if(!(in>>cached))return false;
            if(cached && (!next.peers[i].read(in) || next.peers[i].id!=next.cfg.ids[i]))return false;
        }
        // Older snapshots end at the peer list. New conflicts also remember
        // which creator(s) must withdraw, so a restart cannot clear the guard.
        while(in.peek()!=std::char_traits<char>::eof()){
            if(!next.sharing() || !(in>>version))return false;
            if(version=="C1"){
                if(!next.clipScope.empty() || !(in>>next.clipScope) ||
                   (next.clipScope!="-" && !shelf::hexId(next.clipScope)))return false;
                continue;
            }
            int count;
            if(version!="R1" || !next.rivals.empty() || !next.conflict ||
               !(in>>count) || !range(count,1,3))return false;
            for(int i=0;i<count;i++){
                string id;
                if(!(in>>id) || !shelf::hexId(id) || id==next.own.id ||
                   id==next.cfg.ids[0] || !next.rivals.insert(id).second)return false;
            }
        }
        if(in.peek()!=std::char_traits<char>::eof() || next.self()<0)return false;
        if(next.role==MI_DESK_FOLLOW && next.self()==0)next.cfg.ids={};
        else if(next.role!=MI_DESK_FOLLOW && next.self()!=0)return false;
        next.initialized=true;
        m=std::move(next);return true;
    }
    void session(){
        ++generation;bound=false;m.seen={};onlineMask=0;
        if(!worker.joinable() && m.sharing() && !key.empty())worker=std::thread([this]{run();});
        cv.notify_all();
    }
    void run(){
        std::unique_lock<std::mutex> g(lock);
        while(!stopping){
            if(!m.sharing() || key.empty()){
                cv.wait(g,[&]{return stopping || (m.sharing()&&!key.empty());});continue;
            }
            auto epoch=generation.load();
            auto secret=key;
            auto current=[&]{return generation.load()==epoch;};
            shelf::Profile profile{
                [&]{Lock l(lock);return current()?m.payload():string{};},
                [&](const string& payload){
                    Lock l(lock);
                    if(current()){m.receive(payload);flush();}
                }
            };
            g.unlock();
            try{
                shelf::Network network;
                network.port=47825;
                shelf::Sync sync(secret,std::move(profile),{current,[]{},[](const string&){}},network);
                while(current()){
                    string address;
                    {Lock l(lock);address=hint;}
                    sync.tick(address);
                    std::unique_lock<std::mutex> guard(lock);
                    if(!current())break;
                    if(bound!=sync.ready()){bound=sync.ready();++m.revision;}
                    int mask=0;
                    for(int i=0;i<3;i++)if(m.online(i))mask|=1<<i;
                    if(onlineMask!=mask){onlineMask=mask;++m.revision;}
                    cv.wait_for(guard,65ms,[&]{return !current();});
                }
            }catch(...){
                std::unique_lock<std::mutex> guard(lock);
                bound=false;cv.wait_for(guard,2s,[&]{return !current();});
            }
            g.lock();
        }
    }
    bool poll(Field f,int& n,int* mods=nullptr) {
        Value v{n,mods?*mods:0};
        bool result=mirrors[f].poll(m,f,v);
        if(result){n=v[0];if(mods)*mods=v[1];}
        return result;
    }
    void configure(const char* root,const char* secret,const char* addr,const char* label,
                   int mouse,int ml,int kl,const char* binding){
        if(!root || !*root)return;
        if(!m.initialized){
            auto dir=fs::u8path(root).lexically_normal();
            if(!dir.is_absolute())return;
            if(dir.filename().empty())dir=dir.parent_path();
            file=dir.parent_path()/"OrbitDesk.v1";
            if(!load())m.init(shelf::randomId(),mouse,ml,kl);
        }
        string name=label?label:"";
        if(name.size()>96 || name.find_first_of("\r\n\t")!=string::npos)name.clear();
        if(name!=m.own.name){m.own.name=name;m.touch();}
        hint=addr?addr:"";
        string next=secret?secret:"";
        if(!shelf::hexId(next))next.clear();
        string paired=binding?binding:"";
        if(paired.size()!=32 || paired.find_first_not_of("0123456789ABCDEFabcdef")!=string::npos)paired.clear();
        if(peer!=paired){
            peer=paired;
            peerScope=peer.empty()?"":shelf::derive(peer,"OrbitHub/desk/clipboard/v1");
        }
        if(key!=next){
            key=next;
            if(!key.empty()){
                auto id=shelf::derive(key,"OrbitHub/desk/trust/v1");
                if(!m.trust.empty() && id!=m.trust){
                    // Pair or invitation replaced. Never transfer a grant.
                    m.changeRole(MI_DESK_UNSET,"");mirrors={};prompted=false;
                }else if(m.sharing() && m.trust.empty()){m.trust=id;m.touch();}
            }
            session();
        }
        if(m.sharing() && !m.trust.empty()){
            // Migrate a 3.1.1 profile once its trust source is available.
            // An invitation group can outlive a pairing. Forgetting or
            // replacing that pairing must not silently enroll the next one.
            if(m.clipScope.empty() && !key.empty()){
                m.clipScope=peerScope.empty()?"-":peerScope;m.touch();
            }else if(!m.clipScope.empty() && m.clipScope!="-" && m.clipScope!=peerScope){
                m.clipScope="-";m.touch();
            }
        }
    }
};
static Engine& engine(){static Engine e;return e;}
struct Guard {
    Engine& e=engine();
    Lock guard{e.lock};
    Model& m=e.m;
    ~Guard(){e.flush();}
};
static const char* copyText(const string& s){static thread_local string buffer;buffer=s;return buffer.c_str();}
}

using namespace desk;
void mi_desk_configure(const char *root,const char *key,const char *hint,const char *name,int mouse,int ml,int kl,const char *binding) {
    Guard g;
    try{g.e.configure(root,key,hint,name,mouse,ml,kl,binding);}catch(...){g.e.saveError=true;}
}
void mi_desk_stop(){engine().stop();}
void mi_desk_screens(const MIDeskRect* rects,int count){
    if(!rects||!range(count,1,16))return;
    Guard g;
    Node n=g.m.own;n.screens.assign(rects,rects+count);
    std::sort(n.screens.begin(),n.screens.end(),[](auto a,auto b){
        return std::tie(a.x,a.y,a.w,a.h)<std::tie(b.x,b.y,b.w,b.h);
    });
    if(n.valid() && !(n==g.m.own)){g.m.own=std::move(n);g.m.touch();}
}
int mi_desk_role(){Guard g;return g.m.role;}
int mi_desk_set_role(int role){
    Guard g;
    if(!g.m.initialized||!range(role,1,3))return 0;
    // This setter runs only on an explicit role choice. Choosing Join again
    // requests a new seed even when the former owner lost its roster.
    if(g.m.role==role && !g.m.conflict && role!=MI_DESK_FOLLOW &&
       (role==MI_DESK_LOCAL || g.e.peerScope.empty() || g.m.clipScope==g.e.peerScope))return 1;
    // Reconfirming a role while the link is offline must not discard the
    // previous group binding or transfer that decision to a future new key.
    string id=g.e.key.empty()?g.m.trust:shelf::derive(g.e.key,"OrbitHub/desk/trust/v1");
    if(!g.e.edit([&]{
        g.m.changeRole(role,id);
        if(g.m.sharing() && !id.empty())
            g.m.clipScope=g.e.peerScope.empty()?"-":g.e.peerScope;
        return true;
    }))return 0;
    g.e.mirrors={};g.e.session();
    return 1;
}
int mi_desk_prompt(){
    Guard g;
    if(!g.m.initialized || g.m.role!=MI_DESK_UNSET || g.e.prompted || g.e.key.empty())return 0;
    g.e.prompted=true;return 1;
}
int mi_desk_self(){Guard g;return g.m.initialized?g.m.self():-1;}
int mi_desk_count(){Guard g;return g.m.get(Count);}
int mi_desk_set_count(int n){
    Guard g;
    if(!g.m.editable() || !range(n,2,3) || (n==2 && !g.m.cfg.ids[2].empty()))return 0;
    return g.e.edit([&]{
        if(n!=g.m.get(Count) && !g.m.set(Positions,{}))return false;
        return g.m.set(Count,{n});
    });
}
const char* mi_desk_name(int i){
    Guard g;
    if(!range(i,0,2))return "";
    auto name=g.m.node(i).name;
    if(name.empty())name=i==g.m.self()?"本机":("电脑 "+std::to_string(i+1));
    return copyText(name);
}
const char* mi_desk_status(){
    Guard g;
    auto& m=g.m;
    if(g.e.saveError)return "无法保存配置，请检查应用目录权限";
    if(m.conflict)return "多台电脑创建了配置，请在其余电脑选择「加入并同步」";
    if(m.role==MI_DESK_UNSET)return "选择创建、加入或仅在本机使用";
    if(m.role==MI_DESK_LOCAL)return "仅本机 · 键鼠仍可独立切换";
    if(g.e.key.empty())return "请开启局域网联动或加入同一共享组";
    if(!g.e.bound)return "正在连接 · 若无响应请检查端口 47825";
    if(m.waiting())return "请在第一台电脑选择「创建配置」并保持在线";
    int count=0;
    for(int i=0;i<m.get(Count);i++)if(m.online(i))++count;
    if(count==1)return m.cfg.ids[1].empty() ? "请在其他电脑选择「加入并同步」" : "其他电脑离线 · 重连后自动同步";
    return copyText(std::to_string(count)+" 台在线 · 任意设备均可编辑");
}
int mi_desk_member(int i){Guard g;return range(i,0,2)&&!g.m.cfg.ids[i].empty();}
int mi_desk_online(int i){Guard g;return range(i,0,2)&&g.m.online(i);}
int mi_desk_model(int k){
    Guard g;
    return g.m.initialized&&range(k,1,2)?g.m.get(k==1?Mouse:Keyboard):0;
}
int mi_desk_set_model(int k,int v){
    Guard g;
    return range(k,1,2) && g.e.edit([&]{return g.m.set(k==1?Mouse:Keyboard,{v});});
}
int mi_desk_channel(int i,int k){
    Guard g;return g.m.initialized&&range(i,0,2)&&range(k,1,2)?channel(g.m.get(g.m.map(k)),i):0;
}
int mi_desk_set_channel(int i,int k,int n){
    Guard g;
    if(!range(i,0,g.m.get(Count)-1)||!range(k,1,2)||!range(n,1,3))return 0;
    return g.e.edit([&]{return g.m.set(g.m.map(k),{assign(g.m.get(g.m.map(k)),i,n)});});
}
int mi_desk_layout(){Guard g;return g.m.get(Spatial);}
int mi_desk_set_layout(int on){Guard g;return g.e.edit([&]{return g.m.set(Spatial,{on});});}
int mi_desk_screen_count(int i){Guard g;return range(i,0,2)?int(g.m.node(i).screens.size()):0;}
MIDeskRect mi_desk_screen(int i,int j){
    Guard g;
    if(!range(i,0,2)||!range(j,0,int(g.m.node(i).screens.size())-1))return {};
    auto r=g.m.node(i).screens[j],base=g.m.node(i).bounds();
    return {r.x-base.x,r.y-base.y,r.w,r.h};
}
MIDeskRect mi_desk_bounds(int i){Guard g;return range(i,0,2)?g.m.boxes()[i]:Rect{};}
int mi_desk_preview_layout(int i,int x,int y,MIDeskRect* out,int capacity){
    Guard g;
    Model::Layout b{};
    const int n=g.m.get(Count);
    if(!out || capacity<n || !g.m.propose(i,x,y,b))return 0;
    std::copy_n(b.begin(),n,out);
    return n;
}
int mi_desk_move(int i,int x,int y){Guard g;return g.e.edit([&]{return g.m.move(i,x,y);});}
int mi_desk_reset_layout(){Guard g;return g.e.edit([&]{return g.m.set(Positions,{});});}
uint64_t mi_desk_revision(){Guard g;return g.m.revision;}
MIDeskRoute mi_desk_route(int side,int x,int y){Guard g;return g.m.route(side,x,y);}
MIDeskRoute mi_desk_probe_route(){Guard g;return g.m.route(0,0,0,true);}
int mi_desk_prefs(MIDeskPrefs* p){
    if(!p)return 0;
    Guard g;
    int order=int(p->order);
    bool changed=g.e.poll(Order,order);
    p->order=uint32_t(order);
    changed|=g.e.poll(Units,p->units);changed|=g.e.poll(Size,p->size);
    changed|=g.e.poll(Shortcut,p->shortcut);changed|=g.e.poll(Dwell,p->dwell);
    return changed;
}
int mi_desk_triggers(MIDeskTriggers* p){
    if(!p)return 0;
    Guard g;
    // Opposing desks often use opposite directions. A manual edge is
    // local. With a map, share enabled states only and keep local directions.
    bool changed=false;
    if(g.m.get(Spatial)){
        auto share=[&](Field f,int& side){
            int on=side!=0;
            if(!g.e.poll(f,on))return;
            if(bool(side)!=bool(on)){side=on?2:0;changed=true;}
        };
        share(Edge,p->edge);
        share(ChordEdge,p->chordEdge);
    }else{
        // Manual directions are private. On re-entering map mode the
        // existing shared flags must win over these unrelated directions.
        g.e.mirrors[Edge]={};
        g.e.mirrors[ChordEdge]={};
    }
    changed|=g.e.poll(Direct,p->direct);
    changed|=g.e.poll(desk::Chord,p->chordKey,&p->chordMods);
    changed|=g.e.poll(Hotkey,p->directKey,&p->directMods);
    return changed;
}
int mi_desk_limit(int n){Guard g;g.e.poll(Limit,n);return n;}
int mi_desk_hover(int n){
    Guard g;
    if(g.e.poll(Hover,n)){
#ifdef _WIN32
        bool unsupported=n==2;
#else
        bool unsupported=n>=3;
#endif
        if(unsupported){n=0;g.e.mirrors[Hover].requested={0};}
    }
    return n;
}
int mi_desk_collapse(int n){Guard g;g.e.poll(Collapse,n);return n;}
int mi_desk_clip_shared(const char *binding){
    Guard g;return g.e.clipShared(binding);
}
int mi_desk_clip(int local,const char *binding){
    Guard g;
    if(!binding || !*binding)return 0;
    return g.e.clipShared(binding)?g.m.clipMask(local):local&7;
}
int mi_desk_clip_sync(int local,const char *binding){
    Guard g;
    if(!binding || !*binding)return 0;
    if(!g.e.clipShared(binding))return local&7;
    if(g.m.role==MI_DESK_HOST && (!g.m.cfg.stamps[ClipImage].first ||
        !g.m.cfg.stamps[ClipText].first || !g.m.cfg.stamps[ClipFiles].first))
        g.e.edit([&]{return g.m.seedClip(local);});
    return g.m.clipMask(local);
}
int mi_desk_clip_toggle(int kind,int on,const char *binding){
    Guard g;
    if(!binding || !*binding || !range(on,0,1) || (kind!=1 && kind!=2 && kind!=4))return 0;
    // The native clipboard is also usable if the optional hub failed to start.
    if(!g.m.initialized)return 1;
    if(g.e.peer!=binding)return 0;
    if(!g.e.clipShared(binding))return 1; // standalone, no change to the profile
    auto f=kind==1?ClipImage:kind==2?ClipText:ClipFiles;
    return g.e.edit([&]{return g.m.set(f,{on});});
}
