#pragma once
// Included by settings.cpp so the small modal uses the same typography,
// theme and DPI as the settings page. Input never leaves this window.
#include "handoff_keys.h"

namespace OrbitHandoff {
namespace {
struct Recorder {
    bool direct=false,dark=false,accepted=false;
    float scale=1;
    Binding binding;
    const WCHAR *warning=nullptr;
    int hover=-1,focus=-1,pressed=-1;
    static constexpr int width=364,height=206;
    RectF button(int i) const {
        return {i==0?14.f:(i==1?194.f:274.f),158, i==0?82.f:72.f,32};
    }
    int hit(LPARAM point) const {
        for(int i=0;i<3;++i)if(button(i).Contains(GET_X_LPARAM(point)/scale,GET_Y_LPARAM(point)/scale))return i;
        return -1;
    }
    void input(UINT key,UINT mods) {
        focus=-1;
        Binding next{modifier(key)?0u:key,mods|modifier(key)};
        warning=nullptr;
        if(next.valid(direct))binding=next;
        else if(next.tilt())warning=L"触边需要能按住的键，请换用中键或侧键";
        else if(key==VK_F12)warning=L"F12 由系统保留，请换一个键";
        else if(modifier(key))warning=L"继续按下组合键中的另一个键";
        else warning=L"请加上 Ctrl、Alt 或 Win，也可单独用功能键";
    }
    void paint(Graphics &g) const {
        using Glass::rgb;
        auto text=rgb(dark?0xf6f9fc:0x1c2c3b), muted=rgb(dark?0xb8c7d3:0x536578);
        auto ink=rgb(dark?0xa3edff:0x075eaa);
        g.Clear(rgb(dark?0x202e3b:0xf1f6fb));
        g.ScaleTransform(scale,scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        FontFamily ff(L"Microsoft YaHei UI");
        Font title(&ff,15,FontStyleBold,UnitPixel),body(&ff,13,FontStyleRegular,UnitPixel);
        Font note(&ff,12,FontStyleRegular,UnitPixel);
        Text2(g,direct?L"切换快捷键":L"触边按键",&title,{18,12,328,26},text,StringAlignmentNear);
        Text2(g,direct?L"按下组合键、功能键，或在这里按鼠标中键、侧键":
                       L"按下要配合触边使用的键，或在这里按鼠标中键、侧键",
              &note,{18,38,328,22},muted,StringAlignmentNear);
        Glass::flat(g,{18,68,328,46},10,rgb(0xffffff,dark?19:245),rgb(dark?0x76c5dc:0x558ac0,105));
        auto label=binding.label();
        Text2(g,label.c_str(),label.size()>25?&body:&title,{24,68,316,46},ink,StringAlignmentCenter);
        const WCHAR *tip=warning?warning:binding.mouse()?L"鼠标原有操作仍会生效":direct?
            L"支持横向拨轮。按 Esc 取消，按 Enter 保存":L"按住该键触边，松开后切换";
        Text2(g,tip,&note,{18,119,328,24},warning?ink:muted,StringAlignmentCenter);
        const WCHAR *actions[]={L"恢复默认",L"取消",L"保存"};
        for(int i=0;i<3;i++){
            auto box=button(i);
            bool hot=i==hover || i==focus;
            if(i==2)Glass::flat(g,box,9,rgb(warning?0x647585:hot?0x0662c7:0x0874db));
            else if(hot || i==1)Glass::flat(g,box,9,rgb(dark?0xffffff:0x143c60,hot?33:17));
            Text2(g,actions[i],&body,box,i==2?rgb(0xffffff):i==0?ink:text,StringAlignmentCenter);
        }
    }
};
void activate(HWND h,Recorder &r,int button) {
    if(button==0) {r.binding=defaultKey(r.direct);r.warning=nullptr;r.focus=-1;}
    if(button==2 && !r.warning)r.accepted=true;
    if(r.accepted || button==1)DestroyWindow(h);
    else InvalidateRect(h,nullptr,FALSE);
}
LRESULT CALLBACK recordProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    if(m==WM_NCCREATE)SetWindowLongPtrW(h,GWLP_USERDATA,
        reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto *r=reinterpret_cast<Recorder*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(!r)return DefWindowProcW(h,m,w,l);
    switch(m){
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps;
            HDC dc=BeginPaint(h,&ps);
            RECT rc;GetClientRect(h,&rc);
            Bitmap bitmap(rc.right,rc.bottom,PixelFormat32bppPARGB);
            {Graphics g(&bitmap);r->paint(g);}
            {Graphics g(dc);g.DrawImage(&bitmap,0,0);}
            EndPaint(h,&ps);
            return 0;
        }
        case WM_MOUSEMOVE:{
            int i=r->hit(l);
            if(i!=r->hover){
                r->hover=i;
                TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,h,0};TrackMouseEvent(&t);
                InvalidateRect(h,nullptr,FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:r->hover=-1;InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_LBUTTONDOWN:r->pressed=r->hit(l);SetCapture(h);return 0;
        case WM_LBUTTONUP:{
            int pressed=r->pressed;ReleaseCapture();r->pressed=-1;
            if(pressed>=0 && pressed==r->hit(l))activate(h,*r,pressed);
            return 0;
        }
        case WM_KEYDOWN:case WM_SYSKEYDOWN:{
            if(l&(1LL<<30))return 0;
            auto mods=modifiers();
            if(w==VK_ESCAPE || (w==VK_F4 && (mods&MOD_ALT))){DestroyWindow(h);return 0;}
            if(w==VK_TAB && !(mods&~MOD_SHIFT)){
                r->focus=(r->focus+(mods?2:1)+3)%3;InvalidateRect(h,nullptr,FALSE);return 0;
            }
            if(w==VK_RETURN && !mods){activate(h,*r,r->focus<0?2:r->focus);return 0;}
            r->input(UINT(w),mods);
            InvalidateRect(h,nullptr,FALSE);return 0;
        }
        case WM_XBUTTONDOWN:case WM_MBUTTONDOWN:case WM_MOUSEHWHEEL:{
            UINT key=m==WM_MOUSEHWHEEL?(GET_WHEEL_DELTA_WPARAM(w)<0?tiltLeft:tiltRight):
                     m==WM_MBUTTONDOWN?VK_MBUTTON:GET_XBUTTON_WPARAM(w)==XBUTTON1?VK_XBUTTON1:VK_XBUTTON2;
            r->input(key,modifiers());InvalidateRect(h,nullptr,FALSE);return TRUE;
        }
        case WM_SYSKEYUP:case WM_SYSCHAR:case WM_CHAR:case WM_XBUTTONUP:return TRUE;
        case WM_CLOSE:DestroyWindow(h);return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
}
bool recordBinding(HWND owner,bool direct,Binding &binding) {
    if(!IsWindow(owner) || !IsWindowEnabled(owner))return false;
    Recorder r;
    r.binding=binding;r.direct=direct;r.dark=g_set.th.dark;r.scale=g_set.scale;
    WNDCLASSW wc={};
    wc.lpfnWndProc=recordProc;wc.hInstance=GetModuleHandleW(nullptr);
    wc.style=CS_DROPSHADOW;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    wc.lpszClassName=L"OrbitHubKeyRecorder";
    RegisterClassW(&wc);
    RECT panel;
    if(!GetWindowRect(owner,&panel))return false;
    int width=int(r.width*r.scale+.5f),height=int(r.height*r.scale+.5f);
    int x=(panel.left+panel.right-width)/2,y=(panel.top+panel.bottom-height)/2;
    MONITORINFO mi={};mi.cbSize=sizeof(mi);
    if(GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi)){
        x=std::max<LONG>(mi.rcWork.left,std::min<LONG>(x,mi.rcWork.right-width));
        y=std::max<LONG>(mi.rcWork.top,std::min<LONG>(y,mi.rcWork.bottom-height));
    }
    HWND dialog=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,direct?L"切换快捷键":L"触边按键",
        WS_POPUP,x,y,width,height,owner,nullptr,wc.hInstance,&r);
    if(!dialog)return false;
    if(HMODULE dw=LoadLibraryW(L"dwmapi.dll")){
        auto set=(PFN_DwmSet2)GetProcAddress(dw,"DwmSetWindowAttribute");
        DWORD corner=2;
        if(set)set(dialog,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
        FreeLibrary(dw);
    }
    EnableWindow(owner,FALSE);
    ShowWindow(dialog,SW_SHOW);SetForegroundWindow(dialog);SetFocus(dialog);
    MSG msg;
    while(IsWindow(dialog)) {
        int result=GetMessageW(&msg,nullptr,0,0);
        if(result<=0){if(!result)PostQuitMessage(int(msg.wParam));break;}
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    if(IsWindow(dialog))DestroyWindow(dialog);
    if(!IsWindow(owner))return false;
    EnableWindow(owner,TRUE);SetActiveWindow(owner);
    if(r.accepted)binding=r.binding;
    return r.accepted;
}
}
