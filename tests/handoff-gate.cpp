#include "../windows/handoff_gate.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>
int main(){
    using namespace OrbitHandoff;
    HMONITOR screen=(HMONITOR)1,other=(HMONITOR)2;
    Gate gate;
    assert(!gate.sample(screen,0,400,false,10));
    assert(!gate.sample(screen,0,400,false,1100));
    assert(!gate.sample(screen,20,400,false,1120));
    assert(!gate.sample(screen,0,400,false,1200));
    assert(!gate.sample(screen,0,400,false,1379));
    assert(gate.sample(screen,0,400,false,1380));
    assert(!gate.sample(screen,0,400,false,1800));
    assert(!gate.sample(screen,20,400,false,1900));
    assert(!gate.sample(screen,0,400,true,2000));
    assert(!gate.sample(screen,0,400,false,2200));
    assert(!gate.sample(screen,20,400,false,2400));
    assert(!gate.sample(screen,0,1,false,2500));
    assert(!gate.sample(screen,0,1,false,2800));
    assert(!gate.sample(screen,20,400,false,3000));
    assert(!gate.sample(screen,0,400,false,3100));
    assert(!gate.sample(other,0,400,false,3400));
    assert(!gate.sample(other,30,400,false,3420));
    assert(!gate.sample(other,0,400,false,3440));
    assert(!gate.sample(other,0,400,false,14700)); // resumed at the edge
    const RECT main{0,0,1920,1080},above{-320,-900,2240,0},below{200,1080,1720,2160};
    EdgeCheck left{main,Left};
    assert(left.beyond({-2560,-200,0,880}) && !left.beyond({1920,0,2560,1080}));
    EdgeCheck right{main,Right};
    assert(right.beyond({1920,0,3840,1080}));
    EdgeCheck top{main,Top},bottom{main,Bottom};
    assert(top.beyond(above) && !top.beyond(below));
    assert(!bottom.beyond(above) && bottom.beyond(below));
    assert(!bottom.beyond({1920,0,3840,1080})); // tied lower edges
    assert(bottom.beyond({1920,300,3840,1380})); // staggered, right is lower
    assert(EdgePosition::at(Bottom,below,{900,2159}).distance==0);
    assert(EdgePosition::at(Top,above,{100,-900}).distance==0);
    assert(EdgePosition::at(Top,above,{-319,-900}).corner==1);
    assert(EdgePosition::at(Right,above,{2239,-500}).distance==0);
    assert(EdgePosition::at(Left,above,{-320,-1}).corner==0);
    for(int ms:{100,180,300,500}){
        Gate dwell;
        const auto start=mi_edge_prepare_ms(ms);
        assert(start>=32 && ms-start<=240);
        assert(!dwell.sample(screen,50,50,false,10,ms));
        assert(!dwell.sample(screen,0,50,false,20,ms));
        assert(!dwell.preparing(ms));
        assert(!dwell.sample(screen,0,50,false,20+start-1,ms) && !dwell.preparing(ms));
        assert(!dwell.sample(screen,0,50,false,20+start,ms) && dwell.preparing(ms));
        assert(!dwell.sample(screen,0,50,false,20+ms-1,ms));
        assert(dwell.preparing(ms));
        assert(dwell.sample(screen,0,50,false,20+ms,ms));
        assert(!dwell.preparing(ms));
    }
    // Two computers can share an edge. Require the new route's full
    // dwell even if only a remote channel or model changed.
    Gate mapped;
    MIDeskRoute target{1,2,2,1,1,2,1};
    assert(!mapped.sample(screen,32,250,false,10,180,target));
    assert(!mapped.sample(screen,0,250,false,20,180,target));
    target.slot=2;
    assert(!mapped.sample(screen,0,250,false,190,180,target));
    assert(!mapped.preparing(180));
    target.kt=3;
    assert(!mapped.sample(screen,0,250,false,360,180,target));
    target.mouse=3;
    assert(!mapped.sample(screen,0,250,false,540,180,target));
    assert(!mapped.sample(screen,0,250,false,719,180,target));
    assert(mapped.sample(screen,0,250,false,720,180,target));
    assert((Binding{0,MOD_CONTROL}.valid(false)));
    assert((!Binding{0,MOD_CONTROL}.valid(true)));
    assert((!Binding{'Z',0}.valid(true)));
    assert((Binding{'Z',MOD_CONTROL|MOD_SHIFT}.valid(true)));
    assert((!Binding{VK_F12,MOD_CONTROL}.valid(true)));
    assert((Binding{VK_F20}.valid(true)));
    assert((Binding{VK_BROWSER_BACK}.valid(true)));
    assert((!Binding{tiltLeft}.valid(false)));
    assert((!Binding{VK_LBUTTON}.valid(false)));
    assert((!Binding{VK_RBUTTON}.valid(true)));
    for(int edge=0;edge<=4;edge++)for(int chord=0;chord<=4;chord++)for(int dwell=0;dwell<4;dwell++)
    for(int direct:{0,1})for(UINT button:{UINT(VK_XBUTTON1),UINT(VK_MBUTTON),UINT(VK_F16),tiltRight}){
        Options original{1,2,edge,1,1,dwell,chord,direct,{VK_XBUTTON2,MOD_ALT},{button,MOD_SHIFT}};
        auto saved=Options::unpack(original.packed());
        assert(original.packed()==saved.packed() && saved.enabled && saved.direct==direct);
        assert(saved.edge==edge && saved.chordEdge==chord && saved.dwell==dwell);
        assert(saved.chordKey.key==VK_XBUTTON2 && saved.chordKey.mods==MOD_ALT);
        assert(saved.directKey.key==button && saved.directKey.mods==MOD_SHIFT);
        assert(!Options::unpack(original.packed()|0x10).enabled);
    }
    auto old=Options::unpack(0x48211021);
    Options clash=old;
    clash.chordKey=clash.directKey;
    assert(!clash.conflict());
    clash.chordEdge=Top;assert(clash.conflict());
    clash.direct=0;assert(!clash.conflict());
    assert(old.enabled && old.direct && old.directKey.label()==L"Ctrl + Alt + K");
    assert(old.local==2 && old.keyboardLocal==1 && !old.chordEdge && !old.edge && old.delay()==180);
    assert(!Options::unpack(0).enabled && !Options::unpack(0xffffffff).enabled);
    assert(!Options::unpack(0x48231011u).enabled && !Options::unpack(0x48011031u).enabled);
    assert(!Options::unpack(0x48211013u).enabled && !Options::unpack(0x48011012u).enabled);
    for(int mouse:{1,3})for(int edge:{0,1,2})for(int local:{1,2})for(int enabled:{0,1}) {
        DWORD legacy=0x48010000u | (mouse<<12) | (edge<<8) | (local<<4) | enabled;
        auto migrated=Options::unpack(legacy);
        assert(migrated.enabled==enabled && migrated.local==local && migrated.keyboardLocal==local);
        assert(migrated.edge==edge && migrated.mouse==mouse);
        for(int keyboard:{1,2}){
            Options opt{enabled,local,edge,mouse,keyboard};
            auto saved=Options::unpack(opt.packed());
            assert(saved.enabled==enabled && saved.local==local && saved.keyboardLocal==keyboard);
            assert(saved.edge==edge && saved.mouse==mouse);
        }
    }
    puts("4 outer edges, dwell, key validation, v1/v2 migration, independent trigger combinations passed.");
}
