#pragma once
#include "handoff_keys.h"
#include "../shared/handoff_feedback.h"
namespace OrbitHandoff {
inline bool sameRoute(const MIDeskRoute &a,const MIDeskRoute &b){
    return a.slot==b.slot && a.mouse==b.mouse && a.keyboard==b.keyboard &&
           a.ml==b.ml && a.kl==b.kl && a.mt==b.mt && a.kt==b.kt;
}
struct Gate {
    HMONITOR monitor=nullptr;
    ULONGLONG began=0,previous=0;
    bool armed=false;
    MIDeskRoute destination{};
    bool preparing(int dwell) const {
        return armed && began && destination.slot>=0 && previous>=began &&
               previous-began>=ULONGLONG(mi_edge_prepare_ms(dwell)) &&
               previous-began<ULONGLONG(dwell);
    }
    // Parked at the edge on wake or after a switch? Re-enter the desktop
    // before another crossing. A drag must never hand off a held button.
    bool sample(HMONITOR at,int distance,int corner,bool blocked,ULONGLONG now,int dwell=180,MIDeskRoute route={}) {
        if(!at || at!=monitor || (previous && now-previous>MI_EDGE_GAP_MS)){*this={}; monitor=at;}
        previous=now;
        if(!at)return false;
        if(distance>=MI_EDGE_ARM){armed=true;began=0;return false;}
        if(distance>0){began=0;return false;}
        if(!armed || blocked || corner<MI_EDGE_CORNER_SIZE){*this={};return false;}
        if(!began || !sameRoute(destination,route)){began=now;destination=route;return false;}
        if(now-began<ULONGLONG(dwell))return false;
        *this={};return true;
    }
};
enum Direction { Off, Left, Right, Top, Bottom };
struct EdgePosition {
    int distance,corner;
    static EdgePosition at(int side,RECT r,POINT p) {
        // RECT is half open. The last addressable pixel is right/bottom - 1.
        int l=p.x-r.left, t=p.y-r.top, b=r.bottom-1-p.y, right=r.right-1-p.x;
        if(side==Top || side==Bottom)return {side==Top?t:b,l<right?l:right};
        return {side==Left?l:right,t<b?t:b};
    }
};
struct EdgeCheck {
    RECT current;
    int side;
    bool neighbor=false;
    bool mapped=false;
    POINT point={};
    bool beyond(const RECT &other) const {
        if(mapped){
            POINT test=point;
            if(side==Left)test.x=current.left-1;
            if(side==Right)test.x=current.right;
            if(side==Top)test.y=current.top-1;
            if(side==Bottom)test.y=current.bottom;
            return !!PtInRect(&other,test);
        }
        switch(side) {
            case Left:return other.left<current.left;
            case Right:return other.right>current.right;
            case Top:return other.top<current.top;
            case Bottom:return other.bottom>current.bottom;
            default:return true;
        }
    }
};
inline BOOL CALLBACK otherScreen(HMONITOR,HDC,LPRECT r,LPARAM data) {
    auto &c=*reinterpret_cast<EdgeCheck*>(data);
    if(c.beyond(*r)){c.neighbor=true;return FALSE;}
    return TRUE;
}
struct Options {
    int enabled=0,local=2,edge=0,mouse=1,keyboardLocal=1;
    int dwell=1,chordEdge=Off,direct=1;
    Binding chordKey=defaultKey(false),directKey=defaultKey(true);
    bool conflict() const {return chordEdge && direct && chordKey.packed()==directKey.packed();}
    int delay() const {
        constexpr int times[]={100,180,300,500};
        return times[dwell];
    }
    // Keep the v3 registry format for local consent and triggers. Legacy
    // routing fields are used only to seed the desk at first launch. v3 uses
    // 16 bits for the version, two 13-bit bindings, then the mode flags.
    ULONGLONG packed() const {
        return 0x4830000000000000ull|(ULONGLONG(chordKey.packed())<<31)|
            (ULONGLONG(directKey.packed())<<18)|DWORD(dwell<<16)|DWORD(chordEdge<<13)|
            DWORD(direct<<12)|DWORD(keyboardLocal<<10)|DWORD(mouse<<8)|DWORD(edge<<5)|
            DWORD(local<<1)|DWORD(enabled);
    }
    bool valid() const {
        return (enabled==0||enabled==1) && (local==1||local==2) &&
               edge>=0 && edge<=4 && (mouse==1||mouse==3) &&
               (keyboardLocal==1||keyboardLocal==2) && dwell>=0 && dwell<=3 &&
               chordEdge>=0 && chordEdge<=4 && (direct==0||direct==1) &&
               chordKey.valid(false) && directKey.valid(true);
    }
    static Options unpack(ULONGLONG value) {
        if((value>>48)==0x4830) {
            Options o{int(value&1),int((value>>1)&3),int((value>>5)&7),
                      int((value>>8)&3),int((value>>10)&3),int((value>>16)&3),
                      int((value>>13)&7),int((value>>12)&1),
                      Binding::unpack(UINT(value>>31)),Binding::unpack(UINT(value>>18))};
            return o.valid() && o.packed()==value ? o : Options{};
        }
        // v1 shared one channel. v2 split the channels. Both enabled
        // Ctrl+Alt+K and optionally a left or right edge with 180ms dwell.
        if(value>>32)return {};
        if((value&0xffff0000u)==0x48010000u)
            value=0x48200000u|((value&0xf0u)<<12)|(value&0xffffu);
        if((value&0xfff00000u)!=0x48200000u)return {};
        Options o{int(value&15),int((value>>4)&15),int((value>>8)&15),int((value>>12)&15),
                  int((value>>16)&15)};
        return o.valid() && o.edge<=2 ? o : Options{};
    }
};
}
