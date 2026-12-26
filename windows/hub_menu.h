#pragma once
#include "hub_art.h"
#include "orbit_mark.h"
#include <windowsx.h>
#include <string>
#include <vector>

// Tool menus retain focus on the toolbar. The tray menu takes focus itself
// because its owner is a hidden notification window.
namespace HubMenu {
using namespace Gdiplus;
using Glass::rgb;
using std::wstring;
enum class Icon { Screen, Gear, Desktop, Layout, Add, Remove, Link, Orbit, Power };
struct Item {
    int command;
    Icon icon;
    wstring name;
    wstring detail;
    bool checked=false;
    bool separate=false;
};
struct Menu {
    static constexpr float margin=8,heading=27,padding=5;
    float width=222;
    wstring title;
    std::vector<Item> items;
    int hot=-1,pressed=-1;
    void add(int command,Icon icon,const wstring &name,const wstring &detail={},
             bool checked=false,bool separate=false) {
        items.push_back({command,icon,name,detail,checked,separate&&!items.empty()});
    }
    RectF row(int i) const {
        float y=heading;
        for(int j=0;j<=i;j++){
            if(items[j].separate)y+=7;
            const float h=items[j].icon==Icon::Screen?31.f:30.f;
            if(j==i)return RectF(padding,y,width-2*padding,h);
            y+=h;
        }
        return {};
    }
    float height() const {return items.empty()?heading:row(int(items.size())-1).GetBottom()+padding;}
    int target(float x,float y) const {
        for(int i=0;i<int(items.size());i++)if(row(i).Contains(x,y))return i;
        return -1;
    }
    void move(int delta) {
        int n=int(items.size());
        if(!n)return;
        hot=hot<0?(delta>0?0:n-1):(hot+delta+n)%n;
    }
    int selected() const {return hot>=0 && hot<int(items.size())?items[hot].command:0;}
    void draw(Graphics &g) const {
        const Color ink=rgb(0xeff1f6),sub=rgb(0xb9c1ce),blue=rgb(0xa5d7ff),mint=rgb(0x74dfb8);
        const auto surface=RectF(0,0,width,height());
        for(int i=6;i>=1;i--) {
            auto r=surface;r.Inflate(float(i),float(i));r.Y+=2;
            Glass::flat(g,r,11.f+i,rgb(0x050810,BYTE(13-i)));
        }
        Glass::flat(g,surface,11,rgb(0x24262c),rgb(0xffffff,32));
        auto text=[&](const wstring &s,RectF box,float size,Color color,bool right=false) {
            Font font(L"Microsoft YaHei UI",size,FontStyleRegular,UnitPixel);
            SolidBrush brush(color);
            StringFormat fmt;
            fmt.SetFormatFlags(StringFormatFlagsNoWrap);
            fmt.SetAlignment(right?StringAlignmentFar:StringAlignmentNear);
            fmt.SetLineAlignment(StringAlignmentCenter);
            fmt.SetTrimming(StringTrimmingEllipsisCharacter);
            g.DrawString(s.c_str(),-1,&font,box,&fmt,&brush);
        };
        text(title,RectF(11,3,width-22,heading-3),11.f,sub);
        for(int i=0;i<int(items.size());i++) {
            const auto &item=items[i];
            const auto r=row(i);
            const float cx=20,cy=r.Y+r.Height*.5f;
            if(item.separate) {
                Pen pen(rgb(0xffffff,26),1);
                g.DrawLine(&pen,12.f,r.Y-3.5f,width-12.f,r.Y-3.5f);
            }
            if(hot==i)Glass::flat(g,r,6,rgb(0xffffff,pressed==i?15:23));
            Color symbol=item.checked?blue:sub;
            using HubArt::Symbol;
            switch(item.icon) {
                case Icon::Orbit:OrbitMark::draw(g,cx,cy,19,symbol);break;
                case Icon::Power: {
                    Pen pen(symbol,1.5f);
                    pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                    g.DrawLine(&pen,cx,cy-6.5f,cx,cy-.5f);
                    g.DrawArc(&pen,cx-6,cy-5,12.f,12.f,-54.f,288.f);
                    break;
                }
                case Icon::Screen:HubArt::monitor(g,cx,cy,symbol);break;
                case Icon::Gear:HubArt::icon(g,Symbol::Gear,cx,cy,symbol,.94f);break;
                case Icon::Desktop:HubArt::icon(g,Symbol::Restore,cx,cy,symbol);break;
                case Icon::Layout:HubArt::icon(g,Symbol::Cycle,cx,cy,symbol);break;
                case Icon::Add:HubArt::icon(g,Symbol::Add,cx,cy,symbol);break;
                case Icon::Remove:HubArt::icon(g,Symbol::Trash,cx,cy,rgb(0xffb6a7));break;
                case Icon::Link:HubArt::icon(g,Symbol::Cycle,cx,cy,symbol);break;
            }
            const float end=item.checked?width-29:width-10;
            const float detail=item.detail.empty()?0.f:std::min(83.f,13.f+float(item.detail.size())*7.4f);
            text(item.name,RectF(34,r.Y,end-34-detail,r.Height),12.5f,ink);
            if(detail)text(item.detail,RectF(end-detail,r.Y,detail,r.Height),11.f,mint,true);
            if(item.checked)HubArt::icon(g,Symbol::Check,width-17,cy,blue,1.05f);
        }
    }
};
struct Placement {
    RECT bounds;
    float scale;
};
inline Placement place(const Menu &menu,const RECT &work,const RECT &anchor,float scale) {
    const float totalW=menu.width+menu.margin*2,totalH=menu.height()+menu.margin*2;
    scale=std::min({scale,(work.right-work.left)/totalW,(work.bottom-work.top)/totalH});
    const LONG w=LONG(std::floor(totalW*scale)),h=LONG(std::floor(totalH*scale));
    const LONG x=std::clamp((anchor.left+anchor.right-w)/2,work.left,work.right-w);
    LONG y=anchor.bottom;
    if(y+h>work.bottom && anchor.top-work.top>work.bottom-anchor.bottom)y=anchor.top-h;
    y=std::clamp(y,work.top,work.bottom-h);
    return {{x,y,x+w,y+h},scale};
}
inline bool present(HWND window,const Placement &at,const Menu &menu) {
    const RECT r=at.bounds;
    const int w=r.right-r.left,h=r.bottom-r.top;
    BITMAPINFO bi={};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;
    bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    void *bits=nullptr;
    HDC screen=GetDC(nullptr);
    HBITMAP raster=CreateDIBSection(screen,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
    bool ok=false;
    if(raster){
        {
            Bitmap canvas(w,h,w*4,PixelFormat32bppPARGB,static_cast<BYTE*>(bits));
            Graphics g(&canvas);
            g.Clear(Color(0,0,0,0));g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            g.ScaleTransform(at.scale,at.scale);
            g.TranslateTransform(menu.margin,menu.margin);
            menu.draw(g);
        }
        HDC dc=CreateCompatibleDC(screen);
        if(dc) {
            auto prev=SelectObject(dc,raster);
            POINT dst={r.left,r.top},src={};SIZE size={w,h};
            BLENDFUNCTION alpha={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            ok=UpdateLayeredWindow(window,screen,&dst,&size,dc,&src,0,&alpha,ULW_ALPHA)!=FALSE;
            SelectObject(dc,prev);DeleteDC(dc);
        }
        DeleteObject(raster);
    }
    ReleaseDC(nullptr,screen);
    return ok;
}
// Like TrackPopupMenu, close on focus loss or capture cancellation. The
// caller dispatches the selection only after capture and the window are gone.
// A tray menu that cannot open reports -1 to request the native fallback.
inline int track(HWND owner,Menu menu,RECT anchor,float scale,bool keyboard,bool tray=false) {
    if(menu.items.empty() || !IsWindow(owner) || (!tray && !IsWindowVisible(owner)))return 0;
    MONITORINFO info={};info.cbSize=sizeof info;
    if(!GetMonitorInfoW(MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST),&info))return tray?-1:0;
    const auto at=place(menu,info.rcWork,anchor,scale);
    HWND w=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|(tray?0:WS_EX_NOACTIVATE),
        L"STATIC",menu.title.c_str(),WS_POPUP|SS_NOTIFY,0,0,1,1,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!w)return tray?-1:0;
    if(keyboard) {
        menu.hot=0;
        for(int i=0;i<int(menu.items.size());i++)if(menu.items[i].checked)menu.hot=i;
    }
    if(!present(w,at,menu)){DestroyWindow(w);return tray?-1:0;}
    HWND host=tray?w:owner;
    ShowWindow(w,tray?SW_SHOW:SW_SHOWNOACTIVATE);
    SetForegroundWindow(host);SetFocus(host);
    SetCapture(w);
    int result=tray && (GetCapture()!=w || GetForegroundWindow()!=host)?-1:0;
    MSG msg={};
    while(IsWindow(w)&&GetCapture()==w&&IsWindowVisible(host)&&GetForegroundWindow()==host) {
        const int code=GetMessageW(&msg,nullptr,0,0);
        if(code<=0){if(!code)PostQuitMessage(int(msg.wParam));break;}
        const int hot=menu.hot,pressed=menu.pressed;
        if(msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN){
            const auto key=msg.wParam;
            if(key==VK_ESCAPE || key==VK_APPS || msg.message==WM_SYSKEYDOWN)break;
            if(key==VK_RETURN || key==VK_SPACE){
                if(msg.lParam&(1L<<30))continue;
                result=menu.selected();break;
            }
            if(key==VK_UP || key==VK_DOWN || key==VK_TAB)
                menu.move(key==VK_UP || (key==VK_TAB && GetKeyState(VK_SHIFT)<0)?-1:1);
            if(key==VK_HOME)menu.hot=0;
            if(key==VK_END)menu.hot=int(menu.items.size())-1;
        } else if(msg.message==WM_MOUSEWHEEL) {
            menu.move(GET_WHEEL_DELTA_WPARAM(msg.wParam)<0?1:-1);
        } else if(msg.message==WM_MOUSEMOVE || msg.message==WM_LBUTTONDOWN || msg.message==WM_LBUTTONUP ||
                  msg.message==WM_RBUTTONDOWN || msg.message==WM_RBUTTONUP) {
            const float x=(msg.pt.x-at.bounds.left)/at.scale-menu.margin;
            const float y=(msg.pt.y-at.bounds.top)/at.scale-menu.margin;
            menu.hot=menu.target(x,y);
            if(msg.message==WM_LBUTTONDOWN || msg.message==WM_RBUTTONDOWN) {
                if(menu.hot<0)break;
                menu.pressed=menu.hot;
            }
            if(msg.message==WM_LBUTTONUP || msg.message==WM_RBUTTONUP) {
                if(menu.pressed==menu.hot && menu.hot>=0){result=menu.selected();break;}
                menu.pressed=-1;
            }
        } else {
            if(msg.message==WM_CANCELMODE || msg.message==WM_HOTKEY)break;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if((hot!=menu.hot || pressed!=menu.pressed) && IsWindow(w) && !present(w,at,menu))break;
    }
    if(GetCapture()==w)ReleaseCapture();
    if(IsWindow(w))DestroyWindow(w);
    return IsWindow(owner)&&(tray || IsWindowVisible(owner))?result:0;
}
} // namespace HubMenu
