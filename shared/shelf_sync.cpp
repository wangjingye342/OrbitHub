// Two independent protocols: shared shelf and desktop settings. They reuse
// socket and authenticated channel code but have distinct keys and messages.
// UDP announces presence and an opaque generation, never names or paths.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <net/if.h>
#include <netinet/tcp.h>
#include <ifaddrs.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include "shelf_sync.hpp"
#include "monocypher/monocypher.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <stdexcept>

namespace shelf {
namespace {
using Bytes = std::vector<uint8_t>;
using Tag = std::array<uint8_t,16>;
using Key = std::array<uint8_t,32>;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr size_t MAX_BLOCK=65536;
constexpr size_t MAX_PROFILE=8192, MAX_EXTENDED_PROFILE=16384;
constexpr uint64_t TTL=7*86400;
constexpr size_t MAX_CATALOG=maxActive*(16+1+8+8+2+240)+256*25+2;
struct Failure {};
void check(bool condition) { if (!condition) throw Failure{}; }
void randomBytes(uint8_t* to, size_t n) {
#ifdef _WIN32
    check(BCryptGenRandom(nullptr,to,(ULONG)n,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0);
#else
    arc4random_buf(to,n);
#endif
}
std::string hex(const uint8_t* data,size_t n) {
    constexpr char digits[]="0123456789abcdef";
    std::string s;
    for(size_t i=0;i<n;i++) {
        s+=digits[data[i]>>4];
        s+=digits[data[i]&15];
    }
    return s;
}
void append(Bytes& out,const void* data,size_t n) {
    auto p=static_cast<const uint8_t*>(data);
    out.insert(out.end(),p,p+n);
}
void integer(Bytes& out,uint64_t value,int n) {
    while (n>0) out.push_back(uint8_t(value>>(8*--n)));
}
void appendID(Bytes& out,const std::string& id) {
    check(hexId(id));
    auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
    for(size_t i=0;i<32;i+=2) out.push_back(uint8_t(digit(id[i])*16+digit(id[i+1])));
}
struct Reader {
    const Bytes& data;
    size_t pos=0;
    const uint8_t* take(size_t n) {
        check(n<=data.size()-pos);
        pos+=n;
        return data.data()+pos-n;
    }
    uint64_t number(size_t n) {
        auto p=take(n);
        uint64_t v=0;
        for(size_t i=0;i<n;++i) v=(v<<8)|p[i];
        return v;
    }
    std::string id() { return hex(take(16),16); }
};
Key subkey(const std::string& key,const char* purpose) {
    Key h{};
    check(!key.empty() && key.size()<=64);
    crypto_blake2b_keyed(h.data(),h.size(),(const uint8_t*)key.data(),key.size(),
                         (const uint8_t*)purpose,strlen(purpose));
    return h;
}
Tag mac(const Key& key,const uint8_t* msg,size_t n) {
    Tag t{};
    crypto_blake2b_keyed(t.data(),t.size(),key.data(),key.size(),msg,n);
    return t;
}
using Catalog=std::map<std::string,Item>;
Bytes encode(const std::vector<Item>& items) {
    Catalog ordered;
    for(auto& item:items) ordered[item.id]=item;
    Bytes b;
    integer(b,ordered.size(),2);
    for(const auto& entry:ordered) {
        const auto& file=entry.second;
        appendID(b,file.id);
        b.push_back(file.removed?1:0);
        integer(b,file.created,8);
        if(file.removed) continue;
        check(validName(file.name));
        integer(b,file.size,8);
        integer(b,file.name.size(),2);
        append(b,file.name.data(),file.name.size());
    }
    check(b.size()<=MAX_CATALOG);
    return b;
}
Catalog decode(const Bytes& bytes) {
    Reader in{bytes};
    auto count=in.number(2);
    check(count<=384);
    Catalog result;
    const auto now=uint64_t(time(nullptr));
    unsigned live=0,deleted=0;
    while(count--) {
        Item item;
        item.id=in.id();
        auto flag=in.number(1);
        check(flag<=1 && !result.count(item.id));
        item.removed=flag!=0;
        item.created=in.number(8);
        check(item.created<=now+300);
        if(!item.removed) {
            check(++live<=maxActive);
            item.size=in.number(8);
            auto n=in.number(2);
            check(n>0 && n<=240 && item.size<=(2ULL<<30));
            item.name.assign((const char*)in.take(size_t(n)),size_t(n));
            check(validName(item.name));
        } else check(++deleted<=256);
        if(item.created+TTL>now) result.emplace(item.id,item);
    }
    check(in.pos==bytes.size());
    return result;
}

#ifdef _WIN32
using Handle=SOCKET;
using AddrLen=int;
constexpr Handle invalid=INVALID_SOCKET;
void closeSocket(Handle h) { closesocket(h); }
bool nonblocking(Handle h) {
    u_long set=1;
    return ioctlsocket(h,FIONBIO,&set)==0;
}
bool pending() {
    auto e=WSAGetLastError();
    return e==WSAEINPROGRESS || e==WSAEWOULDBLOCK || e==WSAEINTR;
}
#else
using Handle=int;
using AddrLen=socklen_t;
constexpr Handle invalid=-1;
void closeSocket(Handle h) { close(h); }
bool nonblocking(Handle h) {
    int yes=1;
    return h<FD_SETSIZE && fcntl(h,F_SETFL,O_NONBLOCK)==0 &&
           setsockopt(h,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof yes)==0;
}
bool pending() { return errno==EAGAIN || errno==EWOULDBLOCK || errno==EINPROGRESS || errno==EINTR; }
#endif
struct Socket {
    Handle h=invalid;
    Socket()=default;
    Socket(const Socket&)=delete;
    Socket& operator=(const Socket&)=delete;
    ~Socket() { reset(); }
    void reset(Handle other=invalid) { if(h!=invalid) closeSocket(h); h=other; }
};
sockaddr_in address(uint32_t ip,uint16_t port) {
    sockaddr_in a{};
#ifndef _WIN32
    a.sin_len=sizeof a;
#endif
    a.sin_family=AF_INET;
    a.sin_port=htons(port);
    a.sin_addr.s_addr=ip;
    return a;
}
bool openBound(Socket& s,int type,uint16_t port) {
    s.reset(socket(AF_INET,type,0));
    if(s.h==invalid || !nonblocking(s.h)) return false;
    int one=1;
    if(type==SOCK_DGRAM)
        setsockopt(s.h,SOL_SOCKET,SO_BROADCAST,(const char*)&one,sizeof one);
#ifdef _WIN32
    setsockopt(s.h,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,(const char*)&one,sizeof one);
#else
    if(type==SOCK_STREAM) setsockopt(s.h,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
#endif
#ifdef MI_SHELF_TEST
    auto a=address(htonl(INADDR_LOOPBACK),port);
#else
    auto a=address(htonl(INADDR_ANY),port);
#endif
    if(bind(s.h,(sockaddr*)&a,sizeof a)!=0) return false;
    return type==SOCK_DGRAM || listen(s.h,8)==0;
}
#ifndef MI_SHELF_TEST
std::set<uint32_t> broadcasts() {
    std::set<uint32_t> ips{INADDR_BROADCAST};
#ifdef _WIN32
    ULONG n=0;
    if(GetIpAddrTable(nullptr,&n,FALSE)==ERROR_INSUFFICIENT_BUFFER && n<=1024*1024) {
        Bytes data(n);
        auto t=(MIB_IPADDRTABLE*)data.data();
        if(GetIpAddrTable(t,&n,FALSE)==NO_ERROR) for(DWORD i=0;i<t->dwNumEntries;++i) {
            auto a=t->table[i];
            if(!a.dwAddr || (ntohl(a.dwAddr)>>24)==127 || ntohl(a.dwMask)>=0xfffffffeu || !a.dwMask) continue;
            ips.insert(a.dwAddr|~a.dwMask);
        }
    }
#else
    ifaddrs* all=nullptr;
    if(getifaddrs(&all)==0) {
        for(auto p=all;p;p=p->ifa_next) {
            auto flags=p->ifa_flags;
            if(!p->ifa_addr || p->ifa_addr->sa_family!=AF_INET || !p->ifa_dstaddr ||
               !(flags&IFF_UP) || !(flags&IFF_BROADCAST) || (flags&IFF_LOOPBACK)) continue;
            ips.insert(((sockaddr_in*)p->ifa_dstaddr)->sin_addr.s_addr);
        }
        freeifaddrs(all);
    }
#endif
    return ips;
}
#endif
bool waitReady(Handle s,bool writing,int millis) {
    fd_set f;
    FD_ZERO(&f); FD_SET(s,&f);
    timeval tv{millis/1000,(millis%1000)*1000};
#ifdef _WIN32
    int nfds=0;
#else
    int nfds=s+1;
#endif
    return select(nfds,writing?nullptr:&f,writing?&f:nullptr,nullptr,&tv)>0;
}
enum Type : uint8_t { Proof=1, Index, Request, Chunk, EndFile, Done, Ack, Snapshot };
struct Channel {
    Handle sock;
    Events& events;
    crypto_aead_ctx tx{},rx{};
    Channel(Handle s,Events& e):sock(s),events(e) {}
    ~Channel(){crypto_wipe(&tx,sizeof tx);crypto_wipe(&rx,sizeof rx);}
    void io(bool writing,uint8_t* p,size_t length) {
        auto deadline=Clock::now()+5s;
        while(length) {
            check(events.current() && Clock::now()<deadline);
            int n=writing ? ::send(sock,(char*)p,int(length),0) : recv(sock,(char*)p,int(length),0);
            if(n<0 && pending()) { waitReady(sock,writing,150); continue; }
            check(n>0);
            p+=n;length-=size_t(n);
        }
    }
    void start(bool client,const Key& key,const std::string& own,const std::string& other,const Bytes& request={}) {
        int one=1;
        setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,(const char*)&one,sizeof one);
        // Fresh nonces on both ends. Bind the two roles and both advertised
        // session IDs to the encrypted exchange; no catalog before proof.
        Bytes hello;
        appendID(hello,client?own:other);
        appendID(hello,client?other:own);
        hello.resize(80);
        if(client) {
            randomBytes(hello.data()+32,24);
            io(true,hello.data(),56);
            io(false,hello.data()+56,24);
        } else {
            check(request.size()==56);
            check(std::equal(request.begin(),request.begin()+32,hello.begin()));
            std::copy(request.begin()+32,request.end(),hello.begin()+32);
            randomBytes(hello.data()+56,24);
            io(true,hello.data()+56,24);
        }
        uint8_t keys[64];
        crypto_blake2b_keyed(keys,sizeof keys,key.data(),key.size(),hello.data(),hello.size());
        crypto_aead_init_x(client?&tx:&rx,keys,hello.data()+32);
        crypto_aead_init_x(client?&rx:&tx,keys+32,hello.data()+56);
        crypto_wipe(keys,sizeof keys);
        if(client) { send(Proof);get(Proof,0); }
        else { get(Proof,0);send(Proof); }
    }
    void send(Type type,const uint8_t* data=nullptr,size_t n=0) {
        check(n<=MAX_BLOCK);
        Bytes packet{uint8_t(type)};
        integer(packet,n,4);
        packet.resize(21+n);
        crypto_aead_write(&tx,packet.data()+21,packet.data()+5,packet.data(),5,data,n);
        io(true,packet.data(),packet.size());
    }
    Bytes get(Type type,size_t limit) {
        uint8_t header[21];
        io(false,header,sizeof header);
        uint32_t n=0;
        for(int i=1;i<5;++i)n=(n<<8)|header[i];
        check(header[0]==type && n<=limit);
        Bytes b(n+1);
        io(false,b.data(),n);
        check(crypto_aead_read(&rx,b.data(),header+5,header,5,b.data(),n)==0);
        b.resize(n);
        return b;
    }
    void exchangeProfile(bool client,const std::string& local,const Profile& profile,bool extended,bool presence) {
        size_t n=local.size();
        if(profile.extended && (!extended || (profile.presence && !presence))) {
            auto end=local.find('\n');
            if(extended && end!=std::string::npos)end=local.find('\n',end+1);
            n=std::min(n,end);
        }
        check(n<=(extended?MAX_EXTENDED_PROFILE:MAX_PROFILE));
        auto give=[&]{send(Snapshot,(const uint8_t*)local.data(),n);};
        if(client)give();
        auto remote=get(Snapshot,profile.extended?MAX_EXTENDED_PROFILE:MAX_PROFILE);
        if(!client)give();
        check(events.current());
        if(!remote.empty())profile.receive(std::string(remote.begin(),remote.end()));
    }
    struct Progress {
        Events& events;
        const char* label;
        int previous=-1;
        Clock::time_point next{};
        void update(uint64_t transferred,uint64_t total) {
            int percent=total?int(transferred*100/total):100;
            auto now=Clock::now();
            if(percent==previous && now<next)return;
            events.status(std::string(label)+" "+std::to_string(percent)+"%");
            previous=percent;
            next=now+2s;
        }
    };
    void putFile(const std::string& id,Store& store,uint64_t size) {
        Progress progress{events,"正在发送文件"};
        uint64_t sent=0;
        check(store.send(id,[&](const uint8_t* block,size_t n) {
            if(!n || n>size-sent) return false;
            send(Chunk,block,n);
            sent+=n;
            progress.update(sent,size);
            return true;
        }));
        check(sent==size);
        send(EndFile);
    }
    void fetch(const Item& file,Store& store) {
        Progress progress{events,"正在接收文件"};
        progress.update(0,file.size);
        send(Request,(const uint8_t*)file.id.data(),32);
        uint64_t left=file.size;
        Bytes pendingBytes;
        size_t pos=0;
        if(!left)get(EndFile,0);
        bool complete=store.receive(file,[&](uint8_t* dst,size_t n) {
            if(n>left || !n)return false;
            while(n) {
                if(pos==pendingBytes.size()) {
                    pendingBytes=get(Chunk,size_t(std::min<uint64_t>(left,MAX_BLOCK)));
                    if(pendingBytes.empty())return false;
                    pos=0;
                }
                size_t count=std::min(n,pendingBytes.size()-pos);
                memcpy(dst,pendingBytes.data()+pos,count);
                dst+=count; n-=count; left-=count; pos+=count;
            }
            if(!left)get(EndFile,0);
            progress.update(file.size-left,file.size);
            return events.current();
        });
        check(complete && !left);
        events.changed();
    }
    // Each endpoint is the requester once. A direction ends with an empty
    // request. Never use an offered filename as a path on the sender.
    void serve(Store& store,const Catalog& own) {
        std::set<std::string> done;
        while(true) {
            auto request=get(Request,32);
            if(request.empty())break;
            std::string id(request.begin(),request.end());
            auto it=own.find(id);
            check(it!=own.end() && !it->second.removed && done.insert(id).second);
            events.status("正在发送文件");
            putFile(id,store,it->second.size);
        }
        send(Done);
    }
    void pull(Store& store,const Catalog& own,const Catalog& remote) {
        for(auto& e:remote) {
            const auto& item=e.second;
            if(!item.removed && !own.count(item.id)) fetch(item,store);
        }
        send(Request); get(Done,0);
    }
    void exchange(bool client,Store& store) {
        auto data=encode(store.list());
        Catalog own=decode(data),remote;
        auto give=[&]{send(Index,data.data(),data.size());};
        auto take=[&]{remote=decode(get(Index,MAX_CATALOG));};
        if(client){give();take();}else{take();give();}
        for(auto& e:remote) {
            auto& item=e.second;
            if(!item.removed) continue;
            auto it=own.find(item.id);
            if(it!=own.end() && it->second.removed)continue;
            check(events.current() && store.tombstone(item.id,item.created));
            events.changed();
        }
        if(client){pull(store,own,remote);serve(store,own);get(Ack,0);}
        else {serve(store,own);pull(store,own,remote);send(Ack);}
    }
};
} // namespace

bool hexId(const std::string& s) {
    return s.size()==32 && s.find_first_not_of("0123456789abcdef")==std::string::npos;
}
std::string randomId() {
    Tag bytes{};
    randomBytes(bytes.data(),bytes.size());
    return hex(bytes.data(),bytes.size());
}
std::string derive(const std::string& secret,const char* purpose) {
    auto h=subkey(secret,purpose);
    return hex(h.data(),16);
}

struct Sync::Impl {
    Store* store; // Null for a desktop profile. No file store is opened.
    Profile profile;
    std::string local;
    bool oversized=false;
    Events events;
    Network net;
    Socket udp,tcp;
    std::string node=randomId();
    Key beaconKey,channelKey;
    Tag revision{};
    bool bound=false;
    Clock::time_point announce{},rebind{},interfaces{};
    std::set<uint32_t> cachedBroadcasts;
    struct Peer {
        sockaddr_in endpoint{};
        Tag revision{};
        Clock::time_point seen{},retry{},answered{};
        Clock::time_point earliest{};
        unsigned failures=0;
        bool extended=false,presence=false;
    };
    std::map<std::string,Peer> peers;
    std::string lastPeer;

    Impl(const std::string& shared,Store* s,Profile p,Events cb,Network n)
        :store(s),profile(std::move(p)),events(std::move(cb)),net(std::move(n)),
         beaconKey(subkey(shared,s?"MonitorInput/shelf/beacon/v1":"OrbitHub/desk/beacon/v1")),
         channelKey(subkey(shared,s?"MonitorInput/shelf/transfer/v1":"OrbitHub/desk/transfer/v1")) {
        if(!store) {
            check(events.current && profile.provide && profile.receive && net.port);
            if(!events.status)events.status=[](const std::string&){};
            randomBytes(revision.data(),revision.size());
        }
#ifdef _WIN32
        static bool started=[] { WSADATA d{}; return WSAStartup(MAKEWORD(2,2),&d)==0; }();
        check(started);
#endif
    }
    ~Impl() {
        crypto_wipe(beaconKey.data(),beaconKey.size());
        crypto_wipe(channelKey.data(),channelKey.size());
    }
    void refresh(const std::vector<Item>& items) {
        if(!store)return;
        auto normalized=items;
        // Two offline endpoints can independently remove the same item.
        // Their tombstone timestamps need not agree for convergence.
        for(auto& item:normalized) if(item.removed) item.created=0;
        auto b=encode(normalized);
        auto tag=mac(beaconKey,b.data(),b.size());
        if(tag!=revision) {revision=tag;announce={};}
    }
    void refreshProfile() {
        auto next=profile.provide();
        if(next.size()>(profile.extended?MAX_EXTENDED_PROFILE:MAX_PROFILE)) {
            if(!oversized)events.status(profile.extended?"设置快照过大，已暂停发送":"设置快照超过 8192 字节，已暂停发送");
            oversized=true;
            next.clear(); // Never truncate or keep advertising a stale snapshot.
        } else oversized=false;
        if(local==next)return;
        local.swap(next);
        // Desktop snapshots generally differ between participants. Advertise
        // only a fresh opaque token on change, not a hash of local settings.
        randomBytes(revision.data(),revision.size());
        announce={};
        for(auto& e:peers)if(!e.second.failures)e.second.retry={};
    }
    const char* magic() const {return store?"MSH\1":"ODP\1";}
    Bytes hello(const char* extension=nullptr) {
        Bytes b;
        append(b,extension?extension:magic(),4);
        appendID(b,node);
        append(b,revision.data(),revision.size());
        integer(b,uint64_t(time(nullptr)),8);
        auto tag=mac(beaconKey,b.data(),b.size());
        append(b,tag.data(),tag.size());
        return b;
    }
    void advertise(const Bytes& packet,const sockaddr_in& a) {
        if(!events.current())return;
        // Advertise capabilities only. Presence itself never appears on UDP.
        // Keep the legacy and v2 announcements byte-compatible for old peers.
        if(!store && profile.extended){
            if(profile.presence){
                auto presence=hello("ODP\3");
                sendto(udp.h,(const char*)presence.data(),int(presence.size()),0,(const sockaddr*)&a,sizeof a);
            }
            auto ext=hello("ODP\2");
            sendto(udp.h,(const char*)ext.data(),int(ext.size()),0,(const sockaddr*)&a,sizeof a);
        }
        sendto(udp.h,(const char*)packet.data(),int(packet.size()),0,(const sockaddr*)&a,sizeof a);
    }
    void broadcast(const std::string& hint) {
        auto b=hello();
#ifdef MI_SHELF_TEST
        (void)hint;
        for(auto port:net.loopback) advertise(b,address(htonl(INADDR_LOOPBACK),port));
#else
        auto now=Clock::now();
        if(now>=interfaces) {cachedBroadcasts=broadcasts();interfaces=now+30s;}
        for(auto ip:cachedBroadcasts) advertise(b,address(ip,net.port));
        in_addr ip{};
        if(!hint.empty() && inet_pton(AF_INET,hint.c_str(),&ip)==1) advertise(b,address(ip.s_addr,net.port));
#endif
        for(auto& p:peers)advertise(b,p.second.endpoint);
    }
    void discover() {
        for(unsigned i=0;i<32;++i) {
            sockaddr_in from{};
            AddrLen len=sizeof from;
            uint8_t b[80];
            int n=recvfrom(udp.h,(char*)b,sizeof b,0,(sockaddr*)&from,&len);
            if(n<0)break;
            if(n!=60)continue;
            bool presence=!store && profile.extended && profile.presence && !memcmp(b,"ODP\3",4);
            bool extension=presence || (!store && profile.extended && !memcmp(b,"ODP\2",4));
            if(!extension && memcmp(b,magic(),4))continue;
#ifdef MI_SHELF_TEST
            if(from.sin_addr.s_addr!=htonl(INADDR_LOOPBACK))continue;
#else
            if(ntohs(from.sin_port)!=net.port)continue;
#endif
            auto signature=mac(beaconKey,b,44);
            if(crypto_verify16(signature.data(),b+44))continue;
            auto id=hex(b+4,16);
            if(id==node || (peers.size()>=32 && !peers.count(id)))continue;
            uint64_t stamp=0;
            for(int j=36;j<44;++j) stamp=(stamp<<8)|b[j];
            auto current=uint64_t(time(nullptr));
            if(stamp>current+120 || stamp<current-120)continue;
            auto now=Clock::now();
            auto& peer=peers[id];
            Tag generation{};
            std::copy(b+20,b+36,generation.begin());
            bool changed=peer.revision!=generation || peer.endpoint.sin_addr.s_addr!=from.sin_addr.s_addr ||
                         (extension && !peer.extended) || (presence && !peer.presence);
            peer.extended|=extension;
            peer.presence|=presence;
            peer.endpoint=from;
            peer.seen=now;
            if(changed) {
                peer.revision=generation;
                peer.failures=0;
                peer.retry=now;
                if(now-peer.answered>200ms) {
                    advertise(hello(),from);
                    peer.answered=now;
                }
            }
        }
    }
    void talk(Handle h,bool client,const std::string& id,Peer& peer,const Bytes& helloBytes={}) {
        try {
            Channel ch(h,events);
            ch.start(client,channelKey,node,id,helloBytes);
            if(store)ch.exchange(client,*store);
            else ch.exchangeProfile(client,local,profile,peer.extended,peer.presence);
            peer.failures=0;
            peer.seen=Clock::now();
            if(store) {
                peer.retry=peer.seen+1500ms;
                events.status("暂存区已同步");
                announce={};
            } else {
                // One heartbeat per pair even when neither side changed.
                // Keep rapid edits from opening a connection every tick.
                peer.retry=peer.seen+4s;
                peer.earliest=peer.seen+150ms;
            }
        } catch(...) {
            peer.retry=Clock::now()+std::chrono::seconds(1<<std::min(5u,peer.failures++));
            events.status(store?"同步中断，将自动重试":"设置同步中断，将自动重试");
        }
    }
    bool acceptOne() {
        sockaddr_in remote{};
        AddrLen len=sizeof remote;
        Socket s;
        s.reset(accept(tcp.h,(sockaddr*)&remote,&len));
        if(s.h==invalid)return false;
        if(!nonblocking(s.h))return false;
        bool known=false;
        for(auto& kv:peers) if(kv.first<node && kv.second.endpoint.sin_addr.s_addr==remote.sin_addr.s_addr)known=true;
        if(!known)return false;
        Bytes request(56);
        try {
            Channel ch(s.h,events);
            ch.io(false,request.data(),request.size());
            auto id=hex(request.data(),16);
            auto found=peers.find(id);
            if(found==peers.end() || id>=node || found->second.endpoint.sin_addr.s_addr!=remote.sin_addr.s_addr)
                return false;
            talk(s.h,false,id,found->second,request);
        } catch(...) {}
        return true;
    }
    void contact(const std::string& id,Peer& peer) {
        Socket s;
        s.reset(socket(AF_INET,SOCK_STREAM,0));
        peer.retry=Clock::now()+2s;
        if(s.h==invalid || !nonblocking(s.h))return;
        auto a=peer.endpoint;
        if(connect(s.h,(sockaddr*)&a,sizeof a)!=0) {
            if(!pending())return;
            bool ok=false;
            for(int i=0;i<10 && events.current();++i) if(waitReady(s.h,true,100)){ok=true;break;}
            int err=0;
            AddrLen n=sizeof err;
            if(!ok || getsockopt(s.h,SOL_SOCKET,SO_ERROR,(char*)&err,&n)!=0 || err) {
                if(++peer.failures>=3)events.status("无法连接，请检查防火墙");
                return;
            }
        }
        talk(s.h,true,id,peer);
    }
    void tick(const std::string& hint) {
        if(!store) {
            if(!events.current())return;
            refreshProfile();
        }
        auto now=Clock::now();
        if(!bound) {
            if(now<rebind)return;
            rebind=now+5s;
            if(!openBound(udp,SOCK_DGRAM,net.port) || !openBound(tcp,SOCK_STREAM,net.port)) {
                udp.reset();tcp.reset();return;
            }
            bound=true;
        }
        for(auto it=peers.begin();it!=peers.end();) {
            if(now-it->second.seen>12s)it=peers.erase(it);else ++it;
        }
        if(now>=announce) {
            broadcast(hint);
            announce=now+2500ms;
        }
        discover();
        if(acceptOne() || peers.empty())return;
        // One session moves both ways. Only the lower random node ID
        // initiates a connection. Rotate among peers when several are behind.
        auto it=peers.upper_bound(lastPeer);
        for(size_t n=peers.size();n;--n) {
            if(it==peers.end())it=peers.begin();
            auto& peer=it->second;
            bool due=store ? peer.revision!=revision : peer.earliest<=now;
            if(node<it->first && due && peer.retry<=now) {
                lastPeer=it->first;
                contact(it->first,it->second);
                break;
            }
            ++it;
        }
    }
};

Sync::Sync(const std::string& key,Store& store,Events events,Network net)
    :impl(new Impl(key,&store,{},std::move(events),std::move(net))) {}
Sync::Sync(const std::string& key,Profile profile,Events events,Network net)
    :impl(new Impl(key,nullptr,std::move(profile),std::move(events),std::move(net))) {}
Sync::~Sync()=default;
void Sync::tick(const std::string& hint) {impl->tick(hint);}
void Sync::refresh(const std::vector<Item>& items){impl->refresh(items);}
int Sync::peers() const{return int(impl->peers.size());}
bool Sync::ready() const{return impl->bound;}
} // namespace shelf
