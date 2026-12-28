#pragma once
#include "desk.h"
#include "desk_devices.hpp"
#include "desk_labels.hpp"
#include "handoff.h"
#include "hub_layout.h"
#include "shelf_sync.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <set>
#include <tuple>

// Layout and merge policy have no I/O. Computer IDs are random installation
// IDs, independent of screen IDs, user names, IPs and HID channel numbers.
namespace desk {
using std::string;
using Rect = MIDeskRect;
using Clock = std::chrono::steady_clock;
inline bool range(int n,int a,int b){ return a<=n && n<=b; }
inline bool validRect(Rect r) {
    return range(r.x,-131072,131072) && range(r.y,-131072,131072) &&
           range(r.w,1,32768) && range(r.h,1,32768);
}
inline bool same(Rect a,Rect b) {return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h;}
struct Node {
    string id,name;
    std::vector<Rect> screens;
    Rect bounds() const {
        if(screens.empty())return {0,0,1440,900};
        int l=screens.front().x,t=screens.front().y,r=l,b=t;
        for(auto s:screens){
            l=std::min(l,s.x);t=std::min(t,s.y);
            r=std::max(r,s.x+s.w);b=std::max(b,s.y+s.h);
        }
        return {l,t,r-l,b-t};
    }
    bool valid() const {
        if(!shelf::hexId(id) || name.size()>96 || screens.size()>16)return false;
        for(unsigned char c:name)if(c<32 || c==127)return false;
        return std::all_of(screens.begin(),screens.end(),validRect);
    }
    bool operator==(const Node &b) const {
        return id==b.id && name==b.name && std::equal(screens.begin(),screens.end(),b.screens.begin(),b.screens.end(),same);
    }
    void write(std::ostream& out)const {
        out<<' '<<id<<' '<<std::quoted(name)<<' '<<screens.size();
        for(auto r:screens)out<<' '<<r.x<<' '<<r.y<<' '<<r.w<<' '<<r.h;
    }
    bool read(std::istream& in) {
        int count;
        if(!(in>>id>>std::quoted(name)>>count) || !range(count,0,16))return false;
        screens.resize(count);
        for(auto& r:screens)if(!(in>>r.x>>r.y>>r.w>>r.h))return false;
        return valid();
    }
};

// A permutation, not a pair of toggles. Reassigning a channel swaps its
// occupant in the *same* column. Each column is a single conflict domain.
inline int channel(int packed,int slot) {return packed/(slot==0?100:slot==1?10:1)%10;}
inline int assign(int packed,int slot,int n) {
    int prev=channel(packed,slot),out=0;
    for(int i=0;i<3;i++) {
        int v=channel(packed,i);
        out=out*10+(i==slot?n:v==n?prev:v);
    }
    return out;
}
inline bool permutation(int n) {
    return n==123||n==132||n==213||n==231||n==312||n==321;
}

// The D1 profile (including the local rollback file) supports the original
// five modules. Older clients reject the entire document on an unknown ID.
// Keep voice visibility and position in the native preferences of each device.
inline int sharedOrder(uint32_t native){
    if(mi_hub_clean(native)!=native)return -1;
    return int(mi_hub_index(native,MI_HUB_VOICE)<0?native:mi_hub_toggle(native,MI_HUB_VOICE));
}
inline uint32_t localOrder(uint32_t shared,uint32_t native){
    int slot=mi_hub_index(native,MI_HUB_VOICE);
    if(slot<0)return shared;
    const int end=mi_hub_count(shared);
    uint32_t withVoice=mi_hub_toggle(shared,MI_HUB_VOICE);
    if(slot+1==mi_hub_count(native) || slot>=end)return withVoice;
    return mi_hub_move(withVoice,MI_HUB_VOICE,slot-end);
}

enum Field { Count,Mouse,Keyboard,MouseMap,KeyMap,Spatial,Positions,Order,Units,
             Size,Shortcut,Dwell,Edge,ChordEdge,Direct,Chord,Hotkey,Limit,Hover,
             MasterMap,MXKeysMap,Collapse,ClipImage,ClipText,ClipFiles,Fields };
using Value=std::array<int,6>;
using Stamp=std::pair<uint64_t,string>;
constexpr uint64_t maxClock=uint64_t(1)<<60;
inline bool valid(Field f,const Value& v){
    int n=v[0],used=f==Positions?6:(f==Chord || f==Hotkey)?2:1;
    for(int i=used;i<6;i++)if(v[i])return false;
    switch(f) {
        case Count:return n==2||n==3;
        case Mouse:return n==1||n==3;
        case Keyboard:return n==2||n==4;
        case MouseMap:case KeyMap:case MasterMap:case MXKeysMap:return permutation(n);
        case Collapse:case ClipImage:case ClipText:case ClipFiles:
        case Spatial:case Direct:return n==0||n==1;
        case Positions:for(int x:v)if(!range(x,-1000000,1000000))return false;return true;
        case Order:return n>=0 && sharedOrder(uint32_t(n))==n;
        case Units:return range(n,1,3);
        case Size:case Dwell:return range(n,0,3);
        case Shortcut:case Edge:case ChordEdge:return range(n,0,4);
        case Chord:case Hotkey:
            if(!range(v[1],0,15))return false;
            if(n==0)return f==Chord && v[1]!=0;
            return range(n,4,231) || range(n,0x1002,0x101f);
        case Limit:return n==10||n==30||n==50;
        case Hover:return range(n,0,7);
        default:return false;
    }
}
struct Document {
    std::array<string,3> ids{};
    std::array<Value,Fields> values{};
    std::array<Stamp,Fields> stamps{};
    uint64_t clock=0;
    Document() {
        int initial[]={2,1,2,123,123,0,0,MI_HUB_LEGACY_ORDER,2,1,0,1,0,0,1,0,14,30,0,
                       123,123,1,1,1,1};
        static_assert(sizeof(initial)/sizeof(*initial)==Fields);
        for(int i=0;i<Fields;i++)values[i][0]=initial[i];
        values[Chord][1]=1;values[Hotkey][1]=3;
    }
    int members()const{return ids[2].empty()?(ids[1].empty()?1:2):3;}
    int slot(const string &id)const {
        if(!id.empty())for(int i=0;i<3;i++)if(ids[i]==id)return i;
        return -1;
    }
    void write(std::ostream &out)const {
        for(auto& id:ids)out<<' '<<std::quoted(id);
        for(int i=0;i<Fields;i++){
            out<<' '<<stamps[i].first<<' '<<std::quoted(stamps[i].second);
            for(int x:values[i])out<<' '<<x;
        }
    }
    bool read(std::istream& in){
        std::set<string> unique;
        for(auto& id:ids) {
            if(!(in>>std::quoted(id)))return false;
            if(!id.empty() && (!shelf::hexId(id)||!unique.insert(id).second))return false;
        }
        if(ids[0].empty() || (ids[1].empty() && !ids[2].empty()))return false;
        for(int i=0;i<Fields;i++){
            auto& s=stamps[i];
            if(!(in>>s.first>>std::quoted(s.second)) || s.first>=maxClock ||
               (s.first?slot(s.second)<0:!s.second.empty()))return false;
            clock=std::max(clock,s.first);
            for(int& x:values[i])if(!(in>>x))return false;
            if(!valid(Field(i),values[i]))return false;
        }
        return ids[2].empty() || values[Count][0]==3;
    }
};

struct Extension {
    DeviceTable devices;
    Labels labels;
    void write(std::ostream& out)const{
        out<<"P2";
        devices.write(out);labels.write(out);
    }
    bool read(std::istream& in,int members){
        string tag;
        return (in>>tag) && tag=="P2" && devices.read(in,members) && labels.read(in,members);
    }
};

struct Message {
    Node sender;
    string host;
    bool full=false;
    Document cfg;
    Extension data{};
    bool extended=false;
    int k380=MI_K380_UNKNOWN;
    string encode()const {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out<<"D1";sender.write(out);out<<' '<<std::quoted(host)<<' '<<full;
        if(full)cfg.write(out);
        if(full && extended){out<<'\n';data.write(out);}
        auto wire=out.str();
        // The original two lines always win over an optional observation.
        // Never push an otherwise valid snapshot past the existing limit.
        if(full && extended && k380!=MI_K380_UNKNOWN && wire.size()+5<=16384){
            wire+="\nK1 ";
            wire+=char('0'+k380);
        }
        return wire;
    }
    bool decode(const string& raw){
        if(raw.size()>16384 || std::min(raw.size(),raw.find('\n'))>8192)return false;
        std::istringstream in(raw);
        in.imbue(std::locale::classic());
        string version;
        if(!(in>>version)||version!="D1"||!sender.read(in)||
           !(in>>std::quoted(host)>>full)||(!host.empty()&&!shelf::hexId(host)))return false;
        if(!full && !host.empty())return false;
        if(full && (!cfg.read(in)||cfg.ids[0]!=host||cfg.slot(sender.id)<0))return false;
        extended=full && in.peek()=='\n';
        if(extended && !data.read(in,cfg.members()))return false;
        k380=MI_K380_UNKNOWN;
        if(extended && in.peek()=='\n'){
            if(in.get()!='\n' || in.get()!='K' || in.get()!='1' || in.get()!=' ')return false;
            int value=in.get();
            if(value!='1' && value!='2')return false;
            k380=value-'0';
        }
        return in.peek()==std::char_traits<char>::eof();
    }
};

struct Model {
    Node own;
    Document cfg;
    Extension data;
    std::array<Node,3> peers{};
    std::array<Clock::time_point,3> seen{};
    std::array<bool,3> legacy{}; // A downgraded peer can still exchange base settings.
    // Direct observations only. These live outside Node, Document and the
    // persisted device extension. A slot alone is not an installation ID.
    struct Presence {
        string id;
        int state=MI_K380_UNKNOWN;
        Clock::time_point observed{};
        int recent(const string& expected,Clock::time_point now)const{
            // Profile heartbeats are four seconds apart, vs 15s for the
            // general online flag. Never treat silence as a disconnection.
            return id==expected && now>=observed && now-observed<std::chrono::seconds(6)
                ? state : MI_K380_UNKNOWN;
        }
    };
    std::array<Presence,3> k380{};
    int role=MI_DESK_UNSET;
    string trust,clipScope; // Local fingerprints only, never included in Message.
    std::set<string> rivals;
    bool initialized=false, conflict=false, dirty=false;
    uint64_t revision=1;
    int get(Field f)const{return cfg.values[f][0];}
    Field map(int kind)const{
        if(kind==MI_DESK_MOUSE)return get(Mouse)==3?MasterMap:MouseMap;
        return get(Keyboard)==4?MXKeysMap:KeyMap;
    }
    int self()const{return cfg.slot(own.id);}
    bool waiting()const{return role==MI_DESK_FOLLOW && cfg.ids[0].empty();}
    bool sharing()const{return role==MI_DESK_HOST || role==MI_DESK_FOLLOW;}
    bool editable()const{return initialized && !waiting() && !conflict;}
    bool sharingK380()const{
        return sharing() && editable() && !trust.empty() && get(Keyboard)==MI_K380 &&
               cfg.members()>1 && self()>=0;
    }
    void reportK380(int state,Clock::time_point now=Clock::now()){
        if(!sharingK380())return;
        k380[self()]={own.id,range(state,0,2)?state:MI_K380_UNKNOWN,now};
    }
    int locateK380(int target,Clock::time_point now=Clock::now())const{
        const int me=self(),count=cfg.members();
        if(!sharingK380() || !range(target,0,count-1) || me==target)return MI_K380_LOCATION_UNKNOWN;
        int found=-1;
        bool missing=true;
        for(int i=0;i<count;i++)if(i!=me){
            auto state=online(i)?k380[i].recent(cfg.ids[i],now):MI_K380_UNKNOWN;
            if(state==MI_K380_CONNECTED){
                if(found>=0)return MI_K380_LOCATION_UNKNOWN; // competing observations
                found=i;
            }else if(state!=MI_K380_DISCONNECTED)missing=false;
        }
        if(found>=0)return found==target?MI_K380_AT_TARGET:MI_K380_ELSEWHERE;
        return missing?MI_K380_ALL_DISCONNECTED:MI_K380_LOCATION_UNKNOWN;
    }
    void touch(){dirty=true; ++revision;}
    bool set(Field key,Value value) {
        if(!editable() || !valid(key,value) || cfg.clock>=maxClock-1 ||
           (key==Count && value[0]<3 && !cfg.ids[2].empty()))return false;
        if(cfg.values[key]!=value || !cfg.stamps[key].first) {
            if(key==Keyboard && cfg.values[key]!=value)k380={};
            cfg.values[key]=value;
            cfg.stamps[key]={++cfg.clock,own.id};
            touch();
        }
        return true;
    }
    // In 3.1.1 unstamped ones meant "not paused", not "enabled".
    // Apply only explicit fields. Never feed a stale native mask back as edits.
    int clipMask(int local)const{
        int mask=local&7;
        for(int i=0;i<3;i++){
            auto f=Field(ClipImage+i);
            if(cfg.stamps[f].first)mask=(mask&~(1<<i))|(get(f)<<i);
        }
        return mask;
    }
    bool seedClip(int local){
        if(role!=MI_DESK_HOST || !editable())return false;
        for(int i=0;i<3;i++){
            auto f=Field(ClipImage+i);
            if(!cfg.stamps[f].first && !set(f,{(local>>i)&1}))return false;
        }
        return true;
    }
    void init(string id,int mouse,int ml,int kl){
        own.id=std::move(id);
        cfg.ids[0]=own.id;
        initialized=true;
        set(Mouse,{mouse});
        if(range(ml,1,3))set(map(MI_DESK_MOUSE),{assign(123,0,ml)});
        if(range(kl,1,3))set(map(MI_DESK_KEYBOARD),{assign(123,0,kl)});
    }
    void changeRole(int mode,const string& fingerprint){
        k380={};
        rivals.clear();
        if(role==MI_DESK_HOST && mode==role && fingerprint==trust){
            // Reaffirming the same owner must not strand existing followers
            // by dropping their slots or resetting the document clock.
            conflict=false;touch();return;
        }
        int old=self();
        if(old>0)for(auto f:{MouseMap,KeyMap,MasterMap,MXKeysMap})cfg.values[f][0]=assign(get(f),0,channel(get(f),old));
        if(old>0)cfg.values[Positions]={};
        cfg.ids={};
        if(mode!=MI_DESK_FOLLOW)cfg.ids[0]=own.id;
        // A new sharing decision must start from this pairing's native
        // preferences or the new creator's seed, never a prior group's grant.
        clipScope.clear();data={};
        for(auto f:{ClipImage,ClipText,ClipFiles}){
            cfg.stamps[f]={};cfg.values[f]={1};
        }
        cfg.clock=0;
        for(auto& s:cfg.stamps)if(s.first)s={++cfg.clock,own.id};
        role=mode;trust=sharing()?fingerprint:"";
        conflict=false;peers={};seen={};legacy={};touch();
    }
    const Node& node(int i)const{return i==self()?own:peers[i];}
    bool online(int i)const{
        return i==self() || (seen[i]!=Clock::time_point{} &&
             Clock::now()-seen[i]<std::chrono::seconds(15));
    }
    string payload(Clock::time_point now=Clock::now())const{
        if(!sharing())return {};
        int state=sharingK380()?k380[self()].recent(own.id,now):MI_K380_UNKNOWN;
        return Message{own,cfg.ids[0],!waiting(),cfg,data,true,state}.encode();
    }
    bool receive(const string& raw){
        Message msg;
        if(!sharing() || !msg.decode(raw) || msg.sender.id==own.id ||
           msg.cfg.clock>cfg.clock+1000000000u)return false;
        if(waiting()){
            // A new installation advertises only its identity and screens.
            // The seed must be sent by the owner and explicitly include us.
            if(!msg.full || msg.host!=msg.sender.id || msg.cfg.slot(own.id)<1)return false;
            cfg=msg.cfg;touch();
        }
        const int me=self();
        if(msg.full && msg.host!=cfg.ids[0]){
            if(msg.host==msg.sender.id && rivals.size()<3 && rivals.insert(msg.sender.id).second){
                conflict=true;k380={};touch();
            }
            return false;
        }
        if(conflict){
            // A rival has explicitly changed from creating a group to joining
            // ours. Other traffic, even a trusted peer's heartbeat, cannot
            // resolve a conflict. Followers can miss the join introduction,
            // so also accept the former creator's own joined snapshot.
            if(!rivals.erase(msg.sender.id))return false;
            conflict=!rivals.empty();touch();
            if(conflict)return false;
        }
        if(role==MI_DESK_HOST && !msg.full && msg.host.empty() && cfg.slot(msg.sender.id)<0){
            int slot=cfg.ids[1].empty()?1:cfg.ids[2].empty()?2:-1;
            if(slot<0)return false;
            if(slot==2 && get(Count)!=3 && !set(Count,{3}))return false;
            cfg.ids[slot]=msg.sender.id;
            touch();
        }
        int from=cfg.slot(msg.sender.id);
        if(from<0 || me<0 || from==me)return false;
        // Only the seed can allocate slots. No other setting is privileged.
        if(msg.full && from==0){
            for(int i=1;i<3;i++)
                if(!cfg.ids[i].empty() && cfg.ids[i]!=msg.cfg.ids[i])return false;
            // An offline edit back to two slots can outrank the owner's
            // concurrent admission of computer #3. Resolve it before installing
            // the roster, or even our own next saved document cannot be read.
            if(!msg.cfg.ids[2].empty() && get(Count)!=3 &&
               cfg.stamps[Count]>=msg.cfg.stamps[Count] && !set(Count,{3}))return false;
            if(cfg.ids!=msg.cfg.ids){cfg.ids=msg.cfg.ids;touch();}
        }
        if(msg.full && msg.cfg.ids!=cfg.ids)return false;
        if(!online(from))++revision;
        seen[from]=Clock::now();
        // A join or a snapshot from an older version clears that sender's
        // previous status. Nothing here changes shared preferences.
        k380[from]={};
        if(!(peers[from]==msg.sender)){peers[from]=msg.sender;touch();}
        if(!msg.full)return true;
        if(legacy[from]==msg.extended){
            legacy[from]=!msg.extended;
            ++revision;
        }
        if(msg.extended){
            if(data.devices.merge(msg.data.devices,from))touch();
            if(data.labels.merge(msg.data.labels))touch();
        }
        // Lamport order and an installation-ID tie break converge without
        // comparing wall clocks. Concurrent edits to different fields survive.
        for(int i=0;i<Fields;i++)if(msg.cfg.stamps[i]>cfg.stamps[i]){
            if(i==Keyboard && cfg.values[i]!=msg.cfg.values[i])k380={};
            cfg.values[i]=msg.cfg.values[i];cfg.stamps[i]=msg.cfg.stamps[i];
            cfg.clock=std::max(cfg.clock,cfg.stamps[i].first);touch();
        }
        if(sharingK380() && msg.cfg.values[Keyboard][0]==MI_K380)
            k380[from]={msg.sender.id,msg.k380,seen[from]};
        return true;
    }

    // Keep a whole native desktop together. Store group origins only, not
    // OS display IDs. New monitors and a changed scale preserve usable edges.
    using Layout=std::array<Rect,3>;
    static bool overlap(int a,int w,int b,int v) {return a<b+v && b<a+w;}
    static bool overlaps(Rect a,Rect b){
        return overlap(a.x,a.w,b.x,b.w) && overlap(a.y,a.h,b.y,b.h);
    }
    static bool touches(Rect a,Rect b){
        return ((a.x+a.w==b.x || b.x+b.w==a.x) && overlap(a.y,a.h,b.y,b.h)) ||
               ((a.y+a.h==b.y || b.y+b.h==a.y) && overlap(a.x,a.w,b.x,b.w));
    }
    static Rect snap(Layout boxes,int count,int moving,int x,int y,int anchors=7) {
        Rect best=boxes[moving],r=best;
        int64_t distance=INT64_MAX;
        auto test=[&](int left,int top){
            Rect next{left,top,r.w,r.h};
            for(int i=0;i<count;i++)if(i!=moving && overlaps(next,boxes[i]))return;
            int64_t dx=left-x,dy=top-y;
            int64_t cost=dx*dx+dy*dy;
            if(cost<distance){distance=cost;best=next;}
        };
        for(int i=0;i<count;i++)if(i!=moving && (anchors&(1<<i))){
            auto b=boxes[i];
            int mx=std::min({128,b.w,r.w}),my=std::min({128,b.h,r.h});
            int sx=std::clamp(x,b.x-r.w+mx,b.x+b.w-mx);
            int sy=std::clamp(y,b.y-r.h+my,b.y+b.h-my);
            if(std::abs(sx-b.x)<64)sx=b.x;
            if(std::abs(sy-b.y)<64)sy=b.y;
            test(b.x-r.w,sy);test(b.x+b.w,sy);
            test(sx,b.y-r.h);test(sx,b.y+b.h);
        }
        return best;
    }
    // A resolution change or moving the middle computer can leave a gap
    // without causing overlap. Keep connected chains (including 0-2-1)
    // intact and attach only stranded boxes to the nearest reachable edge.
    static void reconnect(Layout& b,int count) {
        int anchors=1;
        while(anchors!=(1<<count)-1){
            int pick=-1;
            Rect next{};
            int64_t best=INT64_MAX;
            for(int i=1;i<count;i++)if(!(anchors&(1<<i))){
                auto p=b[i];
                for(int j=0;j<count;j++)if((anchors&(1<<j)) && touches(p,b[j])){
                    pick=i;next=p;best=0;break;
                }
                if(!best)break;
                auto q=snap(b,count,i,p.x,p.y,anchors);
                if(same(p,q))continue;
                int64_t dx=q.x-p.x,dy=q.y-p.y,cost=dx*dx+dy*dy;
                if(cost<best){pick=i;next=q;best=cost;}
            }
            if(pick<0)break;
            b[pick]=next;anchors|=1<<pick;
        }
    }
    Layout boxes()const{
        Layout b{};
        auto& p=cfg.values[Positions];
        int next=0;
        bool custom=p!=Value{};
        for(int i=0;i<get(Count);i++){
            auto r=node(i).bounds();
            b[i]={custom?p[2*i]:next,custom?p[2*i+1]:0,r.w,r.h};
            for(int j=0;j<i;++j)if(overlaps(b[i],b[j])){
                b[i]=snap(b,i+1,i,b[i].x,b[i].y);break;
            }
            next=b[i].x+b[i].w;
        }
        if(custom)reconnect(b,get(Count));
        return b;
    }
    // Keep drag feedback and the committed layout identical, even when
    // the middle machine moves and its former neighbour must reattach.
    bool propose(int i,int x,int y,Layout& b)const {
        if(!editable() || !range(i,0,get(Count)-1) ||
           !range(x,-1000000,1000000) || !range(y,-1000000,1000000))return false;
        b=boxes();
        b[i]=snap(b,get(Count),i,x,y);
        reconnect(b,get(Count));
        return true;
    }
    bool move(int i,int x,int y) {
        Layout b{};
        if(!propose(i,x,y,b))return false;
        Value v{};
        for(int j=1;j<get(Count);j++){
            v[2*j]=b[j].x-b[0].x;v[2*j+1]=b[j].y-b[0].y;
        }
        return set(Positions,v);
    }
    // Find the first display along the ray. A local display always wins
    // over crossing computers, including on staggered multi-monitor setups.
    int adjacent(int side,int x,int y)const{
        int me=self();
        if(!range(me,0,get(Count)-1) || !range(side,1,4))return -1;
        auto b=boxes();
        auto origin=own.bounds();
        if(!range(x,origin.x,origin.x+origin.w)||!range(y,origin.y,origin.y+origin.h))return -1;
        x+=b[me].x-origin.x;y+=b[me].y-origin.y;
        int best=-1,nearest=INT32_MAX;
        bool boundary=false;
        for(int i=0;i<get(Count);i++){
            auto base=node(i).bounds();
            auto check=[&](Rect s){
                s.x+=b[i].x-base.x;s.y+=b[i].y-base.y;
                if(side<=2 ? !range(y,s.y,s.y+s.h-1) : !range(x,s.x,s.x+s.w-1))return;
                int a=side==1 ? s.x-x :side==2 ? x-s.x-s.w+1
                                 :side==3 ? s.y-y : y-s.y-s.h+1;
                int distance=side==1 ? x-s.x-s.w :side==2 ? s.x-x-1
                                     :side==3 ? y-s.y-s.h : s.y-y-1;
                if(i==me && std::abs(a)<=2)boundary=true;
                if(distance < -2)return;
                if(i==me || distance<nearest){best=i;nearest=i==me?-5:distance;}
            };
            if(node(i).screens.empty())check(base);
            else for(auto r:node(i).screens)check(r);
        }
        return boundary && best!=me ? best:-1;
    }
    MIDeskRoute route(int side,int x,int y,bool probe=false)const{
        int me=self(),n=get(Count);
        MIDeskRoute result{get(Mouse),get(Keyboard),0,0,0,0,-1};
        if(!editable() || !range(me,0,n-1) || !range(side,0,4))return result;
        int target=(me+1)%n;
        if(!probe && side && get(Spatial)){
            target=adjacent(side,x,y);
            // A waiting rectangle is useful for arranging a future computer,
            // but must never be a destination or redirect to another edge.
            if(sharing() && range(target,0,n-1) && cfg.ids[target].empty())return result;
        }else if(!probe && sharing()){
            // Prefer an online peer in cycling order. When discovery is down,
            // a known computer can still be reached over its hardware channel.
            target=-1;
            for(int step=1;step<n;++step){
                int i=(me+step)%n;
                if(cfg.ids[i].empty())continue;
                if(target<0)target=i;
                if(online(i)){target=i;break;}
            }
        }
        if(!range(target,0,n-1) || target==me)return result;
        // Probe-only and local-only modes need channel numbers even when
        // there is no remote member. A probe never sends a switch command.
        result.ml=channel(get(map(MI_DESK_MOUSE)),me);result.kl=channel(get(map(MI_DESK_KEYBOARD)),me);
        result.mt=channel(get(map(MI_DESK_MOUSE)),target);result.kt=channel(get(map(MI_DESK_KEYBOARD)),target);
        result.slot=target;
        return result;
    }
};
} // namespace desk
