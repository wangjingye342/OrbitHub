#pragma once
#include <windows.h>
#include <windowsx.h>
#include <algorithm>
#include <cwchar>
#include <iterator>
#include <tuple>
#include <set>
#include <string>
#include <vector>
#include "hub_art.h"
#include "ui_theme.h"

// Edge triggers belong to the desktop that contains the pointer. This list
// includes built-in panels and virtual displays, independently of DDC routing.
namespace HubTrigger {
using std::wstring;
using std::vector;
using Keys=std::set<wstring>;
struct Size { int span,depth; const WCHAR *name; };
constexpr Size sizes[]={
    {132,3,L"小 · 132 × 3"}, {240,7,L"标准 · 240 × 7"},
    {360,12,L"大 · 360 × 12"}, {520,18,L"超大 · 520 × 18"}
};
constexpr WCHAR path[]=L"Software\\MonitorInputSwitcher";
constexpr WCHAR sizeKey[]=L"HubTriggerSize",screensKey[]=L"HubTriggerScreens";
constexpr WCHAR handoffScreensKey[]=L"HandoffTriggerScreens";
constexpr int defaultSize=1;

struct Screen {
    HMONITOR monitor=nullptr;
    wstring source,name,info;
    Keys keys;
    RECT bounds={};
    bool selected(const Keys &saved) const {
        for(const auto &k:keys)if(saved.count(k))return true;
        return false;
    }
    void attach(const WCHAR *id,const WCHAR *title) {
        if(!*id)return;
        wstring key=id;
        CharUpperBuffW(key.data(),DWORD(key.size()));
        keys.insert(key);
        if(name.empty())name=title;
    }
};

inline BOOL CALLBACK collect(HMONITOR mon,HDC,RECT*,LPARAM context) {
    MONITORINFOEXW info={};info.cbSize=sizeof info;
    if(!GetMonitorInfoW(mon,&info))return TRUE;
    Screen item;
    item.monitor=mon;
    item.source=info.szDevice;
    const auto &r=info.rcMonitor;
    item.bounds=r;
    item.info=std::to_wstring(r.right-r.left)+L" × "+std::to_wstring(r.bottom-r.top);
    if(info.dwFlags&MONITORINFOF_PRIMARY)item.info+=L" · 主屏";
    reinterpret_cast<vector<Screen>*>(context)->push_back(std::move(item));
    return TRUE;
}
inline vector<Screen> enumerate() {
    vector<Screen> list;
    EnumDisplayMonitors(nullptr,nullptr,collect,reinterpret_cast<LPARAM>(&list));
    // A cloned desktop has one cursor and can map to several output paths.
    // Never persist HMONITOR, a model name or a rearrangeable DISPLAY number.
    for(int attempt=0;attempt<3;attempt++) {
        UINT32 np=0,nm=0;
        if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&np,&nm)!=ERROR_SUCCESS || !np)break;
        vector<DISPLAYCONFIG_PATH_INFO> routes(np);
        vector<DISPLAYCONFIG_MODE_INFO> modes(nm);
        auto status=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&np,routes.data(),&nm,modes.data(),nullptr);
        if(status==ERROR_INSUFFICIENT_BUFFER)continue;
        if(status!=ERROR_SUCCESS)break;
        for(UINT32 i=0;i<np;i++) {
            const auto &r=routes[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME src={};
            src.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof src,r.sourceInfo.adapterId,r.sourceInfo.id};
            DISPLAYCONFIG_TARGET_DEVICE_NAME dst={};
            dst.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof dst,r.targetInfo.adapterId,r.targetInfo.id};
            if(DisplayConfigGetDeviceInfo(&src.header) || DisplayConfigGetDeviceInfo(&dst.header))continue;
            for(auto &s:list)if(!_wcsicmp(s.source.c_str(),src.viewGdiDeviceName))
                s.attach(dst.monitorDevicePath,dst.monitorFriendlyDeviceName);
        }
        break;
    }
    std::sort(list.begin(),list.end(),[](const Screen &a,const Screen &b){return a.source<b.source;});
    int next=0;
    for(auto &s:list) {
        if(s.keys.empty()) {
            DISPLAY_DEVICEW device={};device.cb=sizeof device;
            for(DWORD j=0;EnumDisplayDevicesW(s.source.c_str(),j,&device,EDD_GET_DEVICE_INTERFACE_NAME);j++) {
                if(device.StateFlags&DISPLAY_DEVICE_ACTIVE)s.attach(device.DeviceID,device.DeviceString);
            }
        }
        // Match the system's display numbers even when two models are identical.
        auto last=s.source.find_last_not_of(L"0123456789");
        wstring number=last!=wstring::npos?s.source.substr(last+1):L"";
        if(number.empty())number=std::to_wstring(next+1);
        if(s.name.empty())s.name=L"显示器";
        s.name=number+L" · "+s.name;
        if(s.keys.size()>1)s.info=L"复制 · "+s.info;
        if(s.keys.empty())s.info=L"仅支持全部屏幕";
        next++;
    }
    return list;
}

// The first row means all, including future displays. A manual set stays
// explicit even when it currently covers every connected screen.
struct Draft {
    bool screens;
    int size;
    Keys selected;
    vector<Screen> rows;
    int focus=-1,hot=-1,pressed=-1;
    bool dark=true,accepted=false,all=true,handoff=false;
    const WCHAR *caption()const{return handoff?L"键鼠触边屏幕":screens?L"触发屏幕":L"触发区域";}
    static constexpr int width=372,top=72,step=42;
    Draft(bool chooseScreens,int index,const Keys &saved,const vector<Screen> &live)
        :screens(chooseScreens),size(index),selected(saved),rows(live) {
        if(!screens)return;
        all=selected.empty();
        Keys missing=saved;
        for(const auto &s:rows)for(const auto &key:s.keys)missing.erase(key);
        if(!missing.empty())rows.push_back({nullptr,L"",L"未连接的屏幕",
            std::to_wstring(missing.size())+L" 块 · 保留选择",std::move(missing)});
    }
    int count() const {return screens?1+int(rows.size()):int(std::size(sizes));}
    int height() const {return top+count()*step+68;}
    bool checked(int i) const {
        return !screens?i==size:i?rows[i-1].selected(selected):all;
    }
    bool enabled(int i) const {
        if(screens && i==count()+1)return all || !selected.empty();
        return i>=0 && i<count()+2 && (!screens || !i || i>=count() || !rows[i-1].keys.empty());
    }
    void toggle(int i) {
        if(i>=count() || !enabled(i))return;
        if(!screens){size=i;return;}
        // Unchecking the last display must not silently enable every display.
        all=i==0;
        if(all){selected.clear();return;}
        const auto &s=rows[i-1];
        if(s.selected(selected))for(const auto &k:s.keys)selected.erase(k);
        else selected.insert(s.keys.begin(),s.keys.end());
    }
    Gdiplus::RectF box(int i) const {
        if(i<count())return {20,float(top+i*step),width-40,step};
        return {i==count()?width-182.f:width-98.f,height()-49.f,78,31};
    }
    int hit(float x,float y) const {
        for(int i=0;i<count()+2;i++)if(enabled(i)&&box(i).Contains(x,y))return i;
        return -1;
    }
    void move(int direction) {
        int n=count()+2;
        if(focus<0)focus=direction<0?0:n-1;
        do {focus=(focus+direction+n)%n;}while(!enabled(focus));
    }
    void paint(Gdiplus::Graphics &g,float scale) const {
        using namespace Gdiplus;
        using Glass::rgb;
        auto ink=rgb(dark?OrbitPalette::mainText:0x1d2026),sub=Glass::muted(dark),accent=Glass::accent(dark);
        g.Clear(rgb(dark?OrbitPalette::panel:0xf4f5f8));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.ScaleTransform(scale,scale);
        Font title(L"Microsoft YaHei UI",16,FontStyleBold,UnitPixel);
        Font text(L"Microsoft YaHei UI",13,FontStyleRegular,UnitPixel);
        Font hint(L"Microsoft YaHei UI",12,FontStyleRegular,UnitPixel);
        auto label=[&](const WCHAR *s,Font &f,RectF r,Color tint,StringAlignment align=StringAlignmentNear){
            StringFormat fmt;
            fmt.SetFormatFlags(StringFormatFlagsNoWrap);
            fmt.SetAlignment(align);fmt.SetLineAlignment(StringAlignmentCenter);
            fmt.SetTrimming(StringTrimmingEllipsisCharacter);
            SolidBrush brush(tint);
            g.DrawString(s,-1,&f,r,&fmt,&brush);
        };
        label(caption(),title,{21,13,width-42,26},ink);
        const WCHAR *help=handoff?L"可多选。仅影响键鼠触边，快捷键仍可在所有屏幕使用。":
            screens?L"可多选。仅在所选屏幕边缘唤出工具台。":L"沿边缘的长度 × 向内的深度，随屏幕缩放。";
        if(!enabled(count()+1))help=L"请至少选择一块屏幕，或选择「全部屏幕」。";
        label(help,
              hint,{21,39,width-42,22},sub);
        Glass::flat(g,{18,top-2,width-36,float(step*count()+4)},11,rgb(dark?OrbitPalette::card:0xffffff));
        for(int i=0;i<count()+2;i++) {
            const bool over=hot==i;
            auto rect=box(i);
            float cy=rect.Y+rect.Height/2;
            if(i<count())rect.Inflate(-2,-2);
            if(i>count())Glass::flat(g,rect,8,rgb(over?0x1767c8:0x2472d9,enabled(i)?255:64));
            else if(over || i==count())Glass::flat(g,rect,8,rgb(dark?0xffffff:0x0a1020,over?24:14));
            if(focus==i) {
                GraphicsPath ring;Glass::outline(ring,rect,8);
                Pen line(accent,1.5f);g.DrawPath(&line,&ring);
            }
            if(i>=count()) {
                label(i==count()?L"取消":L"完成",text,rect,i==count()?ink:enabled(i)?rgb(0xffffff):sub,StringAlignmentCenter);
                continue;
            }
            bool on=checked(i);
            Color tone=on?accent:sub;
            if(screens) {
                HubArt::monitor(g,39,cy,tone);
                label(i?rows[i-1].name.c_str():L"全部屏幕",text,{56,cy-15,132,30},enabled(i)?ink:sub);
                label(i?rows[i-1].info.c_str():L"含新接入的屏幕",hint,{188,cy-15,121,30},sub,StringAlignmentFar);
            } else {
                label(sizes[i].name,text,{34,cy-15,140,30},ink);
                Glass::flat(g,{179,cy-1,122,2},1,rgb(dark?0xffffff:0x000000,26));
                const float w=sizes[i].span*122.f/sizes[3].span,h=2+sizes[i].depth*.33f;
                Glass::flat(g,{240-w*.5f,cy-h*.5f,w,h},h*.5f,tone);
            }
            if(on)HubArt::icon(g,HubArt::Symbol::Check,width-40,cy,accent,1.25f);
        }
    }
};

inline LRESULT CALLBACK procedure(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(h,GWLP_USERDATA,LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto d=reinterpret_cast<Draft*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(!d)return DefWindowProcW(h,msg,wp,lp);
    auto invoke=[&](int id){
        if(!d->enabled(id))return;
        if(id==d->count()+1) {d->accepted=true;DestroyWindow(h);}
        else if(id==d->count())DestroyWindow(h);
        else {d->toggle(id);InvalidateRect(h,nullptr,FALSE);}
    };
    RECT client={};GetClientRect(h,&client);
    float scale=float(client.right)/Draft::width;
    switch(msg) {
    case WM_ERASEBKGND:return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps={};HDC dc=BeginPaint(h,&ps);
        if(client.right && client.bottom) {
            using namespace Gdiplus;
            Bitmap buffer(client.right,client.bottom,PixelFormat32bppPARGB);
            { Graphics g(&buffer);d->paint(g,scale); }
            Graphics dest(dc);dest.DrawImage(&buffer,0,0,client.right,client.bottom);
        }
        EndPaint(h,&ps);return 0;
    }
    case WM_NCHITTEST: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(h,&p);
        return p.y<60*scale?HTCAPTION:HTCLIENT;
    }
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP: {
        int id=d->hit(GET_X_LPARAM(lp)/scale,GET_Y_LPARAM(lp)/scale);
        if(msg==WM_MOUSEMOVE) {
            if(id!=d->hot) {
                d->hot=id;
                TRACKMOUSEEVENT e={sizeof e,TME_LEAVE,h,0};TrackMouseEvent(&e);
                InvalidateRect(h,nullptr,FALSE);
            }
            if(id>=0)SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32649)));
        } else if(msg==WM_LBUTTONDOWN) {
            d->pressed=id;d->focus=-1;
            if(id>=0)SetCapture(h);
            InvalidateRect(h,nullptr,FALSE);
        } else {
            int down=d->pressed;d->pressed=-1;
            if(GetCapture()==h)ReleaseCapture();
            if(id==down)invoke(id);
        }
        return 0;
    }
    case WM_MOUSELEAVE:d->hot=-1;InvalidateRect(h,nullptr,FALSE);return 0;
    case WM_CAPTURECHANGED:d->pressed=-1;return 0;
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE)DestroyWindow(h);
        else if(wp==VK_TAB || wp==VK_UP || wp==VK_DOWN || wp==VK_LEFT || wp==VK_RIGHT) {
            d->move(wp==VK_LEFT || wp==VK_UP || (wp==VK_TAB && GetKeyState(VK_SHIFT)<0)?-1:1);
            InvalidateRect(h,nullptr,FALSE);
        } else if((wp==VK_SPACE || wp==VK_RETURN) && !(lp&(1L<<30)))
            invoke(d->focus<0?d->count()+1:d->focus);
        return 0;
    case WM_DISPLAYCHANGE: // An old row must never apply to a newly connected output.
    case WM_CLOSE:DestroyWindow(h);return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}

inline bool show(HWND owner,Draft &draft) {
    if(!IsWindow(owner))return false;
    WNDCLASSW wc={};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=procedure;
    wc.lpszClassName=L"OrbitHubTriggerPicker";wc.style=CS_DROPSHADOW;
    wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
    MONITORINFO mi={};mi.cbSize=sizeof mi;
    if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi))return false;
    RECT parent={};GetWindowRect(owner,&parent);
    const auto &r=mi.rcWork;
    const auto dpi=GetDpiForWindow(owner);
    float desired=Glass::compactUltrawide(mi.rcMonitor,dpi)?1.08f:(dpi?dpi/96.f:1.f);
    const float scale=std::min({desired,(r.right-r.left-12)/float(draft.width),(r.bottom-r.top-12)/float(draft.height())});
    if(scale<=0)return false;
    int w=int(draft.width*scale+.5f),height=int(draft.height()*scale+.5f);
    auto x=std::clamp((parent.left+parent.right-w)/2,r.left,r.right-w);
    auto y=std::clamp((parent.top+parent.bottom-height)/2,r.top,r.bottom-height);
    UiTheme th={};UiGetTheme(&th);draft.dark=th.dark!=FALSE;
    HWND h=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,draft.caption(),
                           WS_POPUP,x,y,w,height,owner,nullptr,wc.hInstance,&draft);
    if(!h)return false;
    // Use the same corner treatment as the layout editor.
    HMODULE dwm=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(dwm) {
        using Attr=HRESULT(WINAPI*)(HWND,DWORD,LPCVOID,DWORD);
        auto attr=reinterpret_cast<Attr>(reinterpret_cast<void*>(GetProcAddress(dwm,"DwmSetWindowAttribute")));
        DWORD rounded=2,dark=draft.dark;
        if(attr){attr(h,33,&rounded,sizeof rounded);attr(h,20,&dark,sizeof dark);}
        FreeLibrary(dwm);
    }
    bool restore=IsWindowEnabled(owner)!=FALSE;
    if(restore)EnableWindow(owner,FALSE);
    ShowWindow(h,SW_SHOW);SetForegroundWindow(h);SetFocus(h);
    MSG m={};
    while(IsWindow(h)) {
        auto received=GetMessageW(&m,nullptr,0,0);
        if(received<=0) {
            if(!received)PostQuitMessage(int(m.wParam));
            if(IsWindow(h))DestroyWindow(h);
            break;
        }
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    if(restore && IsWindow(owner)) {EnableWindow(owner,TRUE);SetForegroundWindow(owner);}
    return draft.accepted;
}

class Preferences {
    using Scan=vector<Screen>(*)();
    Scan scan;
    bool handoff;
    const WCHAR *screenSetting()const{return handoff?handoffScreensKey:screensKey;}
    int index=defaultSize;
    Keys saved;
    vector<Screen> displays;
    wstring summary;
    bool dirty=true;
    ULONGLONG scannedAt=0;
    void update() {
        if(!dirty)return;
        displays=scan();dirty=false;scannedAt=GetTickCount64();
    }
    bool commit(HWND owner,Draft &d) {
        if(!show(owner,d))return false;
        if(d.screens?d.selected==saved:d.size==index)return false;
        if(persist(d))return true;
        MessageBoxW(owner,L"无法保存触发设置，请重试。",L"工具台",MB_ICONINFORMATION);
        return false;
    }
public:
    explicit Preferences(Scan reader=enumerate,bool forHandoff=false):scan(reader),handoff(forHandoff){}
    void load() {
        DWORD v=0,bytes=sizeof v;
        index=RegGetValueW(HKEY_CURRENT_USER,path,sizeKey,RRF_RT_REG_DWORD,nullptr,&v,&bytes)==ERROR_SUCCESS &&
              v<std::size(sizes)?int(v):defaultSize;
        saved.clear();
        vector<WCHAR> data(16384);
        bytes=DWORD(data.size()*sizeof(WCHAR));
        if(RegGetValueW(HKEY_CURRENT_USER,path,screenSetting(),RRF_RT_REG_MULTI_SZ,nullptr,data.data(),&bytes)==ERROR_SUCCESS) {
            auto end=data.begin()+bytes/sizeof(WCHAR);
            for(auto p=data.begin();p<end && *p;) {
                auto q=std::find(p,end,L'\0');
                if(q==end)break;
                saved.emplace(p,q);p=q+1;
            }
        }
        invalidate();
    }
    bool persist(const Draft &d) {
        if(!d.enabled(d.count()+1))return false;
        if(!d.screens) {
            if(d.size<0 || size_t(d.size)>=std::size(sizes))return false;
            DWORD v=DWORD(d.size);
            if(RegSetKeyValueW(HKEY_CURRENT_USER,path,sizeKey,REG_DWORD,&v,sizeof v))return false;
            index=d.size;
        } else {
            vector<WCHAR> data;
            for(const auto &id:d.selected) {
                data.insert(data.end(),id.begin(),id.end());data.push_back(0);
            }
            if(data.empty())data.push_back(0);
            data.push_back(0);
            if(data.size()>16384 || RegSetKeyValueW(HKEY_CURRENT_USER,path,screenSetting(),REG_MULTI_SZ,
                  data.data(),DWORD(data.size()*sizeof(WCHAR))))return false;
            saved=d.selected;invalidate();
        }
        return true;
    }
    const Keys& selection()const{return saved;}
    bool applySelection(const Keys &keys){
        return saved==keys || persist(Draft(true,index,keys,{}));
    }
    void invalidate(){dirty=true;}
    bool allowed(HMONITOR mon) {
        if(!mon)return false;
        if(saved.empty())return true;
        update();
        for(const auto &s:displays)if(s.monitor==mon&&!s.keys.empty())return s.selected(saved);
        // Retry incomplete enumerations after a display-mode transition.
        if(GetTickCount64()-scannedAt>1000)dirty=true;
        return false;
    }
    int span() const {return sizes[index].span;}
    int sizeIndex() const {return index;}
    bool applySize(int n) {
        if(index==n)return true;
        return persist(Draft(false,n,{},{}));
    }
    int depth() const {return sizes[index].depth;}
    const WCHAR *sizeName() const {return sizes[index].name;}
    const WCHAR *screensName() {
        if(saved.empty())return L"全部屏幕";
        update();
        int active=0;Keys missing=saved;
        for(const auto &s:displays)if(s.selected(saved)) {
            ++active;summary=s.name;
            for(const auto &id:s.keys)missing.erase(id);
        }
        if(!active)return L"已选屏幕未连接";
        if(!missing.empty())summary=std::to_wstring(active)+L" 块在线 · "+std::to_wstring(missing.size())+L" 块未连接";
        else if(active>1)summary=L"已选 "+std::to_wstring(active)+L" 块屏幕";
        return summary.c_str();
    }
    bool chooseSize(HWND owner) {
        Draft d(false,index,{},{});return commit(owner,d);
    }
    bool chooseScreens(HWND owner) {
        invalidate();update();
        Draft d(true,index,saved,displays);d.handoff=handoff;return commit(owner,d);
    }
};

// Device profiles use the screen-map order, never DISPLAY1 or an HMONITOR.
// Only the owner translates that mask to its private stable display IDs.
struct DeviceScreens {
    vector<Screen> rows;
    Keys ids;
    std::string context;
    explicit DeviceScreens(vector<Screen> screens={}):rows(std::move(screens)){
        std::sort(rows.begin(),rows.end(),[](auto &a,auto &b){
            auto key=[](const RECT &r){return std::make_tuple(r.left,r.top,r.right,r.bottom);};
            return key(a.bounds)<key(b.bounds);
        });
        if(rows.empty() || rows.size()>16)return;
        wstring identity;
        for(size_t i=0;i<rows.size();++i){
            auto &s=rows[i];
            if(s.keys.empty() || (i && EqualRect(&s.bounds,&rows[i-1].bounds)))return;
            identity+=L"[";
            for(auto &k:s.keys){
                if(k.empty() || !ids.insert(k).second)return;
                identity+=std::to_wstring(k.size())+L":"+k;
            }
            identity+=L"]";
        }
        int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,identity.c_str(),-1,nullptr,0,nullptr,nullptr);
        if(n<=1)return;
        context.resize(n);
        if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,identity.c_str(),-1,context.data(),n,nullptr,nullptr))
            context.clear();
        else context.pop_back();
    }
    int count()const{return context.empty()?0:int(rows.size());}
    int mask(const Keys &selected)const{
        if(!count() || !std::includes(ids.begin(),ids.end(),selected.begin(),selected.end()))return -1;
        int value=0;
        for(int i=0;i<count();++i)if(rows[i].selected(selected))value|=1<<i;
        return value;
    }
    bool apply(Preferences &prefs,int value)const{
        if(!count() || value<0 || unsigned(value)>=(1u<<count()) || mask(prefs.selection())<0)return false;
        Keys next;
        for(int i=0;i<count();++i)if(value&(1<<i))next.insert(rows[i].keys.begin(),rows[i].keys.end());
        return prefs.applySelection(next);
    }
};
} // namespace HubTrigger
