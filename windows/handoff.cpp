#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "handoff.h"
#include "handoff_gate.h"
#include "../shared/handoff.h"
#include "../shared/desk.h"
#include "settings.h"
#include "hub.h"
#include "cliphud.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cwchar>
#include <mutex>
#include <process.h>

namespace OrbitHandoff {
namespace {
constexpr WCHAR prefs[]=L"Software\\MonitorInputSwitcher",value[]=L"KeyboardMouseHandoff";
constexpr UINT_PTR tick=1;
constexpr int shortcut=0x3f12;
constexpr UINT completed=WM_APP+1,confirmGesture=WM_APP+2;
constexpr WCHAR idle[]=L"尚未检测";
struct Controller {
    HWND target=nullptr,receiver=nullptr;
    UINT statusMessage=0;
    Options options;
    // The registry stores local directions. In map mode only the two
    // enabled flags come from the shared document; retain the local choices.
    int manualEdge=Off,manualChord=Off;
    bool spatial=false;
    std::array<Gate,4> gate{},chord{};
    std::array<MIEdgeFeedback,4> feedback{};
    uint64_t revision=0;
    ULONGLONG retryDeviceAt=0;
    int waitSide=Off,pendingDwell=-1;
    MIDeskRoute pendingRoute{};
    RECT screen{};
    Binding pending;
    HMONITOR waitScreen=nullptr;
    POINT pressAt{};
    bool registered=false,rawMouse=false,recording=false;
    HANDLE motionSource=nullptr;
    ULONGLONG movedAt=0;
    ULONGLONG releaseBy=0,cooldown=0;
    HANDLE worker=nullptr;
    bool probed=false;
    MIDeskRoute tested{};
    WCHAR status[96]={};
} ctl;

void status(const WCHAR *text) {
    ctl.probed=false;
    lstrcpynW(ctl.status,text,int(sizeof(ctl.status)/sizeof(*ctl.status)));
    if(ctl.target)PostMessageW(ctl.target,ctl.statusMessage,0,0);
}
void timer(bool activeDwell=false){
    bool watchEdges=ctl.options.enabled && !ctl.recording && (ctl.options.edge || ctl.options.chordEdge);
    if(ctl.receiver && (ctl.releaseBy || watchEdges))
        SetTimer(ctl.receiver,tick,ctl.releaseBy || activeDwell?10:ctl.options.chordEdge?15:20,nullptr);
    else if(ctl.receiver)KillTimer(ctl.receiver,tick);
}

void watchKeyboard() {
    mi_desk_k380_watch(ctl.receiver && ctl.options.enabled && !ctl.worker ? mi_handoff_k380_presence : nullptr);
}
void explain(int reason,HMONITOR monitor) {
    if(reason<=MI_EDGE_QUIET)return;
    WCHAR message[96]={};
    MultiByteToWideChar(CP_UTF8,0,mi_edge_text(reason),-1,message,96);
    ClipHud_HandoffAt(message,TRUE,monitor);
}
struct Operation {
    HWND receiver;
    MIDeskRoute route;
    bool probe;
    HANDLE source;
    MIHandoffResult result;
    HMONITOR monitor;
    int side;
    RECT frame;
    int cancellation; // read and written on the UI thread only
    bool early;
    Gate gesture; // original monitor, first contact and destination, UI thread only
} work;
// At most one HID worker exists. It may read while the normal dwell is
// running, but it cannot authorize a switch on a timer of its own. The UI
// completes the original Gate or cancels it. Reset only after worker join.
struct DwellDecision {
    std::mutex mutex;
    std::condition_variable changed;
    bool settled=false,allow=false;
    void settle(bool accepted){
        {
            std::lock_guard<std::mutex> lock(mutex);
            allow=accepted;
            settled=true;
        }
        changed.notify_one();
    }
    bool accepted(){
        std::unique_lock<std::mutex> lock(mutex);
        return changed.wait_for(lock,std::chrono::milliseconds(MI_EDGE_GAP_MS),
                                [this]{return settled;}) && allow;
    }
} dwell;
bool preparing(){return ctl.worker && work.early && !dwell.settled;}
void rejectGesture(int reason){
    if(!ctl.worker || !work.side)return;
    if(!work.cancellation)work.cancellation=reason;
    if(preparing())dwell.settle(false);
}
// The HID worker may need to wake a receiver. Check the original gesture
// on the window thread after preflight, before either ChangeHost write.
int confirm(void *context) {
    auto &op=*static_cast<Operation*>(context);
    if(op.early && !dwell.accepted())return 0;
    DWORD_PTR approved=0;
    return SendMessageTimeoutW(op.receiver,confirmGesture,0,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,160,&approved) && approved;
}
unsigned __stdcall dispatch(void *context){
    auto &op=*static_cast<Operation*>(context);
    try {
        const auto &r=op.route;
        int action=op.probe?MI_HANDOFF_PROBE:
            (r.keyboard==MI_K380?MI_HANDOFF_SEND_WITH_FALLBACK:MI_HANDOFF_SEND);
        op.result=mi_handoff_route_guarded(r.ml,r.kl,r.mt,r.kt,r.mouse,r.keyboard,action,
                                        op.source?&op.source:nullptr,op.side?confirm:nullptr,&op);
    } catch(...) {}
    // A fast failure (e.g. an absent mouse) must not interrupt an ordinary
    // click, or consume the cooldown for a gesture that was never completed.
    if(op.early && op.result.code!=MI_HANDOFF_CANCELLED && !dwell.accepted())
        op.result={MI_HANDOFF_CANCELLED,0,0};
    PostMessageW(op.receiver,completed,0,0);
    return 0;
}
void run(bool probe,MIDeskRoute route,HANDLE source=nullptr,HMONITOR monitor=nullptr,int side=Off,
         Gate gesture={}) {
    if(!ctl.receiver || ctl.recording || ctl.worker || (!probe && !ctl.options.enabled))return;
    ctl.gate={};ctl.chord={};ctl.feedback={};ctl.releaseBy=0;timer();
    if(route.slot<0) {
        status(mi_desk_self()<0 ? L"请先在「设备与同步」载入配置" :
               mi_desk_role()==MI_DESK_HOST && !mi_desk_member(1) ? L"请先让另一台电脑加入同步" :
               L"请检查设置来源和屏幕排列");
        if(!probe)ClipHud_Handoff(ctl.status,TRUE);
        return;
    }
    POINT point;
    if(!monitor && GetCursorPos(&point))monitor=MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST);
    dwell.settled=false;
    work={ctl.receiver,route,probe,source,{MI_HANDOFF_FAILED,0,0},monitor,side,ctl.screen,0,
          gesture.began!=0,gesture};
    mi_desk_k380_watch(nullptr);
    ctl.worker=reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,dispatch,&work,0,nullptr));
    if(!ctl.worker){
        watchKeyboard();status(L"无法启动设备检测");
        if(!probe)ClipHud_HandoffAt(ctl.status,TRUE,monitor);
        return;
    }
    if(work.early)timer(true);
    // An unrelated pointer at the edge should leave the last manual check intact.
    if(!source)status(probe?L"正在检测键鼠…":L"正在检查通道…");
}

void finish() {
    if(!ctl.worker)return;
    WaitForSingleObject(ctl.worker,INFINITE);
    const auto &result=work.result;
    const int code=result.code;
    CloseHandle(ctl.worker);ctl.worker=nullptr;
    if(work.early)timer();
    watchKeyboard();
    if(work.source && (code==MI_HANDOFF_OTHER_MOUSE || code==MI_HANDOFF_CANCELLED)){
        int reason=code==MI_HANDOFF_OTHER_MOUSE?MI_EDGE_POINTER:work.cancellation;
        explain(reason?reason:MI_EDGE_CANCELLED,work.monitor);
        return;
    }
    ctl.cooldown=GetTickCount64()+MI_EDGE_COOLDOWN_MS;
    const auto &o=work.route;
    const int location=code==MI_HANDOFF_MOUSE_ONLY ? mi_desk_k380_location(o.slot) : 0;
    char text[192]={};
    WCHAR message[96]={};
    mi_handoff_text(text,sizeof(text),result,o,!work.probe,location);
    MultiByteToWideChar(CP_UTF8,0,text,-1,message,96);
    status(message);
    if(work.probe){ctl.tested=o;ctl.probed=true;}
    if(!work.probe)ClipHud_HandoffAt(message,mi_handoff_warn(code,location),work.monitor);
}
bool available(ULONGLONG now) {
    return ctl.options.enabled && !ctl.recording && !ctl.worker && now>=ctl.cooldown &&
           IsWindowEnabled(ctl.target);
}
void latch(ULONGLONG now,Binding key,MIDeskRoute route,HMONITOR monitor=nullptr,int side=Off) {
    if(key.mouse() && !monitor && !GetCursorPos(&ctl.pressAt))return;
    ctl.gate={};ctl.chord={};ctl.pending=key;ctl.waitScreen=monitor;
    ctl.pendingRoute=route;ctl.waitSide=side;
    ctl.releaseBy=now+MI_EDGE_RELEASE_MS;
    timer();
}
void directPress(UINT key) {
    const auto &o=ctl.options;
    auto now=GetTickCount64();
    if(!available(now) || !o.direct || ctl.releaseBy || mainButton() ||
       otherButton(key) || key!=o.directKey.key)return;
    if(o.directKey.mouse() && (!ctl.rawMouse || modifiers()!=o.directKey.mods))return;
    if(!o.directKey.mouse() && !ctl.registered)return;
    latch(now,o.directKey,mi_desk_route(0,0,0));
}

int blockReason(HMONITOR at,const RECT &r,int side,POINT point) {
    int reason=Hub_HandoffBlock(at,&r,point);
    if(reason)return reason;
    EdgeCheck check{r,side,false,!!mi_desk_layout(),point};
    return EnumDisplayMonitors(nullptr,nullptr,otherScreen,reinterpret_cast<LPARAM>(&check)) &&
           !check.neighbor ? MI_EDGE_CLEAR : MI_EDGE_SEAM;
}
bool eligible(HMONITOR at,const RECT &r,int side,POINT point) {
    return !blockReason(at,r,side,point);
}
bool gestureHeld(const Options &o,bool chord) {
    if(mainButton())return false;
    if(chord)return o.chordKey.held();
    // Chords take precedence over automatic dwell, including on release.
    return !modifiers() && !otherButton() && !(o.chordEdge && down(o.chordKey.key))
           && !(o.direct && down(o.directKey.key));
}
void advanceDwell(ULONGLONG now);
void edges(HMONITOR at,RECT r,POINT p,ULONGLONG now,int busyReason=0) {
    if(preparing()){advanceDwell(now);return;}
    const auto &o=ctl.options;
    if(!EqualRect(&r,&ctl.screen)){ctl.gate={};ctl.chord={};ctl.feedback={};ctl.screen=r;}
    const bool mapped=mi_desk_layout()!=0;
    for(int side=Left;side<=Bottom;side++){
        bool automatic=o.edge && (mapped || side==o.edge);
        bool chord=o.chordEdge && (mapped || side==o.chordEdge);
        if(!automatic && !chord)continue;
        auto &normal=ctl.gate[side-1],&held=ctl.chord[side-1];
        auto &report=ctl.feedback[side-1];
        auto d=EdgePosition::at(side,r,p);
        MIDeskRoute route={};route.slot=-1;
        int reason=MI_EDGE_CLEAR;
        bool useChord=false;
        if(!d.distance && (normal.armed || held.armed || report.armed)){
            useChord=chord && gestureHeld(o,true);
            const bool click=mainButton() || (!useChord && otherButton());
            const int area=click?MI_EDGE_QUIET:blockReason(at,r,side,p);
            const bool pointer=ctl.motionSource && now-ctl.movedAt<=ULONGLONG(o.delay()+250);
            reason=mi_edge_reason(area,d.corner<MI_EDGE_CORNER_SIZE,busyReason,automatic,useChord,
                                  !gestureHeld(o,false),false,pointer);
            if(!reason){
                route=mi_desk_route(side,p.x,p.y);
                if(route.slot<0)reason=MI_EDGE_NO_TARGET;
                else if(!normal.armed && !held.armed)reason=MI_EDGE_REARM;
            }
        }
        if(!busyReason){
            if(chord && held.sample(at,d.distance,d.corner,reason || !useChord,now,MI_EDGE_HELD_MS,route)){
                ctl.feedback={};
                latch(now,o.chordKey,route,at,side);
                return;
            }
            if(automatic && normal.sample(at,d.distance,d.corner,reason || useChord,now,o.delay(),route)){
                run(false,route,ctl.motionSource,at,side);
                return;
            }
            if(automatic && normal.preparing(o.delay())){
                run(false,route,ctl.motionSource,at,side,normal);
                return;
            }
        }
        // Win32's RECT is half open; distance 1 is still inside the screen.
        if(report.touching && d.distance>0 && mainButton())reason=MI_EDGE_QUIET;
        int notice=mi_edge_feedback(&report,now,d.distance==1?2:d.distance,reason,
                                    automatic?o.delay():MI_EDGE_HELD_MS);
        if(notice){explain(notice,at);return;}
    }
}
// Remember abandoned gestures even when a Bluetooth wake-up lasts long
// enough for the pointer to return. Check the route again just before I/O.
int cancellationReason(bool final,EdgePosition *position=nullptr) {
    if(work.cancellation)return work.cancellation;
    if(!ctl.worker || !work.side || !ctl.options.enabled || ctl.recording || !IsWindowEnabled(ctl.target))return MI_EDGE_CANCELLED;
    if(mainButton() || otherButton())return MI_EDGE_QUIET;
    if(modifiers() || (work.early && !gestureHeld(ctl.options,false)))return MI_EDGE_MODIFIERS;
    if(!ctl.motionSource || ctl.motionSource!=work.source)return MI_EDGE_POINTER;
    POINT p;
    if(!GetCursorPos(&p) || !PtInRect(&work.frame,p))return MI_EDGE_CANCELLED;
    auto d=EdgePosition::at(work.side,work.frame,p);
    if(position)*position=d;
    if(d.distance!=0)return MI_EDGE_CANCELLED;
    if(d.corner<MI_EDGE_CORNER_SIZE)return MI_EDGE_CORNER;
    if(!final)return MI_EDGE_CLEAR;
    if(int reason=blockReason(work.monitor,work.frame,work.side,p))return reason;
    return sameRoute(work.route,mi_desk_route(work.side,p.x,p.y))?MI_EDGE_CLEAR:MI_EDGE_CHANGED;
}
void advanceDwell(ULONGLONG now) {
    auto &gate=work.gesture;
    const int delay=ctl.options.delay();
    EdgePosition d{};
    int reason=cancellationReason(true,&d);
    if(!reason && (now<gate.previous || now-gate.previous>MI_EDGE_GAP_MS))reason=MI_EDGE_CANCELLED;
    if(!reason && now-ctl.movedAt>ULONGLONG(delay+250))reason=MI_EDGE_POINTER;
    if(reason){
        if(reason==MI_EDGE_CANCELLED && now>=gate.began && now-gate.began<ULONGLONG(delay))
            reason=now-gate.began<65?MI_EDGE_QUIET:MI_EDGE_SHORT;
        rejectGesture(reason);
        return;
    }
    // The current monitor, edge, corner, source and live route just passed
    // cancellationReason. Only this continuation can release early I/O.
    if(gate.sample(work.monitor,d.distance,d.corner,false,now,delay,work.route))
        dwell.settle(true);
}
bool stillPending(){
    auto &key=ctl.pending;
    if(mainButton() || otherButton(key.key) || (modifiers()&~key.mods))return false;
    // A response can arrive between pressing a key and releasing it. Never
    // send the previous channels if that route has since changed.
    POINT p;
    if(ctl.waitScreen){
        if(!ctl.motionSource || !GetCursorPos(&p) || !PtInRect(&ctl.screen,p))return false;
        auto d=EdgePosition::at(ctl.waitSide,ctl.screen,p);
        if(d.distance!=0 || d.corner<MI_EDGE_CORNER_SIZE || !eligible(ctl.waitScreen,ctl.screen,ctl.waitSide,p))return false;
        return sameRoute(ctl.pendingRoute,mi_desk_route(ctl.waitSide,p.x,p.y));
    }
    if(!sameRoute(ctl.pendingRoute,mi_desk_route(0,0,0)))return false;
    if(!key.mouse() || key.tilt())return true;
    return GetCursorPos(&p) && abs(p.x-ctl.pressAt.x)<=10 && abs(p.y-ctl.pressAt.y)<=10;
}
void sample() {
    auto now=GetTickCount64();
    if(preparing()){advanceDwell(now);return;}
    if(!available(now)){
        if(ctl.worker && work.side)work.cancellation=cancellationReason(false);
        ctl.gate={};ctl.chord={};
        if(ctl.releaseBy){ctl.releaseBy=0;timer();}
        if(ctl.options.enabled && !ctl.recording && (ctl.worker || now<ctl.cooldown)){
            POINT p;MONITORINFO info={};info.cbSize=sizeof(info);
            auto at=GetCursorPos(&p)?MonitorFromPoint(p,MONITOR_DEFAULTTONULL):nullptr;
            if(at && GetMonitorInfoW(at,&info))edges(at,info.rcMonitor,p,now,ctl.worker?MI_EDGE_BUSY:MI_EDGE_COOLDOWN);
        }
        return;
    }
    if(ctl.releaseBy){
        if(now>=ctl.releaseBy || !stillPending()){
            if(ctl.waitScreen){
                POINT p;
                if(!mainButton() && GetCursorPos(&p) && Hub_HandoffBlock(ctl.waitScreen,&ctl.screen,p)!=MI_EDGE_QUIET){
                    bool changed=PtInRect(&ctl.screen,p) && !sameRoute(ctl.pendingRoute,mi_desk_route(ctl.waitSide,p.x,p.y));
                    explain(changed?MI_EDGE_CHANGED:MI_EDGE_RELEASE,ctl.waitScreen);
                }
            }
            ctl.releaseBy=0;timer();return;
        }
        if(!modifiers() && !otherButton() && !down(ctl.pending.key))
            run(false,ctl.pendingRoute,ctl.waitScreen?ctl.motionSource:nullptr,ctl.waitScreen,ctl.waitSide);
        return;
    }
    if(!ctl.options.edge && !ctl.options.chordEdge)return;
    POINT p;
    HMONITOR at=GetCursorPos(&p)?MonitorFromPoint(p,MONITOR_DEFAULTTONULL):nullptr;
    MONITORINFO info={};info.cbSize=sizeof(info);
    if(!at || !GetMonitorInfoW(at,&info)){ctl.gate={};ctl.chord={};return;}
    edges(at,info.rcMonitor,p,now);
}

// While edge gestures are enabled keep only the latest moving device and
// time. No pointer history, raw keyboard input or foreground event filtering.
void mouseMoved(HANDLE device,ULONGLONG now) {
    if(device!=ctl.motionSource){
        rejectGesture(MI_EDGE_POINTER);
        // A different pointer must not inherit another device's dwell or
        // pending chord. A direct shortcut is independent of pointer motion.
        HMONITOR active=ctl.releaseBy?ctl.waitScreen:nullptr;
        for(auto &g:ctl.gate)if(g.began){active=g.monitor;g={};}
        for(auto &g:ctl.chord)if(g.began){active=g.monitor;g={};}
        if(ctl.releaseBy && ctl.waitScreen){ctl.releaseBy=0;timer();}
        if(active){
            ctl.feedback={};
            POINT p;
            if(!mainButton() && GetCursorPos(&p) && Hub_HandoffBlock(active,&ctl.screen,p)!=MI_EDGE_QUIET)
                explain(MI_EDGE_POINTER,active);
        }
        ctl.motionSource=device;
    }
    ctl.movedAt=now;
}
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
                   data.header.dwType==RIM_TYPEMOUSE) {
                    const auto &mouse=data.data.mouse;
                    const auto &o=ctl.options;
                    if(mouse.usButtonFlags&(RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_RIGHT_BUTTON_DOWN|
                       RI_MOUSE_MIDDLE_BUTTON_DOWN|RI_MOUSE_BUTTON_4_DOWN|RI_MOUSE_BUTTON_5_DOWN))
                        rejectGesture(MI_EDGE_QUIET);
                    if((o.edge || o.chordEdge) && (mouse.lLastX || mouse.lLastY || (mouse.usFlags&MOUSE_MOVE_ABSOLUTE)))
                        mouseMoved(data.header.hDevice,GetTickCount64());
                    if(o.direct && o.directKey.mouse() && mouse.usButtonFlags)
                        mousePress(mouse.usButtonFlags,SHORT(mouse.usButtonData));
                }
            }
            break;
        case WM_TIMER: if(w==tick)sample();return 0;
        case confirmGesture:
            if(preparing())return FALSE;
            work.cancellation=cancellationReason(true);
            return work.cancellation==MI_EDGE_CLEAR;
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
    ctl.motionSource=nullptr;ctl.movedAt=0;
}
bool bind(const Options &o) {
    unbind();
    if(!o.enabled || (!o.direct && !o.edge && !o.chordEdge))return true;
    if(!ctl.receiver)return false;
    if(o.edge || o.chordEdge || (o.direct && o.directKey.mouse())){
        RAWINPUTDEVICE raw{1,2,RIDEV_INPUTSINK,ctl.receiver};
        ctl.rawMouse=!!RegisterRawInputDevices(&raw,1,sizeof(raw));
        if(!ctl.rawMouse)return false;
    }
    if(!o.direct || o.directKey.mouse())return true;
    ctl.registered=!!RegisterHotKey(ctl.receiver,shortcut,o.directKey.mods|MOD_NOREPEAT,o.directKey.key);
    return ctl.registered;
}
bool configure(HWND owner,const Options &next,bool background=false) {
    if(!next.valid() || ctl.recording)return false;
    if(ctl.worker){status(L"请待检测完成后再更改");return false;}
    if(next.conflict()){
        if(background){status(L"同步按键冲突，已保留本机设置");return false;}
        bind(ctl.options);
        MessageBoxW(owner,L"触边按键和直接快捷键相同，请给其中一种换个按键。",L"键鼠切换",MB_OK|MB_ICONINFORMATION);
        return false;
    }
    if(!bind(next)){
        bind(ctl.options);
        if(background){status(L"同步快捷键已占用，已保留本机设置");return false;}
        MessageBoxW(owner,next.directKey.mouse()?L"无法启用鼠标按键，已保留原设置。":
                    L"这个快捷键已被占用或被系统保留，请换一个组合。",L"键鼠切换",MB_OK|MB_ICONINFORMATION);
        return false;
    }
    Options saved=next;
    if(ctl.spatial){
        saved.edge=ctl.manualEdge;
        saved.chordEdge=ctl.manualChord;
    }
    ULONGLONG raw=saved.packed();
    if(RegSetKeyValueW(HKEY_CURRENT_USER,prefs,value,REG_QWORD,&raw,sizeof(raw))!=ERROR_SUCCESS) {
        bind(ctl.options);
        if(background){status(L"保存同步设置失败");return false;}
        MessageBoxW(owner,L"无法保存键鼠设置。",L"键鼠切换",MB_OK|MB_ICONINFORMATION);
        return false;
    }
    ctl.options=next;ctl.gate={};ctl.chord={};ctl.feedback={};ctl.releaseBy=0;watchKeyboard();
    timer();status(idle);
    return true;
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
        ctl.options.direct=0;
        status(bind(ctl.options)?L"快捷键重复，请重新设置":L"无法识别触边鼠标，请检查设备");
    } else if(!bind(ctl.options)){
        ctl.options.direct=0;status(L"快捷键不可用，请重新设置");
    }
    timer();
    watchKeyboard();
}
void HandoffShutdown() {
    mi_desk_k380_watch(nullptr);
    rejectGesture(MI_EDGE_QUIET);
    unbind();
    if(ctl.worker){
        WaitForSingleObject(ctl.worker,INFINITE);
        CloseHandle(ctl.worker);ctl.worker=nullptr;
    }
    if(ctl.receiver)DestroyWindow(ctl.receiver);
    ctl={};
}
void HandoffResetGesture() {
    rejectGesture(MI_EDGE_CHANGED);
    ctl.gate={};ctl.chord={};ctl.feedback={};ctl.releaseBy=0;ctl.waitScreen=nullptr;
    timer();
}
int HandoffEnabled(){return ctl.options.enabled;}
int HandoffLocal(){
    int n=mi_desk_channel(mi_desk_self(),MI_DESK_MOUSE);
    return n?n:ctl.options.local;
}
int HandoffKeyboardLocal(){
    int n=mi_desk_channel(mi_desk_self(),MI_DESK_KEYBOARD);
    return n?n:ctl.options.keyboardLocal;
}
int HandoffEdge(){return ctl.options.edge;}
int HandoffMouse(){
    int n=mi_desk_model(MI_DESK_MOUSE);
    return n?n:ctl.options.mouse;
}
const WCHAR *HandoffStatus(){
    // A successful check describes this mouse, keyboard and route only.
    if(ctl.probed && !sameRoute(ctl.tested,mi_desk_probe_route())) {
        ctl.probed=false;
        ctl.status[0]=0;
    }
    return *ctl.status?ctl.status:idle;
}
void HandoffProbe(){run(true,mi_desk_probe_route());}
void HandoffConfigure(HWND owner,int enabled,int edge) {
    Options next=ctl.options;
    next.enabled=enabled;next.edge=edge;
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

void HandoffDeskRefresh() {
    ctl.revision=mi_desk_revision();
    HandoffResetGesture();
    if(ctl.target)PostMessageW(ctl.target,ctl.statusMessage,0,0);
}
void HandoffDeskDwell(int index){
    if(index<0 || index>3)return;
    ctl.pendingDwell=-1;
    if(index==ctl.options.dwell)return;
    if(ctl.worker || ctl.recording){ctl.pendingDwell=index;return;}
    Options next=ctl.options;
    next.dwell=index;
    configure(ctl.target,next,true);
}
// Store manual directions independently even while the map is active.
// Only report a remote value as applied after both registration and saving.
static void syncDeviceHandoff(){
    const auto now=GetTickCount64();
    const int edge=ctl.spatial?ctl.manualEdge:ctl.options.edge;
    const int chord=ctl.spatial?ctl.manualChord:ctl.options.chordEdge;
    int target=mi_device_sync(MI_DEVICE_HANDOFF,ctl.options.enabled,"");
    int nextEdge=mi_device_sync(MI_DEVICE_EDGE,edge,"");
    int nextChord=mi_device_sync(MI_DEVICE_CHORD_EDGE,chord,"");
    if(target<0)target=ctl.options.enabled;
    if(nextEdge<0)nextEdge=edge;
    if(nextChord<0)nextChord=chord;
    if(target==ctl.options.enabled && edge==nextEdge && chord==nextChord){ctl.retryDeviceAt=0;return;}
    if(now<ctl.retryDeviceAt)return;
    Options next=ctl.options;
    next.enabled=target;
    if(ctl.spatial){ctl.manualEdge=nextEdge;ctl.manualChord=nextChord;}
    else {next.edge=nextEdge;next.chordEdge=nextChord;}
    if(!configure(ctl.target,next,true)){
        if(ctl.spatial){ctl.manualEdge=edge;ctl.manualChord=chord;}
        ctl.retryDeviceAt=now+3000;
        return;
    }
    ctl.retryDeviceAt=0;
    mi_device_sync(MI_DEVICE_HANDOFF,ctl.options.enabled,"");
    mi_device_sync(MI_DEVICE_EDGE,ctl.spatial?ctl.manualEdge:ctl.options.edge,"");
    mi_device_sync(MI_DEVICE_CHORD_EDGE,ctl.spatial?ctl.manualChord:ctl.options.chordEdge,"");
}
void HandoffDeskTick(){
    if(!ctl.receiver || ctl.recording || ctl.worker)return;
    if(ctl.pendingDwell>=0)HandoffDeskDwell(ctl.pendingDwell);
    if(ctl.revision!=mi_desk_revision())HandoffDeskRefresh();
    const auto &o=ctl.options;
    Options next=o;
    bool mapped=mi_desk_layout()!=0;
    bool transition=mapped!=ctl.spatial;
    if(transition){
        if(mapped){ctl.manualEdge=o.edge;ctl.manualChord=o.chordEdge;}
        else {next.edge=ctl.manualEdge;next.chordEdge=ctl.manualChord;}
        ctl.spatial=mapped;
        HandoffResetGesture();
    }
    MIDeskTriggers state{next.edge,next.chordEdge,o.direct,usage(o.chordKey.key),sharedMods(o.chordKey.mods),
                         usage(o.directKey.key),sharedMods(o.directKey.mods)};
    if(!mi_desk_triggers(&state) && !transition){syncDeviceHandoff();return;}
    next.edge=state.edge;
    next.chordEdge=state.chordEdge;
    next.direct=state.direct;
    bool chord=sharedBinding(state.chordKey,state.chordMods,false,next.chordKey);
    bool direct=sharedBinding(state.directKey,state.directMods,true,next.directKey);
    // A native-only key must not enable a different local shortcut.
    // Turning a gesture off is safe even if its key cannot be represented.
    if(!chord && state.chordEdge)next.chordEdge=mapped?o.chordEdge:state.chordEdge;
    if(!direct && state.direct)next.direct=o.direct;
    if(next.valid() && next.packed()!=o.packed() && configure(ctl.target,next,true)){
        MIDeskTriggers applied{next.edge,next.chordEdge,next.direct,usage(next.chordKey.key),
              sharedMods(next.chordKey.mods),usage(next.directKey.key),sharedMods(next.directKey.mods)};
        mi_desk_ack_triggers(&applied);
    }
    syncDeviceHandoff();
}

void HandoffDeskOpen(HWND owner,int kind){
    if(ctl.recording || ctl.worker){status(L"请等待设备检测完成");return;}
    ctl.recording=true;
    HandoffResetGesture();
    if(kind==0){
        const WCHAR *items[]={L"创建配置 · 以本机设置开始",L"加入并同步 · 先载入对端设置",L"仅本机"};
        int selected=PickBox(owner,L"共享设置含剪贴板开关 · 各端可改",items,3,mi_desk_role()-1);
        if(selected>=0 && selected<3 && !mi_desk_set_role(selected+1)){
            status(L"未保存设置来源，请在「设备与同步」重试");
            ClipHud_Handoff(ctl.status,TRUE);
        }
    }else SettingsDesk(owner,kind);
    ctl.cooldown=GetTickCount64()+350;
    ctl.recording=false;
    HandoffDeskRefresh();
    HandoffDeskTick();
}
void HandoffDeskPrompt(HWND owner){HandoffDeskOpen(owner,0);}
