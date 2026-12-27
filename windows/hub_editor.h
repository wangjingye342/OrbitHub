#pragma once
#include <windows.h>
#include <windowsx.h>
#include <algorithm>
#include <vector>
#include <cwchar>
#include "glass.h"
#include "ui_theme.h"
#include "hub_modules.h"

// A modal draft. The live dashboard and saved preferences change together,
// only after the user accepts. Rows retain their stable ID while reordering.
namespace HubEditor {
using namespace Gdiplus;
using Glass::rgb;
constexpr int W=492, rowHeight=52, listY=152;
constexpr int bottom=listY+rowHeight*MI_HUB_LAST, H=bottom+100;
constexpr wchar_t editorClass[]=L"OrbitHubLayoutEditor";
enum Action { None, Defaults, Cancel, Accept, SizeBase=10, EnableBase=20, UpBase=30, DownBase=40 };
struct Control { int id; RectF bounds; };
using HubModules::moduleNames;

struct Draft {
    uint32_t order;
    int shelf;
    int inputs=4;
    bool dark, accepted=false;
    int hover=None, pressed=None, focus=None;
    double desktop=1920;
    int rows[MI_HUB_LAST]{};
    std::vector<Control> controls;

    Draft(uint32_t saved,int span,bool night):order(mi_hub_clean(saved)),shelf(span),dark(night) {
        if (shelf<1 || shelf>3) shelf=2;
        layout();
    }
    void layout() {
        controls.clear();
        const int count=mi_hub_count(order);
        for(int i=0;i<count;++i)rows[i]=mi_hub_id(order,i);
        int at=count;
        for(int id=1;id<=MI_HUB_LAST;++id)
            if(mi_hub_index(order,id)<0)rows[at++]=id;
        for(int i=0;i<MI_HUB_LAST;++i) {
            int id=rows[i];
            float y=listY+rowHeight*i;
            if(id==MI_HUB_SHELF && i<count) {
                for(int u=1;u<=3;++u)controls.push_back({SizeBase+u, RectF(150.f+43*(u-1),y+12,43,28)});
            }
            if(i<count && i>0)controls.push_back({UpBase+id, RectF(306,y+8,35,36)});
            if(i+1<count)controls.push_back({DownBase+id, RectF(342,y+8,35,36)});
            controls.push_back({EnableBase+id, RectF(398,y+6,61,40)});
        }
        controls.push_back({Defaults,RectF(18,H-52,90,34)});
        controls.push_back({Cancel,RectF(W-192,H-52,78,34)});
        controls.push_back({Accept,RectF(W-104,H-52,82,34)});
    }
    int hit(PointF p) const {
        for(auto c:controls)if(c.bounds.Contains(p))return c.id;
        return None;
    }
    void tab(bool reverse) {
        int n=(int)controls.size(),i=0;
        for(;i<n;++i)if(controls[i].id==focus)break;
        focus=controls[i==n?(reverse?n-1:0):(i+n+(reverse?-1:1))%n].id;
    }
    void edit(int id) {
        if(id==Defaults){order=MI_HUB_DEFAULT_ORDER;shelf=2;}
        else if(id>SizeBase && id<=SizeBase+3)shelf=id-SizeBase;
        else if(id>DownBase)order=mi_hub_move(order,id-DownBase,1);
        else if(id>UpBase)order=mi_hub_move(order,id-UpBase,-1);
        else if(id>EnableBase)order=mi_hub_toggle(order,id-EnableBase);
        layout();
        if(focus>UpBase && std::none_of(controls.begin(),controls.end(),
                [this](Control c){return c.id==focus;}))focus=EnableBase+focus%10;
    }

    void paint(Graphics &g,float scale) const {
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        auto bg=rgb(dark?OrbitPalette::panel:0xf4f5f8);
        auto ink=rgb(dark?OrbitPalette::mainText:0x1d2026);
        auto faint=Glass::muted(dark);
        auto secondary=rgb(dark?0x63666f:0xc0c3ca);
        auto accent=Glass::accent(dark);
        auto card=rgb(dark?OrbitPalette::card:0xffffff);
        auto highlight=rgb(dark?0xffffff:0x0a1020,19);
        g.Clear(bg);
        g.ScaleTransform(scale,scale);
        FontFamily ui(L"Microsoft YaHei UI");
        FontFamily latin(L"Segoe UI");
        auto family=ui.IsAvailable()?&ui:&latin;
        Font title(family,18,FontStyleBold,UnitPixel),body(family,13,FontStyleRegular,UnitPixel);
        Font hint(family,12,FontStyleRegular,UnitPixel),small(family,11,FontStyleRegular,UnitPixel);
        auto text=[&](const wchar_t *s,Font &font,RectF box,Color tint,StringAlignment align=StringAlignmentCenter){
            SolidBrush brush(tint);
            StringFormat format;
            format.SetAlignment(align);
            format.SetLineAlignment(StringAlignmentCenter);
            format.SetFormatFlags(StringFormatFlagsNoWrap);
            format.SetTrimming(StringTrimmingEllipsisCharacter);
            g.DrawString(s,-1,&font,box,&format,&brush);
        };
        auto stroke=[&](RectF r,float radius,Color color) {
            GraphicsPath path;
            Glass::outline(path,r,radius);
            Pen outline(color,1.4f);
            g.DrawPath(&outline,&path);
        };
        auto l=mi_hub_layout_for_inputs(order,shelf,desktop,inputs);
        text(L"模块布局",title,RectF(21,7,155,42),ink,StringAlignmentNear);
        wchar_t summary[48];
        swprintf(summary,48,L"%d 个模块",l.count);
        text(summary,hint,RectF(184,8,W-206,42),faint,StringAlignmentFar);

        // Show the whole order at once, including the cells outside the live viewport.
        Glass::flat(g,RectF(22,55,W-44,63),14,rgb(0x101115));
        int slots=std::max(int(MI_HUB_MIN_UNITS),l.units);
        const float fit=(W-62.f)/float(std::max(l.contentWidth,l.width-MI_HUB_FIXED_WIDTH));
        int cells=l.count+slots-l.units;
        for(int i=0;i<cells;++i) {
            int id=mi_hub_id(l.order,i);
            float x=31+float(mi_hub_x(l,i,0)-MI_HUB_LEADING)*fit;
            float span=float(mi_hub_width(l,i))*fit;
            auto r=RectF(x+2,65,span-4,43);
            bool active=id && ((hover>EnableBase && hover%10==id) || (hover>SizeBase && hover<=SizeBase+3 && id==MI_HUB_SHELF));
            Glass::flat(g,r,8,rgb(active?0x243951:id?0x292b31:0x1b1c20),
                        active?rgb(0x78bdff):rgb(0xffffff,18));
            if(id) {
                const bool compact=r.Width<38 || id==MI_HUB_VOICE;
                HubModules::sectionIcon(g,id,r.X+r.Width/2-8,compact?r.Y+r.Height/2-8:69,active?rgb(0xb0d9ff):rgb(0x8ebffa),
                                        rgb(active?0x243951:0x292b31));
                if(!compact)text(moduleNames[id],slots>6?small:hint,RectF(r.X,86,r.Width,20),rgb(0xf1f3f7));
            } else text(L"＋",body,r,rgb(0x999eac));
        }
        if(l.maxScroll>0)
            swprintf(summary,48,L"滚轮或横滑可浏览其余模块");
        else swprintf(summary,48,L"更改顺序和宽度时，上方会实时预览");
        text(summary,hint,RectF(22,118,W-44,34),faint,StringAlignmentNear);
        Glass::flat(g,RectF(22,listY,W-44,rowHeight*MI_HUB_LAST),13,card,rgb(0x101014,12));
        Pen sep(rgb(dark?0xffffff:0x16171a,19),1.f);
        for(int i=0;i<MI_HUB_LAST;++i) {
            float y=listY+rowHeight*i;
            int id=rows[i];
            bool enabled=i<l.count;
            if(i)g.DrawLine(&sep,38.f,y,W-38.f,y);
            HubModules::sectionIcon(g,id,38,y+18,enabled?accent:faint,card);
            text(moduleNames[id],body,RectF(66,y,82,rowHeight),enabled?ink:faint,StringAlignmentNear);
            if(id==MI_HUB_SHELF && enabled) {
                Glass::track(g,RectF(148,y+10,133,32),dark);
                for(int j=1;j<=3;++j) {
                    RectF r(150.f+43*(j-1),y+12,43,28);
                    if(shelf==j)Glass::slider(g,r,dark);
                    else if(hover==SizeBase+j)Glass::flat(g,r,7,highlight);
                    text(j==1?L"小":j==2?L"中":L"大",hint,r,shelf==j?ink:faint);
                }
            }else{
                text(!enabled?L"未添加":id==MI_HUB_DISPLAY?L"随接口数量调整":id==MI_HUB_CLIPBOARD?L"3 个图标":id==MI_HUB_VOICE?L"1 个图标 · 仅本机":L"",hint,RectF(150,y,129,rowHeight),faint);
            }
            if(enabled)for(int dir=0;dir<2;++dir){
                int command=(dir?DownBase:UpBase)+id;
                bool can=dir?i+1<l.count:i>0;
                float x=323.5f+dir*36,cy=y+26;
                if(can && command==hover)Glass::flat(g,RectF(x-15,cy-14,30,28),7,highlight);
                Pen line(can?(command==hover?accent:faint):secondary,1.6f);
                line.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                line.SetLineJoin(LineJoinRound);
                float dy=dir?2.2f:-2.2f;
                PointF chevron[]={{x-4.5f,cy-dy},{x,cy+dy},{x+4.5f,cy-dy}};
                g.DrawLines(&line,chevron,3);
            }
            bool hot=hover==EnableBase+id;
            Glass::flat(g,RectF(410,y+15,38,22),11,enabled?rgb(hot?0x4087e1:0x2472d9):secondary);
            SolidBrush thumb(rgb(0xffffff));
            g.FillEllipse(&thumb,enabled?428.f:412.f,y+17,18.f,18.f);
        }
        text(L"隐藏模块会保留文件和同步设置",hint,RectF(22,bottom+4,W-44,32),faint,StringAlignmentNear);
        for(auto c:controls) {
            if(c.id==Accept) {
                Glass::flat(g,c.bounds,9,rgb(hover==Accept?0x4188dd:0x2472d9));
                text(L"完成",body,c.bounds,rgb(0xffffff));
            } else if(c.id==Cancel) {
                Glass::flat(g,c.bounds,9,card,rgb(0x101014,12));
                if(hover==Cancel)Glass::flat(g,c.bounds,9,highlight);
                text(L"取消",body,c.bounds,ink);
            } else if(c.id==Defaults) {
                if(hover==Defaults)Glass::flat(g,c.bounds,8,highlight);
                text(L"恢复默认",body,c.bounds,accent);
            }
            if(focus==c.id) {c.bounds.Inflate(1.f,1.f);stroke(c.bounds,9,accent);}
        }
    }
};

inline float scaleFor(HWND h) {
    RECT rc{};
    GetClientRect(h,&rc);
    return rc.right>0?float(rc.right)/W:1.f;
}
inline LRESULT CALLBACK procedure(HWND h,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_NCCREATE) {
        auto *create=reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto *draft=reinterpret_cast<Draft*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(!draft)return DefWindowProcW(h,message,wp,lp);
    auto invoke=[&](int id) {
        if(id==Accept || id==Cancel) {
            draft->accepted=id==Accept;
            DestroyWindow(h);
        } else if(id) {
            draft->edit(id);
            draft->hover=None;
            InvalidateRect(h,nullptr,FALSE);
        }
    };
    switch(message) {
    case WM_ERASEBKGND:return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(h,&ps);
        RECT r{};GetClientRect(h,&r);
        if(r.right>0 && r.bottom>0) {
            Bitmap image(r.right,r.bottom,PixelFormat32bppPARGB);
            {Graphics g(&image);draft->paint(g,scaleFor(h));}
            Graphics dest(dc);dest.DrawImage(&image,0,0,r.right,r.bottom);
        }
        EndPaint(h,&ps);
        return 0;
    }
    case WM_NCHITTEST: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(h,&p);
        return p.y<48*scaleFor(h)?HTCAPTION:HTCLIENT;
    }
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP: {
        float s=scaleFor(h);
        int id=draft->hit(PointF(GET_X_LPARAM(lp)/s,GET_Y_LPARAM(lp)/s));
        if(message==WM_MOUSEMOVE) {
            if(draft->hover!=id) {
                draft->hover=id;
                TRACKMOUSEEVENT tracking={sizeof tracking,TME_LEAVE,h,0};
                TrackMouseEvent(&tracking);
                InvalidateRect(h,nullptr,FALSE);
            }
            if(id)SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32649)));
        } else if(message==WM_LBUTTONDOWN) {
            draft->focus=None;
            draft->pressed=id;
            if(id)SetCapture(h);
            InvalidateRect(h,nullptr,FALSE);
        } else {
            int pressed=draft->pressed;
            draft->pressed=None;
            if(GetCapture()==h)ReleaseCapture();
            if(id && id==pressed)invoke(id);
        }
        return 0;
    }
    case WM_CAPTURECHANGED:draft->pressed=None;return 0;
    case WM_MOUSELEAVE:draft->hover=None;InvalidateRect(h,nullptr,FALSE);return 0;
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE)invoke(Cancel);
        else if(wp==VK_RETURN || wp==VK_SPACE)invoke(draft->focus?draft->focus:Accept);
        else if(wp==VK_TAB || wp==VK_LEFT || wp==VK_RIGHT || wp==VK_UP || wp==VK_DOWN){
            draft->tab(wp==VK_LEFT || wp==VK_UP || (wp==VK_TAB && (GetKeyState(VK_SHIFT)&0x8000)));
            InvalidateRect(h,nullptr,FALSE);
        }
        return 0;
    case WM_CLOSE:invoke(Cancel);return 0;
    }
    return DefWindowProcW(h,message,wp,lp);
}

inline bool show(HWND owner,uint32_t &order,int &shelfUnits,int inputs=4) {
    if(!IsWindow(owner))return false;
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=procedure;
    wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    wc.lpszClassName=editorClass;
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
    MONITORINFO monitor{};
    monitor.cbSize=sizeof monitor;
    if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&monitor))return false;
    const auto &work=monitor.rcWork;
    int dpi=GetDpiForWindow(owner);
    float desired=Glass::compactUltrawide(monitor.rcMonitor,dpi)?1.08f:(dpi?dpi/96.f:1.f);
    float scale=std::min({desired,(work.right-work.left-12)/float(W),(work.bottom-work.top-12)/float(H)});
    if(scale<=0)return false;
    int w=int(W*scale+.5f),height=int(H*scale+.5f);
    UiTheme theme{};UiGetTheme(&theme);
    Draft draft(order,shelfUnits,theme.dark!=FALSE);
    draft.desktop=(work.right-work.left)/desired;
    draft.inputs=inputs;
    HWND h=CreateWindowExW(WS_EX_TOOLWINDOW,editorClass,L"模块布局",
                          WS_POPUP,(work.left+work.right-w)/2,(work.top+work.bottom-height)/2,
                          w,height,owner,nullptr,wc.hInstance,&draft);
    if(!h)return false;
    // Borderless dialog with OS shadow and Windows 11 rounded corners.
    HMODULE dwm=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(dwm) {
        using SetAttr=HRESULT(WINAPI*)(HWND,DWORD,LPCVOID,DWORD);
        auto attr=reinterpret_cast<SetAttr>(reinterpret_cast<void*>(GetProcAddress(dwm,"DwmSetWindowAttribute")));
        DWORD rounded=2,dark=draft.dark;
        if(attr){attr(h,33,&rounded,sizeof rounded);attr(h,20,&dark,sizeof dark);}
        FreeLibrary(dwm);
    }
    bool restore=IsWindowEnabled(owner)!=FALSE;
    if(restore)EnableWindow(owner,FALSE);
    ShowWindow(h,SW_SHOW);SetForegroundWindow(h);SetFocus(h);
    MSG msg{};
    while(IsWindow(h)) {
        auto received=GetMessageW(&msg,nullptr,0,0);
        if(received<=0){
            if(received==0)PostQuitMessage((int)msg.wParam);
            if(IsWindow(h))DestroyWindow(h);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if(restore && IsWindow(owner)) {
        EnableWindow(owner,TRUE);
        SetForegroundWindow(owner);
    }
    if(draft.accepted){order=draft.order;shelfUnits=draft.shelf;}
    return draft.accepted;
}
} // namespace HubEditor
