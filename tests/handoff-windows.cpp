// Exercise the UI worker, release latch and preferences with a message-only
// window and fakes. No real keyboard shortcuts, registry writes or devices.
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <cassert>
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
static int calls,sendMode,mouseModel,mouseFrom,keyboardFrom,tips;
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
extern "C" BOOL Hub_AllowsHandoff(HMONITOR){return allowed;}
extern "C" void ClipHud_Handoff(const WCHAR *text,BOOL warning){assert(*text && !warning);++tips;}
static MIHandoffResult simulated{0,2,1};
extern "C" MIHandoffResult mi_handoff_run(int m,int k,int model,int send){
    ++calls;mouseFrom=m;keyboardFrom=k;sendMode=send;mouseModel=model;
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
int main(){
    HWND win=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    HandoffInit(win,WM_APP+14);
    assert(ctl.receiver && !bound && !HandoffEnabled() && !HandoffEdge() && HandoffLocal()==2 && HandoffKeyboardLocal()==1);
    SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);
    assert(!ctl.releaseBy && !calls);
    HandoffProbe();HandoffProbe();drain();
    assert(calls==1 && !sendMode && !tips && !wcscmp(HandoffStatus(),L"鼠标 2 · 键盘 1 已就绪"));
    HandoffConfigure(win,1,2,0,1,1);assert(bound);
    assert(raw==ctl.options.packed() && HandoffDirect() && HandoffDwell()==1);
    HandoffShutdown();assert(!bound);
    HandoffInit(win,WM_APP+14);
    assert(bound && HandoffLocal()==2 && HandoffKeyboardLocal()==1 && HandoffMouse()==1 && !HandoffEdge());
    pressed=true;SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);
    sample();assert(calls==1 && ctl.releaseBy);
    pressed=false;sample();drain();
    assert(calls==2 && mouseFrom==2 && keyboardFrom==1 && sendMode==1 && mouseModel==1 && tips==1);
    assert(!wcscmp(HandoffStatus(),L"已发送 · 鼠标 1 · 键盘 2"));
    SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);assert(!ctl.releaseBy);
    HandoffConfigure(win,1,1,0,3,2);
    simulated={MI_HANDOFF_WRONG_HOST,2,1};
    HandoffProbe();drain();
    assert(calls==3 && !sendMode && !wcsstr(HandoffStatus(),L"就绪") && wcsstr(HandoffStatus(),L"鼠标 2 · 键盘 1"));
    assert(HandoffLocal()==1 && HandoffKeyboardLocal()==2 && mouseModel==3 && tips==1);
    HandoffConfigure(win,0,1,1,1,1);assert(!bound && !HandoffEnabled());
    HandoffShutdown();
    raw=0x48211021;bytes=4;
    HandoffInit(win,WM_APP+14);
    assert(bound && HandoffDirect() && !HandoffEdge() && HandoffLocal()==2 && HandoffKeyboardLocal()==1);
    assert(!wcscmp(HandoffBindingName(1),L"Ctrl + Alt + K") && !wcscmp(HandoffBindingName(0),L"Ctrl"));
    HandoffRecord(win,1); // cancel
    assert(bound && !ctl.recording && bytes==4);
    HandoffTriggers(win,0,Top,0);
    HandoffConfigure(win,1,2,Bottom,1,1);
    assert(!bound && !HandoffDirect() && HandoffChordEdge()==Top && HandoffDwell()==0);
    SendMessageW(ctl.receiver,WM_HOTKEY,shortcut,0);assert(!ctl.releaseBy);
    simulated={0,2,1};
    auto screen=(HMONITOR)1;
    auto hit=[&](int i,int y,ULONGLONG t){pointer={700,y};edges(screen,desktop[i],pointer,t);};
    hit(1,500,10);hit(1,1079,100);hit(1,1079,200); // internal seam
    assert(!ctl.worker && !ctl.releaseBy);
    hit(2,1800,300);hit(2,2159,350);hit(2,2159,449);assert(!ctl.worker);
    hit(2,2159,450);drain();assert(calls==4 && tips==2);
    allowed=false;hit(2,1600,500);hit(2,2159,600);hit(2,2159,750);
    assert(!ctl.worker);allowed=true;
    ctl.cooldown=0;
    auto now=GetTickCount64();
    hit(0,-500,now);hit(0,-800,now+10);hit(0,-800,now+200);
    assert(!ctl.worker && !ctl.releaseBy);
    pressed=true;hit(0,-800,now+210);hit(0,-800,now+260);
    assert(!ctl.releaseBy && !ctl.worker); // bare arrival, then Ctrl+C
    hit(0,-500,now+261);HandoffResetGesture();hit(0,-800,now+262);
    assert(!ctl.chord.armed); // screen layout changed at the edge
    hit(0,-500,now+275);hit(0,-800,now+300);hit(0,-800,now+350);
    assert(ctl.releaseBy);
    pointer.y=-740;sample();assert(!ctl.releaseBy && !ctl.worker); // backed away
    hit(0,-500,now+375);hit(0,-800,now+410);hit(0,-800,now+465);
    assert(ctl.releaseBy && !ctl.worker);
    sample();assert(calls==4);
    pressed=false;sample();drain();assert(calls==5 && tips==3);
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
    keyChoice=VK_F16;HandoffRecord(win,1);assert(!rawMouse && bound);
    HandoffTriggers(win,3,0,0);HandoffConfigure(win,1,2,0,1,1);
    assert(!bound && !rawMouse && !HandoffEdge() && !HandoffChordEdge() && !HandoffDirect());
    assert(ctl.options.directKey.key==VK_F16 && ctl.options.chordKey.key==VK_XBUTTON2);
    HandoffShutdown();DestroyWindow(win);
    puts("Windows handoff control: opt-in, probe, migration, mouse/keyboard bindings, stacked screens, release and concurrent modes passed.");
}
