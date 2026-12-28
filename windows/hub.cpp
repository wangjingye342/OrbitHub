// Non-persistent desktop panel. File transfers use their own store and never
// take ownership of the user's clipboard or touch the current display layout.
#define _WIN32_WINNT 0x0A00
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <ole2.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>
#include "hub.h"
#include "handoff.h"
#include "cliphud.h"
#include "../shared/desk.h"
#include "../shared/handoff_feedback.h"
#include "motion_clock.h"
#include "glass.h"
#include "clipitems.h"
#include "renamebox.h"
#include "settings.h"
#include "../shared/shelf.h"
#include "../shared/hub_layout.h"
#include "hub_icons.h"
#include "hub_art.h"
#include "hub_key_art.h"
#include "hub_menu.h"
#include "orbit_mark.h"
#include "hub_modules.h"
#include "hub_editor.h"
#include "hub_trigger.h"

namespace {
using namespace Glass;
using namespace Gdiplus;
using std::string;
using std::wstring;
using std::vector;
using Clock=ULONGLONG;

constexpr WCHAR registry[]=L"Software\\MonitorInputSwitcher";
constexpr int hotKeyId=0x2F41, pollTimer=1, animationTimer=2;
constexpr UINT frameMessage=WM_APP+0x387;
constexpr float openMs=210.f,closeMs=140.f,interactiveAt=.96f,dockMs=165.f;
constexpr UINT edgePollMs=24,edgeDelayMs=58;
HubTrigger::Preferences trigger;
HubTrigger::Preferences handoffTrigger(HubTrigger::enumerate,true);
OrbitMotion::FrameClock frames;
constexpr float unit=MI_HUB_UNIT, gutter=MI_HUB_LEADING;
constexpr float minWidth=unit*MI_HUB_MIN_UNITS+MI_HUB_FIXED_WIDTH, height=MI_HUB_BAR_HEIGHT, inviteHeight=206, pad=14, hintSpace=34;
constexpr uint32_t defaultOrder=MI_HUB_DEFAULT_ORDER;
constexpr int defaultShelfUnits=2;
constexpr int previews=8, portsPerPage=4;
constexpr float center=height/2, moduleTop=MI_HUB_MARGIN/2.f, moduleHeight=height-2*moduleTop;
constexpr float panelRadius=MI_HUB_BAR_RADIUS;
constexpr float keyHeight=MI_HUB_KEY_HEIGHT, keyTop=center-keyHeight/2;
constexpr float keyGap=MI_HUB_KEY_GAP, keyMargin=MI_HUB_KEY_INSET;
constexpr int pageSize(int count) {return count>portsPerPage?portsPerPage-1:portsPerPage;}

// Split a shared surface, without rounding or adding invisible dead zones.
RectF groupBox(RectF module) {
    return RectF(module.X+keyMargin,keyTop,module.Width-2*keyMargin,keyHeight);
}
RectF rowKey(RectF module,int count,int index) {
    if(index<0 || index>=count || module.IsEmptyArea())return {};
    auto group=groupBox(module);
    const float pitch=(group.Width+keyGap)/count;
    return RectF(group.X+pitch*index,keyTop,pitch-keyGap,keyHeight);
}
enum Edge { Top, TopLeft, TopRight, Left, Right, Bottom, Off };
using namespace HubModules;
using HubArt::Symbol;
enum Mode { Local, Paired, Group };
enum Target { Nothing, Settings, Browse, Empty, Back, Next, Remove, DismissInvite, ShelfReturn,
              Restore, MoreInputs, Layout, Layout2, Layout3, Devices, Storage, ClipLink, VoiceKey, VoiceSettings,
              ShelfHint, DisplayHint, ClipHint, PortBase, ClipBase=PortBase+8, PreviewBase=ClipBase+3, End=PreviewBase+previews };
constexpr bool displayTarget(int id) {
    return id==DisplayHint || id==MoreInputs || (id>=PortBase && id<ClipBase);
}
const WCHAR *const edgeNames[]={L"顶部居中", L"顶部靠左", L"顶部靠右", L"左侧居中", L"右侧居中", L"底部居中", L"关闭边缘触发"};
struct Shortcut { UINT modifiers,key; const WCHAR *name; };
constexpr Shortcut shortcuts[]={
    {MOD_CONTROL|MOD_ALT,VK_SPACE,L"Ctrl + Alt + Space"},
    {MOD_CONTROL|MOD_SHIFT,VK_SPACE,L"Ctrl + Shift + Space"},
    {MOD_CONTROL|MOD_ALT,'H',L"Ctrl + Alt + H"},
    {MOD_CONTROL|MOD_ALT,'D',L"Ctrl + Alt + D"},
    {0,0,L"关闭快捷键"}
};
struct File { string id; wstring name, path; uint64_t size; };
struct Placement {
    RECT area;       // client rect on the desktop, including the soft shadow
    RECT corridor;   // includes any gap between a taskbar edge and the panel
    Edge anchor;
    float originX;
    MIHubLayout layout=mi_hub_layout(defaultOrder,defaultShelfUnits,1920);
    float width() const {return float(layout.width);}
    // Leave a pass-through gap at every edge, including the top. Context
    // hints grow away from the chosen edge without moving the controls.
    bool fromTop() const {return anchor==Top || anchor==TopLeft || anchor==TopRight || anchor==Off;}
    float insetY(float bodyHeight=height) const {
        return pad+(anchor==Bottom && bodyHeight==height?hintSpace:0.f);
    }
    RECT bounds(float bodyHeight) const {
        RECT frame=area;
        LONG pixels=LONG(ceil((bodyHeight+2*pad+(bodyHeight==height?hintSpace:0.f))*scale));
        LONG extra=std::max(0L,frame.bottom-frame.top-pixels);
        if(anchor==Bottom)frame.top+=extra;
        else if(anchor==Left || anchor==Right) {
            frame.top+=extra/2;frame.bottom-=extra-extra/2;
        } else frame.bottom-=extra;
        return frame;
    }
    bool covers(POINT p,float bodyHeight) const {
        RECT frame=bounds(bodyHeight),hit=corridor;
        int inset=int(scale*10);
        const LONG extra=bodyHeight==height?LONG(hintSpace*scale):0;
        if(fromTop())hit.bottom=frame.bottom-inset-extra;
        else if(anchor==Bottom)hit.top=frame.top+inset+extra;
        else {hit.top=frame.top+inset;hit.bottom=frame.bottom-inset-extra;}
        return PtInRect(&hit,p);
    }
    float scale;
};

float panelScale(const MONITORINFO &screen,UINT dpi) {
    float desired=compactUltrawide(screen.rcMonitor,dpi)?1.08f:(dpi?dpi/96.f:1);
    return std::min({desired,(screen.rcWork.right-screen.rcWork.left)/(minWidth+MI_HUB_PITCH+2*pad),
        (screen.rcWork.bottom-screen.rcWork.top)/(inviteHeight+2*pad)});
}
POINT anchor(const RECT &r,Edge edge) {
    LONG cx=r.left+(r.right-r.left)/2, cy=r.top+(r.bottom-r.top)/2;
    if(edge==Left || edge==Right)return {edge==Left?r.left:r.right-1,cy};
    if(edge==TopLeft)cx=r.left+(r.right-r.left)/6;
    if(edge==TopRight)cx=r.right-(r.right-r.left)/6;
    return {cx,edge==Bottom?r.bottom-1:r.top};
}
bool inTrigger(const RECT &r,Edge edge,float scale,POINT p,int span=240,int depth=7) {
    if(edge==Off || scale<=0 || !PtInRect(&r,p))return false;
    const POINT a=anchor(r,edge);
    const bool vertical=edge==Left || edge==Right;
    const LONG half=std::max(1L,LONG(lroundf(span*scale*.5f)));
    const LONG inset=std::max(1L,LONG(lroundf(depth*scale)));
    const LONG lo=vertical?r.top:r.left,hi=vertical?r.bottom:r.right;
    const LONG size=std::min(2*half,hi-lo);
    const LONG from=std::clamp((vertical?a.y:a.x)-half,lo,hi-size);
    const LONG along=vertical?p.y:p.x;
    return along>=from && along<from+size && abs(vertical?p.x-a.x:p.y-a.y)<inset;
}
Placement place(const MONITORINFO &screen,Edge edge,UINT dpi,uint32_t order=defaultOrder,
                int shelfUnits=defaultShelfUnits,int inputs=4,double displayWidth=0) {
    float scale=panelScale(screen,dpi);
    const RECT &r=screen.rcWork;
    POINT a=anchor(screen.rcMonitor,edge);
    if(scale<=0)return {};
    auto layout=mi_hub_layout_sized(order,shelfUnits,(r.right-r.left)/scale,inputs,
        displayWidth>0?displayWidth:mi_hub_display_width(inputs));
    const float width=float(layout.width);
    LONG w=LONG(floor((width+2*pad)*scale)),h=LONG(floor((inviteHeight+2*pad)*scale));
    LONG x=a.x-w/2,y=a.y-h/2;
    LONG inset=LONG(10*scale);
    x=std::clamp(x,r.left,r.right-w); y=std::clamp(y,r.top,r.bottom-h);
    RECT area={x,y,x+w,y+h},bridge={x+inset,y+inset,x+w-inset,y+h-inset};

    switch(edge) {
        case Left: bridge.left=screen.rcMonitor.left;break;
        case Right: bridge.right=screen.rcMonitor.right;break;
        case Bottom: bridge.bottom=screen.rcMonitor.bottom;break;
        default: bridge.top=screen.rcMonitor.top;break;
    }
    float origin=std::clamp((a.x-area.left)/scale-pad,78.f,width-78.f);
    return {area,bridge,edge,origin,layout,scale};
}
UINT monitorDpi(HMONITOR monitor) {
    using DpiProc=HRESULT(WINAPI*)(HMONITOR,int,UINT*,UINT*);
    static HMODULE shcore=LoadLibraryExW(L"shcore.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    static auto dpi=shcore?reinterpret_cast<DpiProc>(GetProcAddress(shcore,"GetDpiForMonitor")):nullptr;
    UINT x=96,y=96;
    return dpi && SUCCEEDED(dpi(monitor,0,&x,&y)) ? x : 96;
}
wstring fromUtf8(const char *text) {
    return text?clipitems::wide(reinterpret_cast<const BYTE *>(text),strlen(text)):wstring();
}
DWORD pref(const WCHAR *name,DWORD limit,DWORD fallback=0) {
    DWORD value=0,n=sizeof value;
    return !RegGetValueW(HKEY_CURRENT_USER,registry,name,RRF_RT_REG_DWORD,NULL,&value,&n)
           && value<=limit?value:fallback;
}
bool save(const WCHAR *name,DWORD value) {
    return !RegSetKeyValueW(HKEY_CURRENT_USER,registry,name,REG_DWORD,&value,sizeof value);
}
string secret(const WCHAR *name) {
    WCHAR text[33]={};DWORD bytes=sizeof text;
    if(RegGetValueW(HKEY_CURRENT_USER,registry,name,RRF_RT_REG_SZ,NULL,text,&bytes))return {};
    return clipitems::utf8(text);
}
bool saveSecret(const WCHAR *name,const string &value) {
    wstring w=fromUtf8(value.c_str());
    return !RegSetKeyValueW(HKEY_CURRENT_USER,registry,name,REG_SZ,w.c_str(),DWORD((w.size()+1)*sizeof(WCHAR)));
}

// A saved pair grant belongs to a single binding. A manually joined group
// has an independent credential and does not require a shared display.
struct Share {
    Mode mode=Local;
    string root,grant,group,peer,pair,ip,active;
    bool link=false;
    void load() {
        PWSTR local=nullptr;
        if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local))) {
            root=clipitems::utf8(wstring(local)+L"\\MonitorInput\\Shelf");
            CoTaskMemFree(local);
        }
        restoreGrant();
    }
    void restoreGrant() {
        mode=Mode(pref(L"ShelfMode",Group));
        grant=secret(L"ShelfBinding");
        group=secret(L"ShelfGroup");
        if(mode==Group && !mi_shelf_valid_key(group.c_str()))mode=Local;
    }
    bool canPair() const {return link && !peer.empty() && !pair.empty();}
    string target() const {
        if(mode==Group)return group;
        if(mode==Paired && canPair() && grant==peer)return pair;
        return {};
    }
    bool persist(Mode next,const string &key) {
        if(!save(L"ShelfMode",Local))return false;
        grant=next==Paired?peer:string();
        group=next==Group?key:string();
        bool ok=saveSecret(L"ShelfGroup",group) && saveSecret(L"ShelfBinding",grant) && save(L"ShelfMode",next);
        mode=ok?next:Local;
        return ok;
    }
};
struct LayoutPrefs {
    uint32_t order=defaultOrder;
    int shelfUnits=defaultShelfUnits;
    void load() {
        order=mi_hub_upgrade_order(pref(L"HubOrder",UINT32_MAX,defaultOrder),pref(L"HubVoiceLayout",1));
        shelfUnits=int(pref(L"HubShelfUnits",3,defaultShelfUnits));
        if(!shelfUnits)shelfUnits=defaultShelfUnits;
    }
    bool persist(const LayoutPrefs &next) {
        if(order!=next.order && !save(L"HubOrder",next.order))return false;
        if(shelfUnits!=next.shelfUnits && !save(L"HubShelfUnits",next.shelfUnits)) {
            if(order!=next.order)save(L"HubOrder",order);
            return false;
        }
        // The exact old default can now mean the user hid the voice key.
        if(order!=next.order && !save(L"HubVoiceLayout",1)){
            save(L"HubOrder",order);
            if(shelfUnits!=next.shelfUnits)save(L"HubShelfUnits",shelfUnits);
            return false;
        }
        *this=next;
        return true;
    }
};
struct Panel {
    HWND hwnd=nullptr,owner=nullptr;
    HubRead read=nullptr; HubAction action=nullptr;
    HMONITOR (*visibleMonitor)()=nullptr;
    ULONG_PTR graphics=0;
    HubSnapshot model={},pressedModel={};
    Placement pos={};
    MONITORINFO desktop={};
    UINT dpi=96;
    float dockProgress=1,fromWidth=0;
    bool recheckTrigger=true;
    LayoutPrefs prefs;
    float scroll=0,scrollTarget=0;
    Clock snapAfter=0;
    Share share;
    vector<File> files;
    std::set<string> selected;
    string pressedId;
    int first=0, wheel=0, inputStart=0, peers=0, hot=Nothing, down=Nothing, focus=Nothing;
    bool quickShelf=false, manualPage=false;
    Edge edge=Top;
    unsigned shortcut=0;
    bool registered=false,ole=false,dropTarget=false,dragging=false,dropping=false;
    bool visible=false,opening=false,hover=false,busy=false,animated=true,lockout=false;
    bool outsideClick=false;
    float progress=0,origin=0;
    bool translucent=true;
    bool framePending=false,autoHide=false;
    double began=0,lastFrame=0;
    float duration=openMs;
    float warmth[End]={},keyLight[3]={},voiceLight=0,keyDepth[End]={};
    float portChange=1.f, fileChange=1.f;
    DWORD previousPort=0;
    int fileDirection=0;
    DWORD clipSequence=0;
    float bodyHeight() const {return inviteUntil?inviteHeight:height;}
    float width() const {return pos.width();}
    Clock inviteUntil=0,entered=0,exited=0,updated=0,toastUntil=0;
    bool leaveExpired(Clock now,bool inside) {
        if(inside || !hover) {exited=0;return false;}
        if(!exited)exited=now;
        return now-exited>=MI_HUB_LEAVE_MS;
    }
    HMONITOR tracked=nullptr;
    POINT press={};
    uint64_t revision=UINT64_MAX;
    wstring status,toast;
    RectF viewport() const {return RectF(gutter,moduleTop,width()-MI_HUB_FIXED_WIDTH,moduleHeight);}
    int placeholders() const {return std::max(0,int(MI_HUB_MIN_UNITS)-pos.layout.units);}
    bool showsClipboard() const {
        return visible && !inviteUntil && module(ClipboardModule).IntersectsWith(viewport());
    }
    bool showClipHint() const {
        const int id=focus?focus:hot;
        return (id==ClipHint || id==ClipLink) && showsClipboard();
    }
    float depth(int id) const {
        return down==id?std::max(animated?.18f:1.f,keyDepth[id]):keyDepth[id];
    }
    float heat(int id) const {return std::min(1.f,warmth[id]);}
    bool hasShelf() const {return mi_hub_index(pos.layout.order,ShelfModule)>=0 || quickShelf;}
    int shelfKind() const {return quickShelf?StorageModule:ShelfModule;}
    RectF module(int kind) const {
        const auto &layout=pos.layout;
        int index=mi_hub_index(layout.order,kind);
        if(index<0)return {};
        RectF r(float(mi_hub_x(layout,index,scroll)),moduleTop,float(mi_hub_width(layout,index)),moduleHeight);
        // At rest the shelf needs room for a complete file/controls segment.
        if(kind==ShelfModule && scroll==scrollTarget && !snapAfter) {
            if(!r.Intersect(viewport()) || r.Width<unit)return {};
            const float whole=floorf(r.Width/unit)*unit;
            if(r.X==gutter)r.X+=r.Width-whole;
            r.Width=whole;
        }
        return r;
    }
    int capacity() const {
        return std::max(2,3*int(lroundf(module(shelfKind()).Width/unit))-1);
    }
    int slots() const {
        const int n=capacity();
        return int(files.size())>n?n-1:n;
    }
    int fileStart() const {
        if(!manualPage && !quickShelf) {
            const auto &layout=pos.layout;
            int index=mi_hub_index(layout.order,ShelfModule);
            if(index>=0) {
                // Preserve the visible file positions when the left side
                // of a multi-unit shelf scrolls out of the viewport.
                auto shelf=module(ShelfModule);
                int hidden=int(lround((shelf.X-mi_hub_x(layout,index,scroll))/unit));
                return std::clamp(3*hidden,0,std::max(0,int(files.size())-slots()));
            }
        }
        return int(files.size())<=capacity()?0:std::min(first,std::max(0,int(files.size())-1));
    }
    bool paged() const {return !dropping && int(files.size())>capacity();}
    int fileIndex(int id) const {return fileStart()+id-PreviewBase;}
    bool tile(int id) const {
        return id>=PreviewBase && id<End && !rect(id).IsEmptyArea();
    }
    const File &file(int id) const {return files[fileIndex(id)];}
    bool canToggle(int id) const {
        return model.ready || model.clipShared || (model.enabled & (1<<(id-ClipBase)));
    }
    bool clipIssue() const {
        if(!model.ready)return true;
        for(auto text:{L"失败",L"无法",L"检查",L"不可用",L"不足",L"不支持",L"上限",L"未开启",L"请更新",L"最多",L"请确认"})
            if(wcsstr(model.clipStatus,text))return true;
        return false;
    }
    RectF rect(int id) const {
        if(inviteUntil)return id==DismissInvite?RectF(width()/2-74,154,148,32):RectF();
        if(id==Settings)return RectF((gutter-keyHeight)/2,keyTop,keyHeight,keyHeight);
        if(id>=Layout && id<Layout+placeholders())
            return RectF(float(mi_hub_x(pos.layout,pos.layout.count+id-Layout,0))+keyMargin,keyTop,unit-2*keyMargin,keyHeight);
        if(id==Devices || (id==Storage && !quickShelf)) {
            auto r=module(id==Devices?DevicesModule:StorageModule);
            if(r.Width)r.Inflate(-9,-3);
            return r;
        }
        if(id==VoiceKey)return rowKey(module(VoiceModule),1,0);
        if(id>=ClipBase && id<PreviewBase)
            return rowKey(module(ClipboardModule),3,id-ClipBase);
        if(displayTarget(id)) {
            auto r=module(DisplayModule);
            if(r.IsEmptyArea())return {};
            if(id==DisplayHint)return !model.count?rowKey(r,1,0):RectF();
            const bool pagedInputs=model.count>portsPerPage;
            if(id==MoreInputs)return pagedInputs?RectF(r.X+keyMargin+3*MI_HUB_PITCH,keyTop,MI_HUB_PITCH,keyHeight):RectF();
            const int index=id-PortBase-inputStart;
            if(index<0 || index>=pageSize(model.count) || index+inputStart>=model.count)return {};
            // Hold the 48-point pitch as adjacent modules move. The display
            // housing clips ports being revealed during a width transition.
            return RectF(r.X+keyMargin+index*MI_HUB_PITCH,keyTop,MI_HUB_PITCH,keyHeight);
        }
        if(id==Browse || id==Empty || id==Back || id==Next || id==Remove ||
           id==ShelfReturn || (id>=PreviewBase && id<End)) {
            auto r=module(shelfKind());
            if(r.IsEmptyArea())return {};
            const float outer=keyMargin*std::max(1.f,roundf(r.Width/unit));
            const float right=r.GetRight()-outer-42;
            const bool aux=quickShelf || (!selected.empty() && !dropping);
            if(id==Browse)return RectF(right,aux?center-24:keyTop,36,aux?23:keyHeight);
            if(id==ShelfReturn && quickShelf)return RectF(right,center+1,36,23);
            if(id==Remove && aux && !quickShelf)return RectF(right,center+1,36,23);
            if(id==Empty && (files.empty() || dropping))return RectF(r.X+14,keyTop,right-r.X-18,keyHeight);
            if(paged()) {
                if(id==Back && fileStart()>0)return RectF(right-53,keyTop,22,keyHeight);
                if(id==Next && fileStart()+slots()<int(files.size()))return RectF(right-29,keyTop,22,keyHeight);
            }
            const int i=id-PreviewBase;
            if(!dropping && i>=0 && i<slots() && fileIndex(id)<int(files.size())) {
                // File positions repeat exactly every unit, including after scrolling.
                return RectF(r.X+outer+3+MI_HUB_PITCH*i,keyTop,42,keyHeight);
            }
        }
        return {};
    }
    bool available(int id) const {
        return id>Nothing && id<End && !rect(id).IsEmptyArea();
    }
    int hit(POINT p,bool hints=false) const {
        if(pos.scale<=0)return Nothing;
        PointF mouse(p.x/pos.scale-pad,p.y/pos.scale-pos.insetY(bodyHeight()));
        if(inviteUntil)return rect(DismissInvite).Contains(mouse)?DismissInvite:Nothing;
        if(rect(Settings).Contains(mouse))return Settings;
        if(viewport().Contains(mouse)) {
            for(int id=Browse;id<End;id++) {
                auto target=rect(id);
                if(!target.Contains(mouse))continue;
                // A sliver of a neighboring group can be visible when a
                // wider input row crosses a narrow viewport. Keep it inert.
                if(target.Intersect(viewport()) && target.Width>=20)return id;
            }
            // Informational hover areas never receive clicks.
            if(hints) {
                if(module(ClipboardModule).Contains(mouse))return ClipHint;
                if(module(DisplayModule).Contains(mouse))return DisplayHint;
                if(module(shelfKind()).Contains(mouse))return ShelfHint;
            }
        }
        return Nothing;
    }
    // Context actions cover the module margins and any empty slots on
    // the last page. Never extend a source's left-click target into them.
    int contextTarget(POINT p) const {
        const int id=hit(p,true);
        if(id || inviteUntil || pos.scale<=0)return id;
        const float x=p.x/pos.scale-pad,y=p.y/pos.scale-pos.insetY(bodyHeight());
        return y>=0 && y<height && viewport().Contains(x,center) &&
               module(DisplayModule).Contains(x,center)?DisplayHint:Nothing;
    }
    void resetFiles() {
        revision=UINT64_MAX;
        files.clear(); selected.clear();
        status.clear(); toast.clear(); first=0;manualPage=false; peers=0; inviteUntil=0;
    }
} ui;

void render();
void dismiss(bool immediate=false);
void refresh(bool draw=true);
void kick();
void notify(const WCHAR *s) {
    ui.toast=s;ui.toastUntil=GetTickCount64()+3400;
    if(ui.visible)render();
}
void configureShelf() {
    auto &s=ui.share;
    if(s.root.empty())return;
    if(s.mode==Paired && (s.grant.empty() || s.peer!=s.grant)) {
        s.mode=Local;
        s.persist(Local,{});
    }
    string key=s.target();
    if(key!=s.active) {
        ui.resetFiles(); s.active=key;
        ui.pressedId.clear();
    }
    mi_shelf_configure(s.root.c_str(),key.c_str(),s.mode==Paired && !key.empty()?s.ip.c_str():"");
    // Using a paired profile never changes the shelf's file-sharing scope.
    const char *trust=s.mode==Group?s.group.c_str():s.canPair()?s.pair.c_str():"";
    WCHAR name[MAX_COMPUTERNAME_LENGTH+1]={};
    DWORD n=DWORD(std::size(name));
    GetComputerNameW(name,&n);
    mi_desk_configure(s.root.c_str(),trust,s.mode==Group?"":s.ip.c_str(),
                      clipitems::utf8(name).c_str(),HandoffMouse(),HandoffLocal(),HandoffKeyboardLocal(),
                      s.peer.c_str());
}
void refreshFiles() {
    uint64_t stamp=mi_shelf_revision();
    if(stamp!=ui.revision) {
        vector<File> files;
        int count=mi_shelf_count();
        for(int i=0;i<count;i++) {
            File f{};
            const char *id=mi_shelf_id(i);
            if(!id)return;
            f.id=id;
            f.name=fromUtf8(mi_shelf_name(i));
            f.path=fromUtf8(mi_shelf_path(i));
            f.size=mi_shelf_size(i);
            if(f.id.empty() || f.name.empty() || f.path.empty())return;
            files.push_back(std::move(f));
        }
        if(stamp!=mi_shelf_revision())return;
        ui.files.swap(files);ui.revision=stamp;
        for(size_t i=0;i<std::min<size_t>(ui.files.size(),previews);i++)HubIcons::prefetch(ui.files[i].name);
        if(ui.first>=int(ui.files.size()))ui.first=ui.files.empty()?0:((int(ui.files.size())-1)/ui.slots())*ui.slots();
        for(auto i=ui.selected.begin();i!=ui.selected.end();) {
            if(std::none_of(ui.files.begin(),ui.files.end(),[&](const File &f){return f.id==*i;}))
                i=ui.selected.erase(i);
            else ++i;
        }
    }
    ui.peers=mi_shelf_peers();
    ui.status=fromUtf8(mi_shelf_status());
}
// A display selection changes dock geometry, never the trigger monitor.
void layoutInputs(float progress) {
    const double target=mi_hub_display_width(ui.model.count);
    const double t=1-progress;
    const double width=target+(ui.fromWidth-target)*t*t*t;
    ui.pos=place(ui.desktop,ui.edge,ui.dpi,ui.prefs.order,ui.prefs.shelfUnits,ui.model.count,width);
    ui.scroll=float(mi_hub_clamp(ui.pos.layout,ui.scroll));
    ui.scrollTarget=float(mi_hub_clamp(ui.pos.layout,ui.scrollTarget));
}
void fitInputs() {
    if(!ui.desktop.cbSize || ui.pos.layout.inputs==ui.model.count)return;
    const auto &l=ui.pos.layout;
    const auto next=place(ui.desktop,ui.edge,ui.dpi,ui.prefs.order,ui.prefs.shelfUnits,ui.model.count);
    const int index=mi_hub_index(l.order,DisplayModule);
    const bool adjust=index>=0 && l.displayWidth!=next.layout.displayWidth;
    ui.fromWidth=float(l.displayWidth);
    const bool tween=adjust && ui.opening && ui.visible && ui.animated && ui.progress>=interactiveAt &&
                     !ui.inviteUntil && !l.maxScroll && !next.layout.maxScroll;
    ui.dockProgress=tween?0.f:1.f;
    if(adjust){ui.hot=ui.focus=Nothing;ui.snapAfter=0;}
    layoutInputs(ui.dockProgress);
    if(tween)kick();
    else if(adjust && ui.opening && ui.pos.layout.maxScroll) {
        ui.scroll=ui.scrollTarget=float(mi_hub_reveal(ui.pos.layout,index,ui.scrollTarget));
    }
}
void refresh(bool draw) {
    HubSnapshot state={};
    const bool showType=ui.showClipHint();
    const DWORD sequence=showType ? GetClipboardSequenceNumber() : 0;
    if(ui.read && ui.read(&state,showType)) {
        ui.clipSequence=sequence;
        ui.updated=GetTickCount64();
        const bool changedDisplay=ui.model.selected!=state.selected || wcscmp(ui.model.key,state.key) ||
                                  ui.model.count!=state.count;
        if(!ui.opening || changedDisplay || ui.model.current!=state.current) {
            ui.inputStart=0;
            const int step=pageSize(state.count);
            for(int i=0;i<state.count;i++)if(state.ports[i].code==state.current)
                ui.inputStart=(i/step)*step;
            ui.previousPort=ui.model.current;
            ui.portChange=ui.opening && ui.animated && !changedDisplay?0.f:1.f;
            if(ui.portChange<1.f)kick();
        }
        ui.model=state;
        fitInputs();
        if(!ui.opening || !ui.animated || !ui.module(VoiceModule).IntersectsWith(ui.viewport()))
            ui.voiceLight=state.voiceEnabled?1.f:0.f;
        else if(ui.voiceLight!=(state.voiceEnabled?1.f:0.f))kick();
        if(!ui.opening || !ui.animated || !ui.showsClipboard())
            for(int i=0;i<3;i++)ui.keyLight[i]=float((state.enabled>>i)&1);
        else for(int i=0;i<3;i++)
            if(ui.keyLight[i]!=float((state.enabled>>i)&1)) {
                kick();break;
            }
    }
    refreshFiles();
    if(draw && ui.visible)render();
}


const Color ink=rgb(0xf2f5fa),sub=rgb(0xc8cfd9),highlight=rgb(0xa5d7ff),mint=rgb(0x74dfb8);
const Color outlineColor=rgb(0xf0f8ff,27),tint=rgb(0x253e54);

float ease(float t) {
    t=std::clamp(t,0.f,1.f);
    return t*t*(3.f-2.f*t);
}
void label(Graphics &g,const WCHAR *text,RectF r,float size,Color c,bool bold=false,
           StringAlignment align=StringAlignmentNear,const WCHAR *font=L"Microsoft YaHei UI") {
    Font f(font,size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
    SolidBrush fill(c);
    StringFormat fmt; fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    fmt.SetAlignment(align);fmt.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(text,-1,&f,r,&fmt,&fill);
}
void hover(Graphics &g,int target,float radius=9) {
    if(ui.warmth[target]>0 && !ui.rect(target).IsEmptyArea())
        flat(g,ui.rect(target),radius,rgb(0xffffff,BYTE(ui.warmth[target]*16)));
}
void fileIcon(Graphics &g,RectF box,Color c) {
    const float scale=box.Height*MI_HUB_ICON_BODY/(MI_HUB_ICON_CANVAS*20.f);
    auto state=g.Save();
    g.TranslateTransform(box.X+box.Width/2-7.5f*scale,box.Y+box.Height/2-10.f*scale);
    g.ScaleTransform(scale,scale);
    GraphicsPath p;
    p.AddLine(2,0,10,0);p.AddLine(10,0,15,5);p.AddLine(15,5,15,18);
    p.AddArc(11,16,4,4,0,90);p.AddArc(0,16,4,4,90,90);p.AddArc(0,0,4,4,180,90);
    p.CloseFigure();SolidBrush paper(c);g.FillPath(&paper,&p);
    PointF fold[]={{10,0},{15,5},{10,5}};
    SolidBrush glint(rgb(0xffffff,148));g.FillPolygon(&glint,fold,3);
    Pen line(rgb(0x16171a,137),1.15f);line.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    g.DrawLine(&line,4,10,11,10);g.DrawLine(&line,4,13,8,13);
    g.Restore(state);
}
wstring sizeLabel(uint64_t size) {
    WCHAR buffer[32];
    if(size>=(1ull<<30))swprintf(buffer,32,L"%.1f GB",size/1073741824.);
    else if(size>=(1ull<<20))swprintf(buffer,32,L"%.1f MB",size/1048576.);
    else if(size>=1024)swprintf(buffer,32,L"%.0f KB",size/1024.);
    else swprintf(buffer,32,L"%llu B",(unsigned long long)size);
    return buffer;
}
void drawFile(Graphics &g,const File &file,int id) {
    RectF r=ui.rect(id);
    const bool selected=ui.selected.count(file.id);
    if(selected)flat(g,r,9,rgb(0x87cafe,40),rgb(0xb5e0ff,136));
    else hover(g,id,9);
    const float cx=r.X+r.Width/2,cy=r.Y+r.Height/2;
    const float lift=ui.animated?2*ui.heat(id)-ui.depth(id):0;
    const float offset=ui.animated?ui.fileDirection*(1-ease(ui.fileChange))*5:0;
    const float side=MI_HUB_ICON_CANVAS-ui.depth(id)*1.25f;
    RectF box(cx+offset-side/2,cy-side/2-lift,side,side);
    if(!HubIcons::draw(g,file.name,box))fileIcon(g,box,sub);
    if(selected) {
        SolidBrush mark(rgb(0xdaeeff));
        g.FillEllipse(&mark,cx+2,cy+3,13.f,13.f);
        HubArt::icon(g,Symbol::Check,cx+8.5f,cy+9.5f,rgb(0x12334d),.8f);
    }
}
void dropZone(Graphics &g,RectF r) {
    const bool active=ui.dropping || ui.hot==Empty;
    const float cx=r.X+r.Width/2,cy=r.Y+r.Height/2;
    flat(g,r,9,active?rgb(0x80caff,34):rgb(0xffffff,11));
    if(active) {
        GraphicsPath path;outline(path,r,9);
        Pen line(rgb(0x9ccdf7,154),1);g.DrawPath(&line,&path);
    }
    const bool small=r.Width<130;
    float x=cx-(small?29:ui.dropping?43:52);
    HubArt::icon(g,Symbol::Import,x,cy-ui.warmth[Empty]*1.5f,active?highlight:rgb(0x9bcfff),1.12f);
    label(g,small?(ui.dropping?L"松开暂存":L"添加文件"):(ui.dropping?L"松开以暂存":L"拖入或添加文件"),
          RectF(x+13,r.Y,small?65:110,r.Height),small?12.f:12.5f,active?ink:sub);
}
void smallButton(Graphics &g,int id,Symbol icon,Color c=sub) {
    RectF r=ui.rect(id);
    if(r.IsEmptyArea())return;
    hover(g,id,7);
    HubArt::icon(g,icon,r.X+r.Width/2,r.Y+r.Height/2,ui.hot==id?ink:c,1.f+.07f*ui.heat(id)-.08f*ui.depth(id));
}
void title(Graphics &g,RectF r,int kind,const WCHAR *text) {
    const float x=r.X+15;
    sectionIcon(g,kind,x,keyTop,sub,rgb(0x313e4d));
    label(g,text,RectF(x+20,keyTop-3,r.Width-44,22),12,sub);
}
void drawShelf(Graphics &g) {
    smallButton(g,Browse,Symbol::Add);
    if(ui.paged()) {
        smallButton(g,Next,Symbol::Next);
        smallButton(g,Back,Symbol::Previous);
    }
    smallButton(g,Remove,Symbol::Trash,rgb(0xffa699));
    smallButton(g,ShelfReturn,Symbol::Return);
    if(ui.files.empty() || ui.dropping)dropZone(g,ui.rect(Empty));
    else for(int id=PreviewBase;id<End;id++)if(ui.tile(id))drawFile(g,ui.file(id),id);
}
void drawStorage(Graphics &g,float left) {
    uint64_t bytes=0;
    for(auto &item:ui.files)bytes+=item.size;
    label(g,sizeLabel(bytes).c_str(),RectF(left,center-6,140,24),15,ink,true,StringAlignmentNear,L"Segoe UI");
    const float trackY=keyTop+keyHeight-3;
    flat(g,RectF(left+1,trackY,138,3),1.5f,rgb(0xffffff,35));
    if(bytes)flat(g,RectF(left+1,trackY,std::clamp(bytes/4294967296.f*138,4.f,138.f),3),1.5f,mint);
}
float inputLight(DWORD code) {
    const float v=ease(ui.portChange);
    return (code==ui.model.current?v:0.f)+(code==ui.previousPort?1.f-v:0.f);
}
// Animate just the artwork. The housing and lamp never move or brighten
// when a neighboring button changes state.
GraphicsState glyphMotion(Graphics &g,int id,RectF r) {
    auto snapshot=g.Save();
    if(ui.animated) {
        const auto pivot=hubkey::glyphCenter(r);
        const float s=1.f+.045f*ui.heat(id)-.085f*ui.depth(id);
        g.TranslateTransform(pivot.X,pivot.Y+.65f*ui.depth(id));
        g.ScaleTransform(s,s);
        g.TranslateTransform(-pivot.X,-pivot.Y);
    }
    return snapshot;
}
bool isPeerInput(DWORD code) {
    return ui.model.online && code && code==ui.model.peer;
}
void drawDisplay(Graphics &g,RectF slot) {
    const auto face=HubArt::housing(g,groupBox(slot));
    if(!ui.model.count) {
        label(g,ui.model.displayCount?L"暂无输入源":L"未连接显示器",
              ui.rect(DisplayHint),12,sub,false,StringAlignmentCenter);
        return;
    }
    const auto mask=g.Save();
    if(ui.dockProgress<1)g.SetClip(groupBox(slot),CombineModeIntersect);
    const int until=std::min(ui.model.count,ui.inputStart+pageSize(ui.model.count));
    for(int i=ui.inputStart;i<until;i++) {
        const int id=PortBase+i;
        const float on=inputLight(ui.model.ports[i].code);
        const RectF key=ui.rect(id);
        const auto transform=glyphMotion(g,id,key);
        const auto color=HubArt::mix(rgb(0xd5dbe4),ink,ui.heat(id));
        hubkey::port(g,key,hubkey::family(ui.model,i),hubkey::badge(ui.model,i),color,face);
        g.Restore(transform);
        HubArt::inputLamp(g,key,on,isPeerInput(ui.model.ports[i].code),highlight,mint);
    }
    auto more=ui.rect(MoreInputs);
    if(!more.IsEmptyArea())
        HubArt::icon(g,until==ui.model.count?Symbol::Return:Symbol::Next,more.X+more.Width/2,
                     center,HubArt::mix(sub,ink,ui.heat(MoreInputs)),1.f+.08f*ui.heat(MoreInputs));
    g.Restore(mask);
}
const WCHAR *const clipNames[]={L"图片",L"文本",L"文件"};
wstring currentClipLabel() {
    for(int i=0;i<3;i++)if(ui.model.clipKind==(1<<i))return clipNames[i];
    return {};
}
void drawVoice(Graphics &g,RectF r) {
    HubArt::housing(g,groupBox(r));
    const RectF key=ui.rect(VoiceKey);
    const auto transform=glyphMotion(g,VoiceKey,key);
    const auto accent=rgb(0x59d8b1);
    const auto tint=HubArt::mix(rgb(0xd5dbe4),accent,float(MI_HUB_CLIP_TINT));
    const auto pt=hubkey::glyphCenter(key);
    HubModules::agentIcon(g,pt.X,pt.Y,HubArt::mix(rgb(0x929eaf),tint,ui.voiceLight),ui.voiceLight);
    g.Restore(transform);
    HubArt::lamp(g,key,ui.voiceLight,accent,MI_HUB_LAMP_WIDTH*.5f*(1+ui.voiceLight));
}
void drawClipboard(Graphics &g,RectF r) {
    const auto face=HubArt::housing(g,groupBox(r));
    constexpr unsigned accents[]={0x91cbff,0xc9b6ff,0xffca86};
    for(int i=0;i<3;i++) {
        const int id=ClipBase+i;
        const float on=ui.keyLight[i];
        const RectF key=ui.rect(id);
        const auto transform=glyphMotion(g,id,key);
        const auto accent=rgb(accents[i]);
        const auto tint=HubArt::mix(rgb(0xd5dbe4),accent,float(MI_HUB_CLIP_TINT));
        const auto color=HubArt::mix(rgb(ui.canToggle(id)?0x929eaf:0x778292),tint,on);
        hubkey::clip(g,key,i,on,color,face);
        g.Restore(transform);
        HubArt::lamp(g,key,on,accent,MI_HUB_LAMP_WIDTH*.5f*(1+on));
    }
    if(ui.clipIssue()) {
        const float x=r.X+r.Width*.5f;
        const auto viewport=ui.viewport();
        if(x<viewport.X+keyMargin || x>viewport.GetRight()-keyMargin)return;
        SolidBrush warning(ui.model.ready?rgb(0xffbe75):sub);
        g.FillEllipse(&warning,x-2,keyTop/2-2,4.f,4.f);
    }
}
void drawOverview(Graphics &g) {
    const auto &layout=ui.pos.layout;
    auto state=g.Save();
    RectF zone=ui.viewport();
    // The warning sits above the module's hit area, in the top margin.
    g.SetClip(RectF(zone.X,0,zone.Width,height),CombineModeIntersect);
    // The leading Orbit cell is always outside the scrolling viewport.
    Pen rule(outlineColor,1);
    for(int i=0;i<layout.count;i++) {
        int kind=mi_hub_id(layout.order,i);
        RectF slot=ui.module(kind);
        if(!slot.IntersectsWith(zone))continue;
        // Adjacent button groups already have their own edges.
        auto keys=[](int id){return id==DisplayModule || id==ClipboardModule || id==VoiceModule;};
        if(i && slot.X>zone.X && !(keys(kind) && keys(mi_hub_id(layout.order,i-1))))
            g.DrawLine(&rule,slot.X,center-17,slot.X,center+17);
        if(kind==ui.shelfKind())drawShelf(g);
        else if(kind==DisplayModule)drawDisplay(g,slot);
        else if(kind==ClipboardModule)drawClipboard(g,slot);
        else if(kind==VoiceModule)drawVoice(g,slot);
        else {
            hover(g,kind==DevicesModule?Devices:Storage,11);
            title(g,slot,kind,moduleNames[kind]);
            if(kind==StorageModule)drawStorage(g,slot.X+15);
            else {
                bool address=ui.model.online && *ui.model.peerAddress;
                const WCHAR *value=address?ui.model.peerAddress:ui.model.online?L"已连接":L"离线";
                label(g,value,RectF(slot.X+14,center-5,125,29),address?14:15,ink,true,StringAlignmentNear,
                      address?L"Segoe UI":L"Microsoft YaHei UI");
                HubArt::icon(g,Symbol::Next,slot.GetRight()-20,center+8,sub);
            }
        }
    }
    for(int i=0;i<ui.placeholders();i++) {
        int target=Layout+i;
        RectF r=ui.rect(target);
        flat(g,r,11,rgb(0xffffff,7));
        GraphicsPath path;outline(path,r,11);
        Pen line(rgb(0x48505a),1);line.SetDashStyle(DashStyleDash);
        g.DrawPath(&line,&path);hover(g,target,11);
        Color c=ui.hot==target?highlight:sub;
        HubArt::icon(g,Symbol::Add,r.X+r.Width/2-33,r.Y+r.Height/2,highlight);
        label(g,moduleNames[0],RectF(r.X+r.Width/2-18,r.Y,80,r.Height),13,c);
    }
    if(ui.focus!=Settings && ui.available(ui.focus)) {
        RectF r=ui.rect(ui.focus);
        if(!r.IsEmptyArea()) {
            const bool key=ui.focus==VoiceKey || (ui.focus>=PortBase && ui.focus<PreviewBase);
            if(key)r.Inflate(.9f,.9f);else r.Inflate(-1,-1);
            GraphicsPath path;outline(path,r,key?HubArt::keyRadius:9.f);
            Pen line(rgb(0x78bdff,176),1.2f);g.DrawPath(&line,&path);
        }
    }
    g.Restore(state);
    if(layout.maxScroll>0) {
        float x=ui.width()/2-70,thumb=140.f*float(zone.Width/layout.contentWidth);
        const float railY=height-moduleTop-1;
        flat(g,RectF(x,railY,140,2),1,rgb(0xffffff,24));
        flat(g,RectF(x+float((140-thumb)*ui.scroll/layout.maxScroll),railY,thumb,2),1,rgb(0xd9edfc,199));
    }
}
wstring headerHint() {
    const int id=ui.focus?ui.focus:ui.hot;
    const bool idle=id==Nothing || id==ShelfHint;
    if(idle && !ui.toast.empty())return ui.toast;
    if(idle && ui.hasShelf() && !ui.status.empty() &&
       ui.status!=L"暂存区已同步" && ui.status!=L"等待其他设备上线" && ui.status!=L"仅本机暂存")
        return ui.status;
    if(ui.tile(id)) {
        auto &file=ui.file(id);
        return file.name+L"   ·   "+sizeLabel(file.size);
    }
    if(id>=PortBase && id<PortBase+ui.model.count) {
        const auto &input=ui.model.ports[id-PortBase];
        wstring name=ui.model.name;
        if(!name.empty())name+=L"  ·  ";
        name+=*input.label?input.label:input.shortName;
        if(input.code==ui.model.local)name+=L"  ·  本机";
        else if(isPeerInput(input.code))name+=L"  ·  对端";
        if(input.code==ui.model.current)name+=L"  ·  当前输入";
        if(ui.model.restore && ui.model.displayCount<=1)name+=L"  ·  右键管理";
        return name;
    }
    if(id>=ClipBase && id<PreviewBase) {
        int i=id-ClipBase;
        if(!ui.canToggle(id))return wstring(clipNames[i])+L"同步  ·  点击设置局域网联动";
        if(ui.model.enabled&(1<<i))return wstring(L"关闭")+clipNames[i]+L"同步"+
            (ui.clipIssue()?wstring(L"  ·  ")+ui.model.clipStatus+L"  ·  右键设置":wstring());
        const WCHAR *info[]={L"同步截图和图片",L"同步文本，可能包含口令和验证码",L"同步文件，超过 50 MB 需确认发送"};
        return info[i];
    }
    switch(id) {
        case ShelfHint: {
            wstring info=std::to_wstring(ui.files.size())+L" 项  ·  "+Hub_Scope();
            if(!ui.share.active.empty())info+=L"  ·  "+std::to_wstring(ui.peers+1)+L" 台在线";
            if(!ui.dropTarget)info+=L"  ·  请点加号添加";
            return info;
        }
        case VoiceKey:return ui.model.voiceEnabled?L"关闭智能体语音播报":L"开启智能体语音播报";
        case ClipLink:case ClipHint: {
            auto type=currentClipLabel();
            if(!type.empty() && *ui.model.clipStatus)type+=L"  ·  ";
            return type+ui.model.clipStatus;
        }
        case DisplayHint:return *ui.model.name?wstring(ui.model.name)+L"  ·  右键管理":L"显示器设置";
        case Restore:return L"恢复本机桌面";
        case MoreInputs:return ui.inputStart+pageSize(ui.model.count)>=ui.model.count?L"返回第一组输入源":L"下一组输入源";
        case Back:case Next:return std::to_wstring(ui.fileStart()+1)+L" – "+
            std::to_wstring(std::min(int(ui.files.size()),ui.fileStart()+ui.slots()))+L"  /  "+std::to_wstring(ui.files.size());
        case Empty:case Browse:return wstring(L"添加文件  ·  ")+Hub_Scope();
        case Remove:return L"移除选中的 "+std::to_wstring(ui.selected.size())+L" 个副本";
        case Storage:return L"查看暂存区";
        case ShelfReturn:return L"返回暂存容量";
        case Devices:return L"设备与同步";
        case Settings:return ui.model.online?L"OrbitHub · 设置 · 对端在线":L"OrbitHub · 设置 · 对端离线";
    }
    if(!ui.selected.empty())return L"已选 "+std::to_wstring(ui.selected.size())+L" 项";
    return {};
}
void drawHeader(Graphics &g) {
    const auto button=ui.rect(Settings);
    const float cx=gutter*.5f;
    Pen divider(rgb(0xffffff,37),1.f);
    g.DrawLine(&divider,gutter-.5f,center-17,gutter-.5f,center+17);
    if(ui.focus==Settings) {
        auto frame=button;
        frame.Inflate(-2,-2);
        GraphicsPath focus;outline(focus,frame,10);
        Pen ring(highlight,1.f);g.DrawPath(&ring,&focus);
    }
    const float size=float(MI_HUB_MARK_SIZE)+(ui.animated?1.15f*ui.heat(Settings)-2.f*ui.depth(Settings):0.f);
    OrbitMark::draw(g,cx,center,size,HubArt::mix(rgb(0xe8eff7),rgb(0xffffff),ui.heat(Settings)));
    if(!ui.model.online || ui.hot==Settings) {
        SolidBrush dot(ui.model.online?mint:rgb(0xa7afbc));
        g.FillEllipse(&dot,cx-2.f,center+17.f,4.f,4.f);
    }
}

// Context only takes space when needed, outside the fixed-height control bar.
// Never let the hint steal a click, a drop target or the focus.
void drawHint(Graphics &g) {
    if(ui.busy || ui.inviteUntil || ui.progress<interactiveAt || ui.dragging || ui.dropping)return;
    auto text=headerHint();
    if(text.empty())return;
    Font face(L"Microsoft YaHei UI",12,FontStyleRegular,UnitPixel);
    RectF bounds;
    g.MeasureString(text.c_str(),-1,&face,PointF(0,0),&bounds);
    float w=std::clamp(ceilf(bounds.Width)+26.f,64.f,ui.width()-32.f);
    RectF box((ui.width()-w)/2,ui.pos.anchor==Bottom?-hintSpace:height+6,w,28);
    flat(g,box,14,rgb(0x1d2733,246),rgb(0xdbeeff,60));
    box.Inflate(-9,0);
    label(g,text.c_str(),box,12,ui.toast.empty()?ink:highlight,false,StringAlignmentCenter);
}
void drawInvite(Graphics &g) {
    label(g,L"邀请其他设备加入暂存区",RectF(20,12,ui.width()-40,36),16,ink,true,StringAlignmentCenter);
    label(g,L"在另一台设备选择「加入共享组」，手动输入以下密钥。",RectF(30,49,ui.width()-60,25),12,sub,false,StringAlignmentCenter);
    auto code=fromUtf8(ui.share.active.c_str());
    for(int i=24;i>=8 && code.size()>=32;i-=8)code.insert(i,L" ");
    label(g,code.c_str(),RectF(30,74,ui.width()-60,42),20,highlight,true,StringAlignmentCenter,L"Consolas");
    SecureZeroMemory(code.data(),code.size()*sizeof(WCHAR));
    label(g,L"持有密钥的同网设备可接收和移除组内文件。请勿公开，60 秒后自动隐藏。",RectF(30,116,ui.width()-60,27),12,sub,false,StringAlignmentCenter);
    flat(g,ui.rect(DismissInvite),10,tint);
    hover(g,DismissInvite);
    label(g,L"隐藏密钥",ui.rect(DismissInvite),13,highlight,true,StringAlignmentCenter);
}

// Keep the entire strip on one surface. A bottom reveal rises, a top
// reveal descends and each side glides in from its own edge. The controls
// arrive with the housing rather than popping in after a blank opening.
RectF silhouette(float p,const Placement &pos,float fullHeight) {
    const float width=pos.width(),scale=1-.08f*(1-p);
    const bool side=pos.anchor==Left || pos.anchor==Right;
    const float x=side?(pos.anchor==Left?0:width):pos.originX;
    const float y=side?fullHeight*.5f:pos.anchor==Bottom?fullHeight:0;
    return RectF(x*(1-scale),y*(1-scale),width*scale,fullHeight*scale);
}
RectF movingBody(float p,const Placement &pos,float fullHeight) {
    auto b=silhouette(p,pos,fullHeight);
    const float travel=11.f*(1-p);
    if(pos.anchor==Bottom)b.Y+=travel;
    else if(pos.anchor==Left)b.X-=travel;
    else if(pos.anchor==Right)b.X+=travel;
    else b.Y-=travel;
    return b;
}
float opacityAt(float progress) {
    const float t=1-progress;
    return 1-t*t;
}
void contour(GraphicsPath &path,RectF r) {
    outline(path,r,std::min({panelRadius,r.Height*.5f,r.Width*.5f}));
}
void textMode(Graphics &g) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeDefault);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
}
void paint(Graphics &g) {
    textMode(g);
    const auto b=movingBody(ui.progress,ui.pos,ui.bodyHeight());
    GraphicsPath body;contour(body,b);
    // A quiet matte surface with a short, soft shadow. No pointer-dependent
    // lighting or refractive rim. Respect the system transparency preference.
    for(int j=7;j>0;j--) {
        RectF shadow=b;shadow.Inflate(j*.85f,j*.7f);shadow.Y+=2.5f;
        GraphicsPath line;outline(line,shadow,panelRadius+j*.7f);
        SolidBrush fill(rgb(0x090f19,BYTE(9-j)));g.FillPath(&fill,&line);
    }
    SolidBrush base(rgb(OrbitPalette::panel,ui.translucent && !ui.inviteUntil?244:255));
    g.FillPath(&base,&body);
    auto state=g.Save();
    if(ui.progress<1) {
        g.TranslateTransform(b.X,b.Y);
        g.ScaleTransform(b.Width/ui.width(),b.Height/ui.bodyHeight());
    }
    if(ui.inviteUntil)drawInvite(g);
    else {drawHeader(g);drawOverview(g);}
    g.Restore(state);
    drawHint(g);
}

// Reuse the selected 32-bit DIB until the physical window size changes.
// Contents are always cleared and repainted, including when the model changes.
struct PanelBuffer {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ previous=nullptr;
    void *bits=nullptr;
    int width=0,height=0;
    void clear() {
        if(previous)SelectObject(dc,previous);
        if(bitmap)DeleteObject(bitmap);
        if(dc)DeleteDC(dc);
        *this={};
    }
    bool prepare(int w,int h) {
        if(w<=0 || h<=0)return false;
        if(dc && width==w && height==h)return true;
        clear();
        BITMAPINFO info={};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        dc=CreateCompatibleDC(nullptr);
        if(dc)bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(bitmap)previous=SelectObject(dc,bitmap);
        if(!previous){clear();return false;}
        width=w;height=h;return true;
    }
} panelBuffer;
void render() {
    if(!ui.visible)return;
    const RECT r=ui.pos.bounds(ui.bodyHeight());
    const int w=r.right-r.left,h=r.bottom-r.top;
    // During an animated resize reuse a buffer wide enough for either end.
    const int bufferWidth=ui.dockProgress<1?
        int(ceil((ui.width()+2*pad+std::max(0.0,std::max(double(ui.fromWidth),mi_hub_display_width(ui.model.count))-ui.pos.layout.displayWidth))*ui.pos.scale)):w;
    if(!panelBuffer.prepare(bufferWidth,h))return;
    {
        Bitmap canvas(w,h,panelBuffer.width*4,PixelFormat32bppPARGB,static_cast<BYTE *>(panelBuffer.bits));
        Graphics g(&canvas);g.Clear(Color(0,0,0,0));
        g.ScaleTransform(ui.pos.scale,ui.pos.scale);g.TranslateTransform(pad,ui.pos.insetY(ui.bodyHeight()));
        paint(g);
    }
    SIZE size={w,h};POINT src={},dest={r.left,r.top};
    BLENDFUNCTION alpha={AC_SRC_OVER,0,BYTE(255*opacityAt(ui.progress)+.5f),AC_SRC_ALPHA};
    UpdateLayeredWindow(ui.hwnd,nullptr,&dest,&size,panelBuffer.dc,&src,0,&alpha,ULW_ALPHA);
}

// OLE copy-only transfer. Incoming paths and native file picker selections
// both go through the shelf store's path, file type and quota checks.
bool stage(const vector<wstring> &paths) {
    if(paths.empty() || paths.size()>clipitems::maxFiles) {
        notify(L"一次可添加 1 到 32 个本地文件");return false;
    }
    if(ui.share.root.empty()) {notify(L"暂存目录不可用");return false;}
    if(paths.size()>size_t(mi_shelf_available())) {
        notify(L"暂存区剩余位置不足，请先移除部分文件");return false;
    }
    size_t count=0;
    for(auto &path:paths) {
        auto raw=clipitems::utf8(path);
        if(!raw.empty() && mi_shelf_add(raw.c_str()))++count;
    }
    ui.first=0;ui.manualPage=false;ui.selected.clear();
    if(count!=paths.size())notify(count?L"部分文件未能添加，请检查文件类型和剩余空间":L"暂时无法添加，请选择已下载的本地普通文件");
    else ui.toast.clear();
    refresh();
    return count!=0;
}
void scrollTo(float target) {
    ui.scrollTarget=float(mi_hub_clamp(ui.pos.layout,target));
    ui.hot=Nothing;
    if(ui.animated)kick();
    else {ui.scroll=ui.scrollTarget;render();}
}
void revealModule(int kind) {
    auto &layout=ui.pos.layout;
    int index=mi_hub_index(layout.order,kind);
    if(index<0)return;
    ui.snapAfter=0;
    float target=float(mi_hub_reveal(layout,index,mi_hub_snap(layout,ui.scrollTarget)));
    if(target!=ui.scrollTarget)scrollTo(target);
}
void drawDrop(bool active) {
    ui.dropping=active;
    if(active) {
        ui.toast.clear();ui.focus=Nothing;
        revealModule(ui.shelfKind());
    }
    render();
}
FORMATETC hdropFormat() {
    return {CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
}
bool extractFiles(IDataObject *obj,vector<wstring> &out) {
    FORMATETC format=hdropFormat();STGMEDIUM medium={};
    if(!obj || FAILED(obj->GetData(&format,&medium)))return false;
    bool ok=false;
    if(medium.tymed==TYMED_HGLOBAL && medium.hGlobal) {
        size_t size=GlobalSize(medium.hGlobal);
        if(auto p=static_cast<const BYTE *>(GlobalLock(medium.hGlobal))) {
            ok=clipitems::dropPaths(p,size,out);
            GlobalUnlock(medium.hGlobal);
        }
    }
    ReleaseStgMedium(&medium);
    if(!ok)out.clear();
    return ok;
}
bool bodyContains(POINT client);
bool insidePanel(POINTL p) {
    POINT client={p.x,p.y};
    return ui.opening && ui.visible && !ui.busy && !ui.inviteUntil && !ui.dragging &&
           ScreenToClient(ui.hwnd,&client) && bodyContains(client);
}
class DropTarget final:public IDropTarget {
    ULONG refs=1;
    bool accepted=false;
    string group;
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void **out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(id!=IID_IUnknown && id!=IID_IDropTarget)return E_NOINTERFACE;
        *out=static_cast<IDropTarget *>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG left=--refs;
        if(!left)delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *obj,DWORD,POINTL p,DWORD *effect) override {
        FORMATETC format=hdropFormat();
        group=ui.share.active;
        accepted=!ui.dragging && !ui.inviteUntil && !ui.busy && ui.visible && ui.opening && obj &&
                 (*effect&DROPEFFECT_COPY) && obj->QueryGetData(&format)==S_OK;
        if(accepted && !ui.hasShelf()) {
            accepted=false;
            notify(L"请先添加暂存区");
        }
        if(accepted)drawDrop(true);
        *effect=accepted && insidePanel(p)?DROPEFFECT_COPY:DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD,POINTL p,DWORD *effect) override {
        *effect=accepted && ui.hasShelf() && group==ui.share.active && insidePanel(p)?(*effect&DROPEFFECT_COPY):DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        accepted=false;group.clear();
        if(ui.dropping)drawDrop(false);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *obj,DWORD,POINTL p,DWORD *effect) override {
        bool ok=false;
        if(accepted && ui.hasShelf() && insidePanel(p) && (*effect&DROPEFFECT_COPY)) {
            vector<wstring> paths;
            if(!extractFiles(obj,paths))notify(L"请拖入不超过 32 个本地文件");
            else if(group!=ui.share.active)notify(L"同步范围已变化，请重新拖入");
            else if(ui.opening && ui.hasShelf())ok=stage(paths);
        }
        *effect=ok?DROPEFFECT_COPY:DROPEFFECT_NONE;
        return DragLeave();
    }
};
// Keep an immutable list alive for Explorer. The system clipboard is never
// used. The target can copy files but cannot request a destructive move.
class DragFiles final:public IDataObject,public IDropSource {
    LONG refs=1;
    wstring packed;
public:
    explicit DragFiles(const vector<wstring> &paths) {
        for(auto &p:paths) {
            if(p.size()>=MAX_PATH && p[1]==L':')packed+=L"\\\\?\\";
            packed+=p;packed+=L'\0';
        }
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void **out) override {
        if(!out)return E_POINTER;
        if(id==IID_IUnknown || id==IID_IDataObject)*out=static_cast<IDataObject *>(this);
        else if(id==IID_IDropSource)*out=static_cast<IDropSource *>(this);
        else {*out=nullptr;return E_NOINTERFACE;}
        AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override {
        LONG left=InterlockedDecrement(&refs);
        if(!left)delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL esc,DWORD keys) override {
        if(esc)return DRAGDROP_S_CANCEL;
        return keys&MK_LBUTTON?S_OK:DRAGDROP_S_DROP;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {return DRAGDROP_S_USEDEFAULTCURSORS;}
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *format) override {
        if(!format)return E_POINTER;
        if(format->cfFormat!=CF_HDROP)return DV_E_FORMATETC;
        if(format->lindex!=-1)return DV_E_LINDEX;
        if(format->dwAspect!=DVASPECT_CONTENT)return DV_E_DVASPECT;
        return format->tymed&TYMED_HGLOBAL?S_OK:DV_E_TYMED;
    }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *format,STGMEDIUM *medium) override {
        if(!medium)return E_POINTER;
        HRESULT ok=QueryGetData(format);
        if(FAILED(ok))return ok;
        DROPFILES drop={};drop.pFiles=sizeof drop;drop.fWide=TRUE;
        size_t size=(packed.size()+1)*sizeof(WCHAR);
        auto h=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof drop+size);
        if(!h)return E_OUTOFMEMORY;
        auto p=static_cast<BYTE *>(GlobalLock(h));
        if(!p) {GlobalFree(h);return E_OUTOFMEMORY;}
        memcpy(p,&drop,sizeof drop);memcpy(p+sizeof drop,packed.c_str(),size);GlobalUnlock(h);
        medium->tymed=TYMED_HGLOBAL;medium->hGlobal=h;medium->pUnkForRelease=nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dir,IEnumFORMATETC **out) override {
        if(dir!=DATADIR_GET)return E_NOTIMPL;
        FORMATETC format=hdropFormat();
        return SHCreateStdEnumFmtEtc(1,&format,out);
    }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *,FORMATETC *out) override {
        if(out)out->ptd=nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *,STGMEDIUM *) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *,STGMEDIUM *,BOOL) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *,DWORD,IAdviseSink *,DWORD *) override {return OLE_E_ADVISENOTSUPPORTED;}
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override {return OLE_E_ADVISENOTSUPPORTED;}
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override {return OLE_E_ADVISENOTSUPPORTED;}
};
void startDrag() {
    if(!ui.ole || !ui.tile(ui.down) || ui.file(ui.down).id!=ui.pressedId)return;
    vector<wstring> paths;
    for(auto &file:ui.files)if(ui.selected.count(file.id))paths.push_back(file.path);
    if(paths.empty())return;
    ui.dragging=true;
    auto data=new DragFiles(paths);
    ReleaseCapture();ui.down=Nothing;
    DWORD result=0;
    HRESULT hr=DoDragDrop(data,data,DROPEFFECT_COPY,&result);
    data->Release();
    ui.dragging=false;
    if(hr==DRAGDROP_S_DROP && result==DROPEFFECT_COPY)dismiss();
    else if(!ui.hover && GetForegroundWindow()!=ui.hwnd)dismiss();
    else render();
}
void pickFiles() {
    string key=ui.share.active;
    vector<WCHAR> paths(65536);
    OPENFILENAMEW ofn={};ofn.lStructSize=sizeof ofn;
    ofn.hwndOwner=ui.hwnd; ofn.lpstrTitle=L"添加到暂存区";
    ofn.lpstrFile=paths.data(); ofn.nMaxFile=DWORD(paths.size());
    ofn.lpstrFilter=L"本地文件\0*.*\0";
    ofn.Flags=OFN_EXPLORER|OFN_ALLOWMULTISELECT|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_NODEREFERENCELINKS;
    if(!GetOpenFileNameW(&ofn)) {
        if(CommDlgExtendedError())notify(L"无法读取文件列表，请减少选择数量");
        return;
    }
    if(key!=ui.share.active) {notify(L"同步范围已变化，请重新添加");return;}
    wstring first=paths.data();
    const WCHAR *p=paths.data()+first.size()+1;
    vector<wstring> files;
    if(!*p)files.push_back(first);
    else {
        if(!first.empty() && first.back()!=L'\\')first+=L'\\';
        for(;*p;p+=wcslen(p)+1)files.push_back(first+p);
    }
    stage(files);
}


void revealKey() {
    if(!ui.share.active.empty())ui.inviteUntil=GetTickCount64()+60000;
}
string normalizedKey(const WCHAR *raw) {
    string key;
    for(;*raw;raw++) {
        if(*raw==L' '||*raw==L'-')continue;
        if(*raw>127 || !iswxdigit(*raw))return {};
        key.push_back(char(towlower(*raw)));
    }
    return key.size()==32 && mi_shelf_valid_key(key.c_str()) ? key : string();
}
bool confirm(const WCHAR *title,const WCHAR *text) {
    return MessageBoxW(ui.hwnd,text,title,MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONINFORMATION)==IDOK;
}
void chooseScope(HWND owner) {
    auto warning=[&](const WCHAR *text) {MessageBoxW(owner,text,L"暂存区",MB_ICONINFORMATION);};
    Share &s=ui.share;
    auto last=s.active,binding=s.peer;
    enum { UseLocal, UsePair, CreateGroup, JoinGroup, Invite };
    const WCHAR *items[]={L"仅本机暂存",s.canPair()?L"与配对电脑同步":L"与配对电脑同步 · 需先配对",
                          L"创建共享组…",L"加入共享组…",L"邀请其他设备…"};
    const int count=last.empty()?Invite:Invite+1;
    auto mode=s.mode;
    int choice=PickBox(owner,L"暂存区同步范围",items,count,mode==Local ? UseLocal : mode==Paired ? UsePair : -1);
    if(choice<0 || choice>=count || last!=s.active || mode!=s.mode)return;
    if(choice==UsePair && (!s.canPair() || s.peer!=binding)) {
        warning(L"请先在「设备与同步」中连接另一台电脑，再选择同步范围。");
        return;
    }
    if(choice==Invite) {revealKey();return;}
    Mode next=choice==UseLocal?Local:choice==UsePair?Paired:Group;
    if(next==s.mode && next!=Group)return;
    wstring info=next==Local?L"停止共享，切回仅本机暂存区。":
        next==Paired?L"两台电脑都选择此项后，可同步到配对电脑和受邀设备。":
        L"共享组独立于显示器联动，关闭联动不会中止群组同步。";
    if(next!=Local)info+=L"\n\n拖入的文件和移除操作会自动同步到同组电脑。请只与自己的可信设备共享。";
    info+=L"\n\n切换不会转移原暂存文件。暂存副本保留 7 天。";
    if(s.mode==Group)info+=L"\n离开前请记下当前组密钥，以便重新加入。";
    if(MessageBoxW(owner,info.c_str(),L"更改暂存区同步范围",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONINFORMATION)!=IDOK)return;
    string key;
    if(choice==JoinGroup) {
        WCHAR entered[64]={};
        if(!RenameBox(owner,L"加入共享组",L"仅手动输入可信设备的 32 位邀请密钥，请勿公开。",L"",entered,64))return;
        key=normalizedKey(entered);
        SecureZeroMemory(entered,sizeof entered);
    } else if(choice==CreateGroup) {
        const char *newKey=mi_shelf_new_key();
        if(newKey)key=newKey;
    }
    if(next==Group && !mi_shelf_valid_key(key.c_str())) {
        warning(L"密钥无效，请核对另一台电脑的 32 位邀请密钥");return;
    }
    if(last!=s.active || mode!=s.mode || (next==Paired && (!s.canPair() || binding!=s.peer))) {
        warning(L"设备已变化，请重新选择");return;
    }
    if(!s.persist(next,key)) {warning(L"未能保存同步设置，请重试");return;}
    configureShelf();
    if(choice==CreateGroup && key==s.active)revealKey();
}
void removeSelection() {
    if(ui.selected.empty())return;
    auto group=ui.share.active;
    auto targets=ui.selected;
    WCHAR prompt[188];
    swprintf(prompt,188,L"移除 %u 个暂存副本？%ls原文件不受影响。",(unsigned)targets.size(),
             group.empty()?L"":L"同一暂存区内的其他设备也会移除这些副本。");
    if(!confirm(L"移除暂存文件",prompt) || group!=ui.share.active)return;
    for(auto &id:targets)if(!mi_shelf_remove(id.c_str()))notify(L"部分暂存文件已过期或无法移除");
    ui.selected.clear();
}
void changeShortcut(unsigned choice) {
    if(ui.registered)UnregisterHotKey(ui.hwnd,hotKeyId);
    ui.shortcut=choice;
    const auto &key=shortcuts[choice];
    ui.registered=key.key && RegisterHotKey(ui.hwnd,hotKeyId,key.modifiers|MOD_NOREPEAT,key.key);
}
void triggerMenu(HWND owner,bool edge) {
    if(!ui.hwnd || ui.busy || ui.dragging || ui.dropping)return;
    ui.busy=true;
    const WCHAR *keys[std::size(shortcuts)];
    for(unsigned i=0;i<std::size(shortcuts);i++)keys[i]=shortcuts[i].name;
    int count=edge ? (int)std::size(edgeNames) : (int)std::size(shortcuts);
    int previous=edge ? int(ui.edge) : int(ui.shortcut);
    int choice=PickBox(owner,edge?L"触发位置":L"工具台快捷键",edge?edgeNames:keys,count,previous);
    if(choice>=0 && choice<count && ui.hwnd) {
        bool failed=false;
        if(edge && choice!=previous) {
            if(save(L"HubEdge",choice)) {
                ui.edge=Edge(choice);
                ui.lockout=true;ui.entered=0;ui.recheckTrigger=true;
            } else failed=true;
        } else if(!edge && (choice!=previous || (shortcuts[choice].key && !ui.registered))) {
            changeShortcut(choice);
            if(shortcuts[choice].key && !ui.registered) {
                changeShortcut(previous);
                MessageBoxW(owner,L"该快捷键已被占用，请选择另一个组合。",L"工具台快捷键",MB_ICONINFORMATION);
            } else if(!save(L"HubShortcut",ui.shortcut)) {
                changeShortcut(previous);
                failed=true;
            }
        }
        if(failed)MessageBoxW(owner,L"未能保存更改，请重试。",L"工具台",MB_ICONWARNING);
    }
    ui.busy=false;
}
void runModal(void (*fn)()) {
    if(ui.busy)return;
    ui.busy=true;
    SetForegroundWindow(ui.hwnd);
    fn();
    ui.busy=false;ui.exited=0;ui.hot=Nothing;
    if(ui.visible && ui.opening) {
        SetForegroundWindow(ui.hwnd);
        refresh();
    }
}
void stopFrames() {
    frames.stop();
    KillTimer(ui.hwnd,animationTimer);
    ui.framePending=false;
}
void requestFrame() {
    if(ui.framePending)return;
    ui.framePending=frames.request(ui.hwnd,frameMessage) || SetTimer(ui.hwnd,animationTimer,15,nullptr)!=0;
    if(!ui.framePending)ui.animated=false;
}
void kick() {
    if(!ui.animated || ui.framePending)return;
    ui.lastFrame=OrbitMotion::nowMs();
    requestFrame();
}
void changeFiles(int direction) {
    int step=ui.slots();
    int start=ui.fileStart(),next=std::max(0,start+direction*step);
    if(next==start || next>=int(ui.files.size()))return;
    ui.first=next;ui.manualPage=true;
    if(ui.animated) {ui.fileChange=0;ui.fileDirection=direction;kick();}
    ui.hot=Nothing;
    if(ui.focus)ui.focus=PreviewBase;
    render();
}
// A selected row changes the controlled display only. The input action is
// exclusive to a direct click on a socket. Never infer it from an ordinal.
constexpr int selectScreenBase=End+1,displaySettingsCommand=selectScreenBase+HUB_MAX_MONITORS;
HubMenu::Menu trayMenu() {
    using HubMenu::Icon;
    HubMenu::Menu menu;
    menu.title=L"OrbitHub";
    menu.width=160;
    menu.add(HUB_TRAY_OPEN,Icon::Orbit,L"打开工具台");
    menu.add(HUB_TRAY_SETTINGS,Icon::Gear,L"设置");
    menu.add(HUB_TRAY_RESCAN,Icon::Screen,L"重新检测显示器");
    menu.add(HUB_TRAY_EXIT,Icon::Power,L"退出",{},false,true);
    return menu;
}
HubMenu::Menu actionsFor(int id,const HubSnapshot &model) {
    using HubMenu::Icon;
    HubMenu::Menu menu;
    if(displayTarget(id)) {
        menu.title=L"控制显示器";
        int count=std::clamp(model.displayCount,0,int(HUB_MAX_MONITORS));
        for(int i=0;i<count;i++) {
            wstring title=model.monitorNames[i];
            if(title.empty())title=i==model.selected && *model.name?model.name:L"显示器 "+std::to_wstring(i+1);
            for(int j=0;j<count;j++)if(j!=i && title==model.monitorNames[j]){
                title=std::to_wstring(i+1)+L"  ·  "+title;break;
            }
            wstring connection;
            if(model.online && model.monitorShared[i]) {
                connection=L"对端";
                if(*model.monitorPeerLabel[i])connection+=wstring(L" · ")+model.monitorPeerLabel[i];
            }
            menu.add(selectScreenBase+i,Icon::Screen,title,connection,i==model.selected);
        }
        if(model.restore)menu.add(Restore,Icon::Desktop,L"恢复本机桌面",{},false,true);
        menu.add(displaySettingsCommand,Icon::Gear,L"显示器设置",{},false,!model.restore);
    } else if(id==VoiceKey) {
        menu.title=L"智能体语音播报";
        menu.add(VoiceSettings,Icon::Gear,L"播报设置");
        menu.add(Layout,Icon::Layout,L"编辑模块布局");
    } else if(id==ClipHint || (id>=ClipBase && id<PreviewBase) || id==Devices) {
        menu.title=id==Devices?L"设备":L"剪贴板";
        if(id==Devices)menu.add(Devices,Icon::Link,L"设备与同步");
        else menu.add(ClipLink,Icon::Gear,L"剪贴板与文件");
        menu.add(Layout,Icon::Layout,L"编辑模块布局");
    } else if(ui.tile(id) || id==ShelfHint || id==Empty || id==Browse || id==Back || id==Next || id==Remove) {
        menu.title=L"暂存区";
        menu.add(Browse,Icon::Add,L"添加文件");
        if(!ui.selected.empty())menu.add(Remove,Icon::Remove,L"移除 "+std::to_wstring(ui.selected.size())+L" 个暂存副本");
        menu.add(ClipLink,Icon::Gear,L"剪贴板与文件");
        menu.add(Layout,Icon::Layout,L"编辑模块布局",{},false,true);
    } else {
        menu.title=L"OrbitHub";
        menu.add(Settings,Icon::Gear,L"设置");
        menu.add(Layout,Icon::Layout,L"编辑模块布局");
    }
    return menu;
}
void menuCommand(int command,const HubSnapshot &model) {
    if(!ui.action || !command)return;
    if(command>=selectScreenBase && command<selectScreenBase+HUB_MAX_MONITORS) {
        const int index=command-selectScreenBase;
        if(index==model.selected || index>=model.displayCount)return;
        ui.action(HUB_SELECT_MONITOR,index,&model);
        ui.updated=0;ui.focus=Nothing;refresh();
        if(ui.model.selected==index && index<ui.model.displayCount && *ui.model.name &&
           ui.model.monitorHandles[index]==model.monitorHandles[index] &&
           !_wcsicmp(ui.model.monitorKeys[index],model.monitorKeys[index]) &&
           !_wcsicmp(ui.model.monitorDevices[index],model.monitorDevices[index]))
            notify((wstring(L"正在控制  ·  ")+ui.model.name).c_str());
        return;
    }
    if(command==Browse) {runModal(pickFiles);return;}
    if(command==Remove) {runModal(removeSelection);return;}
    if(command==Layout) {Hub_EditLayout(ui.hwnd);return;}
    int action=0;
    switch(command) {
        case Restore:action=HUB_RESTORE;break;
        case Settings:action=HUB_SETTINGS;break;
        case displaySettingsCommand:action=HUB_DISPLAY_SETTINGS;break;
        case Devices:action=HUB_LINK;break;
        case ClipLink:action=HUB_CLIP_SETTINGS;break;
        case VoiceSettings:action=HUB_VOICE_SETTINGS;break;
        default:return;
    }
    dismiss(true);ui.action(action,0,&model);
}
void secondary(int id,bool keyboard) {
    if(!ui.action || ui.busy || !ui.opening || ui.inviteUntil)return;
    if(ui.tile(id)) {
        const auto &key=ui.file(id).id;
        if(!ui.selected.count(key))ui.selected={key};
    }
    const auto model=ui.model;
    auto menu=actionsFor(id,model);
    // Anchor on the selected module, above the panel on bottom-edge setups.
    RECT owner={};GetWindowRect(ui.hwnd,&owner);
    auto r=ui.rect(id);
    if(displayTarget(id))
        r=ui.module(DisplayModule);
    POINT pt={};GetCursorPos(&pt);
    const LONG x=r.IsEmptyArea()?pt.x:owner.left+LONG((pad+r.X+r.Width/2)*ui.pos.scale);
    const LONG top=owner.top+LONG(ui.pos.insetY()*ui.pos.scale);
    RECT anchor={x,top,x+1,top+LONG(height*ui.pos.scale)};
    ui.busy=true;ui.hot=Nothing;ui.toast.clear();render();
    const int command=HubMenu::track(ui.hwnd,std::move(menu),anchor,ui.pos.scale,keyboard);
    ui.busy=false;ui.exited=0;ui.hot=Nothing;
    if(!ui.visible || !ui.opening)return;
    if(GetForegroundWindow()!=ui.hwnd){dismiss();return;}
    menuCommand(command,model);
    kick();render();
}
void choose(int id) {
    if(!ui.available(id))return;
    if(id>=Layout && id<=Layout3) {Hub_EditLayout(ui.hwnd);return;}
    if(id==Storage || id==ShelfReturn) {
        if(mi_hub_index(ui.pos.layout.order,ShelfModule)<0) {
            ui.quickShelf=id==Storage;
            ui.selected.clear();ui.first=0;ui.manualPage=false;
        }
        revealModule(ui.shelfKind());
        ui.hot=Nothing;
        ui.focus=ui.hasShelf()?Browse:Storage;
        render();return;
    }
    if(id==Empty || id==Browse) {runModal(pickFiles);return;}
    if(id==Remove) {runModal(removeSelection);return;}
    if(id==DismissInvite) {dismiss(true);return;}
    if(id==Back || id==Next) {changeFiles(id==Back?-1:1);return;}
    if(id==MoreInputs) {
        ui.inputStart+=pageSize(ui.model.count);
        if(ui.inputStart>=ui.model.count)ui.inputStart=0;
        ui.hot=Nothing;
        render();return;
    }
    if(ui.tile(id)) {
        auto key=ui.file(id).id;
        if(!ui.selected.erase(key))ui.selected.insert(key);
        render();return;
    }
    if(!ui.action)return;
    if(id==VoiceKey) {
        ui.action(HUB_VOICE,!ui.pressedModel.voiceEnabled,&ui.pressedModel);
        ui.updated=0;
        refresh();return;
    }
    if(id>=ClipBase && id<ClipBase+3) {
        DWORD mask=1u<<(id-ClipBase);
        if(!(mask&ui.pressedModel.enabled) && !ui.pressedModel.ready && !ui.pressedModel.clipShared) {
            dismiss(true);ui.action(HUB_LINK,0,&ui.pressedModel);return;
        }
        ui.action(HUB_CLIP,mask,&ui.pressedModel);
        // If a DDC scan owns the snapshot lock, retry on the next short
        // poll rather than leaving the previous lamp on for another 450ms.
        ui.updated=0;
        refresh();return;
    }
    if(id==DisplayHint) {secondary(id,ui.focus!=Nothing);return;}
    if(id>=PortBase && id<PortBase+ui.pressedModel.count) {
        DWORD code=ui.pressedModel.ports[id-PortBase].code;
        if(ui.model.ports[id-PortBase].code!=code || ui.model.selected!=ui.pressedModel.selected ||
           wcscmp(ui.model.key,ui.pressedModel.key))return;
        dismiss();ui.action(HUB_INPUT,code,&ui.pressedModel);return;
    }
    int action=id==Settings?HUB_SETTINGS:id==Devices?HUB_LINK:0;
    if(action) {dismiss(true);ui.action(action,0,&ui.pressedModel);}
}
// Navigate the same controls that are drawn, in the saved module order.
// Moving the focus must never change a port or enable sharing.
void navigate(WPARAM key,bool reverse=false) {
    if((key==VK_RETURN || key==VK_SPACE) && ui.focus) {
        if(ui.available(ui.focus) && ui.scroll==ui.scrollTarget && !ui.snapAfter &&
           (ui.focus==Settings || ui.viewport().Contains(ui.rect(ui.focus)))) {
            ui.pressedModel=ui.model;
            if(ui.animated && (ui.focus>=PortBase || ui.focus==VoiceKey)) {
                ui.keyDepth[ui.focus]=1.f;
                kick();
            }
            choose(ui.focus);
        }
        return;
    }
    vector<std::pair<int,int>> stops;
    auto add=[&](int id,int kind) {
        if(ui.available(id))stops.emplace_back(id,kind);
    };
    add(Settings,0);
    for(int i=0;i<ui.pos.layout.count;i++) {
        int kind=mi_hub_id(ui.pos.layout.order,i);
        if(kind==ui.shelfKind()) {
            // An offscreen shelf is clipped to zero width until revealed.
            if(ui.module(kind).IsEmptyArea())stops.emplace_back(Browse,kind);
            else {
                for(int id=PreviewBase;id<End;id++)add(id,kind);
                for(int id:{Back,Next,Browse,Remove,ShelfReturn})add(id,kind);
            }
        } else if(kind==DisplayModule) {
            add(DisplayHint,kind);
            for(int id=PortBase;id<ClipBase;id++)add(id,kind);
            add(MoreInputs,kind);
        } else if(kind==ClipboardModule) {
            for(int id=ClipBase;id<PreviewBase;id++)add(id,kind);
        } else if(kind==VoiceModule)add(VoiceKey,kind);
        else add(kind==DevicesModule?Devices:Storage,kind);
    }
    for(int i=0;i<ui.placeholders();i++)add(Layout+i,0);
    if(stops.empty())return;
    int count=int(stops.size());
    int next=reverse?count-1:0;
    for(int i=0;i<count;i++)if(stops[i].first==ui.focus) {
        next=(i+count+(reverse?-1:1))%count;
        // All visible keys are on the same baseline.
        break;
    }
    ui.hot=Nothing;
    ui.focus=stops[next].first;
    if(stops[next].second)revealModule(stops[next].second);
    render();
}
void scrollWheel(int delta,bool horizontal,POINT client) {
    if(!ui.opening || ui.busy || ui.inviteUntil || ui.dragging || ui.dropping || ui.down || !delta)return;
    if(!bodyContains(client))return;
    ui.focus=Nothing;
    if(!ui.pos.layout.maxScroll && ui.hasShelf() && ui.paged()) {
        // Windows reports positive horizontal deltas for movement to the right.
        if(horizontal)delta=-delta;
        if((delta<0)!=(ui.wheel<0))ui.wheel=0;
        ui.wheel+=delta;
        while(abs(ui.wheel)>=WHEEL_DELTA) {
            int step=ui.wheel<0?1:-1;
            changeFiles(step);
            ui.wheel+=step*WHEEL_DELTA;
        }
    } else if(ui.pos.layout.maxScroll>0) {
        // In an overflowing strip both wheel axes navigate the modules.
        const int wheel=horizontal?delta:-delta;
        float offset=ui.scrollTarget;
        const auto &l=ui.pos.layout;
        if(wheel%WHEEL_DELTA==0) {
            // Each detent reaches the next real boundary, including a
            // one-port display or the shorter final section.
            for(int n=0;n<abs(wheel/WHEEL_DELTA);n++) {
                double closest=wheel>0?l.maxScroll:0;
                for(int i=0;i<=l.units;i++) {
                    double at=mi_hub_clamp(l,mi_hub_prefix(l,i));
                    if(wheel>0 && at>offset && at<closest)closest=at;
                    if(wheel<0 && at<offset && at>closest)closest=at;
                }
                offset=float(closest);
            }
            ui.snapAfter=0;
        } else {
            offset+=wheel*unit/WHEEL_DELTA;
            ui.snapAfter=GetTickCount64()+105;
        }
        scrollTo(offset);
    }
}
void snapScroll(Clock now) {
    if(ui.snapAfter && now>=ui.snapAfter) {
        ui.snapAfter=0;
        float target=float(mi_hub_snap(ui.pos.layout,ui.scrollTarget));
        if(target!=ui.scrollTarget)scrollTo(target);
        else if(ui.scroll==target)render();
    }
}
// Critically damped feel with an exact endpoint. Keep position continuous
// across reversals and shorten the journey when already near the target.
float settle(float t) {
    t=std::clamp(t,0.f,1.f);
    const float u=1-t;
    return 1-u*u*u*u*(1+3*t);
}
float transition(float origin,bool opening,float t) {
    return origin+(float(opening)-origin)*(opening?settle(t):ease(t));
}
void nextFrame() {
    const double now=OrbitMotion::nowMs();
    const float t=ui.animated?std::clamp(float((now-ui.began)/ui.duration),0.f,1.f):1.f;
    ui.progress=transition(ui.origin,ui.opening,t);
    const float dt=std::clamp(float(now-ui.lastFrame),0.f,64.f);ui.lastFrame=now;
    bool more=t<1;
    if(ui.dockProgress<1) {
        ui.dockProgress=ui.animated?std::min(1.f,ui.dockProgress+dt/dockMs):1.f;
        layoutInputs(ui.dockProgress);
        if(ui.dockProgress<1)more=true;
    }
    ui.scroll+=(ui.scrollTarget-ui.scroll)*(ui.animated?1-expf(-dt/44.f):1);
    if(fabsf(ui.scrollTarget-ui.scroll)<.2f)ui.scroll=ui.scrollTarget;
    else more=true;
    for(auto value:{&ui.portChange,&ui.fileChange}) {
        if(*value<1.f)*value=ui.animated?std::min(1.f,*value+dt/150.f):1.f;
        if(*value<1.f)more=true;
    }
    const float lampStep=ui.animated?1-expf(-dt/39.f):1;
    auto fadeLamp=[&](float& level,float target){
        level+=(target-level)*lampStep;
        if(fabsf(level-target)<.008f)level=target;
        else more=true;
    };
    for(int i=0;i<3;i++)fadeLamp(ui.keyLight[i],float((ui.model.enabled>>i)&1));
    fadeLamp(ui.voiceLight,ui.model.voiceEnabled?1.f:0.f);
    const float hoverStep=ui.animated?1-expf(-dt/32.f):1;
    const float pressStep=ui.animated?1-expf(-dt/26.f):1;
    const float releaseStep=ui.animated?1-expf(-dt/35.f):1;
    for(int i=1;i<End;i++) {
        const float pressed=ui.down==i?1.f:0.f;
        auto &depth=ui.keyDepth[i];
        depth+=(pressed-depth)*(pressed?pressStep:releaseStep);
        if(fabsf(depth-pressed)<.012f)depth=pressed;
        else more=true;
        const float target=ui.hot==i?1.f:0.f;
        auto &warmth=ui.warmth[i];
        warmth+=(target-warmth)*hoverStep;
        if(fabsf(warmth-target)<.012f)warmth=target;
        else more=true;
    }
    if(!more || (t==1 && !ui.opening)) {
        stopFrames();
        if(!ui.opening) {
            ui.visible=false;ui.progress=0;
            ShowWindow(ui.hwnd,SW_HIDE);return;
        }
    } else requestFrame();
    render();
}
void animate(bool show) {
    ui.opening=show;ui.origin=ui.progress;
    const float distance=fabsf(float(show)-ui.progress);
    ui.duration=(show?openMs:closeMs)*std::max(.28f,sqrtf(distance));
    ui.began=OrbitMotion::nowMs();
    // Begin with a visible frame instead of presenting a blank window.
    if(show && ui.progress==0)ui.began-=std::min(9.0,frames.periodMs()*.75);
    if(!distance)ui.began-=ui.duration;
    kick();nextFrame();
}
void dismiss(bool immediate) {
    if(!ui.visible)return;
    bool revealing=ui.inviteUntil!=0;
    ui.inviteUntil=0;ui.lockout=true;ui.entered=0;ui.autoHide=false;
    ui.dropping=false;ui.hot=ui.down=Nothing;ui.selected.clear();
    if(GetCapture()==ui.hwnd)ReleaseCapture();
    if(immediate || revealing) {
        ui.opening=false;ui.visible=false;ui.progress=0;
        stopFrames();
        ShowWindow(ui.hwnd,SW_HIDE);
        if(revealing)panelBuffer.clear();
    } else if(ui.opening)animate(false);
}
void present(HMONITOR monitor,bool hoverMode) {
    if(!ui.hwnd || ui.busy || ui.dragging)return;
    MONITORINFO m={};m.cbSize=sizeof m;
    if(!GetMonitorInfoW(monitor,&m))return;
    ui.desktop=m;ui.dpi=monitorDpi(monitor);ui.dockProgress=1;
    ui.pos=place(m,ui.edge,ui.dpi,ui.prefs.order,ui.prefs.shelfUnits,ui.model.count);
    ui.scroll=ui.scrollTarget=0;ui.snapAfter=0;
    if(ui.pos.scale<=0)return;
    ui.hover=hoverMode;ui.visible=true;ui.animated=motion();ui.autoHide=false;
    if(ui.animated)frames.configure(monitor);
    ui.translucent=transparent();
    ui.entered=ui.exited=0; ui.hot=ui.down=Nothing;ui.focus=Nothing;
    ui.quickShelf=false;ui.wheel=ui.inputStart=0;
    ui.previousPort=0;ui.portChange=ui.fileChange=1;
    ui.outsideClick=!!(GetAsyncKeyState(VK_LBUTTON)&0x8000);
    std::fill(std::begin(ui.keyDepth),std::end(ui.keyDepth),0.f);
    std::fill(std::begin(ui.warmth),std::end(ui.warmth),0.f);
    ui.updated=GetTickCount64();
    ui.model={};ui.clipSequence=0;ui.first=0;ui.manualPage=false;ui.toast.clear();
    // Reset the hidden window geometry before showing an edge reveal. A
    // previous monitor's last cached bitmap must not flash during startup.
    if(!ui.progress)SetWindowPos(ui.hwnd,HWND_TOPMOST,ui.pos.area.left,ui.pos.area.top,
                                1,1,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    ui.opening=false;
    refresh(false);
    animate(true);
    ShowWindow(ui.hwnd,SW_SHOWNOACTIVATE);
    if(!hoverMode) {SetForegroundWindow(ui.hwnd);SetFocus(ui.hwnd);}
}
// Publish only a display-set fingerprint and bit positions. A hot-plug
// between opening a peer's editor and saving must not retarget that edit.
static HubTrigger::DeviceScreens deviceScreens;
static void scanDeviceScreens(){
    deviceScreens=HubTrigger::DeviceScreens(HubTrigger::enumerate());
    vector<MIDeskRect> screens;
    for(const auto &s:deviceScreens.rows){
        const RECT &r=s.bounds;
        screens.push_back({int(r.left),int(r.top),int(r.right-r.left),int(r.bottom-r.top)});
    }
    mi_desk_screens(screens.data(),int(screens.size()));
    mi_device_screen_count_sync(deviceScreens.count());
}
static void syncDeviceScreens(HubTrigger::Preferences &prefs,int field,Clock &retryAt){
    const int local=deviceScreens.mask(prefs.selection());
    const int desired=mi_device_sync(field,local,deviceScreens.context.c_str());
    if(local<0 || desired<0 || desired==local){retryAt=0;return;}
    const auto now=GetTickCount64();
    if(now<retryAt)return;
    auto context=deviceScreens.context;
    scanDeviceScreens();
    auto current=deviceScreens.mask(prefs.selection());
    if(mi_device_sync(field,current,deviceScreens.context.c_str())!=desired ||
       deviceScreens.context!=context || current!=local)return;
    if(!deviceScreens.apply(prefs,desired)){retryAt=now+3000;return;}
    mi_device_sync(field,deviceScreens.mask(prefs.selection()),deviceScreens.context.c_str());
    if(field==MI_DEVICE_HANDOFF_SCREENS)HandoffResetGesture();
    ui.recheckTrigger=true;ui.entered=0;
    retryAt=0;
}
void deskTick(bool screensChanged=false,bool immediate=false){
    static Clock pollAt=0,scanAt=0;
    static bool inPrompt=false;
    auto now=GetTickCount64();
    if(screensChanged)scanAt=0;
    if(immediate)pollAt=0;
    if(inPrompt || ui.share.root.empty() || ui.busy || ui.dragging || ui.dropping ||
       ui.down!=Nothing || now<pollAt || !IsWindowEnabled(ui.owner))return;
    pollAt=now+140;
    if(now>=scanAt){
        scanAt=now+5000;
        scanDeviceScreens();
    }
    static Clock nextScreen=0,nextHandoff=0,nextEdge=0;
    syncDeviceScreens(trigger,MI_DEVICE_HUB_SCREENS,nextScreen);
    syncDeviceScreens(handoffTrigger,MI_DEVICE_HANDOFF_SCREENS,nextHandoff);
    mi_device_sync(MI_DEVICE_SHELF,int(ui.share.mode),"");
    constexpr int toCommon[]={0,4,2,1,3};
    constexpr unsigned fromCommon[]={0,3,2,4,1};
    MIDeskPrefs p{ui.prefs.order,ui.prefs.shelfUnits,trigger.sizeIndex(),
                  toCommon[ui.shortcut],HandoffDwell()};
    bool changed=mi_desk_prefs(&p)!=0;
    if(changed){
        if(p.order!=ui.prefs.order || p.units!=ui.prefs.shelfUnits){
            if(ui.prefs.persist(LayoutPrefs{p.order,p.units})){
                ui.selected.clear();
                if(ui.visible)dismiss(true);
            }
        }
        if(p.size!=trigger.sizeIndex() && trigger.applySize(p.size))ui.recheckTrigger=true;
        static int failedShortcut=-1;
        if(p.shortcut>=0 && p.shortcut<int(std::size(fromCommon))){
            unsigned next=fromCommon[p.shortcut],previous=ui.shortcut;
            if(next!=previous){
                changeShortcut(next);
                if((shortcuts[next].key&&!ui.registered) || !save(L"HubShortcut",next)){
                    changeShortcut(previous);
                    if(failedShortcut!=p.shortcut)ClipHud_Handoff(L"无法使用同步快捷键，请检查占用",TRUE);
                    failedShortcut=p.shortcut;
                }else failedShortcut=-1;
            }else if(ui.registered || !shortcuts[next].key)failedShortcut=-1;
        }
        HandoffDeskDwell(p.dwell);
        MIDeskPrefs applied{ui.prefs.order,ui.prefs.shelfUnits,trigger.sizeIndex(),
                            toCommon[ui.shortcut],HandoffDwell()};
        mi_desk_ack_prefs(&applied);
    }
    int hover=mi_device_sync(MI_DEVICE_HOVER,ui.edge==Off?1:ui.edge==Top?0:int(ui.edge)+2,"");
    Edge next=hover==1?Off:hover>=3&&hover<=7?Edge(hover-2):Top;
    if(hover<0 || next==ui.edge)nextEdge=0;
    else if(now>=nextEdge){
        if(save(L"HubEdge",next)){
            ui.edge=next;ui.lockout=true;ui.entered=0;ui.recheckTrigger=true;
            mi_device_sync(MI_DEVICE_HOVER,hover,"");
        }else nextEdge=now+3000;
    }
    HandoffDeskTick();
    if(!immediate && !ui.visible && mi_desk_prompt()){
        inPrompt=true;
        HandoffDeskPrompt(ui.owner);
        inPrompt=false;
    }
}
void poll() {
    deskTick();
    if(ui.busy || ui.dragging || ui.dropping || ui.down!=Nothing || (!ui.visible && ui.edge==Off))return;
    Clock now=GetTickCount64();
    POINT p;if(!GetCursorPos(&p))return;
    if(!ui.visible) {
        if(!IsWindowEnabled(ui.owner))return;
        // A stationary pointer away from the edge needs no display/DPI lookup.
        static POINT lastPoint={LONG_MIN,LONG_MIN};
        static Edge lastEdge=Off;
        if(!ui.recheckTrigger && !ui.entered && !ui.lockout && lastEdge==ui.edge && lastPoint.x==p.x && lastPoint.y==p.y)return;
        ui.recheckTrigger=false;lastPoint=p;lastEdge=ui.edge;
        HMONITOR mon=MonitorFromPoint(p,MONITOR_DEFAULTTONULL);
        MONITORINFO m={};m.cbSize=sizeof m;
        if(!mon || !GetMonitorInfoW(mon,&m) ||
           !inTrigger(m.rcMonitor,ui.edge,panelScale(m,monitorDpi(mon)),p,trigger.span(),trigger.depth()) ||
           !trigger.allowed(mon)) {
            ui.lockout=false;ui.entered=0;return;
        }
        if(ui.lockout)return;
        if(!ui.entered || mon!=ui.tracked) {ui.entered=now;ui.tracked=mon;return;}
        if(now-ui.entered>=edgeDelayMs)present(mon,true);
        return;
    }
    const bool inside=ui.pos.covers(p,ui.bodyHeight()) ||
        (ui.hover && inTrigger(ui.desktop.rcMonitor,ui.edge,ui.pos.scale,p,trigger.span(),trigger.depth()));
    if(!ui.opening) {
        if(ui.autoHide && inside) {
            ui.autoHide=false;ui.exited=0;animate(true);
        }
        return;
    }
    snapScroll(now);
    bool click=!!((GetAsyncKeyState(VK_LBUTTON)|GetAsyncKeyState(VK_RBUTTON))&0x8000);
    if(!inside && click && !ui.outsideClick){dismiss();return;}
    if(ui.leaveExpired(now,inside)){dismiss();ui.autoHide=true;return;}
    ui.outsideClick=click;
    if(ui.inviteUntil && now>=ui.inviteUntil) {dismiss(true);return;}
    if(!ui.toast.empty() && now>=ui.toastUntil)ui.toast.clear();
    bool copied=ui.showClipHint() && ui.clipSequence!=GetClipboardSequenceNumber();
    if(now-ui.updated>=450 || copied)refresh();
}


// UpdateLayeredWindow already excludes zero-alpha pixels. The soft shadow
// also has nonzero alpha, so reject those pixels from native hit testing too.
bool bodyContains(POINT client) {
    if(ui.pos.scale<=0)return false;
    float x=client.x/ui.pos.scale-pad, y=client.y/ui.pos.scale-ui.pos.insetY(ui.bodyHeight());
    auto frame=movingBody(ui.progress,ui.pos,ui.bodyHeight());
    if(!frame.Contains(x,y))return false;
    GraphicsPath mask;contour(mask,frame);
    return mask.IsVisible(x,y);
}
// A long press can outlive the hover animation. Restart the timer on
// release, even if Windows transferred capture to another application.
void releasePress() {
    if(!ui.down)return;
    if(ui.animated)ui.keyDepth[ui.down]=std::max(.4f,ui.keyDepth[ui.down]);
    ui.down=Nothing;
    kick();
}
LRESULT CALLBACK panelProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    switch(msg) {
    case WM_DEVICECHANGE:
    case WM_DISPLAYCHANGE:
        trigger.invalidate();handoffTrigger.invalidate();ui.entered=0;ui.recheckTrigger=true;
        if(msg==WM_DISPLAYCHANGE && ui.hwnd)deskTick(true);
        if(msg==WM_DISPLAYCHANGE && ui.visible && !ui.busy)dismiss(true);
        break;
    case WM_NCHITTEST:
        ScreenToClient(h,&p);
        return ui.visible && ui.opening && bodyContains(p)?HTCLIENT:HTTRANSPARENT;
    case frameMessage:
        if(frames.consume(wp)) {
            ui.framePending=false;
            if(ui.visible)nextFrame();
        }
        return 0;
    case WM_TIMER:
        if(wp==pollTimer)poll();
        else if(wp==animationTimer && ui.framePending && ui.visible)nextFrame();
        return 0;
    case WM_HOTKEY:
        if(wp==hotKeyId)Hub_Toggle();
        return 0;
    case WM_ACTIVATE:
        if(LOWORD(wp)==WA_INACTIVE && !ui.busy && !ui.dragging && !ui.dropping)dismiss();
        break;
    case WM_MOUSEMOVE: {
        if(!ui.opening || ui.dockProgress<1)return 0;
        if(ui.tile(ui.down) && (wp&MK_LBUTTON) &&
           (abs(p.x-ui.press.x)>GetSystemMetrics(SM_CXDRAG) || abs(p.y-ui.press.y)>GetSystemMetrics(SM_CYDRAG))) {
            startDrag();return 0;
        }
        int id=ui.hit(p,true);
        if(ui.hot!=id || ui.focus!=Nothing) {
            ui.focus=Nothing;ui.hot=id;
            if(ui.showClipHint())refresh();
            kick();if(!ui.animated)nextFrame();
        }
        TRACKMOUSEEVENT t={sizeof t,TME_LEAVE,h,0};
        TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE: ui.hot=Nothing;kick();if(!ui.animated)nextFrame();return 0;
    case WM_LBUTTONDOWN: {
        if(ui.busy || !ui.opening || ui.progress<interactiveAt || ui.dockProgress<1)return 0;
        int id=ui.hit(p);
        if(ui.scroll!=ui.scrollTarget) {
            ui.scrollTarget=ui.scroll;ui.snapAfter=GetTickCount64()+155;
        }
        ui.focus=Nothing;ui.pressedModel=ui.model;ui.press=p;
        if(ui.tile(id)) {
            ui.pressedId=ui.file(id).id;
            if((wp&MK_CONTROL) && ui.selected.erase(ui.pressedId)) {render();return 0;}
            if(!(wp&MK_CONTROL) && !ui.selected.count(ui.pressedId))ui.selected.clear();
            ui.selected.insert(ui.pressedId);
        } else if(!id)ui.selected.clear();
        if(id)SetCapture(h);
        ui.down=id;kick();render();return 0;
    }
    case WM_CAPTURECHANGED:
        if(ui.down) {releasePress();render();}
        return 0;
    case WM_LBUTTONUP: {
        int id=ui.down;releasePress();
        if(GetCapture()==h)ReleaseCapture();
        if(id && ui.opening && ui.hit(p)==id) {
            if(ui.tile(id)) {
                if(!(wp&MK_CONTROL) && ui.file(id).id==ui.pressedId)ui.selected={ui.pressedId};
            } else choose(id);
        }
        render();return 0;
    }
    case WM_RBUTTONUP: {
        if(ui.busy || !ui.opening || ui.progress<interactiveAt || ui.dockProgress<1 || ui.dragging || ui.down)return 0;
        secondary(ui.contextTarget(p),false);
        return 0;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if(ScreenToClient(h,&p))scrollWheel(GET_WHEEL_DELTA_WPARAM(wp),msg==WM_MOUSEHWHEEL,p);
        return 0;
    case WM_SYSKEYDOWN:
        if(wp!=VK_F10 || !(GetKeyState(VK_SHIFT)&0x8000) || (lp&(1L<<29)))break;
        [[fallthrough]];
    case WM_KEYDOWN:
        if(ui.busy || !ui.opening || ui.dragging || ui.dropping || ui.down)return 0;
        if(wp==VK_ESCAPE) {dismiss();return 0;}
        if(ui.inviteUntil || ui.progress<interactiveAt || ui.dockProgress<1)return 0;
        if(wp==VK_APPS || (wp==VK_F10 && (GetKeyState(VK_SHIFT)&0x8000))) {
            if(!(lp&(1L<<30)))secondary(ui.focus?ui.focus:ui.hot,true);
            return 0;
        }
        if((lp&(1L<<30)) && (wp==VK_SPACE || wp==VK_RETURN || wp==VK_DELETE))return 0;
        if(wp==VK_DOWN || wp==VK_UP || wp==VK_SPACE || wp==VK_RETURN ||
           wp==VK_LEFT || wp==VK_RIGHT || wp==VK_TAB) {
            navigate(wp,wp==VK_LEFT || wp==VK_UP || (wp==VK_TAB && (GetKeyState(VK_SHIFT)&0x8000)));
            return 0;
        }
        if(ui.hasShelf() && ui.module(ui.shelfKind()).IntersectsWith(ui.viewport())) {
            int id=ui.focus?ui.focus:ui.hot;
            bool here=(id>=Browse && id<=Remove) || ui.tile(id);
            if(wp==VK_DELETE && !ui.selected.empty())runModal(removeSelection);
            else if(here && wp=='A' && (GetKeyState(VK_CONTROL)&0x8000)) {
                for(auto &file:ui.files)ui.selected.insert(file.id);
                render();
            } else if(here && (wp==VK_PRIOR || wp==VK_NEXT))changeFiles(wp==VK_PRIOR?-1:1);
        }
        return 0;
    case WM_CLOSE: dismiss();return 0;
    case WM_ERASEBKGND:return 1;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
} // namespace

extern "C" BOOL Hub_Init(HWND owner,HubRead read,HubAction action,HMONITOR (*visibleMonitor)(void)) {
    if(ui.hwnd)return TRUE;
    ui.owner=owner;ui.read=read;ui.action=action;ui.visibleMonitor=visibleMonitor;
    GdiplusStartupInput input;
    if(GdiplusStartup(&ui.graphics,&input,nullptr)!=Ok)return FALSE;
    WNDCLASSW wc={};
    wc.lpfnWndProc=panelProc;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    wc.lpszClassName=L"MonitorInputHub";
    RegisterClassW(&wc);
    ui.hwnd=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_LAYERED,wc.lpszClassName,L"OrbitHub",
                             WS_POPUP,0,0,1,1,owner,nullptr,wc.hInstance,nullptr);
    if(!ui.hwnd) {GdiplusShutdown(ui.graphics);ui.graphics=0;return FALSE;}
    ui.ole=SUCCEEDED(OleInitialize(nullptr));
    if(ui.ole) {
        auto target=new DropTarget;
        ui.dropTarget=SUCCEEDED(RegisterDragDrop(ui.hwnd,target));
        target->Release();
    }
    ui.share.load();ui.prefs.load();trigger.load();handoffTrigger.load();
    ui.edge=Edge(pref(L"HubEdge",Off));
    changeShortcut(pref(L"HubShortcut",DWORD(std::size(shortcuts)-1)));
    SetTimer(ui.hwnd,pollTimer,edgePollMs,nullptr);
    return TRUE;
}
extern "C" void Hub_UpdatePeer(BOOL enabled,const char *pin,const char *code,const char *ip) {
    if(!ui.hwnd)return;
    char binding[33]={};
    mi_clip_binding(binding,pin,code);
    auto &s=ui.share;
    s.peer=binding;s.link=enabled;s.ip=ip?ip:"";
    const char *key=*binding?mi_shelf_pair_key(code):nullptr;
    s.pair=key?key:"";
    configureShelf();
}
extern "C" void Hub_Dismiss(void) {dismiss(true);}
// Use the next safe frame rather than interrupting a press or a drag.
extern "C" void Hub_ClipboardChanged(void) {if(ui.visible)ui.updated=0;}
extern "C" int Hub_TrayMenu(HWND owner,POINT at,BOOL keyboard) {
    if(ui.busy || ui.dragging || ui.dropping || !IsWindowEnabled(owner))return 0;
    ui.busy=true;
    dismiss(true);
    const auto menu=trayMenu();
    HMONITOR mon=MonitorFromPoint(at,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info={};info.cbSize=sizeof info;
    int command=-1;
    if(ui.hwnd && GetMonitorInfoW(mon,&info)) {
        RECT anchor={at.x,at.y,at.x+1,at.y+1};
        command=HubMenu::track(owner,menu,anchor,panelScale(info,monitorDpi(mon)),keyboard,true);
    }
    // Keep settings and quit accessible even if the renderer failed to start.
    if(command<0 && IsWindow(owner)) {
        HMENU fallback=CreatePopupMenu();
        if(fallback) {
            for(const auto &item:menu.items) {
                if(item.separate)AppendMenuW(fallback,MF_SEPARATOR,0,nullptr);
                AppendMenuW(fallback,MF_STRING,item.command,item.name.c_str());
            }
            SetForegroundWindow(owner);
            command=TrackPopupMenu(fallback,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
                                   at.x,at.y,0,owner,nullptr);
            DestroyMenu(fallback);
            PostMessageW(owner,WM_NULL,0,0);
        }
    }
    ui.busy=false;
    return command;
}
extern "C" void Hub_Toggle(void) {
    if(!ui.hwnd || ui.busy || ui.dragging || ui.dropping)return;
    if(ui.visible && ui.opening) {dismiss();return;}
    HMONITOR monitor=ui.visibleMonitor?ui.visibleMonitor():nullptr;
    if(!monitor) {
        POINT p={};GetCursorPos(&p);
        monitor=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
    }
    present(monitor,false);
}
extern "C" void Hub_Shutdown(void) {
    if(!ui.hwnd)return;
    dismiss(true);
    KillTimer(ui.hwnd,pollTimer);
    frames.shutdown();panelBuffer.clear();
    if(ui.registered)UnregisterHotKey(ui.hwnd,hotKeyId);
    if(ui.dropTarget)RevokeDragDrop(ui.hwnd);
    if(ui.ole)OleUninitialize();
    DestroyWindow(ui.hwnd);ui.hwnd=nullptr;
    mi_desk_stop();
    mi_shelf_stop();

    HubIcons::shutdown();
    if(ui.graphics)GdiplusShutdown(ui.graphics);
}
extern "C" const WCHAR *Hub_Shortcut(void) {
    if(!ui.hwnd)return L"工具台不可用";
    if(!shortcuts[ui.shortcut].key)return L"快捷键已关闭";
    return ui.registered?shortcuts[ui.shortcut].name:L"快捷键已占用，请重新选择";
}
extern "C" void Hub_SyncPreferences(void){if(ui.hwnd)deskTick(false,true);}
extern "C" int Hub_PackedPort(const HubSnapshot *snapshot,int index){
    if(!snapshot || index<0 || index>=snapshot->count || index>=8)return 0;
    int kind=hubkey::family(*snapshot,index);
    int family=kind==hubkey::DP?1:kind==hubkey::HDMI?2:kind==hubkey::USBC?3:0;
    return (snapshot->ports[index].code&255)|(family<<8)|(hubkey::badge(*snapshot,index)<<16);
}
extern "C" void Hub_ChooseHotkey(HWND owner) {triggerMenu(owner,false);}
extern "C" void Hub_ChooseEdge(HWND owner) {triggerMenu(owner,true);}
extern "C" const WCHAR *Hub_SizeName(void) {return trigger.sizeName();}
extern "C" const WCHAR *Hub_ScreensName(void) {return trigger.screensName();}
extern "C" const WCHAR *Hub_HandoffScreensName(void) {return handoffTrigger.screensName();}
extern "C" int Hub_HandoffBlock(HMONITOR monitor,const RECT *frame,POINT point) {
    if(!ui.hwnd || ui.visible || ui.busy || ui.dragging || ui.dropping ||
       !IsWindowEnabled(ui.owner))return MI_EDGE_QUIET;
    // The toolbar owns its whole trigger even before its hover delay expires.
    MONITORINFO m={};m.cbSize=sizeof(m);
    if(!GetMonitorInfoW(monitor,&m) || !EqualRect(frame,&m.rcMonitor))return MI_EDGE_CHANGED;
    if(ui.edge!=Off && trigger.allowed(monitor)) {
        if(inTrigger(*frame,ui.edge,panelScale(m,monitorDpi(monitor)),point,trigger.span(),trigger.depth()))
            return MI_EDGE_QUIET;
    }
    return handoffTrigger.allowed(monitor)?MI_EDGE_CLEAR:MI_EDGE_NOT_SELECTED;
}
static void chooseTrigger(HWND owner,bool screens,bool handoff=false) {
    if(!ui.hwnd || ui.busy || ui.dragging || ui.dropping)return;
    ui.busy=true;
    if(handoff)handoffTrigger.chooseScreens(owner);
    else if(screens)trigger.chooseScreens(owner);else trigger.chooseSize(owner);
    ui.recheckTrigger=true;ui.entered=0;ui.busy=false;
}
extern "C" void Hub_ChooseSize(HWND owner) {chooseTrigger(owner,false);}
extern "C" void Hub_ChooseScreens(HWND owner) {chooseTrigger(owner,true);}
extern "C" void Hub_ChooseHandoffScreens(HWND owner) {chooseTrigger(owner,true,true);}
extern "C" const WCHAR *Hub_EdgeName(void) {return edgeNames[ui.edge];}
extern "C" const WCHAR *Hub_Scope(void) {
    if(!ui.hwnd || ui.share.root.empty())return L"暂存目录不可用";
    if(ui.share.mode==Paired && ui.share.active.empty())return L"联动已暂停 · 仅本机";
    if(ui.share.mode==Local)return L"仅本机暂存";
    return ui.share.mode==Group?L"共享组":L"配对暂存区";
}
extern "C" const WCHAR *Hub_LayoutName(void) {
    static WCHAR summary[64];
    int count=mi_hub_count(ui.prefs.order);
    if(!count)return L"添加模块";
    if(mi_hub_index(ui.prefs.order,ShelfModule)>=0)
        swprintf(summary,64,L"%d 个模块 · %ls号暂存区",count,ui.prefs.shelfUnits==1?L"小":ui.prefs.shelfUnits==2?L"中":L"大");
    else swprintf(summary,64,L"%d 个模块",count);
    return summary;
}
extern "C" void Hub_EditLayout(HWND owner) {
    if(!ui.hwnd || ui.busy || ui.dragging || ui.dropping || ui.inviteUntil)return;
    ui.busy=true;
    auto next=ui.prefs;
    HubSnapshot current={};
    const int inputs=ui.read && ui.read(&current,FALSE)?current.count:ui.model.count;
    bool edited=HubEditor::show(owner,next.order,next.shelfUnits,inputs);
    if(edited && !ui.prefs.persist(next)) {
        edited=false;
        MessageBoxW(owner,L"无法保存模块布局，请重试。",L"模块布局",MB_ICONINFORMATION);
    }
    ui.busy=false;
    if(!ui.visible || !ui.opening)return;
    ui.exited=0;ui.hot=Nothing;
    if(edited) {
        ui.selected.clear();
        HMONITOR monitor=MonitorFromWindow(ui.hwnd,MONITOR_DEFAULTTONEAREST);
        present(monitor,ui.hover);
    } else refresh();
}
extern "C" void Hub_ManageShelf(HWND owner) {
    if(!ui.hwnd || ui.busy || ui.dragging || ui.dropping)return;
    ui.busy=true;
    chooseScope(owner);
    ui.busy=false;
    if(ui.inviteUntil && !ui.visible)Hub_Toggle();
    if(ui.visible)refresh();
}
