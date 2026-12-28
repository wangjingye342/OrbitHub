// Production authenticated transport, bound only to private loopback ports.
// No desktop hardware, user settings or file paths are used.
#ifndef MI_SHELF_TEST
#error Build this test and shelf_sync.cpp with -DMI_SHELF_TEST
#endif
#include "../shared/shelf_sync.hpp"
#include "../shared/desk_model.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <map>
#include <mutex>
#include <random>
#include <thread>

using namespace std::chrono_literals;
using namespace shelf;
using std::string;
using Clock=std::chrono::steady_clock;

template<class Predicate>
void waitFor(Predicate done,Clock::duration timeout=8s) {
    auto deadline=Clock::now()+timeout;
    while(!done() && Clock::now()<deadline)std::this_thread::sleep_for(10ms);
    assert(done());
}

struct Node {
    std::mutex mutex;
    string local;
    std::map<string,int> deliveries;
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<int> peers{0},oversizeWarnings{0};

    ~Node() {
        running=false;
        if(worker.joinable())worker.join();
    }
    void publish(const string& data) {
        std::lock_guard<std::mutex> guard(mutex);
        local=data;
    }
    int received(const string& data) {
        std::lock_guard<std::mutex> guard(mutex);
        auto it=deliveries.find(data);
        return it==deliveries.end()?0:it->second;
    }
    int total() {
        std::lock_guard<std::mutex> guard(mutex);
        int count=0;
        for(auto& item:deliveries)count+=item.second;
        return count;
    }
    void start(const string& key,Network net,const string& value,bool shelfControl=false,bool extended=false,
               bool presence=false) {
        publish(value);
        running=true;
        worker=std::thread([this,key,net,shelfControl,extended,presence] {
            Events events{[this]{return running.load();},[]{assert(false);},[this](const string& msg) {
                if(msg.find("8192")!=string::npos)++oversizeWarnings;
            }};
            Profile profile{
                [this]{std::lock_guard<std::mutex> guard(mutex);return local;},
                [this,extended](const string& bytes){
                    assert(!bytes.empty() && bytes.size()<=(extended?16384:8192));
                    std::lock_guard<std::mutex> guard(mutex);
                    ++deliveries[bytes];
                }
            };
            profile.extended=extended;
            profile.presence=presence;
            auto run=[&](Sync& sync) {
                while(running) {
                    sync.tick("");
                    if(!running)break;
                    assert(sync.ready());
                    peers=sync.peers();
                    std::this_thread::sleep_for(8ms);
                }
            };
            if(shelfControl) {
                // A legacy beacon with the same secret must remain invisible.
                // Empty inventory, never call Store::list or ingest a file.
                Store unused("");
                Sync sync(key,unused,events,net);
                sync.refresh({});
                run(sync);
            } else {
                Sync sync(key,profile,events,net);
                run(sync);
            }
        });
    }
};

int main() {
    Node a,b,c,wrong,shelfOnly;
    const uint16_t base=uint16_t(19000+std::random_device{}()%18000);
    auto net=[&](int id) {
        Network result;
        result.port=uint16_t(base+id);
        for(int i=0;i<5;++i)if(i!=id)result.loopback.push_back(uint16_t(base+i));
        return result;
    };
    const auto key=randomId();
    const string first("a\0x",3),second("b\0y",3),third("c\0z",3);
    wrong.start(randomId(),net(3),"wrong group");
    shelfOnly.start(key,net(4),"",true);
    a.start(key,net(0),first);
    b.start(key,net(1),second);
    waitFor([&]{return a.received(second) && b.received(first);});
    c.start(key,net(2),third);
    waitFor([&]{
        return a.received(third) && b.received(third) && c.received(first) && c.received(second)
            && a.peers==2 && b.peers==2 && c.peers==2;
    });

    // Stable *different* snapshots must not trigger an exchange on every tick.
    // Expect a heartbeat on every link after roughly four seconds.
    std::this_thread::sleep_for(450ms);
    int at=a.total(),bt=b.total(),ct=c.total();
    int ab=a.received(second),ac=a.received(third),ba=b.received(first);
    int bc=b.received(third),ca=c.received(first),cb=c.received(second);
    std::this_thread::sleep_for(1600ms);
    assert(a.total()==at && b.total()==bt && c.total()==ct);
    waitFor([&]{
        return a.received(second)>ab && a.received(third)>ac &&
               b.received(first)>ba && b.received(third)>bc &&
               c.received(first)>ca && c.received(second)>cb;
    },4s);
    assert(a.total()==at+2 && b.total()==bt+2 && c.total()==ct+2);

    // Trigger independent updates from every endpoint. A random lower ID
    // initiates each session, even if it was the higher ID which changed.
    string full(8192,0);
    for(size_t i=0;i<full.size();++i)full[i]=char(i%256);
    a.publish(full);
    waitFor([&]{return b.received(full) && c.received(full);},2200ms);
    b.publish("changed B");
    waitFor([&]{return a.received("changed B") && c.received("changed B");},2200ms);
    c.publish("changed C");
    waitFor([&]{return a.received("changed C") && b.received("changed C");},2200ms);

    // Real D1 snapshots travel through the authenticated profile transport.
    desk::Model host,mac,other;
    host.init(randomId(),1,1,2);mac.init(randomId(),1,2,1);other.init(randomId(),1,3,3);
    host.changeRole(MI_DESK_HOST,key);mac.changeRole(MI_DESK_FOLLOW,key);other.changeRole(MI_DESK_FOLLOW,key);
    assert(host.seedClip(0) && host.receive(mac.payload()) && host.receive(other.payload()));
    const auto initial=host.payload();
    a.publish(initial);
    waitFor([&]{return b.received(initial) && c.received(initial);},3s);
    assert(mac.receive(initial) && other.receive(initial) && mac.clipMask(7)==0);
    for(auto type:{desk::ClipImage,desk::ClipText,desk::ClipFiles})assert(mac.set(type,{1}));
    const auto all=mac.payload();
    b.publish(all);
    waitFor([&]{return a.received(all) && c.received(all);},3s);
    assert(host.receive(all) && other.receive(all) && host.clipMask(0)==7 && other.clipMask(0)==7);
    assert(host.set(desk::ClipText,{0}));
    const auto less=host.payload();
    a.publish(less);
    waitFor([&]{return b.received(less) && c.received(less);},3s);
    assert(mac.receive(less) && other.receive(less) && mac.clipMask(7)==5 && other.clipMask(7)==5);

    // Reject oversized snapshots without leaking a prefix or the old value.
    const string oversized(8193,'z');
    a.publish(oversized);
    waitFor([&]{return a.oversizeWarnings==1;},1500ms);
    std::this_thread::sleep_for(400ms);
    assert(a.oversizeWarnings==1 && !b.received(oversized) && !c.received(oversized));
    assert(!b.received(oversized.substr(0,8192)) && !c.received(oversized.substr(0,8192)));
    a.publish("");
    b.publish("for receive-only");
    waitFor([&]{return a.received("for receive-only");},2200ms);
    a.publish("resumed");
    waitFor([&]{return b.received("resumed") && c.received("resumed");},2200ms);
    assert(wrong.peers==0 && shelfOnly.peers==0 && wrong.total()==0);
    assert(!a.received("wrong group") && !b.received("wrong group") && !c.received("wrong group"));
    // Two new clients exchange complete data alongside a v3.3.4 reader
    // and a legacy reader, which accepts only the original line.
    Node firstNew,secondNew,legacy,v334;
    auto compatKey=randomId();
    auto compat=[&](int id) {
        Network n;n.port=uint16_t(base+id);
        for(int k=5;k<9;++k)if(k!=id)n.loopback.push_back(uint16_t(base+k));
        return n;
    };
    string expanded="D1 legacy-prefix\nP2 "+string(9000,'T');
    string prefix="D1 legacy-prefix";
    firstNew.start(compatKey,compat(5),expanded,false,true,true);
    secondNew.start(compatKey,compat(6),"D1 second\nP2 settings",false,true,true);
    legacy.start(compatKey,compat(7),"D1 previous");
    v334.start(compatKey,compat(8),"D1 v334\nP2 settings",false,true);
    waitFor([&]{return secondNew.received(expanded) && firstNew.received("D1 second\nP2 settings")
        && legacy.received(prefix) && legacy.received("D1 second") && firstNew.received("D1 previous");});
    legacy.publish("D1 revised");
    waitFor([&]{return secondNew.received("D1 revised") && firstNew.received("D1 revised");});
    assert(!legacy.received(expanded));
    // Older P2 and D1 readers reject *all* settings on trailing bytes.
    // Unknown/transition, connected and missing must all arrive promptly.
    const auto present=expanded+"\nK1 2", missing=expanded+"\nK1 1";
    firstNew.publish(present);
    waitFor([&]{return secondNew.received(present) && v334.received(expanded);},3s);
    firstNew.publish(missing);
    waitFor([&]{return secondNew.received(missing);},2200ms);
    auto previous=secondNew.received(expanded);
    firstNew.publish(expanded);
    waitFor([&]{return secondNew.received(expanded)>previous;},2200ms);
    assert(!legacy.received(present) && !legacy.received(missing));
    assert(!v334.received(present) && !v334.received(missing));
    std::cout<<"Desktop profiles: three-way live snapshots, heartbeat, size bounds, group and shelf isolation passed.\n";
}
