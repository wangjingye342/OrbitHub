// Offscreen native-panel test. Uses in-memory shelf and peer test doubles.
// Does not launch the application, hook input, use the clipboard, register
// a hotkey, access DDC, open a network socket or change real preferences.
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <cassert>
#include <cstdio>
#include <windows.h>
#include <map>
#include <string>
#include <vector>

static std::map<std::wstring,std::vector<BYTE>> settings;
static LSTATUS readPreference(HKEY,LPCWSTR,LPCWSTR key,DWORD,LPDWORD,LPVOID out,LPDWORD length) {
    auto it=settings.find(key);
    if(it==settings.end())return ERROR_FILE_NOT_FOUND;
    assert(it->second.size()<=*length);
    *length=DWORD(it->second.size());memcpy(out,it->second.data(),*length);return 0;
}
static LSTATUS savePreference(HKEY,LPCWSTR,LPCWSTR key,DWORD,const void *p,DWORD length) {
    auto bytes=static_cast<const BYTE *>(p);
    settings[key]=std::vector<BYTE>(bytes,bytes+length);return 0;
}
#define RegGetValueW readPreference
#define RegSetKeyValueW savePreference
#include "../windows/hub.cpp"
#undef RegSetKeyValueW
#undef RegGetValueW

static vector<File> sample;
static vector<string> staged;
static uint64_t rev=1;
static int available=128;
static const char *fakeKey="0123456789abcdef0123456789abcdef";
static bool online=true;
static string configured,hint;
extern "C" {
BOOL PopupIsOpen(void){return FALSE;}
void PopupDismiss(void){}
void PopupGetTheme(UiTheme *t){t->dark=TRUE;}
BOOL RenameBox(HWND,const WCHAR *,const WCHAR *,const WCHAR *,WCHAR *,int){assert(false);return FALSE;}
void mi_clip_binding(char out[33],const char *pin,const char *) {strcpy(out,pin);}
const char *mi_shelf_pair_key(const char *){return fakeKey;}
const char *mi_shelf_new_key(void){return fakeKey;}
int mi_shelf_valid_key(const char *key){return key && strlen(key)==32 && strspn(key,"abcedf0123456789")==32;}
void mi_shelf_configure(const char*,const char*key,const char*ip){configured=key;hint=ip;}
void mi_shelf_stop(void){}
int mi_shelf_add(const char *path){staged.push_back(path);return 1;}
int mi_shelf_remove(const char*){assert(false);return 0;}
int mi_shelf_count(void){return int(sample.size());}
int mi_shelf_available(void){return available;}
const char *mi_shelf_id(int i){return sample.at(i).id.c_str();}
const char *mi_shelf_path(int i){static string value;value=clipitems::utf8(sample.at(i).path);return value.c_str();}
const char *mi_shelf_name(int i){static string value;value=clipitems::utf8(sample.at(i).name);return value.c_str();}
uint64_t mi_shelf_size(int i){return sample.at(i).size;}
int mi_shelf_peers(void){return online?1:0;}
uint64_t mi_shelf_revision(void){return rev;}
const char *mi_shelf_status(void){return online?"暂存区已同步":"等待其他设备上线";}
}

static CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
static void preview(const WCHAR *path,Tab tab,float scale,float progress=1) {
    ui.tab=tab==TabCount?Shelf:tab;ui.expanded=tab!=TabCount;
    ui.detail=ui.expanded?1:0;ui.progress=progress;
    for(int i=0;i<3;i++)ui.switches[i]=float((ui.model.enabled>>i)&1);
    float width=ui.width();
    ui.pos.anchor=Top;ui.pos.scale=scale;ui.pos.originX=width/2;
    Bitmap canvas(int(ceil((width+pad*2)*scale)),int(ceil((ui.bodyHeight()+pad)*scale)),PixelFormat32bppPARGB);
    {
        Graphics g(&canvas);
        g.Clear(rgb(0xe9edf3));
        g.ScaleTransform(scale,scale);
        g.TranslateTransform(pad,0);
        paint(g);
    }
    assert(canvas.Save(path,&png,nullptr)==Ok);
}
static void testPlacement() {
    for(RECT screen:{RECT{-2560,-180,0,900},RECT{0,0,1920,1080},RECT{900,-1080,3100,0},
                     RECT{-600,0,0,400}}) {
        MONITORINFO m={};m.cbSize=sizeof m;
        m.rcMonitor=m.rcWork=screen;m.rcWork.bottom-=48;
        for(UINT dpi:{96u,120u,144u,192u}) {
            for(Edge edge:{Top,TopLeft,TopRight,Left,Right,Bottom}) {
                auto pt=anchor(screen,edge);
                Placement p=place(m,edge,dpi);
                assert(inTrigger(screen,edge,p.scale,pt));
                assert(!inTrigger(screen,Off,p.scale,pt));
                assert(!inTrigger(screen,edge,p.scale,POINT{screen.left+20,screen.top+25}));
                assert(PtInRect(&p.corridor,pt));
                assert(p.area.left>=m.rcWork.left && p.area.top>=m.rcWork.top);
                assert(p.area.right<=m.rcWork.right && p.area.bottom<=m.rcWork.bottom);
                ui.pos=p;ui.scroll=ui.scrollTarget=0;ui.progress=1;ui.detail=0;ui.expanded=false;
                const float width=ui.width();
                auto small=p.bounds(height),large=p.bounds(expandedHeight);
                assert(small.bottom-small.top<=ceil((height+pad+p.insetY())*p.scale));
                assert(large.bottom-large.top>small.bottom-small.top);
                POINT body={LONG((pad+width/2)*p.scale),LONG((p.insetY()+height/2)*p.scale)};
                POINT shadow={body.x,LONG((p.insetY()+height+5)*p.scale)};
                POINT hidden={body.x,LONG((p.insetY()+height+44)*p.scale)};
                assert(bodyContains(body) && !bodyContains(shadow) && !bodyContains(hidden));
                assert(ui.hit(hidden)==Nothing);
                float w=0,h=0;
                for(float t:{0.f,.3f,.67f,.88f,1.f}) {
                    auto r=silhouette(t,p,height);
                    assert(r.Width>w && r.Height>h && r.X>=-.01f && r.Y>=-.01f);
                    assert(r.GetRight()<=width+.01f && r.GetBottom()<=height+.01f);
                    w=r.Width;h=r.Height;
                }
                ui.detail=1;ui.expanded=true;
                assert(bodyContains(hidden));
                for(Tab tab:{Shelf,Display,Clipboard}) {
                    ui.tab=tab;ui.expanded=true;ui.detail=1;
                    for(int id=Settings;id<End;id++) {
                        auto r=ui.rect(id); if(r.IsEmptyArea())continue;
                        if(r.Y<height && id!=Settings) {
                            bool visible=r.Intersect(ui.viewport());
                            if(!visible || r.Width<2)continue;
                        }
                        assert(r.X>=0 && r.Y>=0 && r.GetRight()<width && r.GetBottom()<expandedHeight);
                        POINT center={LONG((pad+r.X+r.Width/2)*p.scale),LONG((p.insetY()+r.Y+r.Height/2)*p.scale)};
                        if(id==TabBase+Shelf)center.y=LONG((p.insetY()+52)*p.scale);
                        assert(ui.hit(center)==id);
                    }
                }
            }
        }
    }
}
static void testMembership() {
    Share s;
    s.peer=s.grant="same";s.pair=fakeKey;s.link=true;
    assert(s.target().empty()); // local by default
    s.mode=Paired; assert(s.target()==s.pair);
    s.link=false;assert(s.target().empty());
    s.link=true;s.peer="replacement";assert(s.target().empty());
    s.mode=Group;s.group=fakeKey;s.link=false;assert(s.target()==fakeKey);
    assert(normalizedKey(L"01234567 89ABCDEF 01234567-89abcdef")==fakeKey);
    assert(normalizedKey(L"").empty());
    assert(normalizedKey(L"0123456789abcdef0123456789abcde!").empty());
    ui.share.root="private-test-shelf";ui.share.mode=Paired;ui.share.grant="same";
    Hub_UpdatePeer(TRUE,"same","unused","192.0.2.5");
    assert(configured==fakeKey && hint=="192.0.2.5");
    ui.files.push_back({"stale",L"only in previous shelf",L"C:\\sample",0});ui.selected.insert("stale");
    Hub_UpdatePeer(FALSE,"same","unused","");
    assert(configured.empty() && hint.empty() && ui.files.empty() && ui.selected.empty());
    Hub_UpdatePeer(TRUE,"same","unused","192.0.2.5");
    assert(configured==fakeKey);
    assert(ui.share.persist(Paired,{}));
    Share reboot;
    reboot.restoreGrant();assert(reboot.mode==Paired && reboot.grant=="same");
    Hub_UpdatePeer(TRUE,"someone-else","unused","192.0.2.7");
    reboot.restoreGrant();assert(reboot.mode==Local && reboot.grant.empty() && configured.empty());
    assert(ui.share.persist(Group,fakeKey));
    reboot.restoreGrant();assert(reboot.mode==Group && reboot.group==fakeKey);
    assert(save(L"HubTab",Display) && save(L"HubEdge",Right) && save(L"HubShortcut",2));
    assert(pref(L"HubTab",Clipboard)==Display && pref(L"HubEdge",Off)==Right && pref(L"HubShortcut",4)==2);
    assert(save(L"HubEdge",255) && pref(L"HubEdge",Off)==Top);
    assert(ui.share.persist(Paired,{}));
    Hub_UpdatePeer(TRUE,"someone-else","unused","192.0.2.7");
}
static void testKeyboard() {
    ui.animated=false;ui.opening=true;ui.expanded=false;ui.tab=Shelf;
    auto press=[](int key){panelProc(nullptr,WM_KEYDOWN,key,0);};
    assert(ui.bodyHeight()==height);
    press(VK_DOWN);assert(ui.expanded && ui.tab==Display);
    press(VK_RIGHT);assert(ui.expanded && ui.tab==Clipboard && pref(L"HubTab",TabCount-1)==Clipboard);
    press(VK_UP);assert(!ui.expanded && ui.bodyHeight()==height);
    press(VK_DOWN);assert(ui.expanded && ui.tab==Clipboard);
    showDetails(Shelf,true,false); // A drag must not overwrite the user's last selection.
    press(VK_UP);press(VK_DOWN);assert(ui.tab==Clipboard);
    press(VK_RIGHT);assert(ui.tab==Shelf);
    press(VK_LEFT);assert(ui.tab==Clipboard);
    assert(save(L"HubTab",77));
    press(VK_UP);press(VK_DOWN);assert(ui.tab==Shelf);
    ui.animated=true;ui.opening=false;ui.expanded=false;ui.detail=0;
}
static void testClipboardCards() {
    ui.tab=Clipboard;ui.detail=1;ui.expanded=true;ui.pos.scale=1;ui.pos.anchor=Top;
    for(int i=0;i<3;i++) {
        RectF r=ui.rect(ClipBase+i);
        auto left=knob(r,0),middle=knob(r,.5f),right=knob(r,1);
        assert(r.X==32+228*i && r.Y==181 && r.Width==220 && r.Height==123);
        assert(left.X<middle.X && middle.X<right.X && r.Contains(left) && r.Contains(right));
        POINT p={LONG(pad+r.X+174),207};
        ui.model.ready=false;ui.model.enabled=0;
        assert(ui.hit(p)==Nothing);
        ui.model.enabled=1<<i;assert(ui.hit(p)==ClipBase+i);
    }
    ui.model.ready=TRUE;ui.model.enabled=7;
    ui.detail=0;ui.expanded=false;ui.tab=Shelf;
}
static void testLayout() {
    auto was=ui.pos;auto layout=ui.prefs;
    MONITORINFO monitor={};
    monitor.rcWork=monitor.rcMonitor={0,0,1512,982};
    assert(place(monitor,Top,96,0x54321,3).layout.visible==6);
    LayoutPrefs custom={0x24513,3};
    assert(ui.prefs.persist(custom));
    LayoutPrefs saved;saved.load();
    assert(saved.order==custom.order && saved.shelfUnits==3);
    assert(wcsstr(Hub_LayoutName(),L"3 格"));
    assert(ui.prefs.persist({0,1}));
    saved.load();assert(!saved.order && saved.shelfUnits==1);
    assert(save(L"HubOrder",0x112) && save(L"HubShelfUnits",0));
    saved.load();assert(saved.order==defaultOrder && saved.shelfUnits==defaultShelfUnits);
    assert(ui.prefs.persist(layout));

    ui.animated=false;ui.opening=true;ui.detail=0;ui.expanded=false;
    ui.pos.anchor=Top;ui.progress=ui.pos.scale=1;
    auto setup=[](uint32_t order,int units,int width) {
        ui.pos.layout=mi_hub_layout(order,units,width);
        ui.scroll=ui.scrollTarget=0;ui.snapAfter=0;ui.focus=-1;
    };
    auto point=[](float x,float y) {return POINT{LONG(pad+x),LONG(y)};};
    auto hit=[&](float x,float y) {return ui.hit(point(x,y));};
    for(int n:{1,2,3}) {
        setup(defaultOrder,n,1920);
        assert(ui.width()==minWidth+unit*(n-1));
        for(int i=0;i<previews;i++)assert(ui.tile(PreviewBase+i)==(i<2*n-1));
        ui.detail=1;ui.expanded=true;
        for(Tab tab:{Shelf,Display,Clipboard}) {
            ui.tab=tab;
            for(int id=TileBase;id<PreviewBase;id++) {
                RectF r=ui.rect(id);
                if(r.IsEmptyArea())continue;
                assert(r.X>=ui.start()+28 && r.GetRight()<=ui.end()-28+.001f);
                assert(r.Width>=122 && r.Y>=height);
                assert(hit(r.X+r.Width/2,r.Y+r.Height/2)==id);
            }
        }
        ui.detail=0;ui.expanded=false;
    }

    setup(0,1,1920);
    assert(!ui.hasShelf() && ui.width()==minWidth && hit(ui.width()-40,17)==Settings);
    for(int i=0;i<3;i++)assert(hit(gutter+unit*(i+.5f),75)==Layout+i);
    assert(!ui.tile(PreviewBase) && ui.rect(Browse).IsEmptyArea());
    navigate(VK_DOWN);assert(!ui.expanded && ui.focus==0);
    navigate(VK_LEFT,true);assert(!ui.expanded && ui.target(ui.focus)==Layout3);
    setup(0x54,3,1920);
    assert(!ui.hasShelf() && hit(gutter+unit/2,65)==Devices && hit(gutter+unit*1.5f,65)==Storage);
    navigate(VK_RIGHT);assert(ui.focus==0 && ui.target(ui.focus)==Devices);
    assert(hit(gutter+unit*2.5f,65)==Layout);
    static int invoked=0;
    ui.action=[](int op,DWORD,const HubSnapshot *) {invoked=op;};
    navigate(VK_RETURN);assert(invoked==HUB_LINK);ui.action=nullptr;
    choose(Storage);assert(ui.tab==Shelf && ui.expanded && ui.hasShelf());
    choose(Collapse);assert(!ui.hasShelf());

    setup(0x54321,3,1920);
    assert(ui.width()==1084 && ui.pos.layout.maxScroll==unit);
    POINT track=point(300,80);
    assert(ui.hit(track)==PreviewBase+2);
    scrollWheel(-WHEEL_DELTA,false,track);
    assert(ui.scroll==unit && ui.hit(track)==PreviewBase+4);
    assert(ui.module(ShelfModule).Width==unit*2 && ui.module(ShelfModule).X==gutter);
    assert(!ui.tile(PreviewBase) && !ui.tile(PreviewBase+1));
    for(int i=2;i<5;i++) {
        auto r=ui.rect(PreviewBase+i);
        assert(r.X>=gutter && r.GetRight()<=gutter+2*unit);
        assert(hit(r.X+10,r.Y+10)==PreviewBase+i);
    }
    assert(hit(gutter+30,52)==TabBase+Shelf && hit(gutter+2*unit-20,52)==Browse);
    assert(hit(gutter-4,80)==Nothing && hit(ui.width()-gutter+4,80)==Nothing);
    assert(hit(ui.width()-gutter-26,80)==Storage);
    scrollWheel(-WHEEL_DELTA,true,track);assert(ui.scroll==0);
    scrollWheel(36,true,track);scrollWheel(36,true,track);
    assert(fabsf(ui.scroll-unit*.6f)<.1f);
    assert(hit(gutter-4,80)==Nothing && hit(ui.width()-gutter+4,80)==Nothing);
    snapScroll(ui.snapAfter);assert(ui.scroll==unit);
    scrollWheel(WHEEL_DELTA,false,track);assert(ui.scroll==0);
    scrollWheel(WHEEL_DELTA,true,point(4,80));assert(!ui.scroll); // shoulder
    revealModule(StorageModule);assert(ui.scroll==unit);
    revealModule(ShelfModule);assert(!ui.scroll);

    setup(custom.order,3,900);
    assert(ui.pos.layout.visible==3);
    assert(ui.module(ShelfModule).Width==unit*2 && ui.tile(PreviewBase) && !ui.tile(PreviewBase+3));
    scrollWheel(3*WHEEL_DELTA,true,track);
    assert(ui.module(ShelfModule).Width==unit && !ui.tile(PreviewBase) && ui.tile(PreviewBase+4));
    assert(save(L"HubTab",Display));
    navigate(VK_DOWN);assert(ui.tab==Display && ui.scroll==unit*4);
    navigate(VK_RIGHT);assert(ui.tab==Clipboard && ui.scroll==0);
    navigate(VK_RIGHT);assert(ui.tab==Shelf && ui.scroll==unit);
    navigate(VK_LEFT,true);assert(ui.tab==Clipboard && ui.scroll==0);
    choose(Collapse);
    setup(0x2,1,900);navigate(VK_DOWN);
    assert(ui.tab==Display && ui.expanded); // remembered clipboard is hidden
    choose(Collapse);ui.tab=Shelf;
    ui.animated=true;ui.opening=false;ui.pos=was;
}
static void testOle() {
    const vector<wstring> files={L"C:\\Example\\中文 文件.pdf",L"D:\\Example\\notes.txt"};
    auto data=new DragFiles(files);
    assert(data->QueryContinueDrag(FALSE,MK_LBUTTON)==S_OK);
    assert(data->QueryContinueDrag(TRUE,MK_LBUTTON)==DRAGDROP_S_CANCEL);
    assert(data->QueryContinueDrag(FALSE,0)==DRAGDROP_S_DROP);
    FORMATETC fmt=hdropFormat();fmt.cfFormat=CF_UNICODETEXT;
    assert(data->QueryGetData(&fmt)==DV_E_FORMATETC);
    vector<wstring> received;
    assert(extractFiles(data,received) && received==files);
    // Exercise the exact conversion and enqueue path used by Drop.
    available=1;
    assert(!stage(received) && staged.empty() && ui.toast==L"暂存区剩余位置不足，请先移除部分文件");
    available=2;
    assert(stage(received));
    assert(staged.size()==2 && staged[0]==clipitems::utf8(files[0]) && staged[1]==clipitems::utf8(files[1]));
    auto more=new DragFiles(vector<wstring>(33,files.front()));
    vector<wstring> invalid;
    assert(!extractFiles(more,invalid) && invalid.empty());
    more->Release();data->Release();
}
int main() {
    GdiplusStartupInput input;ULONG_PTR token=0;
    assert(GdiplusStartup(&token,&input,nullptr)==Ok);
    ui.hwnd=(HWND)1;ui.registered=ui.dropTarget=true;
    ui.model.displayCount=2;ui.model.online=ui.model.ready=TRUE;
    ui.model.current=ui.model.local=16; ui.model.peer=15; ui.model.enabled=7;
    wcscpy(ui.model.name,L"泰坦军团");
    wcscpy(ui.model.clipStatus,L"已发送图片");
    wcscpy(ui.model.peerAddress,L"192.0.2.7");
    const PopupItem ports[]={{16,L"DisplayPort",L"DP"},{17,L"HDMI 1",L"HDMI 1"},{18,L"HDMI 2",L"HDMI 2"},
        {15,L"USB-C",L"USB-C"},{1,L"VGA",L"VGA"},{2,L"DVI",L"DVI"},{3,L"自定义",L"自定义"},{4,L"会议室",L"会议室"}};
    memcpy(ui.model.ports,ports,sizeof ports);
    testMembership();testKeyboard();testClipboardCards();testOle();
    ui.focus=-1; // A fresh reveal has no keyboard selection.
    ui.model.count=4;
    preview(L"hub-empty.png",TabCount,1);
    sample={{"one",L"项目简报.pdf",L"C:\\one",5201200},{"two",L"设计稿.png",L"C:\\two",420117},
        {"three",L"产品资料.zip",L"C:\\three",90100123},{"four",L"会议记录.docx",L"C:\\four",104323}};
    rev++;refreshFiles();
    Clock deadline=GetTickCount64()+2000;
    for(auto &f:sample)while(!HubIcons::ready(f.name) && GetTickCount64()<deadline)Sleep(10);
    preview(L"hub-preview.png",TabCount,2);
    preview(L"hub-preview-wide.png",TabCount,1.08f);
    preview(L"hub-progress.png",TabCount,1,.76f);
    preview(L"hub-shelf.png",Shelf,1);
    ui.model.count=4;
    preview(L"hub-display.png",Display,1);
    preview(L"hub-clipboard.png",Clipboard,1);
    sample.push_back({"five",L"数据.csv",L"C:\\five",1234});sample.push_back({"six",L"照片.jpeg",L"C:\\six",3456789});
    sample.push_back({"seven",L"资料.txt",L"C:\\seven",2345});
    sample.push_back({"eight",L"笔记.md",L"C:\\eight",4567});sample.push_back({"nine",L"草图.png",L"C:\\nine",4});
    rev++;refreshFiles();ui.model.restore=TRUE;
    deadline=GetTickCount64()+2000;
    for(size_t i=4;i<8;i++)while(!HubIcons::ready(sample[i].name) && GetTickCount64()<deadline)Sleep(10);
    testLayout();
    ui.pos.layout=mi_hub_layout(0,1,1920);
    preview(L"hub-no-modules.png",TabCount,1);
    ui.pos.layout=mi_hub_layout(0x23,1,1920);
    preview(L"hub-add.png",TabCount,1);
    ui.pos.layout=mi_hub_layout(defaultOrder,1,1920);
    preview(L"hub-single.png",TabCount,1);
    preview(L"hub-single-clipboard.png",Clipboard,1);
    preview(L"hub-single-display.png",Display,1);
    ui.selected={"one"};
    preview(L"hub-single-shelf.png",Shelf,1);
    ui.selected.clear();
    ui.pos.layout=mi_hub_layout(defaultOrder,3,1920);
    preview(L"hub-triple.png",TabCount,1);
    ui.pos.layout=mi_hub_layout(0x54321,3,1920);
    preview(L"hub-overflow.png",TabCount,1);
    ui.scroll=ui.scrollTarget=unit;
    preview(L"hub-scrolled.png",TabCount,1);
    preview(L"hub-scrolled-display.png",Display,1);
    ui.scroll=ui.scrollTarget=0;
    ui.selected={"one"};
    for(int i=0;i<=8;i++) {
        ui.model.count=i;ui.page=i%2;testPlacement();
    }
    sample.clear();rev++;refreshFiles();assert(ui.selected.empty() && ui.page==0);
    HubIcons::shutdown();
    GdiplusShutdown(token);
    puts("Hub variants, scrolling, navigation, geometry, consent, copy-only drag data, grouping, selection and hit targets passed.");
}
