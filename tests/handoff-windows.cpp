// Exercise the UI worker, release latch and preferences with a message-only
// window and fakes. No real keyboard shortcuts, registry writes or devices.
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <cassert>
#include <atomic>
#include <cstdio>
#include <cwchar>
static ULONGLONG raw;
static DWORD bytes=4;
static bool bound,rawMouse,mockDown[256],picked,allowed=true;
static bool &pressed=mockDown[VK_CONTROL];
static UINT keyChoice,keyMods;
static POINT pointer={700,500};
static BOOL positionFake(LPPOINT pos){*pos=pointer;return TRUE;}
static RECT desktop[]={{-500,-800,2200,0},{0,0,1920,1080},{260,1080,1720,2160}};
static BOOL enumFake(HDC,LPCRECT,MONITORENUMPROC callback,LPARAM arg){
    for(auto &r:desktop)if(!callback(nullptr,nullptr,&r,arg))return FALSE;
    return TRUE;
}
static BOOL rawFake(PCRAWINPUTDEVICE device,UINT n,UINT size){
    assert(n==1 && size==sizeof(*device) && device->usUsage==2 && device->usUsagePage==1);
    rawMouse=device->dwFlags==RIDEV_INPUTSINK;
    assert((rawMouse && device->hwndTarget) || (!rawMouse && device->dwFlags==RIDEV_REMOVE));
    return TRUE;
}
static RAWINPUT input;
static UINT dataFake(HRAWINPUT,UINT command,LPVOID data,PUINT size,UINT header){
    assert(command==RID_INPUT && *size==sizeof(input) && header==sizeof(RAWINPUTHEADER));
    memcpy(data,&input,sizeof(input));
    return sizeof(input);
}
static HANDLE mouseA=reinterpret_cast<HANDLE>(11),mouseB=reinterpret_cast<HANDLE>(12),source;
static int calls,sendMode,mouseModel,mouseFrom,keyboardFrom,tips;
static std::atomic<int> preflights{0},authorizations{0};
static LSTATUS readFake(HKEY,LPCWSTR,LPCWSTR,DWORD,LPDWORD type,LPVOID out,LPDWORD n) {
    assert(*n>=bytes && type); *type=bytes==4?REG_DWORD:REG_QWORD;
    *n=bytes;memcpy(out,&raw,bytes);return 0;
}
static LSTATUS saveFake(HKEY,LPCWSTR,LPCWSTR,DWORD,const void *data,DWORD n) {
    assert(n==sizeof(raw));bytes=n;memcpy(&raw,data,n);return 0;
}
static BOOL bindFake(HWND,int,UINT mods,UINT key){
    assert(!bound && (mods&MOD_NOREPEAT) && key!=0);
    return bound=true;
}
static BOOL unbindFake(HWND,int){assert(bound);bound=false;return TRUE;}
static SHORT stateFake(int key){return key>=0 && key<256 && mockDown[key] ? SHORT(0x8000):0;}
#define RegisterHotKey bindFake
#define RegisterRawInputDevices rawFake
#define GetRawInputData dataFake
#define EnumDisplayMonitors enumFake
#define GetCursorPos positionFake
#define UnregisterHotKey unbindFake
#define RegGetValueW readFake
#define RegSetKeyValueW saveFake
#define GetAsyncKeyState stateFake
#undef NOMINMAX
#include "../windows/handoff.cpp"
#undef RegisterHotKey
#undef RegisterRawInputDevices
#undef GetRawInputData
#undef EnumDisplayMonitors
#undef GetCursorPos
#undef UnregisterHotKey
#undef RegGetValueW
#undef RegSetKeyValueW
#undef GetAsyncKeyState
bool OrbitHandoff::recordBinding(HWND,bool,Binding &key){
    assert(ctl.recording && !bound && !rawMouse && !ctl.releaseBy);
    key={keyChoice,keyMods};return picked;
}
static bool inHub=false;
extern "C" int Hub_HandoffBlock(HMONITOR,const RECT*,POINT){
    return inHub?MI_EDGE_QUIET:allowed?MI_EDGE_CLEAR:MI_EDGE_NOT_SELECTED;
}
static int (*watching)();
static int location,mouseOnlyTips,notices;
static HMONITOR lastMonitor;
static WCHAR lastHud[96];
static bool lastWarning;
extern "C" void mi_desk_k380_watch(int (*read)()){watching=read;}
extern "C" int mi_handoff_k380_presence(){return MI_K380_UNKNOWN;}
extern "C" int mi_desk_k380_location(int target){assert(target==1);return location;}
static int rolePick=-1,roleWarnings,mouseWarnings,routeWarnings;
extern "C" void ClipHud_Handoff(const WCHAR *text,BOOL warning){
    assert(*text);
    if(warning && wcsstr(text,L"仅发现"))++mouseWarnings;
    else if(warning && wcsstr(text,L"屏幕排列"))++routeWarnings;
    else if(warning){assert(rolePick==0 && wcsstr(text,L"设备与同步"));++roleWarnings;}
    else ++tips;
}
extern "C" void ClipHud_HandoffAt(const WCHAR *text,BOOL warning,HMONITOR monitor){
    ++notices;
    lastMonitor=monitor;
    lastWarning=warning;
    lstrcpynW(lastHud,text,96);
    if(wcsstr(text,L"仅鼠标"))++mouseOnlyTips;
    else if(!warning || wcsstr(text,L"仅发现"))ClipHud_Handoff(text,warning);
}
static MIHandoffResult simulated{0,2,1};
static MIDeskRoute route{1,2,2,1,1,2,1};
static int keyboardModel,mouseTo,keyboardTo,mapped,routeSide,slot=0;
static bool applyTriggers;
static MIDeskTriggers triggers;
static int defaults[3]={-1,-1,-1}, acknowledgements[3]={};
extern "C" void mi_desk_ack_triggers(const MIDeskTriggers*){}
extern "C" int mi_device_sync(int field,int actual,const char*){
    assert(field>=0 && field<3);
    if(defaults[field]==actual){++acknowledgements[field];defaults[field]=-1;}
    return defaults[field]<0?actual:defaults[field];
}
extern "C" int mi_desk_self(){return slot;}
extern "C" int mi_desk_member(int){return 1;}
extern "C" MIDeskRoute mi_desk_probe_route(){return route;}
extern "C" int mi_desk_model(int kind){return kind==MI_DESK_MOUSE?route.mouse:route.keyboard;}
extern "C" int mi_desk_channel(int,int kind){return kind==MI_DESK_MOUSE?route.ml:route.kl;}
extern "C" MIDeskRoute mi_desk_route(int side,int,int){
    auto current=route;
    if(mapped && side && side!=routeSide)current.slot=-1;
    return current;
}
extern "C" int mi_desk_layout(){return mapped;}
extern "C" uint64_t mi_desk_revision(){return 1;}
extern "C" int mi_desk_role(){return MI_DESK_LOCAL;}
extern "C" int mi_desk_set_role(int value){return value!=MI_DESK_HOST;}
extern "C" int mi_desk_triggers(MIDeskTriggers *data){
    if(!applyTriggers){triggers=*data; return 0;}
    *data=triggers; return 1;
}
extern "C" int PickBox(HWND,const WCHAR *, const WCHAR *const *,int,int){return rolePick;}
extern "C" void SettingsDesk(HWND,int){}
extern "C" MIHandoffResult mi_handoff_route_guarded(int m,int k,int mt,int kt,int model,int keyboard,int send,const void *from,
                                                         int (*confirm)(void *),void *context){
    ++calls;mouseFrom=m;keyboardFrom=k;sendMode=send;mouseModel=model;
    mouseTo=mt;keyboardTo=kt;keyboardModel=keyboard;
    source=from?*static_cast<const HANDLE *>(from):nullptr;
    if(source==mouseB)return MIHandoffResult{MI_HANDOFF_OTHER_MOUSE,0,0};
    if(simulated.code==MI_HANDOFF_WRONG_HOST || simulated.code==MI_HANDOFF_NO_MOUSE ||
       simulated.code==MI_HANDOFF_NONE)return simulated; // no writes or final confirmation
    if(confirm){
        ++preflights;
        if(!confirm(context))return MIHandoffResult{MI_HANDOFF_CANCELLED,0,0};
        ++authorizations;
    }
    return simulated;
}
static void drain(){
    auto until=GetTickCount64()+3000;
    while(ctl.worker){
        MSG msg={};
        if(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))DispatchMessageW(&msg);
        else Sleep(1);
        assert(GetTickCount64()<until);
    }
}
static BOOL canStartEdge(HMONITOR at,const RECT *r,POINT p) {
    // Query only. The sampler alone arms a gesture and performs a switch.
    const auto &o=ctl.options;
    if(!at || !r || !available(GetTickCount64()) || (!o.edge && !o.chordEdge) ||
       !ctl.motionSource || mainButton() || !EqualRect(r,&ctl.screen))return FALSE;
    bool mapped=mi_desk_layout()!=0;
    for(int side=Left;side<=Bottom;++side){
        auto d=EdgePosition::at(side,*r,p);
        if(d.distance!=0 || d.corner<MI_EDGE_CORNER_SIZE)continue;
        if(ctl.releaseBy)return ctl.waitScreen==at && ctl.waitSide==side;
        auto owns=[&](int selected,const Gate &gate,bool chord){
            return selected && (mapped || selected==side) && gate.armed &&
                   gate.monitor==at && gestureHeld(o,chord);
        };
        return (owns(o.edge,ctl.gate[side-1],false) ||
                owns(o.chordEdge,ctl.chord[side-1],true)) &&
               eligible(at,*r,side,p) && mi_desk_route(side,p.x,p.y).slot>=0;
    }
    return FALSE;
}
int main(){
    HWND win=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    HandoffInit(win,WM_APP+14);
    assert(ctl.receiver && !bound && !HandoffEnabled() && !HandoffEdge() && HandoffLocal()==2 && HandoffKeyboardLocal()==1);
    SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);
    assert(!ctl.releaseBy && !calls);
    HandoffProbe();HandoffProbe();drain();
    assert(calls==1 && !sendMode && !tips && !wcscmp(HandoffStatus(),L"鼠标 2 · 键盘 1 已就绪"));
    route.keyboard=MI_MX_KEYS;
    assert(!wcscmp(HandoffStatus(),L"尚未检测"));
    route.keyboard=MI_K380;
    assert(!wcscmp(HandoffStatus(),L"尚未检测"));
    HandoffConfigure(win,1,0);assert(bound);
    assert(raw==ctl.options.packed() && HandoffDirect() && HandoffDwell()==1);
    HandoffShutdown();assert(!bound);
    HandoffInit(win,WM_APP+14);
    assert(bound && HandoffLocal()==2 && HandoffKeyboardLocal()==1 && HandoffMouse()==1 && !HandoffEdge());
    pressed=true;SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);
    sample();assert(calls==1 && ctl.releaseBy);
    pressed=false;sample();drain();
    assert(calls==2 && mouseFrom==2 && keyboardFrom==1 && sendMode==MI_HANDOFF_SEND_WITH_FALLBACK && mouseModel==1 && tips==1 && !source);
    assert(!wcscmp(HandoffStatus(),L"已发送 · 鼠标 1 · 键盘 2"));
    SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);assert(!ctl.releaseBy);
    route={3,2,1,2,2,1,1};
    HandoffConfigure(win,1,0);
    simulated={MI_HANDOFF_WRONG_HOST,2,1};
    HandoffProbe();drain();
    assert(calls==3 && !sendMode && !wcsstr(HandoffStatus(),L"就绪") && wcsstr(HandoffStatus(),L"鼠标 2 · 键盘 1"));
    assert(HandoffLocal()==1 && HandoffKeyboardLocal()==2 && mouseModel==3 && tips==1);
    HandoffConfigure(win,0,1);assert(!bound && !HandoffEnabled());
    route={1,2,2,1,1,2,1};
    HandoffShutdown();
    raw=0x48211021;bytes=4;
    HandoffInit(win,WM_APP+14);
    assert(bound && HandoffDirect() && !HandoffEdge() && HandoffLocal()==2 && HandoffKeyboardLocal()==1);
    assert(!wcscmp(HandoffBindingName(1),L"Ctrl + Alt + K") && !wcscmp(HandoffBindingName(0),L"Ctrl"));
    HandoffRecord(win,1); // cancel
    assert(bound && !ctl.recording && bytes==4);
    HandoffTriggers(win,0,Top,0);
    HandoffConfigure(win,1,Bottom);
    assert(!bound && rawMouse && !HandoffDirect() && HandoffChordEdge()==Top && HandoffDwell()==0);
    SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);assert(!ctl.releaseBy);
    simulated={0,2,1};
    auto screen=(HMONITOR)1;
    ctl.cooldown=0;
    auto hit=[&](int i,int y,ULONGLONG t){
        if(rawMouse && pointer.y!=y)mouseMoved(mouseA,t);
        pointer={700,y};edges(screen,desktop[i],pointer,t);
    };
    auto owns=[&](int i,int y){return !!canStartEdge(screen,&desktop[i],{700,y});};
    hit(1,500,10);assert(!owns(1,1079));hit(1,1079,100);hit(1,1079,200); // internal seam
    assert(!ctl.worker && !ctl.releaseBy);
    assert(notices==1); // only the earlier explicit shortcut
    hit(2,1800,300);
    assert(owns(2,2159) && !owns(2,2158));
    mockDown[VK_LBUTTON]=true;assert(!owns(2,2159));mockDown[VK_LBUTTON]=false;
    allowed=false;assert(!owns(2,2159));allowed=true;
    route.slot=-1;assert(!owns(2,2159));route.slot=1;
    hit(2,2159,350);hit(2,2159,381);assert(!ctl.worker);
    hit(2,2159,382);assert(preparing());
    auto deadline=GetTickCount64()+2000;
    while(!preflights && GetTickCount64()<deadline)Sleep(1);
    assert(preflights==1 && !authorizations);
    hit(2,2159,449);assert(preparing() && !authorizations);
    hit(2,2159,450);drain();assert(calls==4 && tips==2 && source==mouseA);
    assert(authorizations==1);
    allowed=false;hit(2,1600,500);hit(2,2159,600);hit(2,2159,750);
    assert(!ctl.worker);allowed=true;
    assert(notices==2 && lastMonitor==screen && !lastWarning);
    ctl.cooldown=0;
    auto now=GetTickCount64();
    hit(0,-500,now);assert(!owns(0,-800));
    pressed=true;assert(owns(0,-800));pressed=false;
    hit(0,-800,now+10);hit(0,-800,now+200);
    assert(!ctl.worker && !ctl.releaseBy);
    pressed=true;hit(0,-800,now+210);hit(0,-800,now+260);
    assert(!ctl.releaseBy && !ctl.worker); // bare arrival, then Ctrl+C
    hit(0,-500,now+261);HandoffResetGesture();hit(0,-800,now+262);
    assert(!ctl.chord[Top-1].armed); // screen layout changed at the edge
    hit(0,-500,now+275);hit(0,-800,now+300);hit(0,-800,now+350);
    assert(ctl.releaseBy);
    pointer.y=-740;sample();assert(!ctl.releaseBy && !ctl.worker); // backed away
    assert(notices==2);
    hit(0,-500,now+375);hit(0,-800,now+410);hit(0,-800,now+465);
    assert(ctl.releaseBy && !ctl.worker);
    sample();assert(calls==4);
    pressed=false;sample();drain();assert(calls==5 && tips==3 && source==mouseA);
    HandoffTriggers(win,1,Bottom,1);
    picked=true;keyChoice=VK_XBUTTON1;keyMods=MOD_ALT;HandoffRecord(win,1);
    keyChoice=VK_XBUTTON2;keyMods=0;HandoffRecord(win,0);
    assert(!bound && rawMouse);
    HandoffShutdown();assert(!rawMouse);
    HandoffInit(win,WM_APP+14);
    assert(!bound && rawMouse && HandoffDirect() && HandoffEdge()==Bottom && HandoffChordEdge()==Bottom);
    assert(ctl.options.directKey.key==VK_XBUTTON1 && ctl.options.chordKey.key==VK_XBUTTON2);
    mousePress(RI_MOUSE_BUTTON_4_DOWN,0);assert(!ctl.releaseBy);
    mockDown[VK_MENU]=true;
    mousePress(RI_MOUSE_BUTTON_4_DOWN,0);pointer.x+=50;sample();
    assert(!ctl.releaseBy && !ctl.worker); // a drag is not a shortcut
    mockDown[VK_XBUTTON1]=true;mousePress(RI_MOUSE_BUTTON_4_DOWN,0);
    assert(ctl.releaseBy);sample();assert(!ctl.worker);
    mockDown[VK_MENU]=mockDown[VK_XBUTTON1]=false;
    sample();drain();assert(calls==6);
    ctl.cooldown=0;
    now=GetTickCount64();
    hit(2,1800,now);mockDown[VK_XBUTTON2]=true;
    hit(2,2159,now+40);hit(2,2159,now+90);
    assert(ctl.releaseBy && !ctl.worker);
    mockDown[VK_XBUTTON2]=false;sample();drain();assert(calls==7);
    keyChoice=tiltRight;HandoffRecord(win,1);
    ctl.cooldown=0;
    mousePress(RI_MOUSE_HWHEEL,-120);assert(!ctl.releaseBy);
    mousePress(RI_MOUSE_HWHEEL,120);assert(ctl.releaseBy);
    sample();drain();assert(calls==8);
    keyChoice=VK_F16;HandoffRecord(win,1);assert(rawMouse && bound);
    HandoffTriggers(win,3,0,0);HandoffConfigure(win,1,0);
    hit(0,-500,GetTickCount64());assert(!owns(0,-800));
    assert(!bound && !rawMouse && !HandoffEdge() && !HandoffChordEdge() && !HandoffDirect());
    assert(ctl.options.directKey.key==VK_F16 && ctl.options.chordKey.key==VK_XBUTTON2);
    for(UINT vk=0;vk<258;vk++){
        Binding back;
        if(usage(vk)<0 || !Binding{vk,MOD_CONTROL}.valid(false))continue;
        assert(sharedBinding(usage(vk),sharedMods(MOD_CONTROL),false,back));
        assert(back.key==vk && back.mods==MOD_CONTROL);
    }
    assert(usage(tiltRight)==-1 && usage('K')==14 && usage(VK_XBUTTON1)==0x1003);
    HandoffConfigure(win,0,0);
    HandoffDeskTick();
    assert(triggers.directKey==107 && triggers.chordKey==0x1004);
    applyTriggers=true;
    triggers={Top,0,1,0,1,14,3};
    HandoffDeskTick();HandoffDeskDwell(0);
    assert(!bound && !HandoffEnabled() && HandoffEdge()==Top && HandoffDwell()==0);
    hit(0,-500,GetTickCount64());assert(!owns(0,-800));
    assert(ctl.options.directKey.key=='K' && ctl.options.directKey.mods==(MOD_CONTROL|MOD_ALT));
    triggers.directKey=0x1009;
    HandoffDeskTick();
    assert(ctl.options.directKey.key=='K'); // unmappable, local binding survives
    route={MI_MASTER3,MI_MX_KEYS,2,3,3,1,2};
    simulated={0,2,3};mapped=1;routeSide=Bottom;
    HandoffProbe();drain();assert(!sendMode && keyboardModel==MI_MX_KEYS && keyboardFrom==3);
    HandoffConfigure(win,1,Top);ctl.cooldown=0;
    int before=notices;
    hit(0,-500,10);hit(0,-800,100);hit(0,-800,222); // no neighbor in map
    assert(!ctl.worker && calls==9 && notices==before);
    hit(1,500,300);hit(1,1079,320);hit(1,1079,440); // local seam
    assert(!ctl.worker && calls==9 && notices==before);
    hit(2,1800,500);assert(owns(2,2159));hit(2,2159,520);hit(2,2159,625);drain();
    assert(calls==10 && sendMode==MI_HANDOFF_SEND && mouseTo==3 && keyboardTo==1 && keyboardModel==MI_MX_KEYS);
    assert(!wcscmp(HandoffStatus(),L"已发送 · 鼠标 3 · 键盘 1"));
    ctl.cooldown=0;
    pressed=true;SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);
    assert(ctl.releaseBy);route.mt=1;pressed=false;sample();
    assert(!ctl.worker && !ctl.releaseBy && calls==10);
    ctl.recording=true;HandoffDeskDwell(3);assert(HandoffDwell()==0);
    ctl.recording=false;HandoffDeskTick();assert(HandoffDwell()==3);
    // The prior manual edge must survive mapped choices and any unrelated
    // save, even across a restart. A foreign key must still let us pause.
    assert(ctl.spatial && ctl.manualEdge==Top);
    triggers={0,2,0,0,1,0x1009,0};
    HandoffDeskTick();
    assert(!HandoffEdge() && HandoffChordEdge() && !HandoffDirect());
    assert(Options::unpack(raw).edge==Top && !Options::unpack(raw).chordEdge);
    HandoffShutdown();
    HandoffInit(win,WM_APP+14);
    assert(HandoffEdge()==Top && !HandoffChordEdge());
    HandoffDeskTick();assert(!HandoffEdge() && HandoffChordEdge());
    // Remote manual direction edits must not arm a mapped gesture.
    defaults[MI_DEVICE_EDGE]=Bottom;defaults[MI_DEVICE_CHORD_EDGE]=Right;
    HandoffDeskTick();
    assert(ctl.manualEdge==Bottom && ctl.manualChord==Right && !HandoffEdge());
    assert(Options::unpack(raw).edge==Bottom && Options::unpack(raw).chordEdge==Right);
    assert(acknowledgements[MI_DEVICE_EDGE]==1 && acknowledgements[MI_DEVICE_CHORD_EDGE]==1);
    defaults[MI_DEVICE_EDGE]=Top;defaults[MI_DEVICE_CHORD_EDGE]=0;
    HandoffDeskTick();
    mapped=0;applyTriggers=false;HandoffDeskTick();
    assert(HandoffEdge()==Top && !HandoffChordEdge() && !HandoffDirect());
    defaults[MI_DEVICE_HANDOFF]=0;HandoffDeskTick();
    assert(!HandoffEnabled() && acknowledgements[MI_DEVICE_HANDOFF]==1 && !Options::unpack(raw).enabled);
    defaults[MI_DEVICE_HANDOFF]=1;HandoffDeskTick();
    assert(HandoffEnabled() && acknowledgements[MI_DEVICE_HANDOFF]==2 && Options::unpack(raw).enabled);
    assert(calls==10);
    rolePick=-1;HandoffDeskPrompt(win);assert(!roleWarnings);
    rolePick=0;HandoffDeskPrompt(win);assert(roleWarnings==1 && !ctl.recording);
    rolePick=2;HandoffDeskPrompt(win);assert(roleWarnings==1 && !ctl.recording);
    route.slot=-1;HandoffProbe();assert(!ctl.worker && calls==10);
    // Edge gestures follow the latest moving pointer. An auxiliary mouse
    // leaves the HUD, previous probe and cooldown untouched.
    route.slot=1;HandoffTriggers(win,0,Bottom,1);
    assert(rawMouse && bound);
    HandoffProbe();drain();assert(!source && !sendMode && ctl.probed);
    auto move=[&](HANDLE device,LONG dy=4){
        input={};input.header.dwType=RIM_TYPEMOUSE;input.header.hDevice=device;
        input.data.mouse.lLastY=dy;
        input.data.mouse.usButtonFlags=dy?0:RI_MOUSE_WHEEL;
        SendMessageW(ctl.receiver,WM_INPUT,RIM_INPUTSINK,0);
    };
    auto edge=[&](int i,int y,ULONGLONG t){
        pointer={700,y};edges(screen,desktop[i],pointer,t);
    };
    ctl.cooldown=0;
    move(mouseB);move(mouseA,0);assert(ctl.motionSource==mouseB);
    now=GetTickCount64();int shown=tips;before=notices;
    edge(0,-450,now);edge(0,-800,now+10);edge(0,-800,now+115);drain();
    assert(calls==12 && source==mouseB && !mouseWarnings && tips==shown && !ctl.cooldown && ctl.probed);
    assert(notices==before);
    pressed=true;
    edge(2,1800,now+120);edge(2,2159,now+140);edge(2,2159,now+193);
    assert(ctl.releaseBy);pressed=false;sample();drain();
    assert(calls==13 && source==mouseB && !mouseWarnings && tips==shown && !ctl.cooldown && ctl.probed);
    pressed=true;
    edge(2,1800,now+200);edge(2,2159,now+220);edge(2,2159,now+270);
    assert(ctl.releaseBy);move(mouseA);pressed=false;sample();
    assert(!ctl.releaseBy && !ctl.worker && calls==13);
    // Null handles (precision touchpad), stale motion and a source change
    // halfway through a dwell are all non-gestures.
    move(nullptr);now=GetTickCount64();
    edge(0,-450,now);edge(0,-800,now+10);edge(0,-800,now+111);
    move(mouseA);now=GetTickCount64();
    edge(0,-450,now+500);edge(0,-800,now+520);edge(0,-800,now+625);
    move(mouseB);now=GetTickCount64();
    edge(0,-450,now);edge(0,-800,now+12);move(mouseA);edge(0,-800,now+120);
    assert(!ctl.worker && calls==13 && !mouseWarnings && tips==shown && notices==before && ctl.probed);
    // An explicit shortcut and a manual check still explain the mismatch.
    simulated={MI_HANDOFF_OTHER_MOUSE,0,0};
    HandoffProbe();drain();assert(!source && !sendMode && wcsstr(HandoffStatus(),L"仅发现") && !mouseWarnings);
    ctl.cooldown=0;
    move(mouseB);SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);
    assert(ctl.releaseBy);sample();drain();
    assert(calls==15 && !source && sendMode && mouseWarnings==1);
    // Hovering the Hub, unassigned edges, and crossing displays must leave
    // the previous HUD intact even when the pointer parks at the edge.
    route={MI_MASTER3,MI_K380,2,1,1,2,1};simulated={MI_HANDOFF_MOUSE_ONLY,2,0};
    before=notices;
    auto approach=[&](){
        ctl.cooldown=0;HandoffResetGesture();move(mouseA);now=GetTickCount64();
        edge(0,-450,now);edge(0,-800,now+10);edge(0,-800,now+115);
    };
    inHub=true;approach();inHub=false;
    assert(!ctl.worker && notices==before && calls==15);
    route.slot=-1;approach();edge(0,-800,now+300);
    assert(!ctl.worker && notices==before && !routeWarnings && calls==15);
    SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);sample();
    assert(!ctl.worker && routeWarnings==1 && calls==15); // explicit request
    route.slot=1;simulated={MI_HANDOFF_OK,2,1};HandoffProbe();drain();
    assert(ctl.probed && notices==before);
    auto checked=std::wstring(HandoffStatus());
    mapped=1;routeSide=Bottom;
    for(int i=0;i<12;++i){
        approach(); // map has no neighbor on this side
        edge(1,400,now+130);edge(1,0,now+145);edge(1,0,now+260); // seam
        edge(0,-1,now+280);
        assert(!ctl.worker && !ctl.releaseBy && !ctl.cooldown && ctl.probed && notices==before);
    }
    assert(calls==16 && checked==HandoffStatus());
    mapped=0;
    for(int code:{MI_HANDOFF_NONE,MI_HANDOFF_NO_MOUSE}){
        simulated={code,0,0};approach();drain();
        assert(notices==before && ctl.probed && checked==HandoffStatus() && !ctl.cooldown);
    }
    simulated={MI_HANDOFF_WRONG_HOST,3,2};
    approach();pointer.y=-400;drain(); // hardware failure with no final confirmation
    assert(notices==before && ctl.probed && checked==HandoffStatus() && !ctl.cooldown);
    approach();drain();
    assert(notices==before+1 && lastWarning && wcsstr(lastHud,L"核对通道"));
    approach();drain(); // repeated hardware fault stays quiet
    assert(notices==before+1);
    ctl.cooldown=0;SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);sample();drain();
    assert(notices==before+2 && lastWarning && wcsstr(lastHud,L"核对通道"));
    simulated={MI_HANDOFF_PARTIAL,2,1};
    approach();drain();approach();drain();
    assert(notices==before+4 && lastWarning && wcsstr(lastHud,L"手动切回"));
    simulated={MI_HANDOFF_MOUSE_ONLY,2,0};
    route.slot=1;location=MI_K380_AT_TARGET;approach();drain();
    assert(sendMode==MI_HANDOFF_SEND_WITH_FALLBACK && watching && mouseOnlyTips==1 && lastMonitor==screen);
    assert(!lastWarning && !wcscmp(lastHud,L"已发送 · 仅鼠标 1 · 目标端已检测到 K380"));
    // Returning just eight pixels after a send never rearms or posts a HUD.
    before=notices;
    ctl.cooldown=0;move(mouseA);now=GetTickCount64();
    edge(0,-792,now);edge(0,-800,now+10);edge(0,-800,now+115);
    assert(!ctl.worker && mouseOnlyTips==1 && notices==before);
    location=MI_K380_ALL_DISCONNECTED;approach();drain();
    assert(lastWarning && mouseOnlyTips==2 && wcsstr(lastHud,L"K380 未连接"));
    location=MI_K380_LOCATION_UNKNOWN;approach();drain();
    assert(lastWarning && mouseOnlyTips==3 && wcsstr(lastHud,L"K380 位置未知"));
    before=notices;
    approach();pointer.y=-400;drain();
    assert(mouseOnlyTips==3 && notices==before);
    approach();route.mt=3;drain();route.mt=1;
    assert(mouseOnlyTips==3 && notices==before);
    approach();inHub=true;drain();inHub=false;
    assert(mouseOnlyTips==3 && notices==before);
    // Every automatic delay starts reads once; the full dwell and then a
    // final UI confirmation are mandatory even with instantaneous replies.
    auto prepare=[&](){
        HandoffResetGesture();ctl.cooldown=0;
        now=GetTickCount64();mouseMoved(mouseA,now);
        int start=mi_edge_prepare_ms(ctl.options.delay());
        edge(0,-450,now);edge(0,-800,now+10);
        edge(0,-800,now+10+start-1);assert(!ctl.worker);
        edge(0,-800,now+10+start);assert(preparing());
    };
    for(int index=0;index<4;++index){
        HandoffDeskDwell(index);
        int observed=preflights.load(),sent=authorizations.load();
        prepare();
        const int delay=ctl.options.delay();
        edge(0,-800,now+9+delay);assert(preparing() && authorizations==sent);
        edge(0,-800,now+10+delay);drain();
        assert(preflights==observed+1 && authorizations==sent+1);
    }
    HandoffDeskDwell(1);
    int committed=authorizations.load();
    before=notices;
    prepare();edge(0,-400,now+100);drain();
    prepare();route.mt=3;edge(0,-800,now+90);route.mt=1;drain();
    prepare();move(mouseB);move(mouseA);drain();
    prepare();inHub=true;edge(0,-800,now+100);inHub=false;drain();
    prepare();mockDown[VK_LBUTTON]=true;edge(0,-800,now+100);mockDown[VK_LBUTTON]=false;drain();
    prepare();HandoffResetGesture();drain();
    prepare();edge(0,-800,now+1000);drain();
    prepare();edge(0,-800,now+190);pointer.y=-400;drain(); // left during final check
    assert(authorizations==committed && !ctl.cooldown && notices==before);
    prepare(); // closing with the read in flight cannot authorize a send
    HandoffShutdown();assert(!rawMouse && !bound && !watching);
    assert(authorizations==committed);
    // A stale direct binding conflict must not disable the independent edge listener.
    Options conflict;
    conflict.enabled=1;conflict.chordEdge=Top;conflict.chordKey=conflict.directKey;
    raw=conflict.packed();bytes=8;
    HandoffInit(win,WM_APP+14);
    assert(rawMouse && !bound && !HandoffDirect() && HandoffChordEdge()==Top);
    HandoffShutdown();assert(!rawMouse && !bound);DestroyWindow(win);
    puts("Windows handoff control: opt-in, probe, migration, mouse/keyboard bindings, stacked screens, release and concurrent modes passed.");
}
