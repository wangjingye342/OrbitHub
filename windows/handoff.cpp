#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "handoff.h"
#include "handoff_gate.h"
#include "../shared/handoff.h"
#include "hub.h"
#include "cliphud.h"
#include <algorithm>
#include <cwchar>
#include <process.h>

namespace OrbitHandoff {
namespace {
constexpr WCHAR prefs[]=L"Software\\MonitorInputSwitcher",value[]=L"KeyboardMouseHandoff";
constexpr UINT_PTR tick=1;
constexpr int shortcut=0x3f12;
constexpr UINT completed=WM_APP+1;
constexpr WCHAR idle[]=L"尚未检测";
struct Controller {
    HWND target=nullptr,receiver=nullptr;
    UINT statusMessage=0;
    Options options;
    Gate gate,chord;
    RECT screen{};
    Binding pending;
    HMONITOR waitScreen=nullptr;
    POINT pressAt{};
    bool registered=false,rawMouse=false,recording=false;
    ULONGLONG releaseBy=0,cooldown=0;
    HANDLE worker=nullptr;
    WCHAR status[96]={};
} ctl;

void status(const WCHAR *text) {
    lstrcpynW(ctl.status,text,int(sizeof(ctl.status)/sizeof(*ctl.status)));
    if(ctl.target)PostMessageW(ctl.target,ctl.statusMessage,0,0);
}
void timer(){
    bool watchEdges=ctl.options.enabled && !ctl.recording && (ctl.options.edge || ctl.options.chordEdge);
    if(ctl.receiver && (ctl.releaseBy || watchEdges))
        SetTimer(ctl.receiver,tick,ctl.options.chordEdge || ctl.releaseBy?15:20,nullptr);
    else if(ctl.receiver)KillTimer(ctl.receiver,tick);
}

struct Operation { HWND receiver; Options options; bool probe; MIHandoffResult result; } work;
unsigned __stdcall dispatch(void *context){
    auto &op=*static_cast<Operation*>(context);
    try {
        op.result=mi_handoff_run(op.options.local,op.options.keyboardLocal,op.options.mouse,
                                op.probe?MI_HANDOFF_PROBE:MI_HANDOFF_SEND);
    } catch(...) {}
    PostMessageW(op.receiver,completed,0,0);
    return 0;
}
void run(bool probe) {
    if(!ctl.receiver || ctl.recording || ctl.worker || (!probe && !ctl.options.enabled))return;
    ctl.gate={};ctl.chord={};ctl.releaseBy=0;timer();
    work={ctl.receiver,ctl.options,probe,{MI_HANDOFF_FAILED,0,0}};
    ctl.worker=reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,dispatch,&work,0,nullptr));
    if(!ctl.worker){status(L"无法启动设备检测");return;}
    status(probe?L"正在检测键鼠…":L"正在检查通道…");
}

void finish() {
    if(!ctl.worker)return;
    WaitForSingleObject(ctl.worker,INFINITE);
    const auto &result=work.result;
    const int code=result.code;
    CloseHandle(ctl.worker);ctl.worker=nullptr;
    ctl.cooldown=GetTickCount64()+850;
    const auto &o=work.options;
    WCHAR channels[64]={};
    const WCHAR *message=L"键鼠暂不可用";
    switch(code) {
        case MI_HANDOFF_OK:
            if(work.probe)
                std::swprintf(channels,64,L"鼠标 %d · 键盘 %d 已就绪",result.mouse_host,result.keyboard_host);
            else
                std::swprintf(channels,64,L"已发送 · 鼠标 %d · 键盘 %d",3-result.mouse_host,3-result.keyboard_host);
            message=channels;break;
        case MI_HANDOFF_NO_MOUSE:message=o.mouse==MI_VERTICAL?L"未找到 MX Vertical":L"未找到 MX Master 3";break;
        case MI_HANDOFF_NO_KEYBOARD:message=L"未找到 K380";break;
        case MI_HANDOFF_NONE:message=L"请唤醒所选键鼠后重试";break;
        case MI_HANDOFF_WRONG_HOST:
            std::swprintf(channels,64,L"实测 鼠标 %d · 键盘 %d，请核对",result.mouse_host,result.keyboard_host);
            message=channels;break;
        case MI_HANDOFF_DUPLICATE:message=L"请断开多余的同型号设备";break;
        case MI_HANDOFF_FAILED:message=L"键鼠切换指令发送失败";break;
        case MI_HANDOFF_PARTIAL:
            std::swprintf(channels,64,L"请手动切回鼠标 %d、键盘 %d",o.local,o.keyboardLocal);
            message=channels;break;
        case MI_HANDOFF_PERMISSION:message=L"设备被占用或无法访问";break;
        case MI_HANDOFF_UNSUPPORTED:message=L"设备不支持目标通道";break;
        case MI_HANDOFF_OTHER_MOUSE:message=o.mouse==MI_VERTICAL?L"仅发现 MX Master 3，未切换":L"仅发现 MX Vertical，未切换";break;
    }
    status(message);
    if(!work.probe)ClipHud_Handoff(message,code!=MI_HANDOFF_OK);
}
bool available(ULONGLONG now) {
    return ctl.options.enabled && !ctl.recording && !ctl.worker && now>=ctl.cooldown &&
           IsWindowEnabled(ctl.target);
}
void latch(ULONGLONG now,Binding key,HMONITOR monitor=nullptr) {
    if(key.mouse() && !monitor && !GetCursorPos(&ctl.pressAt))return;
    ctl.gate={};ctl.chord={};ctl.pending=key;ctl.waitScreen=monitor;
    ctl.releaseBy=now+1500;
    timer();
}
void directPress(UINT key) {
    const auto &o=ctl.options;
    auto now=GetTickCount64();
    if(!available(now) || !o.direct || ctl.releaseBy || mainButton() ||
       otherButton(key) || key!=o.directKey.key)return;
    if(o.directKey.mouse() && (!ctl.rawMouse || modifiers()!=o.directKey.mods))return;
    if(!o.directKey.mouse() && !ctl.registered)return;
    latch(now,o.directKey);
}

bool eligible(HMONITOR at,const RECT &r,int side) {
    EdgeCheck check{r,side};
    return Hub_AllowsHandoff(at) &&
           EnumDisplayMonitors(nullptr,nullptr,otherScreen,reinterpret_cast<LPARAM>(&check)) &&
           !check.neighbor;
}
void edges(HMONITOR at,RECT r,POINT p,ULONGLONG now) {
    const auto &o=ctl.options;
    if(!EqualRect(&r,&ctl.screen)){ctl.gate={};ctl.chord={};ctl.screen=r;}
    auto hit=[&](Gate &gate,int side,bool chord) {
        if(!side)return false;
        auto d=EdgePosition::at(side,r,p);
        bool blocked=false;
        if(d.distance==0 && gate.armed) {
            blocked=mainButton() || !eligible(at,r,side);
            if(chord) {
                // Pressing Ctrl to copy after parking at an edge must not
                // turn an idle pointer into a handoff.
                blocked|=!o.chordKey.held();
            } else {
                // A deliberate chord takes precedence over an automatic
                // dwell on the same edge, including while it is released.
                blocked|=modifiers()!=0 || otherButton() ||
                         (o.chordEdge && down(o.chordKey.key)) ||
                         (o.direct && down(o.directKey.key));
            }
        }
        return gate.sample(at,d.distance,d.corner,blocked,now,chord?45:o.delay());
    };
    if(hit(ctl.chord,o.chordEdge,true))latch(now,o.chordKey,at);
    else if(hit(ctl.gate,o.edge,false))run(false);
}
bool stillPending(){
    auto &key=ctl.pending;
    if(mainButton() || otherButton(key.key) || (modifiers()&~key.mods))return false;
    POINT p;
    if(ctl.waitScreen){
        if(!GetCursorPos(&p) || !PtInRect(&ctl.screen,p))return false;
        auto d=EdgePosition::at(ctl.options.chordEdge,ctl.screen,p);
        return d.distance<=1 && d.corner>=30 &&
               eligible(ctl.waitScreen,ctl.screen,ctl.options.chordEdge);
    }
    if(!key.mouse() || key.tilt())return true;
    return GetCursorPos(&p) && abs(p.x-ctl.pressAt.x)<=10 && abs(p.y-ctl.pressAt.y)<=10;
}
void sample() {
    auto now=GetTickCount64();
    if(!available(now)){
        ctl.gate={};ctl.chord={};
        if(ctl.releaseBy){ctl.releaseBy=0;timer();}
        return;
    }
    if(ctl.releaseBy){
        if(now>=ctl.releaseBy || !stillPending()){ctl.releaseBy=0;timer();return;}
        if(!modifiers() && !otherButton() && !down(ctl.pending.key))run(false);
        return;
    }
    if(!ctl.options.edge && !ctl.options.chordEdge)return;
    POINT p;
    HMONITOR at=GetCursorPos(&p)?MonitorFromPoint(p,MONITOR_DEFAULTTONULL):nullptr;
    MONITORINFO info={};info.cbSize=sizeof(info);
    if(!at || !GetMonitorInfoW(at,&info)){ctl.gate={};ctl.chord={};return;}
    edges(at,info.rcMonitor,p,now);
}

// A mouse shortcut is opt-in. Ignore pointer motion, never request keyboard
// raw input, and leave the foreground application's normal mouse events alone.
void mousePress(USHORT flags,SHORT wheel) {
    if(flags&RI_MOUSE_MIDDLE_BUTTON_DOWN)directPress(VK_MBUTTON);
    if(flags&RI_MOUSE_BUTTON_4_DOWN)directPress(VK_XBUTTON1);
    if(flags&RI_MOUSE_BUTTON_5_DOWN)directPress(VK_XBUTTON2);
    if((flags&RI_MOUSE_HWHEEL) && wheel)directPress(wheel<0?tiltLeft:tiltRight);
}
LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    switch(msg){
        case WM_HOTKEY:
            if(w==shortcut && ctl.registered && (!l || HIWORD(l)==ctl.options.directKey.key))
                directPress(ctl.options.directKey.key);
            return 0;
        case WM_INPUT:
            if(ctl.rawMouse && !ctl.recording){
                RAWINPUT data;UINT n=sizeof(data);
                UINT read=GetRawInputData(reinterpret_cast<HRAWINPUT>(l),RID_INPUT,&data,&n,sizeof(RAWINPUTHEADER));
                if(read!=UINT(-1) && read>=sizeof(RAWINPUTHEADER)+sizeof(RAWMOUSE) &&
                   data.header.dwType==RIM_TYPEMOUSE && data.data.mouse.usButtonFlags)
                    mousePress(data.data.mouse.usButtonFlags,SHORT(data.data.mouse.usButtonData));
            }
            break;
        case WM_TIMER: if(w==tick)sample();return 0;
        case completed:finish();return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
void unbind() {
    if(ctl.registered)UnregisterHotKey(ctl.receiver,shortcut);
    if(ctl.rawMouse) {
        RAWINPUTDEVICE raw{1,2,RIDEV_REMOVE,nullptr};
        RegisterRawInputDevices(&raw,1,sizeof(raw));
    }
    ctl.registered=ctl.rawMouse=false;
}
bool bind(const Options &o) {
    unbind();
    if(!o.enabled || !o.direct)return true;
    if(!ctl.receiver)return false;
    if(o.directKey.mouse()){
        RAWINPUTDEVICE raw{1,2,RIDEV_INPUTSINK,ctl.receiver};
        ctl.rawMouse=!!RegisterRawInputDevices(&raw,1,sizeof(raw));
        return ctl.rawMouse;
    }
    ctl.registered=!!RegisterHotKey(ctl.receiver,shortcut,o.directKey.mods|MOD_NOREPEAT,o.directKey.key);
    return ctl.registered;
}
void configure(HWND owner,const Options &next) {
    if(!next.valid() || ctl.recording)return;
    if(ctl.worker){status(L"请待检测完成后再更改");return;}
    if(next.conflict()){
        bind(ctl.options);
        MessageBoxW(owner,L"触边按键和直接快捷键相同，请给其中一种换个按键。",L"键鼠切换",MB_OK|MB_ICONINFORMATION);
        return;
    }
    if(!bind(next)){
        bind(ctl.options);
        MessageBoxW(owner,next.directKey.mouse()?L"无法启用鼠标按键，已保留原设置。":
                    L"这个快捷键已被占用或被系统保留，请换一个组合。",L"键鼠切换",MB_OK|MB_ICONINFORMATION);
        return;
    }
    ULONGLONG raw=next.packed();
    if(RegSetKeyValueW(HKEY_CURRENT_USER,prefs,value,REG_QWORD,&raw,sizeof(raw))!=ERROR_SUCCESS) {
        bind(ctl.options);
        MessageBoxW(owner,L"无法保存键鼠设置。",L"键鼠切换",MB_OK|MB_ICONINFORMATION);
        return;
    }
    ctl.options=next;ctl.gate={};ctl.chord={};ctl.releaseBy=0;
    timer();status(idle);
}
}
}
using namespace OrbitHandoff;
void HandoffInit(HWND hwnd,UINT message) {
    ctl.target=hwnd;ctl.statusMessage=message;
    WNDCLASSW wc={};wc.lpfnWndProc=proc;wc.lpszClassName=L"OrbitHubLocalHandoff";
    wc.hInstance=GetModuleHandleW(nullptr);RegisterClassW(&wc);
    ctl.receiver=CreateWindowExW(0,wc.lpszClassName,nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,wc.hInstance,nullptr);
    ULONGLONG raw=0;
    DWORD n=sizeof(raw),type=0;
    if(RegGetValueW(HKEY_CURRENT_USER,prefs,value,RRF_RT_REG_DWORD|RRF_RT_REG_QWORD,&type,&raw,&n)==ERROR_SUCCESS &&
       ((type==REG_DWORD && n==4) || (type==REG_QWORD && n==8)))
        ctl.options=Options::unpack(raw);
    if(ctl.options.conflict()){
        ctl.options.direct=0;status(L"快捷键重复，请重新设置");
    } else if(!bind(ctl.options)){
        ctl.options.direct=0;status(L"快捷键不可用，请重新设置");
    }
    timer();
}
void HandoffShutdown() {
    unbind();
    if(ctl.worker){
        WaitForSingleObject(ctl.worker,INFINITE);
        CloseHandle(ctl.worker);ctl.worker=nullptr;
    }
    if(ctl.receiver)DestroyWindow(ctl.receiver);
    ctl={};
}
void HandoffResetGesture() {
    ctl.gate={};ctl.chord={};ctl.releaseBy=0;ctl.waitScreen=nullptr;
    timer();
}
int HandoffEnabled(){return ctl.options.enabled;}
int HandoffLocal(){return ctl.options.local;}
int HandoffKeyboardLocal(){return ctl.options.keyboardLocal;}
int HandoffEdge(){return ctl.options.edge;}
int HandoffMouse(){return ctl.options.mouse;}
const WCHAR *HandoffStatus(){return *ctl.status?ctl.status:idle;}
void HandoffProbe(){run(true);}
void HandoffConfigure(HWND owner,int enabled,int local,int edge,int mouse,int keyboardLocal) {
    Options next=ctl.options;
    next.enabled=enabled;next.local=local;next.edge=edge;
    next.mouse=mouse;next.keyboardLocal=keyboardLocal;
    configure(owner,next);
}
int HandoffDwell(){return ctl.options.dwell;}
int HandoffChordEdge(){return ctl.options.chordEdge;}
int HandoffDirect(){return ctl.options.direct;}
const WCHAR *HandoffBindingName(int direct){
    static std::wstring labels[2];
    auto &label=labels[!!direct];
    label=(direct?ctl.options.directKey:ctl.options.chordKey).label();
    return label.c_str();
}
void HandoffTriggers(HWND owner,int dwell,int chordEdge,int direct) {
    Options next=ctl.options;
    next.dwell=dwell;next.chordEdge=chordEdge;next.direct=direct;
    configure(owner,next);
}
void HandoffRecord(HWND owner,int direct) {
    if(ctl.recording || ctl.worker)return;
    ctl.recording=true;
    ctl.gate={};ctl.chord={};ctl.releaseBy=0;timer();
    unbind();
    Options next=ctl.options;
    bool saved=recordBinding(owner,direct!=0,direct?next.directKey:next.chordKey);
    ctl.recording=false;
    ctl.cooldown=GetTickCount64()+350;
    if(saved && next.valid())configure(owner,next);
    else if(!bind(ctl.options)){ctl.options.direct=0;status(L"快捷键不可用，请重新设置");}
    timer();
}
