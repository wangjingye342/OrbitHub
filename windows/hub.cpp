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
#include "glass.h"
#include "clipitems.h"
#include "renamebox.h"
#include "../shared/shelf.h"
#include "../shared/hub_layout.h"
#include "hub_icons.h"
#include "hub_modules.h"
#include "hub_editor.h"

namespace {
using namespace Glass;
using namespace Gdiplus;
using std::string;
using std::wstring;
using std::vector;
using Clock=ULONGLONG;

constexpr WCHAR registry[]=L"Software\\MonitorInputSwitcher";
constexpr int hotKeyId=0x2F41, pollTimer=1, animationTimer=2;
constexpr float unit=MI_HUB_UNIT, gutter=MI_HUB_MARGIN;
constexpr float minWidth=unit*MI_HUB_MIN_UNITS+2*gutter, detailMaxWidth=740, height=134, detailHeight=188, pad=14;
constexpr uint32_t defaultOrder=MI_HUB_DEFAULT_ORDER;
constexpr int defaultShelfUnits=2;
constexpr int pageSize=8, previews=5;
constexpr float expandedHeight=height+detailHeight;
enum Edge { Top, TopLeft, TopRight, Left, Right, Bottom, Off };
enum Tab { Shelf, Display, Clipboard, TabCount };

using namespace HubModules;
enum Mode { Local, Paired, Group };
enum Target { Nothing, Settings, Browse, Add, Empty, Back, Next, Remove, DismissInvite, Collapse,
              Cycle, Restore, Layout, Layout2, Layout3, Devices, Storage, TabBase=20, TileBase=30, PortBase=40, ClipBase=50,
              PreviewBase=60, End=PreviewBase+previews };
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
    bool attached() const {return anchor==Top || anchor==TopLeft || anchor==TopRight || anchor==Off;}
    float insetY() const {return attached()?0.f:pad;}
    RECT bounds(float bodyHeight) const {
        RECT frame=area;
        LONG pixels=LONG(ceil((bodyHeight+pad+insetY())*scale));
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
        if(attached())hit.bottom=frame.bottom-inset;
        else if(anchor==Bottom)hit.top=frame.top+inset;
        else {hit.top=frame.top+inset;hit.bottom=frame.bottom-inset;}
        return PtInRect(&hit,p);
    }
    float scale;
};

float panelScale(const MONITORINFO &screen,UINT dpi) {
    float desired=compactUltrawide(screen.rcMonitor,dpi)?1.08f:(dpi?dpi/96.f:1);
    return std::min({desired,(screen.rcWork.right-screen.rcWork.left)/(minWidth+2*pad),
        (screen.rcWork.bottom-screen.rcWork.top)/(expandedHeight+2*pad)});
}
POINT anchor(const RECT &r,Edge edge) {
    LONG cx=r.left+(r.right-r.left)/2, cy=r.top+(r.bottom-r.top)/2;
    if(edge==Left || edge==Right)return {edge==Left?r.left:r.right-1,cy};
    if(edge==TopLeft)cx=r.left+(r.right-r.left)/6;
    if(edge==TopRight)cx=r.right-(r.right-r.left)/6;
    return {cx,edge==Bottom?r.bottom-1:r.top};
}
bool inTrigger(const RECT &r,Edge edge,float scale,POINT p) {
    if(edge==Off || !PtInRect(&r,p))return false;
    POINT a=anchor(r,edge);
    bool vertical=edge==Left || edge==Right;
    return abs(p.x-a.x)<(vertical?3:66)*scale && abs(p.y-a.y)<(vertical?66:3)*scale;
}
Placement place(const MONITORINFO &screen,Edge edge,UINT dpi,uint32_t order=defaultOrder,int shelfUnits=defaultShelfUnits) {
    float scale=panelScale(screen,dpi);
    const RECT &r=screen.rcWork;
    POINT a=anchor(screen.rcMonitor,edge);
    if(scale<=0)return {};
    auto layout=mi_hub_layout(order,shelfUnits,(r.right-r.left)/scale);
    const float width=float(layout.width);
    LONG w=LONG(floor((width+2*pad)*scale)),h=LONG(floor((expandedHeight+2*pad)*scale));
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
        order=mi_hub_clean(pref(L"HubOrder",UINT32_MAX,defaultOrder));
        shelfUnits=int(pref(L"HubShelfUnits",3,defaultShelfUnits));
        if(!shelfUnits)shelfUnits=defaultShelfUnits;
    }
    bool persist(const LayoutPrefs &next) {
        if(order!=next.order && !save(L"HubOrder",next.order))return false;
        if(shelfUnits!=next.shelfUnits && !save(L"HubShelfUnits",next.shelfUnits)) {
            if(order!=next.order)save(L"HubOrder",order);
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
    LayoutPrefs prefs;
    float scroll=0,scrollTarget=0;
    Clock snapAfter=0;
    Share share;
    vector<File> files;
    std::set<string> selected;
    string pressedId;
    int page=0, peers=0, hot=Nothing, down=Nothing, focus=-1;
    Tab tab=Shelf;
    Edge edge=Top;
    unsigned shortcut=0;
    bool registered=false,ole=false,dropTarget=false,dragging=false,dropping=false;
    bool visible=false,opening=false,hover=false,busy=false,animated=true,lockout=false;
    bool outsideClick=false;
    bool expanded=false;
    float progress=0,origin=0,detail=0,detailOrigin=0;
    float warmth[End]={},switches[3]={};
    Clock changed=0;
    float bodyHeight() const {return inviteUntil?206:height+detailHeight*detail;}
    float width() const {return pos.width();}
    float detailWidth() const {return std::min(width(),detailMaxWidth);}
    float start() const {return (width()-detailWidth())/2;}
    float end() const {return start()+detailWidth();}
    bool detailed() const {return expanded && detail>.985f;}
    Clock inviteUntil=0,began=0,entered=0,exited=0,updated=0,toastUntil=0,lastFrame=0;
    HMONITOR tracked=nullptr;
    POINT press={};
    uint64_t revision=UINT64_MAX;
    wstring status,toast;
    RectF viewport() const {return RectF(gutter,36,width()-2*gutter,83);}
    int placeholders() const {return std::max(0,int(MI_HUB_MIN_UNITS)-pos.layout.units);}
    int slots() const {return pos.layout.count+placeholders();}
    int target(int index) const {
        int kind=mi_hub_id(pos.layout.order,index);
        if(!kind)return Layout+index-pos.layout.count;
        return kind==DevicesModule?Devices:kind==StorageModule?Storage:TabBase+kind-1;
    }
    RectF module(int kind) const {
        const auto &layout=pos.layout;
        int index=mi_hub_index(layout.order,kind);
        if(index<0)return {};
        RectF r(float(mi_hub_x(layout,index,scroll)),36,float(mi_hub_width(layout,index)),83);
        // While gliding, all tiles travel together. At a unit boundary a
        // partially visible shelf becomes a complete, narrower shelf.
        if(kind==ShelfModule && scroll==roundf(scroll/unit)*unit && !r.Intersect(viewport()))return {};
        return r;
    }
    int firstPreview(const RectF &shelf,int slots) const {
        auto &layout=pos.layout;
        double x=mi_hub_x(layout,mi_hub_index(layout.order,ShelfModule),scroll);
        int hidden=int(lround((shelf.X-x)/unit));
        return std::clamp(hidden*2,0,std::max(0,int(files.size())-slots));
    }
    RectF rect(int id) const {
        if(inviteUntil)return id==DismissInvite?RectF(width()/2-74,154,148,32):RectF();
        if(id==Settings)return RectF(width()-57,1,34,32);
        if(id>=Layout && id<Layout+placeholders())
            return RectF(gutter+unit*(pos.layout.units+id-Layout)+9,45,unit-18,65);
        if(id==Devices || id==Storage || (id>=TabBase && id<TabBase+TabCount)) {
            auto r=module(id==Devices?DevicesModule:id==Storage?StorageModule:id-TabBase+1);
            if(r.Width)r.Inflate(-4,0);
            return r;
        }
        if(id==Browse || id==Empty || (id>=PreviewBase && id<End)) {
            RectF shelf=module(ShelfModule);
            if(!shelf.Width)return {};
            if(id==Browse)return RectF(shelf.GetRight()-36,37,32,30);
            RectF row(shelf.X+9,70,shelf.Width-18,40);
            if(id==Empty)return files.empty() || dropping?row:RectF();
            int slots=int(shelf.Width/unit)*2-1;
            int i=id-PreviewBase-firstPreview(shelf,slots);
            if(!dropping && i>=0 && i<slots && size_t(id-PreviewBase)<files.size()) {
                float step=(row.Width+8)/slots;
                return RectF(row.X+step*i,row.Y,step-8,row.Height);
            }
            return {};
        }
        const float left=start(),right=end(),body=detailWidth();
        if(id==Collapse)return RectF(right-60,139,32,32);
        if(tab==Shelf) {
            if(id==Add && (files.empty() || dropping))return RectF(left+28,179,body-56,120);
            if(id>=TileBase && id<TileBase+pageSize) {
                int i=id-TileBase;
                float step=(body-48)/4;
                if(size_t(page*pageSize+i)<files.size())return RectF(left+28+i%4*step,179+i/4*64,step-8,56);
            }
            if(id==Back && page>0)return RectF(right-185,139,32,32);
            if(id==Next && size_t((page+1)*pageSize)<files.size())return RectF(right-101,139,32,32);
            if(id==Remove && !selected.empty())return RectF(right-286,139,92,32);
        } else if(tab==Display) {
            if(id==Cycle && model.displayCount>1)return RectF(left+21,139,280,32);
            if(id==Restore && model.restore)return RectF(right-187,139,118,32);
            if(id>=PortBase && id<PortBase+model.count) {
                int i=id-PortBase;
                int columns=std::min(4,model.count);
                float step=(body-48)/columns;
                return RectF(left+28+i%columns*step,179+i/columns*64,step-8,model.count<=4?120:56);
            }
        } else if(tab==Clipboard) {
            float step=(body-56)/3;
            if(id>=ClipBase && id<ClipBase+3)return RectF(left+32+(id-ClipBase)*step,181,step-8,123);
        }
        return {};
    }
    int hit(POINT p) const {
        if(pos.scale<=0)return Nothing;
        PointF mouse(p.x/pos.scale-pad,p.y/pos.scale-pos.insetY());
        if(inviteUntil)return rect(DismissInvite).Contains(mouse)?DismissInvite:Nothing;
        if(rect(Settings).Contains(mouse))return Settings;
        // Use the same viewport for clipping and hit tests, including partial
        // cards in motion. Nested actions precede their containing module.
        if(viewport().Contains(mouse)) {
            for(int id:{Browse,Empty,Layout,Layout2,Layout3,Devices,Storage})
                if(rect(id).Contains(mouse))return id;
            for(int id=PreviewBase;id<End;id++)if(rect(id).Contains(mouse))return id;
            for(int id=TabBase;id<TabBase+TabCount;id++)if(rect(id).Contains(mouse))return id;
            return Nothing;
        }
        if(!detailed() || mouse.Y<height)return Nothing;
        for(int id=PreviewBase-1;id>Nothing;id--) {
            if(id>=ClipBase && id<ClipBase+3 && !model.ready && !(model.enabled&(1<<(id-ClipBase))))continue;
            if(rect(id).Contains(mouse))return id;
        }
        return Nothing;
    }
    bool hasShelf() const {
        return mi_hub_index(pos.layout.order,ShelfModule)>=0 ||
               (expanded && tab==Shelf && mi_hub_index(pos.layout.order,StorageModule)>=0);
    }
    bool tile(int id) const {
        return ((id>=TileBase && id<TileBase+pageSize) || (id>=PreviewBase && id<End))
            && !rect(id).IsEmptyArea();
    }
    const File &file(int id) const {return files[id>=PreviewBase?id-PreviewBase:page*pageSize+id-TileBase];}
    void resetFiles() {
        revision=UINT64_MAX;
        files.clear(); selected.clear();
        status.clear(); toast.clear(); page=0; peers=0; inviteUntil=0;
    }
} ui;

void render();
void dismiss(bool immediate=false);
void refresh();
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
        for(size_t i=0;i<std::min<size_t>(ui.files.size(),pageSize);i++)HubIcons::prefetch(ui.files[i].name);
        ui.page=std::min(ui.page,ui.files.empty()?0:int((ui.files.size()-1)/pageSize));
        for(auto i=ui.selected.begin();i!=ui.selected.end();) {
            if(std::none_of(ui.files.begin(),ui.files.end(),[&](const File &f){return f.id==*i;}))
                i=ui.selected.erase(i);
            else ++i;
        }
    }
    ui.peers=mi_shelf_peers();
    ui.status=fromUtf8(mi_shelf_status());
}
void refresh() {
    HubSnapshot state={};
    if(ui.read && ui.read(&state)) {
        ui.model=state;
        if(!ui.opening || !ui.detailed() || ui.tab!=Clipboard || !ui.animated)
            for(int i=0;i<3;i++)ui.switches[i]=float((state.enabled>>i)&1);
        else for(int i=0;i<3;i++)
            if(ui.switches[i]!=float((state.enabled>>i)&1))SetTimer(ui.hwnd,animationTimer,15,NULL);
    }
    refreshFiles();
    if(ui.visible)render();
}


const Color ink=rgb(0xf5f6f8),sub=rgb(0xaaaeb9),highlight=rgb(0x78bdff),mint=rgb(0x60dfb6);
const Color surface=rgb(0x26282c),outlineColor=rgb(0xffffff,19),tint=rgb(0x20394e);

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
void glyph(Graphics &g,const WCHAR *icon,RectF r,float size,Color c) {
    label(g,icon,r,size,c,false,StringAlignmentCenter,L"Segoe MDL2 Assets");
}
void hover(Graphics &g,int target,float radius=9) {
    if(ui.warmth[target]>0 && !ui.rect(target).IsEmptyArea())
        flat(g,ui.rect(target),radius,rgb(0xffffff,BYTE(ui.warmth[target]*16)));
}
void arrow(Graphics &g,float x,float y,bool up,Color c=sub) {
    Pen pen(c,1.55f);pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);pen.SetLineJoin(LineJoinRound);
    int d=up?-2:2;
    PointF shape[]={{x-4,y-d},{x,y+d},{x+4,y-d}};
    g.DrawLines(&pen,shape,3);
}
void orbit(Graphics &g,float x,float y) {
    auto state=g.Save();g.TranslateTransform(x,y);g.RotateTransform(-32);
    Pen line(highlight,1.6f);
    g.DrawEllipse(&line,-11.5f,-5.8f,23.f,11.6f);
    SolidBrush core(highlight),moon(ink),back(rgb(0x0b0d10));
    g.FillEllipse(&core,-3.3f,-3.3f,6.6f,6.6f);
    g.FillEllipse(&back,4.6f,-7.6f,6.8f,6.8f);
    g.FillEllipse(&moon,5.7f,-6.5f,4.6f,4.6f);
    g.Restore(state);
}
void fileIcon(Graphics &g,float x,float y,Color c) {
    auto state=g.Save();g.TranslateTransform(x,y);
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
void drawFile(Graphics &g,const File &file,int id) {
    RectF r=ui.rect(id);
    const bool on=ui.selected.count(file.id),compact=id>=PreviewBase;
    r.Y-=ui.warmth[id]*1.6f;
    flat(g,r,compact?10:12,on?tint:surface,on?highlight:outlineColor);
    if(ui.warmth[id])flat(g,r,compact?10:12,rgb(0xffffff,BYTE(ui.warmth[id]*15)));
    size_t dot=file.name.find_last_of(L'.');
    float side=compact?20.f:24.f;
    RectF box(r.X+(compact?7:8),r.Y+(r.Height-side)/2,side,side);
    if(!HubIcons::draw(g,file.name,box))
        fileIcon(g,box.X+(side-15)/2,box.Y+(side-20)/2,sub);
    auto title=compact && dot!=wstring::npos && dot && dot+1<file.name.size()?file.name.substr(0,dot):file.name;
    if(compact) {
        label(g,title.c_str(),RectF(r.X+30,r.Y,r.Width-35,r.Height),12,ink);
        return;
    }
    label(g,title.c_str(),RectF(r.X+35,r.Y+6,r.Width-41,23),13,ink);
    WCHAR size[32];
    if(file.size>=1024*1024)swprintf(size,32,L"%.1f MB",file.size/1048576.);
    else if(file.size>=1024)swprintf(size,32,L"%.1f KB",file.size/1024.);
    else swprintf(size,32,L"%llu B",(unsigned long long)file.size);
    label(g,size,RectF(r.X+35,r.Y+27,r.Width-41,21),11.5f,sub,false,StringAlignmentNear,L"Segoe UI");
}
void dropZone(Graphics &g,RectF r) {
    Color c=ui.dropping || ui.hot==Add || ui.hot==Empty?highlight:sub;
    flat(g,r,11,ui.dropping?tint:rgb(0xffffff,7));
    GraphicsPath path;outline(path,r,11);
    Pen line(ui.dropping?highlight:rgb(0x48505a),1);line.SetDashStyle(DashStyleDash);
    g.DrawPath(&line,&path);
    glyph(g,L"\xE896",RectF(r.X+r.Width/2-65,r.Y,20,r.Height),15,c);
    label(g,ui.dropping?L"松开以暂存":L"拖入或添加文件",RectF(r.X+r.Width/2-37,r.Y,116,r.Height),13,c);
}
const WCHAR *currentInput() {
    for(int i=0;i<ui.model.count;i++)if(ui.model.ports[i].code==ui.model.current) {
        auto &item=ui.model.ports[i];return *item.shortName?item.shortName:item.label;
    }
    return ui.model.displayCount?L"未识别":L"未连接";
}
const WCHAR *clipboardSummary() {
    if(!ui.model.ready)return ui.model.enabled?L"等待连接":L"未连接";
    if(!ui.model.enabled)return L"已关闭";
    auto status=ui.model.clipStatus;
    if(wcsstr(status,L"失败") || wcsstr(status,L"无法") || wcsstr(status,L"检查") ||
       wcsstr(status,L"不可用") || wcsstr(status,L"不足"))return L"同步异常";
    if(ui.model.enabled==7)return L"全部同步";
    if(ui.model.enabled==MI_CLIP_IMAGE)return L"仅图片";
    if(ui.model.enabled==MI_CLIP_TEXT)return L"仅文本";
    if(ui.model.enabled==MI_CLIP_FILES)return L"仅文件";
    return L"部分同步";
}
void drawShelfPreview(Graphics &g,RectF slot,bool selected) {
    const float left=slot.X+9;
    WCHAR count[14];swprintf(count,14,L"%u",unsigned(ui.files.size()));
    label(g,count,RectF(left+68,37,30,30),13,sub,false,StringAlignmentNear,L"Segoe UI");
    arrow(g,left+84+7*float(wcslen(count)),52,selected,selected?highlight:sub);
    if(slot.Width>unit && !ui.status.empty() && ui.status!=L"暂存区已同步" && ui.status!=L"等待其他设备上线")
        label(g,ui.status.c_str(),RectF(left+117,37,slot.Width-166,30),11,highlight,false,StringAlignmentFar);
    hover(g,Browse);glyph(g,L"\xE710",ui.rect(Browse),15,ink);
    if(ui.files.empty() || ui.dropping)dropZone(g,ui.rect(Empty));
    else for(int id=PreviewBase;id<End;id++)if(ui.tile(id))drawFile(g,ui.file(id),id);
}
void drawStorage(Graphics &g,float left) {
    uint64_t bytes=0;
    for(auto &item:ui.files)bytes+=item.size;
    WCHAR text[32];
    if(bytes>=(1ull<<30))swprintf(text,32,L"%.1f GB",bytes/1073741824.);
    else if(bytes>=(1ull<<20))swprintf(text,32,L"%.1f MB",bytes/1048576.);
    else swprintf(text,32,L"%.0f KB",bytes/1024.);
    label(g,text,RectF(left-2,66,128,33),19,ink,true,StringAlignmentNear,L"Segoe UI");
    flat(g,RectF(left+1,102,116,4),2,rgb(0x393b43));
    if(bytes)flat(g,RectF(left+1,102,std::clamp(bytes/4294967296.f*116,4.f,116.f),4),2,mint);
}
void drawOverview(Graphics &g) {
    const auto &layout=ui.pos.layout;
    auto state=g.Save();
    RectF zone=ui.viewport();
    g.SetClip(zone,CombineModeIntersect);
    Pen rule(outlineColor,1);
    for(int i=0;i<layout.count;i++) {
        int kind=mi_hub_id(layout.order,i);
        RectF slot=ui.module(kind);
        if(!slot.IntersectsWith(zone))continue;
        if(i && slot.X>zone.X)g.DrawLine(&rule,slot.X,46.f,slot.X,108.f);
        int id=ui.target(i);
        bool selected=ui.expanded && (int(ui.tab)+1==kind || (kind==StorageModule && ui.tab==Shelf));
        Color accent=selected?highlight:sub;
        hover(g,id,13);
        float left=slot.X+9;
        sectionIcon(g,kind,left,44,accent);
        const WCHAR *title=kind==DisplayModule && *ui.model.name?ui.model.name:moduleNames[kind];
        label(g,title,RectF(left+21,37,130,30),13,accent);
        if(kind==ShelfModule) {
            drawShelfPreview(g,slot,selected);
        } else if(kind==DevicesModule) {
            const WCHAR *value=!ui.model.online?L"离线":*ui.model.peerAddress?ui.model.peerAddress:L"已连接";
            bool address=ui.model.online && *ui.model.peerAddress;
            label(g,value,RectF(left-2,68,134,42),address?15:19,ink,true,StringAlignmentNear,
                  address?L"Segoe UI":L"Microsoft YaHei UI");
            glyph(g,L"\xE76C",RectF(slot.GetRight()-31,74,22,32),12,sub);
        } else {
            if(kind==StorageModule)drawStorage(g,left);
            else {
                const WCHAR *value=kind==DisplayModule?currentInput():clipboardSummary();
                bool latin=kind==DisplayModule && wcsspn(value,L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .-/")==wcslen(value);
                label(g,value,RectF(left-2,68,129,42),latin?23:19,ink,true,StringAlignmentNear,
                      latin?L"Segoe UI":L"Microsoft YaHei UI");
            }
            arrow(g,slot.GetRight()-20,90,selected,accent);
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
        glyph(g,L"\xE710",RectF(r.X+r.Width/2-42,r.Y,18,r.Height),14,highlight);
        label(g,moduleNames[0],RectF(r.X+r.Width/2-18,r.Y,80,r.Height),13,c);
    }
    if(ui.focus>=0 && ui.focus<ui.slots()) {
        RectF r=ui.rect(ui.target(ui.focus));
        if(!r.IsEmptyArea()) {
            r.Inflate(-1,-1);
            GraphicsPath path;outline(path,r,12);
            Pen line(rgb(0x78bdff,176),1.2f);g.DrawPath(&line,&path);
        }
    }
    g.Restore(state);
    if(layout.maxScroll>0) {
        float x=ui.width()/2-70,thumb=140.f*layout.visible/layout.units;
        flat(g,RectF(x,123,140,2),1,rgb(0x33353c));
        flat(g,RectF(x+float((140-thumb)*ui.scroll/layout.maxScroll),123,thumb,2),1,rgb(0x888e9a));
    }
}
void drawShelf(Graphics &g) {
    wstring summary=Hub_Scope();
    if(!ui.share.active.empty())summary+=L"  ·  "+std::to_wstring(ui.peers+1)+L" 台在线";
    wstring message=ui.status;
    if(ui.share.root.empty())message=L"暂存目录不可用";
    else if(!ui.dropTarget)message=L"系统拖放不可用，可点击添加";
    if(message.empty())message=L"保留 7 天";
    summary+=L"  ·  "+message;
    label(g,summary.c_str(),RectF(ui.start()+28,139,ui.detailWidth()-(ui.selected.empty()?218:318),32),12.5f,sub);
    if(!ui.selected.empty()) {
        hover(g,Remove);
        WCHAR text[28];
        swprintf(text,28,L"移除 (%u)",unsigned(ui.selected.size()));
        label(g,text,ui.rect(Remove),12,rgb(0xffa699),false,StringAlignmentCenter);
    }
    if(ui.files.size()>pageSize) {
        hover(g,Back);hover(g,Next);
        WCHAR page[32];
        swprintf(page,32,L"%d / %d",ui.page+1,int((ui.files.size()+pageSize-1)/pageSize));
        label(g,page,RectF(ui.end()-153,139,52,32),12,sub,false,StringAlignmentCenter,L"Segoe UI");
        if(ui.page)glyph(g,L"\xE76B",ui.rect(Back),11,sub);
        if(!ui.rect(Next).IsEmptyArea())glyph(g,L"\xE76C",ui.rect(Next),11,sub);
    }
    if(ui.files.empty()||ui.dropping)dropZone(g,ui.rect(Add));
    else for(int i=TileBase;ui.tile(i);i++)drawFile(g,ui.file(i),i);
}
void drawDisplay(Graphics &g) {
    hover(g,Cycle);
    label(g,ui.model.displayCount?ui.model.name:L"等待显示器连接",RectF(ui.start()+28,139,238,32),13,ink,true);
    if(ui.model.displayCount>1)arrow(g,ui.start()+281,155,false);
    if(ui.model.restore) {
        hover(g,Restore);
        label(g,L"恢复本机桌面",ui.rect(Restore),12,highlight,false,StringAlignmentCenter);
    }
    for(int i=0;i<ui.model.count;i++) {
        const PopupItem &item=ui.model.ports[i];
        bool active=item.code==ui.model.current;
        RectF r=ui.rect(PortBase+i);
        if(ui.model.count<=4)r.Height=120;
        flat(g,r,12,active?tint:surface,active?highlight:outlineColor);
        hover(g,PortBase+i,11);
        const WCHAR *hint=item.code==ui.model.local?L"本机":item.code==ui.model.peer?L"对端":L"";
        if(active)glyph(g,L"\xE73E",RectF(r.GetRight()-28,r.Y+6,21,22),12,highlight);
        float cy=r.Y+r.Height/2;
        label(g,item.shortName[0]?item.shortName:item.label,RectF(r.X+8,cy-23,r.Width-16,26),
              15,active?highlight:ink,true,StringAlignmentCenter);
        label(g,*hint?hint:active?L"当前输入":L"切换",RectF(r.X+6,cy+2,r.Width-12,23),12,
              active?highlight:sub,false,StringAlignmentCenter);
    }
}
Color mix(Color a,Color b,float t) {
    auto channel=[&](int x,int y){return BYTE(lroundf(x+(y-x)*t));};
    return Color(255,channel(a.GetR(),b.GetR()),channel(a.GetG(),b.GetG()),channel(a.GetB(),b.GetB()));
}
void clipSymbol(Graphics &g,int kind,float x,float y,Color c) {
    auto state=g.Save();g.TranslateTransform(x,y);
    Pen line(c,1.7f);
    line.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    line.SetLineJoin(LineJoinRound);
    if(kind==MI_CLIP_IMAGE) {
        GraphicsPath frame;outline(frame,RectF(1,3,20,16),3);
        g.DrawPath(&line,&frame);
        SolidBrush sun(c);g.FillEllipse(&sun,5.f,6.f,3.5f,3.5f);
        PointF hills[]={{2,16},{7,12},{10,15},{15,9},{21,15}};
        g.DrawLines(&line,hills,5);
    } else if(kind==MI_CLIP_TEXT) {
        for(int i=0;i<4;i++)g.DrawLine(&line,1,4+i*5,i%2?14:21,4+i*5);
    } else {
        GraphicsPath doc;
        doc.AddLine(6,1,13,1);doc.AddLine(13,1,19,7);
        doc.AddArc(13,15,6,6,0,90);doc.AddArc(3,15,6,6,90,90);
        doc.AddArc(3,1,6,6,180,90);doc.CloseFigure();
        g.DrawPath(&line,&doc);
        PointF fold[]={{13,1},{13,7},{19,7}};g.DrawLines(&line,fold,3);
    }
    g.Restore(state);
}
RectF knob(RectF card,float fraction) {return RectF(card.GetRight()-52+18*fraction,202,16,16);}
void drawClipboard(Graphics &g) {
    static const WCHAR *titles[]={L"图片",L"文本",L"文件"};
    static const WCHAR *hints[]={L"截图和单张静态图片",L"可能含口令和验证码",L"超过 50 MB 时确认发送"};
    const Color primary=rgb(0xf6f7fa),muted=rgb(0xa7acb8);
    label(g,L"剪贴板同步",RectF(ui.start()+33,141,100,30),13,primary);
    label(g,ui.model.clipStatus,RectF(ui.start()+139,141,ui.detailWidth()-208,30),12,muted);
    for(int i=0;i<3;i++) {
        RectF r=ui.rect(ClipBase+i);
        bool canChange=(ui.model.enabled&(1<<i)) || ui.model.ready;
        float v=ui.switches[i],hovered=canChange?std::min(1.f,ui.warmth[ClipBase+i]):0;
        flat(g,r,13,mix(rgb(0x232428),rgb(0x32343a),hovered));
        clipSymbol(g,1<<i,r.X+17,199,mix(muted,highlight,v));
        label(g,titles[i],RectF(r.X+17,233,r.Width-28,24),15,primary,true);
        const WCHAR *caption=r.Width<180 && i==2?L"超过 50 MB 时确认":hints[i];
        label(g,caption,RectF(r.X+17,259,r.Width-24,24),12,muted);
        flat(g,RectF(r.GetRight()-54,200,38,20),10,mix(rgb(0x51535a),rgb(0x62d9b1),v));
        flat(g,knob(r,v),8,mix(canChange?primary:muted,rgb(0x14332b),v));
    }
}
void drawDetails(Graphics &g) {
    Pen line(outlineColor);
    g.DrawLine(&line,ui.start()+29,132.f,ui.end()-29,132.f);
    hover(g,Collapse);
    arrow(g,ui.end()-44,155,true);
    static void (*const modules[])(Graphics &)={drawShelf,drawDisplay,drawClipboard};
    static_assert(std::size(modules)==TabCount,"Every section needs a detail renderer");
    modules[ui.tab](g);
}
void drawHeader(Graphics &g) {
    auto state=g.Save();g.TranslateTransform(35,17);g.ScaleTransform(.8f,.8f);
    orbit(g,0,0);g.Restore(state);
    label(g,L"OrbitHub",RectF(49,1,130,32),13,ink,true,StringAlignmentNear,L"Segoe UI");
    SolidBrush dot(ui.model.online?mint:sub);
    g.FillEllipse(&dot,ui.width()-115,14.f,6.f,6.f);
    label(g,ui.model.online?L"已连接":L"离线",RectF(ui.width()-104,1,48,32),11.5f,sub);
    hover(g,Settings);
    state=g.Save();g.TranslateTransform(ui.width()-40,17);g.RotateTransform(ui.warmth[Settings]*26.f);
    glyph(g,L"\xE713",RectF(-15,-15,30,30),15,ui.hot==Settings?highlight:sub);
    g.Restore(state);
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

// A single mask for all modules grows out from the chosen screen edge.
// The body paint stays full resolution throughout; only the mask moves.
RectF silhouette(float p,const Placement &pos,float fullHeight) {
    float width=pos.width();
    float side=pos.anchor==Left||pos.anchor==Right;
    float w=(side?12:145)*(1-p)+width*p;
    float h=(side?76:12)*(1-p)+fullHeight*p;
    float x=side?(pos.anchor==Left?0:width-w):(pos.originX-72.5f)*(1-p);
    float y=side?(fullHeight-h)/2:pos.anchor==Bottom?fullHeight-h:0;
    return RectF(x,y,w,h);
}
void contour(GraphicsPath &path,RectF r,bool top) {
    float rr=std::min({26.f,r.Height*.45f,r.Width*.4f});
    if(!top) {outline(path,r,rr);return;}
    float x=r.X,y=r.Y,b=r.GetBottom(),end=r.GetRight();
    float shoulder=std::min(11.f,r.Height*.38f);
    path.AddBezier(x,y,x+shoulder*.62f,y,x+shoulder,y+shoulder*.38f,x+shoulder,y+shoulder);
    path.AddArc(x+shoulder,b-rr*2,rr*2,rr*2,180,-90);
    path.AddArc(end-shoulder-2*rr,b-2*rr,rr*2,rr*2,90,-90);
    path.AddBezier(end-shoulder,y+shoulder,end-shoulder,y+shoulder*.38f,end-shoulder*.62f,y,end,y);
    path.CloseFigure();
}
void textMode(Graphics &g) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeDefault);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
}
// Composite the partial entrance once per section. At rest we draw directly.
void phase(Graphics &g,void (*draw)(Graphics &),float t,float distance) {
    if(t<=0)return;
    if(t>=1) {draw(g);return;}
    float scale=ui.pos.scale,width=ui.width();
    float frameHeight=draw==drawHeader?34.f:draw==drawOverview?height:expandedHeight;
    int w=int(ceil(width*scale)),h=int(ceil(frameHeight*scale));
    Bitmap layer(w,h,PixelFormat32bppPARGB);
    {
        Graphics fg(&layer);fg.Clear(Color(0,0,0,0));textMode(fg);
        fg.ScaleTransform(scale,scale);draw(fg);
    }
    ColorMatrix alpha={};
    for(int i=0;i<5;i++)alpha.m[i][i]=(i==3?t:1.f);
    ImageAttributes attributes;attributes.SetColorMatrix(&alpha);
    RectF body=silhouette(ui.progress,ui.pos,ui.bodyHeight());
    float ratio=std::min(body.Width/width,body.Height/ui.bodyHeight());
    float x=body.X+(body.Width-width*ratio)/2;
    float y=body.Y+(body.Height-ui.bodyHeight()*ratio)/2+distance*(1-t)*ratio;
    g.DrawImage(&layer,RectF(x,y,w/scale*ratio,h/scale*ratio),0.f,0.f,float(w),float(h),UnitPixel,&attributes);
}
void paint(Graphics &g) {
    textMode(g);
    const auto b=silhouette(ui.progress,ui.pos,ui.bodyHeight());
    GraphicsPath body;contour(body,b,ui.pos.attached());
    for(int j=10;j>0;j--) {
        RectF shadow=b;shadow.Inflate(j*.84f,j*.68f);shadow.Y+=4;
        GraphicsPath line;contour(line,shadow,ui.pos.attached());
        SolidBrush fill(rgb(0x070812,(BYTE)(12-j*.96f)));g.FillPath(&fill,&line);
    }
    LinearGradientBrush base(PointF(0,-1),PointF(0,155),rgb(0x090a0b),rgb(0x191a1e));
    base.SetWrapMode(WrapModeTileFlipXY);
    g.FillPath(&base,&body);
    auto state=g.Save();g.SetClip(&body,CombineModeIntersect);
    if(ui.inviteUntil)phase(g,drawInvite,ease((ui.progress-.51f)/.49f),-14);
    else {
        phase(g,drawHeader,ease((ui.progress-.57f)/.43f),-8);
        phase(g,drawOverview,ease((ui.progress-.64f)/.36f),-14);
        if(ui.detail>0)phase(g,drawDetails,ease((ui.detail-.35f)/.65f),-18);
        if(!ui.toast.empty()) {
            flat(g,RectF(ui.width()/2-242,57,484,56),12,rgb(0x1a2838),rgb(0x3b536b));
            label(g,ui.toast.c_str(),RectF(ui.width()/2-230,57,460,56),13,ink,false,StringAlignmentCenter);
        }
    }
    g.Restore(state);
}
void render() {
    if(!ui.visible)return;
    RECT r=ui.pos.bounds(ui.bodyHeight());
    int w=r.right-r.left,h=r.bottom-r.top;
    if(w<1||h<1)return;
    HDC screen=GetDC(NULL);
    BITMAPINFO info={};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    void *bits=nullptr;
    HBITMAP bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&bits,NULL,0);
    if(bitmap) {
        {
            Bitmap canvas(w,h,w*4,PixelFormat32bppPARGB,static_cast<BYTE *>(bits));
            Graphics g(&canvas);g.Clear(Color(0,0,0,0));
            g.ScaleTransform(ui.pos.scale,ui.pos.scale);g.TranslateTransform(pad,ui.pos.insetY());
            paint(g);
        }
        HDC memory=CreateCompatibleDC(screen);
        HGDIOBJ old=SelectObject(memory,bitmap);
        SIZE size={w,h};POINT src={};
        POINT dest={r.left,r.top};
        BLENDFUNCTION alpha={AC_SRC_OVER,0,BYTE(255*ease(ui.progress*6)),AC_SRC_ALPHA};
        if(size.cx>0 && size.cy>0)
            UpdateLayeredWindow(ui.hwnd,screen,&dest,&size,memory,&src,0,&alpha,ULW_ALPHA);
        SelectObject(memory,old);DeleteDC(memory);DeleteObject(bitmap);
    }
    ReleaseDC(NULL,screen);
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
    ui.page=0;ui.selected.clear();
    if(count!=paths.size())notify(count?L"部分文件未能添加，请检查文件类型和剩余空间":L"暂时无法添加，请选择已下载的本地普通文件");
    else ui.toast.clear();
    refresh();
    return count!=0;
}
void kick();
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
    float target=float(mi_hub_reveal(layout,index,roundf(ui.scrollTarget/unit)*unit));
    if(target!=ui.scrollTarget)scrollTo(target);
}
void showDetails(Tab next,bool open,bool remember=true,int source=0);
void drawDrop(bool active) {
    ui.dropping=active;
    if(active) {
        ui.toast.clear();ui.focus=-1;
        revealModule(ShelfModule);
        if(ui.expanded) {showDetails(Shelf,true,false);return;}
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
UINT menuAtPointer(HWND owner,HMENU menu) {
    POINT p={};GetCursorPos(&p);
    SetForegroundWindow(owner);
    UINT id=TrackPopupMenu(menu,TPM_LEFTALIGN|TPM_TOPALIGN|TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,owner,NULL);
    DestroyMenu(menu);
    return id;
}
void chooseScope(HWND owner) {
    auto warning=[&](const WCHAR *text) {MessageBoxW(owner,text,L"暂存区",MB_ICONINFORMATION);};
    Share &s=ui.share;
    auto last=s.active,binding=s.peer;
    enum { UseLocal=1, UsePair, CreateGroup, JoinGroup, Invite };
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING|(s.mode==Local?MF_CHECKED:0),UseLocal,L"仅本机暂存");
    AppendMenuW(menu,MF_STRING|(s.mode==Paired?MF_CHECKED:0)|(s.canPair()?0:MF_GRAYED),
                UsePair,s.canPair()?L"与配对电脑同步":L"与配对电脑同步（需开启联动并配对）");
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING,CreateGroup,L"创建新共享组…");
    AppendMenuW(menu,MF_STRING,JoinGroup,L"加入共享组…");
    if(!last.empty())AppendMenuW(menu,MF_STRING,Invite,L"邀请其他设备…");
    UINT choice=menuAtPointer(owner,menu);
    if(!choice || last!=s.active)return;
    if(choice==Invite) {revealKey();return;}
    Mode next=choice==UseLocal?Local:choice==UsePair?Paired:Group;
    if(next==s.mode && next!=Group)return;
    if(next==Paired && !s.canPair())return;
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
    if(last!=s.active || (next==Paired && (!s.canPair() || binding!=s.peer))) {
        warning(L"设备已变化，请重新选择");return;
    }
    if(!s.persist(next,key))warning(L"未能保存同步设置，请重试");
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
    if(!ui.hwnd || ui.busy || ui.dragging)return;
    ui.busy=true;
    HMENU menu=CreatePopupMenu();
    if(edge) {
        for(unsigned i=0;i<std::size(edgeNames);i++)
            AppendMenuW(menu,MF_STRING|(ui.edge==i?MF_CHECKED:0),10+i,edgeNames[i]);
    } else {
        for(unsigned i=0;i<std::size(shortcuts);i++)
            AppendMenuW(menu,MF_STRING|(ui.shortcut==i?MF_CHECKED:0),30+i,shortcuts[i].name);
    }
    UINT choice=menuAtPointer(owner,menu);
    if(choice>=10 && choice<10+std::size(edgeNames)) {
        ui.edge=Edge(choice-10);
        save(L"HubEdge",ui.edge);
        ui.lockout=true;
    } else if(choice>=30 && choice<30+std::size(shortcuts)) {
        auto previous=ui.shortcut;
        changeShortcut(choice-30);
        if(shortcuts[ui.shortcut].key && !ui.registered) {
            changeShortcut(previous);
            MessageBoxW(owner,L"该快捷键已被占用，请选择另一个组合。",L"全局快捷键",MB_ICONINFORMATION);
        } else save(L"HubShortcut",ui.shortcut);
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
void kick() {
    ui.lastFrame=GetTickCount64();
    if(ui.animated)SetTimer(ui.hwnd,animationTimer,15,NULL);
}
void showDetails(Tab next,bool open,bool remember,int source) {
    if(open) {
        if(!source)source=next==Shelf && mi_hub_index(ui.pos.layout.order,ShelfModule)<0?StorageModule:int(next)+1;
        revealModule(source);
    }
    if(!open)ui.focus=-1;
    if(open && remember)save(L"HubTab",next);
    ui.tab=next;ui.hot=Nothing;ui.toast.clear();
    ui.expanded=open;
    ui.detailOrigin=ui.detail;
    ui.changed=GetTickCount64();
    if(!ui.animated)ui.detail=float(open);
    kick();refresh();
}
void choose(int id) {
    if(id>=Layout && id<=Layout3) {Hub_EditLayout(ui.hwnd);return;}
    if(id==Storage) {showDetails(Shelf,ui.tab!=Shelf || !ui.expanded,true,StorageModule);return;}
    if(id>=TabBase && id<TabBase+TabCount) {
        auto next=Tab(id-TabBase);
        showDetails(next,ui.tab!=next || !ui.expanded);return;
    }
    if(id==Add || id==Empty || id==Browse) {runModal(pickFiles);return;}
    if(id==Collapse) {showDetails(ui.tab,false);return;}
    if(id==Remove) {runModal(removeSelection);return;}
    if(id==DismissInvite) {dismiss(true);return;}
    if(id==Back || id==Next) {
        ui.page+=id==Back?-1:1;ui.hot=Nothing;render();return;
    }
    if(!ui.action)return;
    if(id>=ClipBase && id<ClipBase+3) {
        DWORD mask=1u<<(id-ClipBase);
        if(!(mask&ui.pressedModel.enabled) && !ui.pressedModel.ready)
            notify(L"请先在局域网联动中连接另一台电脑");
        else ui.action(HUB_CLIP,mask,&ui.pressedModel);
        refresh();return;
    }
    if(id==Cycle) {ui.action(HUB_CYCLE,0,&ui.pressedModel);refresh();return;}
    if(id>=PortBase && id<PortBase+ui.pressedModel.count) {
        dismiss();ui.action(HUB_INPUT,ui.pressedModel.ports[id-PortBase].code,&ui.pressedModel);return;
    }
    int action=id==Restore?HUB_RESTORE:id==Settings?HUB_SETTINGS:id==Devices?HUB_LINK:0;
    if(action) {dismiss(true);ui.action(action,0,&ui.pressedModel);}
}
// Cycle through the actual visual order, including settings links and empty
// cells. Moving focus never launches a modal editor or changes a setting.
void navigate(WPARAM key,bool reverse=false) {
    auto &layout=ui.pos.layout;
    bool activate=key==VK_DOWN || key==VK_SPACE || key==VK_RETURN;
    if(activate) {
        if(ui.focus<0) {
            int kind=int(pref(L"HubTab",TabCount-1))+1;
            ui.focus=mi_hub_index(layout.order,kind);
            if(ui.focus<0 && kind==ShelfModule)ui.focus=mi_hub_index(layout.order,StorageModule);
            if(ui.focus<0)ui.focus=0;
        }
    } else {
        int active=ui.focus;
        if(active<0 && ui.expanded)active=mi_hub_index(layout.order,int(ui.tab)+1);
        int count=ui.slots();
        ui.focus=active<0 ? (reverse?count-1:0) : (active+count+(reverse?-1:1))%count;
    }
    int kind=mi_hub_id(layout.order,ui.focus);
    if(kind)revealModule(kind);
    bool detail=kind==StorageModule || (kind>=ShelfModule && kind<=ClipboardModule);
    if(detail && (activate || ui.expanded)) {
        Tab next=kind==StorageModule?Shelf:Tab(kind-1);
        if(!ui.expanded || ui.tab!=next)showDetails(next,true,true,kind);
    } else if(activate && !detail && key!=VK_DOWN) {
        ui.pressedModel=ui.model;
        choose(ui.target(ui.focus));
    }
    render();
}
void scrollWheel(int delta,bool horizontal,POINT client) {
    if(!ui.opening || ui.busy || ui.inviteUntil || ui.dragging || ui.dropping || ui.down || !delta)return;
    if(!bodyContains(client))return;
    ui.focus=-1;
    float y=client.y/ui.pos.scale-ui.pos.insetY();
    if(ui.pos.layout.maxScroll>0 && (horizontal || y<height)) {
        // Precision wheels provide fractions of a detent. Accumulate them
        // during the gesture, then settle on a unit after the user pauses.
        float step=(horizontal?delta:-delta)*unit/WHEEL_DELTA;
        scrollTo(ui.scrollTarget+step);
        ui.snapAfter=GetTickCount64()+155;
    } else if(ui.detailed() && ui.tab==Shelf && y>=height) {
        int id=(horizontal?delta<0:delta>0)?Back:Next;
        if(!ui.rect(id).IsEmptyArea())choose(id);
    }
}
void snapScroll(Clock now) {
    if(ui.snapAfter && now>=ui.snapAfter) {
        ui.snapAfter=0;
        float target=roundf(ui.scrollTarget/unit)*unit;
        if(target!=ui.scrollTarget)scrollTo(target);
    }
}
float settle(float t) {
    if(t>=1)return 1;
    t*=7.6f;
    return 1-(1+t)*expf(-t);
}
void nextFrame() {
    Clock now=GetTickCount64();
    float t=ui.animated?std::min(1.f,(now-ui.began)/(ui.opening?360.f:210.f)):1.f;
    float eased=ui.opening?settle(t):ease(t);
    ui.progress=ui.origin+(float(ui.opening)-ui.origin)*eased;
    float blend=ui.animated?std::min(1.f,(now-ui.changed)/(ui.expanded?330.f:200.f)):1.f;
    ui.detail=ui.detailOrigin+(float(ui.expanded)-ui.detailOrigin)*(ui.expanded?settle(blend):ease(blend));
    float dt=std::min<float>(64,now-ui.lastFrame);ui.lastFrame=now;
    bool more=t<1 || blend<1;
    ui.scroll+=(ui.scrollTarget-ui.scroll)*(ui.animated?1-expf(-dt/44.f):1);
    if(fabsf(ui.scrollTarget-ui.scroll)<.2f)ui.scroll=ui.scrollTarget;
    else more=true;
    for(int i=0;i<3;i++) {
        float target=float((ui.model.enabled>>i)&1);
        ui.switches[i]+=(target-ui.switches[i])*(ui.animated?1-expf(-dt/50.f):1);
        if(fabsf(ui.switches[i]-target)<.008f)ui.switches[i]=target;
        else more=true;
    }
    for(int i=1;i<End;i++) {
        float target=ui.down==i?1.5f:ui.hot==i?1.f:0.f;
        auto &warmth=ui.warmth[i];
        warmth+=(target-warmth)*(ui.animated?1-expf(-dt/45.f):1);
        if(fabsf(warmth-target)<.012f)warmth=target;
        else more=true;
    }
    if(!more || (t==1 && !ui.opening)) {
        KillTimer(ui.hwnd,animationTimer);
        if(!ui.opening) {
            ui.visible=false;ui.progress=0;
            ShowWindow(ui.hwnd,SW_HIDE);return;
        }
    }
    render();
}
void animate(bool show) {
    ui.opening=show;ui.began=GetTickCount64();ui.origin=ui.progress;
    kick();nextFrame();
}
void dismiss(bool immediate) {
    if(!ui.visible)return;
    bool revealing=ui.inviteUntil!=0;
    ui.inviteUntil=0;ui.lockout=true;ui.entered=0;
    ui.dropping=false;ui.hot=ui.down=Nothing;ui.selected.clear();
    if(GetCapture()==ui.hwnd)ReleaseCapture();
    if(immediate || revealing) {
        ui.opening=false;ui.visible=false;ui.progress=0;
        KillTimer(ui.hwnd,animationTimer);
        ShowWindow(ui.hwnd,SW_HIDE);
    } else if(ui.opening)animate(false);
}
void present(HMONITOR monitor,bool hoverMode) {
    if(!ui.hwnd || ui.busy || ui.dragging)return;
    MONITORINFO m={};m.cbSize=sizeof m;
    if(!GetMonitorInfoW(monitor,&m))return;
    ui.pos=place(m,ui.edge,monitorDpi(monitor),ui.prefs.order,ui.prefs.shelfUnits);
    ui.scroll=ui.scrollTarget=0;ui.snapAfter=0;
    if(ui.pos.scale<=0)return;
    if(PopupIsOpen())PopupDismiss();
    ui.hover=hoverMode;ui.visible=true;ui.animated=motion();
    ui.entered=ui.exited=0; ui.hot=ui.down=Nothing;ui.focus=-1;
    ui.tab=Shelf;ui.expanded=false;ui.detail=ui.detailOrigin=0;ui.changed=0;
    ui.outsideClick=!!(GetAsyncKeyState(VK_LBUTTON)&0x8000);
    std::fill(std::begin(ui.warmth),std::end(ui.warmth),0.f);
    ui.updated=GetTickCount64();
    ui.model={};ui.page=0;ui.toast.clear();
    // Reset the hidden window geometry before showing an edge reveal. A
    // previous monitor's last cached bitmap must not flash during startup.
    if(!ui.progress)SetWindowPos(ui.hwnd,HWND_TOPMOST,ui.pos.area.left,ui.pos.area.top,
                                1,1,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    refresh();
    animate(true);
    ShowWindow(ui.hwnd,SW_SHOWNOACTIVATE);
    if(!hoverMode) {SetForegroundWindow(ui.hwnd);SetFocus(ui.hwnd);}
}
void poll() {
    if(ui.busy || ui.dragging || ui.dropping || ui.down!=Nothing || (!ui.visible && ui.edge==Off))return;
    Clock now=GetTickCount64();
    POINT p;if(!GetCursorPos(&p))return;
    if(!ui.visible) {
        if(!IsWindowEnabled(ui.owner) || PopupIsOpen())return;
        HMONITOR mon=MonitorFromPoint(p,MONITOR_DEFAULTTONULL);
        MONITORINFO m={};m.cbSize=sizeof m;
        if(!mon || !GetMonitorInfoW(mon,&m) ||
           !inTrigger(m.rcMonitor,ui.edge,panelScale(m,monitorDpi(mon)),p)) {
            ui.lockout=false;ui.entered=0;return;
        }
        if(ui.lockout)return;
        if(!ui.entered || mon!=ui.tracked) {ui.entered=now;ui.tracked=mon;return;}
        if(now-ui.entered>=160)present(mon,true);
        return;
    }
    if(!ui.opening)return;
    snapScroll(now);
    bool click=!!((GetAsyncKeyState(VK_LBUTTON)|GetAsyncKeyState(VK_RBUTTON))&0x8000);
    if(!ui.pos.covers(p,ui.bodyHeight())) {
        if(!ui.exited)ui.exited=now;
        if((ui.hover && now-ui.exited>210) || (click&&!ui.outsideClick)) {dismiss();return;}
    } else ui.exited=0;
    ui.outsideClick=click;
    if(ui.inviteUntil && now>=ui.inviteUntil) {dismiss(true);return;}
    if(!ui.toast.empty() && now>=ui.toastUntil)ui.toast.clear();
    if(now-ui.updated>=450) {ui.updated=now;refresh();}
}


// UpdateLayeredWindow already excludes zero-alpha pixels. The soft shadow
// also has nonzero alpha, so reject those pixels from native hit testing too.
bool bodyContains(POINT client) {
    if(ui.pos.scale<=0)return false;
    float x=client.x/ui.pos.scale-pad, y=client.y/ui.pos.scale-ui.pos.insetY();
    auto frame=silhouette(ui.progress,ui.pos,ui.bodyHeight());
    if(!frame.Contains(x,y))return false;
    GraphicsPath mask;contour(mask,frame,ui.pos.attached());
    return mask.IsVisible(x,y);
}
LRESULT CALLBACK panelProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    switch(msg) {
    case WM_NCHITTEST:
        ScreenToClient(h,&p);
        return ui.visible && ui.opening && bodyContains(p)?HTCLIENT:HTTRANSPARENT;
    case WM_TIMER:
        if(wp==pollTimer)poll();
        else if(wp==animationTimer)nextFrame();
        return 0;
    case WM_HOTKEY:
        if(wp==hotKeyId)Hub_Toggle();
        return 0;
    case WM_ACTIVATE:
        if(LOWORD(wp)==WA_INACTIVE && !ui.busy && !ui.dragging && !ui.dropping)dismiss();
        break;
    case WM_MOUSEMOVE: {
        if(!ui.opening)return 0;
        if(ui.tile(ui.down) && (wp&MK_LBUTTON) &&
           (abs(p.x-ui.press.x)>GetSystemMetrics(SM_CXDRAG) || abs(p.y-ui.press.y)>GetSystemMetrics(SM_CYDRAG))) {
            startDrag();return 0;
        }
        int id=ui.hit(p);
        if(ui.hot!=id || ui.focus>=0) {ui.focus=-1;ui.hot=id;kick();if(!ui.animated)nextFrame();}
        TRACKMOUSEEVENT t={sizeof t,TME_LEAVE,h,0};
        TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE: ui.hot=Nothing;kick();if(!ui.animated)nextFrame();return 0;
    case WM_LBUTTONDOWN: {
        if(ui.busy || !ui.opening || ui.progress<.995f)return 0;
        int id=ui.hit(p);
        if(ui.scroll!=ui.scrollTarget) {
            ui.scrollTarget=ui.scroll;ui.snapAfter=GetTickCount64()+155;
        }
        ui.focus=-1;ui.pressedModel=ui.model;ui.press=p;
        if(ui.tile(id)) {
            ui.pressedId=ui.file(id).id;
            if((wp&MK_CONTROL) && ui.selected.erase(ui.pressedId)) {render();return 0;}
            if(!(wp&MK_CONTROL) && !ui.selected.count(ui.pressedId))ui.selected.clear();
            ui.selected.insert(ui.pressedId);
        } else if(!id)ui.selected.clear();
        if(id)SetCapture(h);
        ui.down=id;kick();render();return 0;
    }
    case WM_CAPTURECHANGED: ui.down=Nothing;return 0;
    case WM_LBUTTONUP: {
        int id=ui.down;ui.down=Nothing;
        if(GetCapture()==h)ReleaseCapture();
        if(id && ui.opening && ui.hit(p)==id) {
            if(ui.tile(id)) {
                if(!(wp&MK_CONTROL) && ui.file(id).id==ui.pressedId)ui.selected={ui.pressedId};
                if(id>=PreviewBase) {ui.page=0;showDetails(Shelf,true);}
            } else choose(id);
        }
        render();return 0;
    }
    case WM_RBUTTONUP: {
        int id=ui.hit(p);
        if(!ui.busy && ui.opening && ui.tile(id)) {
            auto key=ui.file(id).id;
            if(!ui.selected.count(key))ui.selected={key};
            render();runModal(removeSelection);
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if(ScreenToClient(h,&p))scrollWheel(GET_WHEEL_DELTA_WPARAM(wp),msg==WM_MOUSEHWHEEL,p);
        return 0;
    case WM_KEYDOWN:
        if(ui.busy || !ui.opening || ui.dragging || ui.dropping || ui.down)return 0;
        if(wp==VK_ESCAPE) {if(ui.expanded)showDetails(ui.tab,false);else dismiss();return 0;}
        if(ui.inviteUntil)return 0;
        if(wp==VK_DOWN || wp==VK_SPACE || (wp==VK_RETURN && (ui.focus>=0 || !ui.expanded))) {
            navigate(wp);
            return 0;
        }
        if(wp==VK_UP) {
            ui.focus=-1;
            if(ui.expanded)showDetails(ui.tab,false);
            else render();
            return 0;
        }
        if(wp==VK_LEFT || wp==VK_RIGHT || wp==VK_TAB) {
            int previous=wp==VK_LEFT || (wp==VK_TAB && (GetKeyState(VK_SHIFT)&0x8000));
            navigate(wp,previous);return 0;
        }
        if(ui.tab==Shelf && ui.hasShelf()) {
            if(wp==VK_DELETE && !ui.selected.empty())runModal(removeSelection);
            else if(wp=='A' && (GetKeyState(VK_CONTROL)&0x8000)) {
                for(auto &file:ui.files)ui.selected.insert(file.id);
                render();
            } else if(wp==VK_RETURN)runModal(pickFiles);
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
    ui.share.load();ui.prefs.load();
    ui.edge=Edge(pref(L"HubEdge",Off));
    changeShortcut(pref(L"HubShortcut",DWORD(std::size(shortcuts)-1)));
    SetTimer(ui.hwnd,pollTimer,80,nullptr);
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
    if(ui.registered)UnregisterHotKey(ui.hwnd,hotKeyId);
    if(ui.dropTarget)RevokeDragDrop(ui.hwnd);
    if(ui.ole)OleUninitialize();
    DestroyWindow(ui.hwnd);ui.hwnd=nullptr;
    mi_shelf_stop();
    HubIcons::shutdown();
    if(ui.graphics)GdiplusShutdown(ui.graphics);
}
extern "C" const WCHAR *Hub_Shortcut(void) {
    if(!ui.hwnd)return L"工具台不可用";
    if(!shortcuts[ui.shortcut].key)return L"快捷键已关闭";
    return ui.registered?shortcuts[ui.shortcut].name:L"快捷键已占用，请重新选择";
}
extern "C" void Hub_ChooseHotkey(HWND owner) {triggerMenu(owner,false);}
extern "C" void Hub_ChooseEdge(HWND owner) {triggerMenu(owner,true);}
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
        swprintf(summary,64,L"%d 个模块 · 暂存区 %d 格",count,ui.prefs.shelfUnits);
    else swprintf(summary,64,L"%d 个模块",count);
    return summary;
}
extern "C" void Hub_EditLayout(HWND owner) {
    if(!ui.hwnd || ui.busy || ui.dragging || ui.dropping || ui.inviteUntil)return;
    ui.busy=true;
    auto next=ui.prefs;
    bool edited=HubEditor::show(owner,next.order,next.shelfUnits);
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
