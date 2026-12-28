// Pure in-memory integration of the production desktop models. No settings,
// clock sleeps, LAN, native display enumeration or HID operations.
#include "../shared/desk_model.hpp"
#include "../shared/handoff.h"
#include <cassert>
#include <iostream>

namespace {
using namespace desk;
constexpr int direct=0,left=1,right=2,up=3,down=4;
const string trust(32,'e');

Model device(char id,int ml,int kl) {
    Model m;
    m.init(string(32,id),MI_VERTICAL,ml,kl);
    m.own.name=string("Desk \"")+id+"\" \\ 工作台";
    return m;
}
void identical(const Model& a,const Model& b) {
    assert(a.cfg.ids==b.cfg.ids && a.cfg.values==b.cfg.values &&
           a.cfg.stamps==b.cfg.stamps && a.cfg.clock==b.cfg.clock);
}
void rejected(Model& dst,const string& data) {
    auto before=dst;
    assert(!dst.receive(data));
    identical(before,dst);
    assert(dst.revision==before.revision && dst.conflict==before.conflict &&
           dst.rivals==before.rivals && dst.peers==before.peers && dst.seen==before.seen);
}
struct Group {
    Model a=device('a',2,1), b=device('b',3,2), c=device('c',1,3);
    void converge() {
        // Each round starts with a consistent snapshot of each sender.
        for(int round=0;round<2;++round) {
            auto x=a.payload(),y=b.payload(),z=c.payload();
            assert(a.receive(z) && a.receive(y));
            assert(b.receive(x) && b.receive(z));
            assert(c.receive(y) && c.receive(x));
        }
        identical(a,b);
        identical(b,c);
    }
    Group() {
        a.own.screens={{0,-720,1280,720},{0,0,1280,720}};
        b.own.screens={{-900,0,900,720}};
        c.own.screens={{0,0,800,600}};
        assert(a.payload().empty() && b.payload().empty() && c.payload().empty());
        a.changeRole(MI_DESK_HOST,trust);
        assert(a.set(Keyboard,{MI_MX_KEYS}) && a.set(Size,{2}) && a.set(Order,{0x213}));
        assert(a.set(Hotkey,{0x1004,2}) && a.set(Limit,{50}));
        rejected(c,a.payload());
        b.changeRole(MI_DESK_LOCAL,trust);
        assert(!b.sharing() && b.trust.empty() && b.payload().empty());
        rejected(b,a.payload());
        b.changeRole(MI_DESK_FOLLOW,trust);
        c.changeRole(MI_DESK_FOLLOW,trust);
        assert(b.waiting() && !b.editable() && b.self()==-1);
        assert(!b.set(Mouse,{MI_MASTER3}) && b.route(direct,0,0).slot==-1);
        Message intro;
        assert(intro.decode(b.payload()) && intro.sender==b.own && !intro.full && intro.host.empty());
        rejected(b,a.payload()); // An owner must first allocate this installation.
        assert(a.receive(b.payload()) && b.receive(a.payload()));
        assert(a.self()==0 && b.self()==1 && !b.waiting() && b.editable());
        assert(b.get(MouseMap)==213 && b.get(MXKeysMap)==123 && b.get(Keyboard)==MI_MX_KEYS);
        assert(b.get(Order)==0x213 && b.get(Hotkey)==0x1004 && b.get(Limit)==50);
        identical(a,b);
        assert(a.route(direct,0,0).slot==1 && b.route(direct,0,0).slot==0);
        assert(a.receive(c.payload()) && a.get(Count)==3);
        assert(b.receive(a.payload()));
        rejected(c,b.payload()); // A follower cannot seed a new installation.
        assert(c.receive(a.payload()) && c.self()==2);
        converge();
        for(Model* m:{&a,&b,&c}) {
            assert(m->online(0) && m->online(1) && m->online(2));
            assert(m->node(0)==a.own && m->node(1)==b.own && m->node(2)==c.own);
        }
        auto revision=a.revision;
        converge();
        assert(a.revision==revision); // Idle heartbeats do not trigger UI writes.
    }
};

void routing() {
    for(int original:{123,132,213,231,312,321})
        for(int i=0;i<3;++i)for(int n=1;n<=3;++n) {
            int next=assign(original,i,n),old=channel(original,i);
            assert(permutation(next) && channel(next,i)==n && assign(next,i,old)==original);
            for(int j=0;j<3;++j)if(j!=i) {
                int value=channel(original,j);
                assert(channel(next,j)==(value==n?old:value));
            }
        }
    Group g;
    assert(g.a.set(MouseMap,{assign(g.a.get(MouseMap),0,3)}));
    assert(g.a.get(MouseMap)==312 && g.a.get(MXKeysMap)==123);
    assert(g.b.set(MXKeysMap,{assign(g.b.get(MXKeysMap),1,3)}));
    g.converge();
    Model* nodes[]={&g.a,&g.b,&g.c};
    const int mouse[]={3,1,2},keys[]={1,3,2};
    for(int i=0;i<3;++i) {
        auto r=nodes[i]->route(direct,0,0);
        int next=(i+1)%3;
        assert(r.slot==next && r.ml==mouse[i] && r.kl==keys[i]);
        assert(r.mt==mouse[next] && r.kt==keys[next] && r.mouse==MI_VERTICAL && r.keyboard==MI_MX_KEYS);
        assert(nodes[i]->route(up,500,500).slot==next);
    }
    g.a.seen[1]=Clock::now()-std::chrono::seconds(20);
    assert(!g.a.online(1) && g.a.route(direct,0,0).slot==2);
    assert(g.a.receive(g.b.payload()) && g.a.route(direct,0,0).slot==1);
    assert(g.a.route(5,0,0).slot==-1 && !g.a.set(Count,{4}) && !g.a.set(Count,{2}));
    g.b.changeRole(MI_DESK_LOCAL,trust);
    assert(g.b.self()==0 && g.b.payload().empty());
    assert(channel(g.b.get(MouseMap),0)==1 && channel(g.b.get(MXKeysMap),0)==3);
}

void waitingSlots() {
    auto a=device('a',2,1),b=device('b',1,2),c=device('c',3,3);
    a.own.screens=b.own.screens=c.own.screens={{0,0,1280,720}};
    a.changeRole(MI_DESK_HOST,trust);
    assert(a.set(Count,{3}) && a.set(Spatial,{1}));
    assert(a.route(direct,0,0).slot==-1 && a.route(right,1279,350).slot==-1);
    auto probe=a.route(direct,0,0,true);
    assert(probe.slot==1 && probe.ml==2 && probe.kl==1);
    b.changeRole(MI_DESK_FOLLOW,trust);
    assert(a.receive(b.payload()) && b.receive(a.payload()));
    assert(b.cfg.ids[2].empty() && b.route(direct,0,0).slot==0);
    assert(b.adjacent(right,1279,350)==2 && b.route(right,1279,350).slot==-1);
    b.seen[0]={};
    assert(!b.online(0) && b.route(direct,0,0).slot==0);
    c.changeRole(MI_DESK_FOLLOW,trust);
    assert(a.receive(c.payload()) && c.receive(a.payload()) && b.receive(a.payload()));
    assert(b.receive(c.payload()) && b.route(direct,0,0).slot==2);
    assert(b.route(right,1279,350).slot==2);
    b.changeRole(MI_DESK_LOCAL,trust);
    assert(b.route(direct,0,0).slot==1 && b.route(right,1279,350).slot==1);
}

void placement() {
    Group g;
    assert(g.a.set(Spatial,{1}));
    g.converge();
    assert(g.a.route(right,1279,-360).slot==1 && g.b.route(left,-900,360).slot==0);
    assert(g.b.route(right,-1,360).slot==2 && g.c.route(left,0,360).slot==1);
    assert(g.a.route(right,1279,360).slot==-1); // No screen along this ray.
    assert(g.a.route(right,640,-360).slot==-1); // Not near an edge.
    assert(g.a.route(left,0,-360).slot==-1 && g.c.route(right,799,360).slot==-1);
    assert(!g.a.move(-1,0,0) && !g.a.move(g.a.get(Count),0,0) && !g.a.move(1,1000001,0));
    // Preview every possible drag in the current coordinate system. Moving
    // A re-centres all origins on commit without changing relative positions.
    for(int i=0;i<3;i++)for(int x:{-2200,-710,0,470,1980,2980})
        for(int y:{-1900,-178,0,740,2190}){
            auto sample=g.a;
            auto rev=sample.revision;
            Model::Layout proposed{};
            assert(sample.propose(i,x,y,proposed) && rev==sample.revision);
            assert(sample.move(i,x,y));
            auto result=sample.boxes();
            for(int k=0;k<3;k++){
                assert(proposed[k].x-proposed[0].x==result[k].x);
                assert(proposed[k].y-proposed[0].y==result[k].y);
            }
        }
    // Drag B above and C below A. A has two stacked displays with a native
    // desktop origin halfway down the map. The internal seam is never routed.
    assert(g.b.move(1,20,-715) && g.b.move(2,31,1443));
    g.converge();
    auto boxes=g.a.boxes();
    assert(same(boxes[0],{0,0,1280,1440}));
    assert(same(boxes[1],{0,-720,900,720}) && same(boxes[2],{0,1440,800,600}));
    assert(g.a.route(up,400,-720).slot==1 && g.a.route(down,400,719).slot==2);
    assert(g.a.route(up,400,0).slot==-1 && g.a.route(down,400,-1).slot==-1);
    assert(g.a.route(up,1150,-720).slot==-1 && g.a.route(down,1150,719).slot==-1);
    assert(g.b.route(down,-410,719).slot==0 && g.c.route(up,410,0).slot==0);
    assert(g.a.route(direct,0,0).slot==1 && g.b.route(direct,0,0).slot==2);
    assert(g.c.set(Positions,{}));
    g.converge();
    assert(g.a.route(right,1279,-360).slot==1);
    // Move the origin itself; the normalized coordinates must stay disjoint.
    assert(g.a.move(0,3000,0));
    g.converge();
    boxes=g.c.boxes();
    assert(boxes[0].x==0 && boxes[0].y==0 && boxes[2].x==-800);
    for(int i=0;i<3;++i)for(int j=0;j<i;++j)assert(!Model::overlaps(boxes[i],boxes[j]));
    assert(g.a.route(left,0,-400).slot==2);
    // Reconfigure A as two horizontal monitors. The same native origin
    // now lies inside a horizontal seam, with a distinct computer at each end.
    g.a.own.screens={{-1280,0,1280,720},{0,0,1280,720}};
    assert(g.a.set(Positions,{}) && g.a.move(2,-800,0));
    g.converge();
    assert(g.a.route(left,0,300).slot==-1 && g.a.route(right,-1,300).slot==-1);
    assert(g.a.route(left,-1280,300).slot==2 && g.a.route(right,1279,300).slot==1);
    assert(g.c.route(right,799,300).slot==0 && g.b.route(left,-900,300).slot==0);
}

void rescale() {
    auto a=device('a',2,1),b=device('b',1,2);
    a.changeRole(MI_DESK_HOST,trust);b.changeRole(MI_DESK_FOLLOW,trust);
    a.own.screens={{0,0,3840,2160}};b.own.screens={{0,0,1920,1080}};
    assert(a.receive(b.payload()) && a.set(Spatial,{1}) && a.move(1,3840,1530));
    assert(b.receive(a.payload()) && same(a.boxes()[1],{3840,1530,1920,1080}));
    auto saved=a.cfg.values[Positions];
    a.own.screens={{0,0,1920,1080}};
    assert(b.receive(a.payload()));
    auto box=a.boxes();
    assert(Model::touches(box[0],box[1]) && same(box[1],b.boxes()[1]));
    assert(a.route(right,1919,1079).slot==1 && b.route(left,0,1079-box[1].y).slot==0);
    assert(a.cfg.values[Positions]==saved);
    a.own.screens={{0,0,3840,2160}};
    assert(same(a.boxes()[1],{3840,1530,1920,1080}));

    Group g;
    assert(g.a.set(Positions,{0,0,2080,0,1280,0}));
    box=g.a.boxes();
    assert(box[1].x==2080 && box[2].x==1280); // do not reorder 0-2-1
    assert(g.a.move(2,0,-600)); // moving the bridge leaves the last box stranded
    box=g.a.boxes();
    assert(Model::touches(box[0],box[2]) && Model::touches(box[0],box[1]));
    for(int i=0;i<3;i++)for(int j=0;j<i;j++)assert(!Model::overlaps(box[i],box[j]));
}

void admissions() {
    auto a=device('a',2,1),b=device('b',1,2),c=device('c',3,3);
    a.changeRole(MI_DESK_HOST,trust);b.changeRole(MI_DESK_FOLLOW,trust);
    c.changeRole(MI_DESK_FOLLOW,trust);
    assert(a.receive(b.payload()) && b.receive(a.payload()));
    // While B was offline it edited the two-computer layout. The host
    // admitted C at a lower logical timestamp than B's count edit.
    assert(b.set(Count,{3}) && b.set(Count,{2}) && b.set(Limit,{50}));
    assert(a.receive(c.payload()) && c.receive(a.payload()));
    assert(b.cfg.stamps[Count]>a.cfg.stamps[Count]);
    assert(b.receive(a.payload()) && b.get(Count)==3 && b.cfg.slot(c.own.id)==2);
    Message joined;
    assert(joined.decode(b.payload()));
    assert(a.receive(b.payload()) && c.receive(b.payload()));
    identical(a,b);identical(b,c);
    assert(a.get(Limit)==50 && !a.set(Count,{2}));

    // Accidentally choosing Create on a third machine must not require
    // resetting the owner or replacing the existing follower's identity.
    c.changeRole(MI_DESK_HOST,trust);
    assert(!a.receive(c.payload()) && !b.receive(c.payload()));
    assert(!c.receive(a.payload()) && a.conflict && b.conflict && c.conflict);
    rejected(a,b.payload()); // a heartbeat cannot resolve the wrong creator
    auto before=a;
    a.changeRole(MI_DESK_HOST,trust);
    identical(before,a);
    assert(!a.conflict && !a.receive(c.payload()) && a.conflict);
    c.changeRole(MI_DESK_FOLLOW,trust);
    assert(a.receive(c.payload()) && !a.conflict && a.editable());
    assert(c.receive(a.payload()) && c.self()==2);
    // B missed the introduction but sees C's joined snapshot.
    assert(b.receive(c.payload()) && !b.conflict && b.editable());
    identical(a,b);identical(b,c);

    // Two initial creators, one without any previously allocated slots.
    auto x=device('a',2,1),y=device('b',1,2),z=device('c',3,3);
    for(auto p:{&x,&y,&z})p->changeRole(MI_DESK_HOST,trust);
    assert(!x.receive(y.payload()) && !x.receive(z.payload()) && x.rivals.size()==2);
    y.changeRole(MI_DESK_FOLLOW,trust);
    assert(!x.receive(y.payload()) && x.conflict && x.rivals.size()==1);
    z.changeRole(MI_DESK_FOLLOW,trust);
    assert(x.receive(z.payload()) && !x.conflict && x.receive(y.payload()));
    assert(y.receive(x.payload()) && z.receive(x.payload()));
    identical(x,y);identical(y,z);
}

void merge() {
    Group g;
    auto old=g.a.payload();
    // Same logical timestamp: the installation ID breaks the tie. Different
    // fields and whole keyboard bindings must not overwrite one another.
    assert(g.a.set(Dwell,{0}) && g.b.set(Dwell,{2}) && g.c.set(Dwell,{3}));
    assert(g.a.set(Edge,{4}) && g.b.set(Chord,{0x1003,5}) && g.c.set(Units,{3}));
    g.converge();
    assert(g.a.get(Dwell)==3 && g.b.get(Edge)==4 && g.a.get(Units)==3);
    assert((g.c.cfg.values[Chord]==Value{0x1003,5}));
    assert(g.b.receive(old));
    identical(g.a,g.b);
    // C stays offline. One follower can carry changes back to the other
    // without the initial owner being online.
    assert(g.c.set(Keyboard,{MI_K380}) && g.c.set(Shortcut,{3}));
    assert(g.a.set(Limit,{10}) && g.b.set(Hotkey,{14,5}));
    assert(g.b.receive(g.a.payload()) && g.a.receive(g.b.payload()));
    assert(g.b.get(Keyboard)==MI_MX_KEYS && g.c.get(Limit)==50);
    assert(g.c.receive(g.b.payload()) && g.b.receive(g.c.payload()));
    identical(g.b,g.c);
    assert(g.b.get(Keyboard)==MI_K380 && g.b.get(Shortcut)==3 && g.c.get(Limit)==10);
    g.converge();
    assert(g.a.set(Dwell,{1})); // A later edit supersedes an earlier ID tie.
    g.converge();
    assert(g.c.get(Dwell)==1);
}

void rejection() {
    Group g;
    auto other=device('d',1,1);
    other.changeRole(MI_DESK_FOLLOW,trust);
    rejected(g.a,other.payload()); // No fourth slot.
    rejected(g.b,other.payload());
    rejected(g.a,g.a.payload());
    auto good=g.b.payload();
    for(const auto& raw:{string{},good.substr(0,good.size()-1),good+"x",string(8193,'a'),"D2"+good.substr(2)})
        rejected(g.a,raw);
    auto bad=[&](auto change) {
        Message packet;
        assert(packet.decode(good));
        change(packet);
        rejected(g.a,packet.encode());
    };
    bad([](Message& m){m.sender.name=string(97,'x');});
    bad([](Message& m){m.sender.name="bad\nname";});
    bad([](Message& m){m.sender.screens[0].w=0;});
    bad([](Message& m){m.sender.screens.resize(17,{0,0,100,100});});
    bad([](Message& m){m.sender.id=string(32,'d');});
    bad([](Message& m){m.full=false;}); // A join request cannot declare an existing owner.
    bad([](Message& m){m.cfg.ids[2]=m.cfg.ids[0];});
    bad([](Message& m){m.cfg.values[Count][0]=2;}); // Never hide an assigned third member.
    bad([](Message& m){m.cfg.values[MouseMap][0]=113;});
    bad([](Message& m){m.cfg.values[Keyboard][0]=MI_VERTICAL;});
    bad([](Message& m){m.cfg.values[Positions][4]=-1000001;});
    bad([](Message& m){m.cfg.values[Hotkey]={0x1001,0};});
    bad([](Message& m){m.cfg.values[Limit][1]=5;});
    bad([](Message& m){m.cfg.stamps[Size].second=string(32,'d');});
    bad([](Message& m){m.cfg.stamps[Size].first=maxClock;});
    bad([](Message& m){m.cfg.ids[2]=string(32,'d');m.sender.name="changed by rejected packet";});
    bad([&](Message& m){m.sender=other.own;m.cfg.ids[1]=other.own.id;});
    auto exhausted=g.a;
    exhausted.cfg.clock=maxClock-1;
    auto before=exhausted.payload();
    assert(!exhausted.set(Units,{3}) && exhausted.payload()==before);
    other.changeRole(MI_DESK_HOST,trust);
    assert(!g.a.receive(other.payload()) && g.a.conflict && !g.a.editable());
    assert(!g.a.set(Dwell,{0}) && g.a.route(direct,0,0).slot==-1);
    rejected(g.a,g.c.payload());
    g.a.changeRole(MI_DESK_LOCAL,trust);
    assert(!g.a.conflict && g.a.editable() && g.a.payload().empty());
}

void clipboard(){
    Group group;
    for(int from=0;from<8;++from)for(int to=0;to<8;++to){
        auto g=group;
        assert(g.a.seedClip(from) && !g.b.seedClip(to));
        g.converge();
        auto stale=g.a.payload();
        for(int i=0;i<3;i++)assert(g.b.set(Field(ClipImage+i),{(to>>i)&1}));
        g.converge();
        assert(g.c.receive(stale));
        for(int local=0;local<8;local++)
            assert(g.a.clipMask(local)==to && g.b.clipMask(local)==to && g.c.clipMask(local)==to);
        assert(g.a.set(ClipImage,{1}) && g.b.set(ClipText,{0}) && g.c.set(ClipFiles,{1}));
        g.converge();
        assert(g.a.clipMask(to)==5 && g.b.clipMask(from)==5 && g.c.clipMask(0)==5);
        g.a.changeRole(MI_DESK_LOCAL,"");
        g.a.changeRole(MI_DESK_HOST,trust);
        assert(g.a.seedClip(0) && g.a.clipMask(7)==0);
    }
}

void keyboardPresence() {
    using namespace std::chrono_literals;
    Model host=device('a',1,2),peer=device('b',2,1);
    host.changeRole(MI_DESK_HOST,trust);
    peer.changeRole(MI_DESK_FOLLOW,trust);
    peer.reportK380(MI_K380_CONNECTED);
    assert(peer.payload().find("K1")==string::npos);
    assert(host.receive(peer.payload()) && peer.receive(host.payload()));
    assert(host.receive(peer.payload()));
    // An unfilled slot does not count toward "all disconnected".
    assert(host.set(Count,{3}) && peer.receive(host.payload()));
    assert(host.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    auto old=peer.payload(), local=host.payload();
    auto revision=host.revision;
    host.dirty=false;
    auto now=Clock::now();
    peer.reportK380(MI_K380_CONNECTED,now);
    auto connected=peer.payload(now);
    assert(connected==old+"\nK1 2" && peer.payload(now+6s)==old);
    assert(host.receive(connected) && host.locateK380(1)==MI_K380_AT_TARGET);
    assert(host.payload()==local && !host.dirty && host.revision==revision);
    assert(host.locateK380(1,Clock::now()+6s)==MI_K380_LOCATION_UNKNOWN);
    assert(host.locateK380(0)==0 && host.locateK380(2)==0 && host.locateK380(-1)==0);
    for(const auto* bad:{"\nK1 0","\nK1 3","\nK1 1 extra","\nK1 2\nK1 1","\nK1 02"})
        rejected(host,old+bad);
    assert(host.locateK380(1)==MI_K380_AT_TARGET);
    assert(host.receive(old) && host.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    peer.reportK380(MI_K380_DISCONNECTED);
    assert(host.receive(peer.payload()) && host.locateK380(1)==MI_K380_ALL_DISCONNECTED);
    assert(host.receive(connected) && host.receive(old.substr(0,old.find('\n'))));
    assert(host.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    assert(host.receive(connected));
    host.seen[1]={};
    assert(host.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    assert(host.receive(connected));
    host.cfg.ids[1]=string(32,'f');
    assert(host.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    host.changeRole(MI_DESK_LOCAL,"");
    assert(host.locateK380(1)==MI_K380_LOCATION_UNKNOWN && host.payload().empty());

    Group g;
    assert(g.a.set(Keyboard,{MI_K380}));
    g.converge();
    g.b.reportK380(MI_K380_DISCONNECTED);
    g.c.reportK380(MI_K380_CONNECTED);
    assert(g.a.receive(g.b.payload()) && g.a.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    assert(g.a.receive(g.c.payload()) && g.a.locateK380(1)==MI_K380_ELSEWHERE);
    assert(g.a.locateK380(2)==MI_K380_AT_TARGET);
    assert(g.b.receive(g.a.payload()) && g.b.locateK380(2)==MI_K380_LOCATION_UNKNOWN); // no relay
    g.b.reportK380(MI_K380_CONNECTED);
    assert(g.a.receive(g.b.payload()) && g.a.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    g.b.reportK380(MI_K380_DISCONNECTED);
    g.c.reportK380(MI_K380_DISCONNECTED);
    assert(g.a.receive(g.b.payload()) && g.a.receive(g.c.payload()));
    assert(g.a.locateK380(1)==MI_K380_ALL_DISCONNECTED);
    g.c.reportK380(MI_K380_UNKNOWN);
    assert(g.a.receive(g.c.payload()) && g.a.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
    assert(g.a.set(Keyboard,{MI_MX_KEYS}) && g.a.set(Keyboard,{MI_K380}));
    g.c.reportK380(MI_K380_DISCONNECTED);
    assert(g.a.receive(g.c.payload()) && g.a.locateK380(1)==MI_K380_LOCATION_UNKNOWN);
}

void localVoice() {
    assert(Document{}.values[Order][0]==0x321);
    assert(sharedOrder(MI_HUB_DEFAULT_ORDER)==0x321);
    assert(!valid(Order,{0x6321}) && !valid(Order,{0x661}) && valid(Order,{0x54321}));
    assert(sharedOrder(0x661)==-1 && sharedOrder(0x6)==0);
    assert(localOrder(0x321,0x321)==0x321);      // hidden stays hidden
    assert(localOrder(0x54321,0x6321)==0x654321); // pinned to the end
    assert(localOrder(0x435,0x3261)==0x4365);    // middle position
    assert(localOrder(0x12,0x3216)==0x126);      // first
    assert(localOrder(0x1,0x56321)==0x61);       // clamped on shrink
    assert(localOrder(0,0x6321)==0x6 && localOrder(0,0)==0);
    assert(localOrder(0x123,0x6)==0x6123);
    for(int slot=0;slot<=5;slot++){
        uint32_t shown=mi_hub_move(0x654321,MI_HUB_VOICE,slot-5);
        assert(sharedOrder(shown)==0x54321 && localOrder(0x54321,shown)==shown);
    }
}
} // namespace

int main() {
    keyboardPresence();
    localVoice();
    clipboard();
    routing();
    waitingSlots();
    placement();
    rescale();
    admissions();
    merge();
    rejection();
    std::cout<<"Desktop model: host seeding, three-device routes, display placement, concurrent edits, reconnect and rejection passed.\n";
}
