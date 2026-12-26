#pragma once

#include <windows.h>
#include <cmath>

namespace OrbitMotion {

inline double nowMs() {
    static const double msPerTick=[] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1000.0/double(f.QuadPart);
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart)*msPerTick;
}

inline double framePeriod(DWORD hz) {
    return 1000.0/(hz<30?60:hz>240?240:hz);
}

// UI-thread owned, one outstanding wake per window. No busy wait, change to
// global timer resolution, or worker touching GDI/UI state. Windows without
// a high-resolution waitable timer use the calling window's WM_TIMER path.
class FrameClock {
    PTP_WAIT wait=nullptr;
    HANDLE timer=nullptr;
    HWND target=nullptr;
    UINT message=0;
    WPARAM serial=0;
    bool pending=false;
    bool attempted=false;
    double interval=framePeriod(60),deadline=0;
    HMONITOR screen=nullptr;
    double checkedAt=0;

    static void CALLBACK wake(PTP_CALLBACK_INSTANCE,void *context,PTP_WAIT,TP_WAIT_RESULT) {
        const auto &c=*static_cast<FrameClock *>(context);
        PostMessageW(c.target,c.message,c.serial,0);
    }
public:
    FrameClock()=default;
    FrameClock(const FrameClock &)=delete;
    FrameClock &operator=(const FrameClock &)=delete;
    void configure(HMONITOR monitor) {
        const double now=nowMs();
        if(screen==monitor && checkedAt && now-checkedAt<2000)return;
        screen=monitor;checkedAt=now;
        MONITORINFOEXW info={};info.cbSize=sizeof info;
        DEVMODEW mode={};mode.dmSize=sizeof mode;
        interval=framePeriod(monitor && GetMonitorInfoW(monitor,&info) &&
                  EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)?mode.dmDisplayFrequency:60);
    }
    double periodMs() const {return interval;}
    bool request(HWND hwnd,UINT msg) {
        if(pending)return true;
        if(!hwnd || !IsWindow(hwnd))return false;
        if(!attempted) {
            attempted=true;
            constexpr DWORD highResolution=0x2; // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
            timer=CreateWaitableTimerExW(nullptr,nullptr,highResolution,TIMER_MODIFY_STATE|SYNCHRONIZE);
            if(timer)wait=CreateThreadpoolWait(wake,this,nullptr);
        }
        if(!wait)return false;
        // Advance from the last target time, not the end of painting. Drop
        // missed frames instead of queuing a burst after a blocked UI thread.
        const double now=nowMs();
        if(deadline<=0 || now-deadline>=interval)deadline=now;
        deadline+=interval;
        LARGE_INTEGER due;
        due.QuadPart=-LONGLONG(std::ceil((deadline-now)*10000.0));
        if(!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))return false;
        target=hwnd;message=msg;++serial;pending=true;
        SetThreadpoolWait(wait,timer,nullptr);
        return true;
    }
    bool consume(WPARAM token) {
        if(!pending || token!=serial)return false;
        pending=false;
        return true;
    }
    void stop() {
        deadline=0;
        if(!pending)return;
        SetThreadpoolWait(wait,nullptr,nullptr);
        CancelWaitableTimer(timer);
        WaitForThreadpoolWaitCallbacks(wait,TRUE);
        pending=false;
    }
    void shutdown() {
        stop();
        if(wait){CloseThreadpoolWait(wait);wait=nullptr;}
        if(timer){CloseHandle(timer);timer=nullptr;}
        attempted=false;
    }
};
} // namespace OrbitMotion
