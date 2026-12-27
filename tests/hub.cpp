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
static UINT_PTR runningTimer=0;
static UINT_PTR armTimer(HWND,UINT_PTR id,UINT,TIMERPROC) {return runningTimer=id;}
static BOOL stopTimer(HWND,UINT_PTR id) {if(id==runningTimer)runningTimer=0;return TRUE;}
#define SetTimer armTimer
#define KillTimer stopTimer
#define GetClipboardSequenceNumber() 100u
#include "../windows/hub.cpp"
#undef GetClipboardSequenceNumber
#undef SetTimer
#undef KillTimer
#undef RegSetKeyValueW
#undef RegGetValueW

static vector<File> sample;
static vector<string> staged;
static uint64_t rev=1;
static int available=128;
static const char *fakeKey="0123456789abcdef0123456789abcdef";
static bool online=true;
static int picked=-1,optionCount,initial;
static string configured,hint,deskTrust,deskHint,deskBinding;
extern "C" {
int HandoffLocal(){return 2;}
int HandoffKeyboardLocal(){return 1;}
int HandoffMouse(){return 1;}
int HandoffDwell(){return 1;}
BOOL HandoffOwnsEdge(HMONITOR,const RECT*,POINT){return FALSE;}
void HandoffDeskDwell(int){}
void HandoffDeskTick(){}
void HandoffDeskPrompt(HWND){assert(false);}
void mi_desk_configure(const char*,const char*key,const char*ip,const char*,int,int,int,const char *binding){
    deskTrust=key;deskHint=ip;deskBinding=binding;
}
void mi_desk_screens(const MIDeskRect*,int){}
void mi_desk_stop(){}
int mi_desk_prompt(){return 0;}
int mi_desk_prefs(MIDeskPrefs*){return 0;}
void mi_desk_ack_prefs(const MIDeskPrefs*){}
void mi_device_screen_count_sync(int){}
int mi_device_sync(int,int local,const char*){return local;}
void HandoffResetGesture(){}
void ClipHud_Handoff(const WCHAR*,BOOL){assert(false);}
void UiGetTheme(UiTheme *t){t->dark=TRUE;}
int PickBox(HWND,const WCHAR *title,const WCHAR *const *items,int n,int selected){
    assert(title && *title && n>0);
    for(int i=0;i<n;++i)assert(items[i] && *items[i]);
    optionCount=n;initial=selected;
    return picked;
}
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
static void preview(const WCHAR *path,float scale,float progress=1) {
    ui.progress=progress;
    assert(ui.bodyHeight()==height);
    for(int i=0;i<3;i++)ui.keyLight[i]=float((ui.model.enabled>>i)&1);
    ui.voiceLight=ui.model.voiceEnabled?1.f:0.f;
    float width=ui.width();
    ui.pos.anchor=Top;ui.pos.scale=scale;ui.pos.originX=width/2;
    Bitmap canvas(int(ceil((width+pad*2)*scale)),int(ceil((ui.bodyHeight()+2*pad+(headerHint().empty()?0:hintSpace))*scale)),PixelFormat32bppPARGB);
    {
        Graphics g(&canvas);
        g.Clear(rgb(0xe9edf3));
        g.ScaleTransform(scale,scale);
        g.TranslateTransform(pad,ui.pos.insetY());
        paint(g);
    }
    assert(canvas.Save(path,&png,nullptr)==Ok);
}
static void testFrameClock() {
    // Isolated message-only window, never touches a running OrbitHub.
    OrbitMotion::FrameClock clock;
    HWND h=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(h);
    assert(!clock.request(nullptr,frameMessage));
    clock.configure(MonitorFromPoint(POINT{},MONITOR_DEFAULTTOPRIMARY));
    if(clock.request(h,frameMessage)) {
        auto receive=[&]() {
            MSG m={};const double until=OrbitMotion::nowMs()+2000;
            while(OrbitMotion::nowMs()<until) {
                if(PeekMessageW(&m,h,frameMessage,frameMessage,PM_REMOVE))return m.wParam;
                Sleep(1);
            }
            assert(false);return WPARAM(0);
        };
        assert(clock.request(h,frameMessage)); // coalesce an extra request
        const auto cancelled=receive();
        clock.stop();
        assert(!clock.consume(cancelled));
        assert(clock.request(h,frameMessage));
        assert(!clock.consume(cancelled));
        const auto current=receive();
        assert(current!=cancelled && clock.consume(current) && !clock.consume(current));
        assert(clock.request(h,frameMessage));
    }
    clock.shutdown();DestroyWindow(h);
}
static void testMotion() {
    const auto saved=ui.pos;
    assert(OrbitMotion::framePeriod(0)==OrbitMotion::framePeriod(60));
    assert(OrbitMotion::framePeriod(144)<7 && OrbitMotion::framePeriod(240)>4);
    for(Edge edge:{Bottom,Top,TopLeft,TopRight,Left,Right}) {
        MONITORINFO m={};m.rcMonitor=m.rcWork={0,0,2560,1080};
        const auto p=place(m,edge,96);
        auto previous=movingBody(0,p,height);
        // Sub-frame sampling catches changes of direction and endpoint snaps.
        for(int frame=1;frame<=300;frame++) {
            const float t=frame/300.f;
            const float progress=transition(0,true,t);
            auto b=movingBody(progress,p,height);
            assert(b.Width>=previous.Width-.001f && b.Height>=previous.Height-.001f);
            assert(opacityAt(progress)>=0 && opacityAt(progress)<=1);
            if(edge==Bottom)assert(b.Y<=previous.Y+.001f);
            if(p.fromTop())assert(b.Y>=previous.Y-.001f);
            if(edge==Left)assert(b.X>=previous.X-.001f);
            if(edge==Right)assert(b.X<=previous.X+.001f);
            assert(transition(progress,false,0)==progress);
            assert(transition(progress,true,0)==progress);
            previous=b;
        }
        assert(previous.X==0 && previous.Y==0 && previous.Width==p.width() && previous.Height==height);
    }
    assert(settle(180/openMs)>=interactiveAt && closeMs<openMs);
    PanelBuffer buffer;
    assert(buffer.prepare(768,138));
    HBITMAP b=buffer.bitmap;
    assert(buffer.prepare(768,138) && buffer.bitmap==b);
    assert(buffer.prepare(820,148) && buffer.width==820);
    buffer.clear();
    assert(!buffer.dc && !buffer.bitmap);
    ui.pos=saved;
}
static void motionSheet() {
    const auto saved=ui.pos;
    constexpr int rows=8;
    const int w=int(ui.width()+2*pad),h=int(height+2*pad);
    Bitmap canvas(w,rows*h,PixelFormat32bppPARGB);
    {
        Graphics g(&canvas);g.Clear(rgb(0xe9edf3));
        for(int i=0;i<rows;i++) {
            ui.progress=settle(i/float(rows-1));
            ui.pos.anchor=Bottom;ui.pos.originX=ui.width()/2;ui.pos.scale=1;
            Bitmap layer(w,h,PixelFormat32bppPARGB);
            {
                Graphics fg(&layer);fg.Clear(Color(0,0,0,0));
                fg.TranslateTransform(pad,pad);paint(fg);
            }
            ColorMatrix alpha={};
            for(int c=0;c<5;c++)alpha.m[c][c]=c==3?opacityAt(ui.progress):1.f;
            ImageAttributes a;a.SetColorMatrix(&alpha);
            g.DrawImage(&layer,Rect(0,i*h,w,h),0,0,w,h,UnitPixel,&a);
        }
    }
    ui.pos=saved;ui.progress=1;
    assert(canvas.Save(L"hub-motion.png",&png,nullptr)==Ok);
}
static void testTriggerAndDock() {
    const bool hover=ui.hover;
    ui.hover=true;
    assert(!ui.leaveExpired(1000,false) && !ui.leaveExpired(1099,false));
    assert(!ui.leaveExpired(1100,true)); // returning cancels the pending close
    assert(!ui.leaveExpired(1150,false) && !ui.leaveExpired(1249,false));
    assert(ui.leaveExpired(1250,false));
    ui.hover=false;
    assert(!ui.leaveExpired(2000,false) && !ui.exited); // shortcut or tray
    ui.hover=hover;
    MONITORINFO m={};m.cbSize=sizeof m;
    m.rcMonitor=m.rcWork={-2560,-180,0,900};
    for(const auto &size:HubTrigger::sizes)for(Edge edge:{Top,TopLeft,TopRight,Bottom,Left,Right}) {
        const auto pt=anchor(m.rcMonitor,edge);
        for(float scale:{1.f,1.08f,1.5f,2.f}) {
            const bool side=edge==Left || edge==Right;
            const LONG depth=lroundf(size.depth*scale),half=lroundf(size.span*scale*.5f);
            auto matches=[&](LONG along,LONG inward) {
                const auto sign=edge==Bottom || edge==Right?-1:1;
                POINT p={pt.x+(side?inward*sign:along),pt.y+(side?along:inward*sign)};
                return inTrigger(m.rcMonitor,edge,scale,p,size.span,size.depth);
            };
            assert(matches(0,depth-1) && !matches(0,depth));
            LONG extent=0;
            for(LONG i=-2*half;i<=2*half;i++)if(matches(i,0))extent++;
            assert(extent==2*half && !matches(-2*half-1,0));
            assert(!matches(0,-1));
        }
    }
    const auto before=ui.pos;
    const auto model=ui.model;
    ui.desktop=m;ui.dpi=96;
    ui.opening=ui.animated=ui.visible=true;ui.progress=1;
    for(Edge edge:{Top,Bottom,Left,Right}) {
        ui.edge=edge;
        ui.pos=place(m,edge,96);
        const auto initial=ui.pos.area;
        for(int count:{3,4,2,1,4,0,5}) {
            const auto oldWidth=ui.width();
            ui.model.count=count;fitInputs();
            const auto target=float(MI_HUB_FIXED_WIDTH+320+160+MI_HUB_VOICE_WIDTH+mi_hub_display_width(count));
            if(oldWidth!=target)assert(ui.dockProgress==0 && ui.width()==oldWidth);
            for(int frame=1;frame<=30;frame++) {
                const float last=ui.width();
                layoutInputs(ui.dockProgress=frame/30.f);
                assert(target>=oldWidth?ui.width()>=last:ui.width()<=last);
                assert(ui.rect(ClipBase).Width==MI_HUB_PITCH);
                const auto lastKey=ui.rect(VoiceKey);
                assert(lastKey.Width==MI_HUB_PITCH && lastKey.Height==keyHeight);
                assert(fabsf(lastKey.X-ui.rect(ClipBase+2).GetRight()-2*keyMargin)<.001f);
                assert(fabsf(ui.width()-lastKey.GetRight()-MI_HUB_MARGIN)<.001f);
                assert(lastKey.Y==MI_HUB_MARGIN && height-lastKey.GetBottom()==MI_HUB_MARGIN);
                if(edge==Left)assert(ui.pos.area.left==initial.left);
                else if(edge==Right)assert(ui.pos.area.right==initial.right);
                else assert(abs(ui.pos.area.left+ui.pos.area.right-initial.left-initial.right)<=1);
                if(count)assert(ui.rect(PortBase).Width==MI_HUB_PITCH);
            }
            assert(ui.width()==target);
            stopFrames();
        }
    }
    ui.model=model;ui.edge=Top;ui.desktop={};ui.pos=before;ui.visible=ui.opening=false;
}
static void testPlacement() {
    for(RECT screen:{RECT{-2560,-180,0,900},RECT{0,0,1920,1080},RECT{900,-1080,3100,0},
                     RECT{-600,0,0,400}}) {
        MONITORINFO m={};m.cbSize=sizeof m;
        m.rcMonitor=m.rcWork=screen;m.rcWork.bottom-=48;
        for(UINT dpi:{96u,120u,144u,192u}) {
            for(Edge edge:{Top,TopLeft,TopRight,Left,Right,Bottom}) {
                auto pt=anchor(screen,edge);
                Placement p=place(m,edge,dpi,defaultOrder,defaultShelfUnits,ui.model.count);
                assert(inTrigger(screen,edge,p.scale,pt));
                assert(!inTrigger(screen,Off,p.scale,pt));
                assert(!inTrigger(screen,edge,p.scale,POINT{screen.left+20,screen.top+25}));
                assert(PtInRect(&p.corridor,pt));
                assert(p.area.left>=m.rcWork.left && p.area.top>=m.rcWork.top);
                assert(p.area.right<=m.rcWork.right && p.area.bottom<=m.rcWork.bottom);
                ui.pos=p;ui.scroll=ui.scrollTarget=0;ui.progress=1;
                const float width=ui.width();
                auto small=p.bounds(height),large=p.bounds(inviteHeight);
                if(p.fromTop()) {
                    // Trimming the body must not move its top edge down.
                    assert(small.top==m.rcWork.top && p.insetY()==14);
                    assert(large.top==small.top && p.insetY(inviteHeight)==p.insetY());
                }
                assert(small.bottom-small.top<=ceil((height+2*pad+hintSpace)*p.scale));
                assert(large.bottom-large.top>small.bottom-small.top);
                POINT body={LONG((pad+width/2)*p.scale),LONG((p.insetY()+height/2)*p.scale)};
                POINT shadow={body.x,LONG((p.insetY()+height+5)*p.scale)};
                POINT hidden={body.x,LONG((p.insetY()+height+44)*p.scale)};
                assert(p.covers(pt,height)); // the gap over a floating capsule stays bridged
                assert(!bodyContains(POINT{body.x,LONG((p.insetY()-3)*p.scale)}));
                assert(!bodyContains(POINT{LONG((pad+3)*p.scale),LONG((p.insetY()+3)*p.scale)}));
                assert(!p.covers(POINT{small.left+body.x,small.top+LONG((p.insetY()+(edge==Bottom?-14:height+14))*p.scale)},height));
                assert(bodyContains(body) && !bodyContains(shadow) && !bodyContains(hidden));
                assert(ui.hit(hidden)==Nothing);
                float w=0,h=0;
                for(float t:{0.f,.3f,.67f,.88f,1.f}) {
                    auto r=silhouette(t,p,height);
                    assert(r.Width>w && r.Height>h && r.X>=-.01f && r.Y>=-.01f);
                    assert(r.GetRight()<=width+.01f && r.GetBottom()<=height+.01f);
                    w=r.Width;h=r.Height;
                }
                for(int id=Settings;id<End;id++) {
                    auto r=ui.rect(id); if(r.IsEmptyArea())continue;
                    if(id!=Settings && (!r.Intersect(ui.viewport()) || r.Width<2))continue;
                    assert(r.X>=0 && r.Y>=0 && r.GetRight()<width && r.GetBottom()<height);
                    POINT center={LONG((pad+r.X+r.Width/2)*p.scale),LONG((p.insetY()+r.Y+r.Height/2)*p.scale)};
                    assert(bodyContains(center));
                    assert(ui.hit(center)==id);
                }
                ui.inviteUntil=1;
                hidden.y=LONG((p.insetY(inviteHeight)+height+44)*p.scale);
                assert(bodyContains(hidden) && ui.bodyHeight()==inviteHeight);
                assert(ui.hit(body)==Nothing);
                ui.inviteUntil=0;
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
    assert(deskTrust==fakeKey && deskHint==hint && deskBinding=="same");
    ui.files.push_back({"stale",L"only in previous shelf",L"C:\\sample",0});ui.selected.insert("stale");
    Hub_UpdatePeer(FALSE,"same","unused","");
    assert(configured.empty() && hint.empty() && ui.files.empty() && ui.selected.empty());
    assert(deskTrust.empty() && deskHint.empty());
    Hub_UpdatePeer(TRUE,"same","unused","192.0.2.5");
    assert(configured==fakeKey);
    assert(ui.share.persist(Paired,{}));
    Share reboot;
    reboot.restoreGrant();assert(reboot.mode==Paired && reboot.grant=="same");
    Hub_UpdatePeer(TRUE,"someone-else","unused","192.0.2.7");
    reboot.restoreGrant();assert(reboot.mode==Local && reboot.grant.empty() && configured.empty());
    // Local shelf still permits a paired desk. A deliberately selected
    // invitation group is independent of the current display peer.
    assert(deskTrust==fakeKey && deskHint=="192.0.2.7" && deskBinding=="someone-else");
    const string group="123456789abcdef0123456789abcdef0";
    assert(ui.share.persist(Group,group));
    Hub_UpdatePeer(TRUE,"someone-else","unused","192.0.2.7");
    assert(configured==group && deskTrust==group && deskHint.empty() && deskBinding=="someone-else");
    Hub_UpdatePeer(FALSE,"","","");
    assert(deskTrust==group && deskHint.empty() && deskBinding.empty());
    assert(ui.share.persist(Group,fakeKey));
    reboot.restoreGrant();assert(reboot.mode==Group && reboot.group==fakeKey);
    picked=-1;
    auto oldWindow=ui.hwnd;ui.hwnd=(HWND)(intptr_t)1234;
    chooseScope(nullptr);
    assert(optionCount==5 && initial==-1 && ui.share.mode==Group);
    auto oldEdge=ui.edge;
    triggerMenu(nullptr,true);
    assert(!ui.busy && ui.edge==oldEdge && initial==int(oldEdge) && optionCount==7);
    triggerMenu(nullptr,false);
    assert(!ui.busy && initial==int(ui.shortcut) && optionCount==5);
    picked=Right;
    triggerMenu(nullptr,true);
    assert(!ui.busy && ui.edge==Right && pref(L"HubEdge",Off)==Right);
    picked=-1;ui.hwnd=oldWindow;ui.edge=oldEdge;ui.lockout=false;
    assert(save(L"HubEdge",Right) && save(L"HubShortcut",2));
    assert(pref(L"HubEdge",Off)==Right && pref(L"HubShortcut",4)==2);
    assert(save(L"HubEdge",255) && pref(L"HubEdge",Off)==Top);
    Hub_UpdatePeer(TRUE,"someone-else","unused","192.0.2.7");
    assert(ui.share.persist(Paired,{}));
    Hub_UpdatePeer(TRUE,"someone-else","unused","192.0.2.7");
}
static POINT point(float x,float y) {return {LONG(pad+x),LONG(ui.pos.insetY()+y)};}
static POINT middle(int id) {
    RectF r=ui.rect(id);
    assert(!r.IsEmptyArea());
    return point(r.X+r.Width/2,r.Y+r.Height/2);
}
static int invoked=0;
static DWORD chosen=0;
static void record(int op,DWORD value,const HubSnapshot *) {invoked=op;chosen=value;}
static void testControls() {
    ui.animated=false;ui.opening=true;ui.progress=1;ui.pos.scale=1;ui.pos.anchor=Top;
    const auto visible=ui.visible;
    ui.updated=123;ui.visible=false;Hub_ClipboardChanged();assert(ui.updated==123);
    ui.visible=true;Hub_ClipboardChanged();assert(!ui.updated);
    ui.visible=visible;
    ui.action=record;
    assert(!ui.showsClipboard());
    ui.visible=true;
    assert(ui.showsClipboard() && !ui.showClipHint());
    ui.hot=ClipHint;assert(ui.showClipHint());
    ui.hot=Nothing;
    ui.inviteUntil=1;assert(!ui.showsClipboard());ui.inviteUntil=0;
    ui.visible=false;
    assert(ui.hit(point(26,center),true)==Settings && ui.hit(point(26,center))==Settings);
    auto press=[](int key){panelProc(nullptr,WM_KEYDOWN,key,0);};
    press(VK_DOWN);assert(ui.focus==Settings);
    press(VK_RETURN);assert(invoked==HUB_SETTINGS);invoked=0;
    press(VK_RIGHT);assert(ui.focus==Browse);
    press(VK_RIGHT);assert(ui.focus==PortBase && !invoked);
    press(VK_DOWN);assert(ui.focus==PortBase+1 && !invoked);
    press(VK_UP);assert(ui.focus==PortBase && !invoked);
    press(VK_RETURN);assert(invoked==HUB_INPUT && chosen==16);
    invoked=0;ui.focus=ClipBase+1;
    panelProc(nullptr,WM_KEYDOWN,VK_RETURN,1L<<30);
    assert(!invoked);
    press(VK_SPACE);assert(invoked==HUB_CLIP && chosen==MI_CLIP_TEXT);
    for(int i=0;i<3;i++) {
        RectF r=ui.rect(ClipBase+i);
        auto key=r;
        auto up=HubArt::keyFace(key,0),pressed=HubArt::keyFace(key,1);
        assert(fabsf(key.Width-MI_HUB_PITCH)<.01f && key.Height==44);
        assert(r.Y==MI_HUB_MARGIN && r.GetBottom()==height-MI_HUB_MARGIN && HubArt::keyRadius==10);
        assert(r.Contains(key) && key.Contains(up) && key.Contains(pressed));
        assert(up.Width>=44 && up.Height>=44 && pressed.Y>up.Y && pressed.Width<up.Width);
        assert(fabsf((pressed.X+pressed.Width/2)-(up.X+up.Width/2))<.01f);
        ui.model.clipKind=1<<i;
        ui.model.ready=true;ui.model.enabled=0;
        assert(currentClipLabel()==clipNames[i]);
        for(float y:{r.Y+8,r.Y+29,r.Y+41})
            assert(ui.hit(point(r.X+r.Width/2,y))==ClipBase+i);
        ui.model.ready=false;ui.model.enabled=0;
        assert(ui.hit(middle(ClipBase+i))==ClipBase+i);
        ui.pressedModel=ui.model;choose(ClipBase+i);
        assert(invoked==HUB_LINK); // A standalone device needs a live peer to turn on.
        ui.model.clipShared=true;
        assert(ui.canToggle(ClipBase+i) && ui.clipIssue()); // Offline, still editable.
        ui.pressedModel=ui.model;choose(ClipBase+i);
        assert(invoked==HUB_CLIP && chosen==(1u<<i));
        ui.model.clipShared=false;
        ui.model.enabled=1<<i;assert(ui.hit(middle(ClipBase+i))==ClipBase+i);
        ui.pressedModel=ui.model;choose(ClipBase+i);
        assert(invoked==HUB_CLIP && chosen==(1u<<i));
    }
    ui.model.ready=TRUE;ui.model.enabled=7;
    ui.model.clipKind=0;
    assert(currentClipLabel().empty());
    assert(!ui.clipIssue());
    wcscpy(ui.model.clipStatus,L"不支持此内容");
    assert(ui.clipIssue());auto cm=actionsFor(ClipBase,ui.model);
    assert(cm.items.front().command==ClipLink);
    menuCommand(cm.items[0].command,ui.model);assert(invoked==HUB_CLIP_SETTINGS);
    auto shelf=actionsFor(Browse,ui.model);assert(shelf.items[1].command==ClipLink);
    auto devices=actionsFor(Devices,ui.model);
    menuCommand(devices.items.front().command,ui.model);assert(invoked==HUB_LINK);
    wcscpy(ui.model.clipStatus,L"已发送图片");
    for(int n=0;n<=8;n++) {
        ui.model.count=n;ui.inputStart=0;
        ui.pos.layout=mi_hub_layout_for_inputs(defaultOrder,defaultShelfUnits,1920,n);
        assert(ui.module(DisplayModule).Width==mi_hub_display_width(n));
        assert(ui.rect(ClipBase).Width==MI_HUB_PITCH);
        ui.model.restore=TRUE;
        assert(ui.available(DisplayHint)==(n==0));
        assert(ui.available(MoreInputs)==(n>4));
        // From the full-height margins to the last page, right-clicks
        // select the monitor menu. Blank spaces cannot send input changes.
        const auto band=ui.module(DisplayModule);
        auto checkContext=[&](){
            for(float y:{1.f,keyTop-2,center,height-keyTop+2,height-1})
                for(float x=band.X;x<band.GetRight();x+=2) {
                    auto pt=point(x,y);
                    const int id=ui.contextTarget(pt);
                    assert(displayTarget(id));
                    assert(actionsFor(id,ui.model).items.front().command==selectScreenBase);
                    if(id==DisplayHint && n)assert(ui.hit(pt)==Nothing);
                }
            assert(!displayTarget(ui.contextTarget(point(band.X-1,center))));
            assert(!displayTarget(ui.contextTarget(point(band.GetRight(),center))));
        };
        checkContext();
        for(int i=0;i<n;i++) {
            if(i && i%pageSize(n)==0){choose(MoreInputs);checkContext();}
            assert(ui.hit(middle(PortBase+i))==PortBase+i);
            const auto box=ui.rect(PortBase+i);
            assert(box.Width==MI_HUB_PITCH && box.Height==44 && box.Y==keyTop);
            if(i>ui.inputStart)assert(fabsf(box.X-ui.rect(PortBase+i-1).GetRight()-keyGap)<.001f);
            ui.pressedModel=ui.model;choose(PortBase+i);
            assert(invoked==HUB_INPUT && chosen==ui.model.ports[i].code && ui.bodyHeight()==height);
        }
        if(n>4)choose(MoreInputs);
        assert(ui.inputStart==0);
    }
    invoked=0;ui.pressedModel=ui.model;ui.pressedModel.ports[0].code=99;
    choose(PortBase);
    assert(!invoked); // Changed between press and release.
    ui.read=[](HubSnapshot *s,BOOL showType)->BOOL{assert(!showType);*s=ui.model;s->current=ui.model.ports[6].code;return TRUE;};
    refresh();
    assert(ui.inputStart==6 && ui.hit(middle(PortBase+6))==PortBase+6);
    choose(MoreInputs);refresh();assert(ui.inputStart==0);
    ui.read=nullptr;
    ui.model.current=16;ui.model.restore=FALSE;ui.model.count=4;
    ui.pos.layout=mi_hub_layout(defaultOrder,defaultShelfUnits,1920);
    for(int i=0;i<4;i++){
        assert(fabsf(ui.rect(PortBase+i).Width-MI_HUB_PITCH)<.01f);
        assert(ui.rect(PortBase+i).Height==ui.rect(ClipBase).Height);
        if(i<3)assert(ui.hit(point(ui.rect(PortBase+i).GetRight()+2,center))==PortBase+i+1);
    }
    // The voice key is a local toggle. It never opens pairing or changes clipboard consent.
    const auto oldModel=ui.model;
    ui.model.online=ui.model.ready=ui.model.clipShared=FALSE;
    ui.model.voiceEnabled=FALSE;
    invoked=0;ui.focus=ClipBase+2;
    navigate(VK_RIGHT);
    assert(ui.focus==VoiceKey && !invoked && ui.hit(middle(VoiceKey))==VoiceKey);
    assert(headerHint()==L"开启智能体语音播报" && ui.rect(VoiceKey).Width==ui.rect(ClipBase).Width);
    navigate(VK_SPACE);
    assert(invoked==HUB_VOICE && chosen==1 && ui.model.enabled==oldModel.enabled);
    ui.model.voiceEnabled=TRUE;
    assert(headerHint()==L"关闭智能体语音播报");
    auto voicePoint=middle(VoiceKey);
    invoked=0;ui.down=VoiceKey;ui.pressedModel=ui.model;
    panelProc(ui.hwnd,WM_LBUTTONUP,0,MAKELPARAM(voicePoint.x,voicePoint.y));
    assert(invoked==HUB_VOICE && chosen==0);
    auto voiceMenu=actionsFor(VoiceKey,ui.model);
    assert(voiceMenu.items[0].command==VoiceSettings);
    menuCommand(VoiceSettings,ui.model);assert(invoked==HUB_VOICE_SETTINGS);
    ui.model=oldModel;ui.focus=Nothing;
    const auto hintArea=point(ui.rect(ClipBase).X+MI_HUB_PITCH/2,keyTop-2);
    assert(ui.hit(hintArea,true)==ClipHint && ui.hit(hintArea)==Nothing);
    // Simulate release with the original target snapshot, without capturing
    // the desktop pointer or sending anything to an installed application.
    for(int id=PortBase;id<PreviewBase;id++) {
        if(id>=PortBase+ui.model.count && id<ClipBase)continue;
        auto at=middle(id);
        invoked=0;ui.down=id;ui.pressedModel=ui.model;
        panelProc(ui.hwnd,WM_LBUTTONUP,0,MAKELPARAM(at.x,at.y));
        if(id<ClipBase)assert(invoked==HUB_INPUT && chosen==ui.model.ports[id-PortBase].code);
        else assert(invoked==HUB_CLIP && chosen==(1u<<(id-ClipBase)));
        assert(ui.bodyHeight()==height);
    }
    ui.action=nullptr;ui.focus=Nothing;ui.animated=true;ui.opening=false;
}
// No badge may move a connector by even a subpixel. Outside the overlay
// the exact same outline must survive at each DPI, regardless of numbering.
static void testConnectorAxis() {
    const RectF key(2,2,35.5f,44);
    assert(HubArt::keyFace(key,0).Y==key.Y);
    for(float dpi:{1.f,1.08f,1.25f,2.f}) {
        constexpr int w=96,h=100;
        auto raster=[&](int family,int badge,int clip=-1) {
            vector<ARGB> bits(w*h);
            Bitmap b(w,h,4*w,PixelFormat32bppPARGB,reinterpret_cast<BYTE*>(bits.data()));
            Graphics g(&b);textMode(g);g.Clear(rgb(0x212329));g.ScaleTransform(dpi,dpi);
            if(clip>=0)hubkey::clip(g,key,clip,1,sub,rgb(0x212329));
            else hubkey::port(g,key,family,badge,sub,rgb(0x212329));
            g.Flush(FlushIntentionSync);
            return bits;
        };
        // Check the rendered outline independent of the badge and lamp.
        auto centered=[&](const vector<ARGB> &bits) {
            int left=w,top=h,right=0,bottom=0;
            for(int y=0;y<h;y++)for(int x=0;x<w;x++)if(Color(bits[y*w+x]).GetG()>96) {
                left=std::min(left,x);right=std::max(right,x);
                top=std::min(top,y);bottom=std::max(bottom,y);
            }
            assert(right>left && bottom>top);
            assert(fabsf((left+right)*.5f-(key.X+key.Width/2)*dpi)<=1);
            assert(fabsf((top+bottom)*.5f-(key.Y+key.Height/2)*dpi)<=1);
            return (right-left+1)/dpi;
        };
        for(int i=0;i<3;++i) {
            float width=centered(raster(0,0,i));
            assert(width>=17 && width<=21.5f);
        }
        for(int family:{hubkey::DP,hubkey::HDMI,hubkey::USBC}) {
            auto bare=raster(family,0);
            centered(bare);
            for(int n:{1,2}) {
                auto numbered=raster(family,n);
                int changes=0;
                for(int y=0;y<h;y++)for(int x=0;x<w;x++)if(bare[y*w+x]!=numbered[y*w+x]){
                    const float cy=key.Y+key.Height*.5f;
                    assert(x>21*dpi && x<37*dpi && y>(cy-15)*dpi && y<(cy-1)*dpi);
                    changes++;
                }
                assert(changes>40);
            }
        }
    }
}
static void previewTrayMenu() {
    auto menu=trayMenu();
    assert(menu.width<=170 && menu.height()<=170 && menu.items.size()==4);
    assert(!menu.selected() && menu.target(12,10)==-1);
    for(int action:{HUB_TRAY_OPEN,HUB_TRAY_SETTINGS,HUB_TRAY_RESCAN,HUB_TRAY_EXIT}) {
        menu.move(1);
        RectF row=menu.row(menu.hot);
        assert(menu.selected()==action && menu.target(20,row.Y+row.Height*.5f)==menu.hot);
    }
    assert(menu.items.back().separate);
    menu.move(1);assert(menu.selected()==HUB_TRAY_OPEN);
    for(float scale:{1.f,1.08f,2.f}) {
        const RECT work={-1920,0,0,1040};
        auto pos=HubMenu::place(menu,work,{-10,1060,-9,1061},scale);
        assert(pos.bounds.right<=0 && pos.bounds.bottom<=work.bottom);
        Bitmap canvas(pos.bounds.right-pos.bounds.left,pos.bounds.bottom-pos.bounds.top,PixelFormat32bppPARGB);
        {
            Graphics g(&canvas);
            g.Clear(rgb(0xe9edf3));g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            g.ScaleTransform(scale,scale);g.TranslateTransform(menu.margin,menu.margin);
            menu.draw(g);
        }
        if(scale==1)assert(canvas.Save(L"hub-tray-menu.png",&png,nullptr)==Ok);
    }
}
static void previewMenu() {
    const auto &model=ui.model;
    auto menu=actionsFor(DisplayHint,model);
    assert(menu.width<=224 && menu.height()<=135);
    assert(menu.items.size()==3 && menu.items.front().checked && !menu.items[1].checked);
    assert(menu.items.front().detail==L"对端 · USB-C");
    assert(menu.items[1].detail.empty());
    assert(actionsFor(PortBase,model).items.size()==menu.items.size());
    assert(menu.target(20,10)==-1 && menu.target(20,menu.height()-2)==-1);
    for(int i=0;i<int(menu.items.size());i++) {
        auto r=menu.row(i);assert(menu.target(30,r.Y+r.Height/2)==i);
    }
    for(RECT work:{RECT{-1920,0,0,1030},RECT{0,0,1920,1080},RECT{200,-240,680,0}}){
        for(float scale:{1.f,1.08f,2.f}){
            auto place=HubMenu::place(menu,work,{work.right-20,work.bottom-86,work.right-18,work.bottom},scale);
            assert(place.bounds.left>=work.left && place.bounds.right<=work.right);
            assert(place.bounds.top>=work.top && place.bounds.bottom<=work.bottom);
        }
    }
    menu.move(-1);assert(menu.selected()==displaySettingsCommand);
    menu.move(1);assert(menu.selected()==selectScreenBase);
    ui.action=record;invoked=0;menuCommand(menu.selected(),model);assert(!invoked);
    menu.move(1);menuCommand(menu.selected(),model);assert(invoked==HUB_SELECT_MONITOR && chosen==1);
    menuCommand(displaySettingsCommand,model);assert(invoked==HUB_DISPLAY_SETTINGS);
    ui.action=nullptr;
    HubSnapshot offline=model;offline.online=false;
    assert(actionsFor(DisplayHint,offline).items[0].detail.empty());
    HubSnapshot same=model;wcscpy(same.monitorNames[1],model.name);
    auto pair=actionsFor(DisplayHint,same);
    assert(pair.items[0].name!=pair.items[1].name);
    const auto group=ui.module(DisplayModule);
    ui.progress=1;
    auto renderMenu=[&](float scale,const WCHAR *file) {
        Bitmap canvas(int(ceil((ui.width()+2*pad)*scale)),int(ceil((height+2*pad+menu.height()+10)*scale)),PixelFormat32bppPARGB);
        {
            Graphics g(&canvas);g.Clear(rgb(0xe9edf3));g.ScaleTransform(scale,scale);g.TranslateTransform(pad,pad);
            paint(g);
            g.TranslateTransform(group.X+unit/2-menu.width/2,height+menu.margin);
            menu.draw(g);
        }
        assert(canvas.Save(file,&png,nullptr)==Ok);
    };
    renderMenu(2,L"hub-monitor-menu.png");
    renderMenu(1,L"hub-monitor-menu-small.png");
    renderMenu(1.08f,L"hub-monitor-menu-wide.png");
}
static void testMargins() {
    // Verify visible artwork, including the blank area in Orbit's SVG.
    const auto focus=ui.focus, hot=ui.hot;
    const auto depth=ui.keyDepth[Settings], heat=ui.warmth[Settings];
    ui.focus=ui.hot=Nothing;
    ui.keyDepth[Settings]=ui.warmth[Settings]=0;
    for(float scale:{1.f,1.08f,1.25f,2.f}) {
        const int w=int(ceilf(gutter*scale)), h=int(ceilf(height*scale));
        Bitmap mark(w,h,PixelFormat32bppPARGB);
        {
            Graphics g(&mark);
            g.Clear(Color(0,0,0,0));
            g.ScaleTransform(scale,scale);
            drawHeader(g);
        }
        int first=w,last=-1;
        for(int y=0;y<h;y++)for(int x=0;x<w;x++) {
            Color pixel;
            assert(mark.GetPixel(x,y,&pixel)==Ok);
            if(pixel.GetA()<128)continue;
            first=std::min(first,x);last=std::max(last,x);
        }
        assert(fabsf(first-MI_HUB_MARGIN*scale)<=1);
        assert(fabsf(last+1-(gutter-MI_HUB_MARGIN)*scale)<=1);
    }
    ui.focus=focus;ui.hot=hot;
    ui.keyDepth[Settings]=depth;ui.warmth[Settings]=heat;
}
static void testMaterial() {
    testMargins();
    testConnectorAxis();
    ui.status=L"暂存区同步中";ui.toast=L"等待同步";
    ui.hot=PortBase+1;assert(headerHint().find(L"HDMI 1")!=wstring::npos);
    ui.hot=ClipBase+1;ui.model.enabled=5;
    assert(headerHint().find(L"验证码")!=wstring::npos);
    ui.hot=Nothing;assert(headerHint()==ui.toast);
    ui.status.clear();ui.toast.clear();ui.model.enabled=7;
    assert(hubkey::badge(ui.model,0)==0 && hubkey::badge(ui.model,1)==1 &&
           hubkey::badge(ui.model,2)==2 && hubkey::badge(ui.model,3)==0);
    HubSnapshot alt=ui.model;
    std::swap(alt.ports[1],alt.ports[2]);
    assert(hubkey::badge(alt,1)==2 && hubkey::badge(alt,2)==1);
    alt.count=2;assert(hubkey::badge(alt,1)==0);
    alt.count=7;
    alt.ports[4]={27,L"Type C",L""};alt.ports[5]={28,L"DP",L""};
    alt.ports[6]={29,L"HDMI 3",L""};
    assert(hubkey::badge(alt,0)==1 && hubkey::badge(alt,5)==2);
    assert(hubkey::badge(alt,3)==1 && hubkey::badge(alt,4)==2);
    assert(hubkey::badge(alt,6)==3);
    assert(hubkey::family(15,L"Mac",nullptr,L"LHC907D")==hubkey::USBC);
    assert(hubkey::family(15,L"",nullptr,L"generic")==hubkey::DP);
    assert(hubkey::family(15,L"USB-C")==hubkey::USBC);
    assert(hubkey::family(17,L"HDMI 2.1")==hubkey::HDMI);
    for(int index=0;index<3;index++) {
        Bitmap icon(48,44,PixelFormat32bppPARGB);
        {
            Graphics g(&icon);g.Clear(Color(0,0,0,0));textMode(g);
            hubkey::clip(g,RectF(0,0,48,44),index,1,highlight,rgb(0x3d424b));
        }
        int colored=0;
        for(int y=0;y<44;y++)for(int x=0;x<48;x++) {
            Color c;assert(icon.GetPixel(x,y,&c)==Ok);
            if(c.GetA()>110 && c.GetB()>c.GetR()+38)colored++;
            if(y>34 || y<2 || x<3 || x>44)assert(!c.GetA());
        }
        assert(colored>55);
    }
    for(bool translucent:{true,false}) {
        ui.translucent=translucent;
        Bitmap canvas(int(ui.width()),int(height),PixelFormat32bppPARGB);
        {
            Graphics g(&canvas);g.Clear(Color(0,0,0,0));
            paint(g);
        }
        // No white bevel, hotspot or edge glow should cross the empty header.
        Color c,left,right;
        assert(canvas.GetPixel(200,int(moduleTop),&c)==Ok);
        assert(canvas.GetPixel(85,int(moduleTop),&left)==Ok && canvas.GetPixel(600,int(moduleTop),&right)==Ok);
        assert(left.GetValue()==c.GetValue() && right.GetValue()==c.GetValue());
        assert(translucent?(c.GetA()>200 && c.GetA()<255):c.GetA()==255);
    }
    ui.translucent=true;
    assert(panelRadius==14 && height==68 && HubArt::keyRadius==10);
    const auto ready=ui.model.ready;
    ui.model.ready=FALSE;
    Bitmap offline(int(ui.width()),int(height),PixelFormat32bppPARGB);
    {
        Graphics g(&offline);
        g.Clear(Color(0,0,0,0));
        textMode(g);
        drawOverview(g);
    }
    const auto group=groupBox(ui.module(ClipboardModule));
    const int mid=int(group.X+group.Width/2);
    Color dot;
    assert(offline.GetPixel(mid,int(keyTop/2)-1,&dot)==Ok && dot.GetA()>100);
    assert(offline.GetPixel(mid,int(keyTop)-1,&dot)==Ok && dot.GetA()<80);
    ui.model.ready=ready;
    assert(ui.hit(middle(Settings))==Settings && ui.rect(Settings).Width>=24);
    // The same contour controls painting and pointer hit testing.
    assert(!bodyContains(point(2,2)) && bodyContains(point(8,8)));
}
static void testSourceLamps() {
    const auto module=ui.module(DisplayModule);
    const auto saved=ui.model;
    const auto progress=ui.portChange;
    const auto previous=ui.previousPort;
    ui.portChange=1;
    ui.model.peer=15;
    ui.model.count=4;
    for(float scale:{1.f,1.08f,1.25f,2.f}) {
        const int w=int(ceil(module.Width*scale)),h=int(ceil(module.Height*scale));
        Bitmap frame(w,h,PixelFormat32bppPARGB);
        auto render=[&](DWORD current,BOOL online) {
            ui.model.current=current;ui.model.online=online;
            Graphics g(&frame);g.Clear(rgb(0x191a1e));textMode(g);
            g.ScaleTransform(scale,scale);
            g.TranslateTransform(-module.X,-module.Y);
            drawDisplay(g,module);
        };
        auto read=[&](int index,float dx=0.f,float dy=0.f) {
            auto r=ui.rect(PortBase+index);
            const float x=r.X+r.Width/2-module.X+dx;
            const float y=r.GetBottom()-HubArt::lampInset-module.Y+dy;
            Color c;assert(frame.GetPixel(int(x*scale),int(y*scale),&c)==Ok);
            return c;
        };
        auto blue=[](Color c){return c.GetB()>c.GetG()+10 && c.GetG()>130;};
        auto mint=[](Color c){return c.GetG()>c.GetB()+10 && c.GetG()>130;};
        auto apricot=[](Color c){return c.GetR()>c.GetG()+18 && c.GetG()>c.GetB()+25;};
        render(16,TRUE);
        assert(blue(read(0)) && blue(read(0,4.9f)) && mint(read(3)));
        const auto face=read(0,0,-30).GetValue();
        ui.previousPort=16;
        for(float step:{0.f,.25f,.5f,.75f,1.f}) {
            ui.portChange=step;
            render(15,TRUE);
            // A single solid stroke through the center, even mid-animation.
            for(int dx=-4;dx<=4;dx++) {
                auto c=read(3,float(dx));
                assert(c.GetG()>140 && !blue(c));
                if(!step)assert(mint(c));
                if(step==1)assert(apricot(c));
            }
            for(int dx:{-8,8})assert(read(3,float(dx)).GetG()<90);
        }
        assert(!blue(read(0)) && face==read(0,0,-30).GetValue());
        render(15,FALSE);
        assert(blue(read(3)));
        render(16,FALSE);
        assert(blue(read(0)) && read(3).GetValue()==face);
    }
    ui.model=saved;ui.portChange=progress;ui.previousPort=previous;
}

// Sample the same vector at editor and strip sizes. Changing state must
// animate the two eyes in place, never the outer shell or the antenna.
static void testAgentIcon() {
    for(float s:{.75f,1.f,1.08f,1.25f,1.5f,2.f}) {
        constexpr int extent=56,mid=extent/2;
        auto render=[&](float level){
            vector<ARGB> pixels(extent*extent);
            Bitmap b(extent,extent,4*extent,PixelFormat32bppPARGB,reinterpret_cast<BYTE*>(pixels.data()));
            Graphics g(&b);textMode(g);g.Clear(rgb(0));
            HubModules::agentIcon(g,mid,mid,rgb(0xffffff),level,s);
            g.Flush(FlushIntentionSync);
            return pixels;
        };
        auto open=render(1),shut=render(0),half=render(.5f);
        int changed[2]={},tip=0,edges[2]={};
        for(int y=0;y<extent;y++)for(int x=0;x<extent;x++){
            const int p=y*extent+x;
            float dx=(x-mid)/s,dy=(y-mid)/s;
            if(open[p]!=shut[p] || half[p]!=open[p]){
                assert(fabsf(dx)<6.6f && fabsf(dy-1)<3.6f);
                changed[dx>0]++;
            }
            if(Color(open[p]).GetR()<110)continue;
            if(dy<-7 && fabsf(dx)<2)tip++;
            if(fabsf(dx)>7.75f && fabsf(dy-1)<2.5f)edges[dx>0]++;
        }
        assert(tip && edges[0] && edges[1] && changed[0] && changed[1]);
        assert(open!=shut && half!=open && half!=shut);
    }
}

static void testKeys() {
    // Use the actual face rendering to verify that the icon and key
    // brightness depend only on permissions, across all eight masks.
    const auto module=ui.module(ClipboardModule);
    constexpr int w=MI_HUB_UNIT,h=int(moduleHeight);
    auto pixels=[&](int offered) {
        ui.model.clipKind=offered;
        vector<ARGB> out(w*h);
        Bitmap b(w,h,4*w,PixelFormat32bppPARGB,reinterpret_cast<BYTE *>(out.data()));
        Graphics g(&b);
        g.Clear(rgb(0x191a1e));textMode(g);
        g.TranslateTransform(-module.X,-module.Y);
        drawClipboard(g,module);
        g.Flush(FlushIntentionSync);
        return out;
    };
    ui.hot=ui.focus=ui.down=Nothing;
    for(int mask=0;mask<8;mask++) {
        ui.model.enabled=mask;
        for(int i=0;i<3;i++)ui.keyLight[i]=float((mask>>i)&1);
        const auto frame=pixels(0);
        for(int i=0;i<3;i++) {
            assert(frame==pixels(1<<i)); // No persistent text or copy glow.
            auto key=ui.rect(ClipBase+i);
            int x=int(key.X+key.Width/2-module.X),y=int(key.Y+5-module.Y);
            const Color sample(frame[y*w+x]);
            const int luma=(sample.GetR()+2*sample.GetG()+sample.GetB())/4;
            assert(luma>=42 && luma<=45 && sample.GetValue()==rgb(0x292c32).GetValue());
            // A light belongs to the permission, not the most recent content.
            int lampY=int(key.GetBottom()-module.Y-HubArt::lampInset);
            Color lamp(frame[lampY*w+x]),edge(frame[(lampY+4)*w+x]);
            assert((mask&(1<<i))?lamp.GetR()+lamp.GetG()+lamp.GetB()>460:lamp.GetValue()==sample.GetValue());
            if(mask&(1<<i)) {
                // The housing has a lightly tinted glyph, while the status
                // stroke keeps the full color of the corresponding channel.
                if(i==0)assert(lamp.GetB()>lamp.GetR()+65);
                if(i==1)assert(lamp.GetB()>lamp.GetG()+44 && lamp.GetR()>lamp.GetG());
                if(i==2)assert(lamp.GetR()>lamp.GetB()+70);
                int peak=0;
                for(int dy=-10;dy<=10;dy++)for(int dx=-11;dx<=11;dx++) {
                    Color c(frame[(h/2+dy)*w+x+dx]);
                    const int hi=std::max({c.GetR(),c.GetG(),c.GetB()});
                    const int lo=std::min({c.GetR(),c.GetG(),c.GetB()});
                    assert(hi-lo<45);
                    peak=std::max(peak,hi);
                }
                assert(peak>170);
            }
            assert(edge.GetValue()==sample.GetValue());
            if(i) {
                auto first=ui.rect(ClipBase);
                int firstX=int(first.X+first.Width/2-module.X);
                assert(frame[y*w+firstX]==sample.GetValue());
            }
            ui.hot=ClipBase+i;
            // Even a hovered off key cannot be mistaken for an on key.
            ui.warmth[ui.hot]=1;
            assert(pixels(0)[y*w+x]==sample.GetValue());
            ui.warmth[ui.hot]=0;ui.hot=Nothing;
        }
    }
    ui.model.clipKind=0;
    // A press held until the hover timer stops must still spring back
    // after losing capture. No action may fire when release is cancelled.
    ui.opening=true;ui.animated=true;ui.began=OrbitMotion::nowMs()-500;
    ui.down=ClipBase+1;ui.keyDepth[ui.down]=ui.warmth[ui.down]=1.f;
    ui.action=record;invoked=0;runningTimer=0;
    panelProc(ui.hwnd,WM_CAPTURECHANGED,0,0);
    assert(ui.down==Nothing && runningTimer==animationTimer && !invoked);
    assert(ui.depth(ClipBase+1)==1.f);
    for(int frame=0;frame<12 && runningTimer;frame++) {
        ui.lastFrame=OrbitMotion::nowMs()-64;nextFrame();
    }
    assert(ui.depth(ClipBase+1)==0 && !runningTimer && !invoked);
    ui.animated=false;ui.down=ClipBase;
    panelProc(ui.hwnd,WM_CAPTURECHANGED,0,0);
    assert(ui.depth(ClipBase)==0 && !runningTimer);
    ui.action=nullptr;ui.opening=false;ui.animated=true;
}

static void testLayout() {
    auto was=ui.pos;auto layout=ui.prefs;
    MONITORINFO monitor={};
    monitor.rcWork=monitor.rcMonitor={0,0,1512,982};
    assert(place(monitor,Top,96,0x54321,3).layout.visible==6);
    LayoutPrefs migrated;
    settings.erase(L"HubVoiceLayout");
    assert(save(L"HubOrder",MI_HUB_LEGACY_ORDER));
    migrated.load();
    assert(migrated.order==MI_HUB_DEFAULT_ORDER);
    assert(migrated.persist({MI_HUB_LEGACY_ORDER,2}));
    migrated.load();
    assert(migrated.order==MI_HUB_LEGACY_ORDER); // Explicitly hidden, never re-added on restart.
    LayoutPrefs custom={0x24513,3};
    assert(ui.prefs.persist(custom));
    LayoutPrefs saved;saved.load();
    assert(saved.order==custom.order && saved.shelfUnits==3);
    assert(wcsstr(Hub_LayoutName(),L"大号暂存区"));
    assert(ui.prefs.persist({0,1}));
    saved.load();assert(!saved.order && saved.shelfUnits==1);
    assert(save(L"HubOrder",0x112) && save(L"HubShelfUnits",0));
    saved.load();assert(saved.order==defaultOrder && saved.shelfUnits==defaultShelfUnits);
    assert(ui.prefs.persist(layout));

    ui.animated=false;ui.opening=true;
    ui.pos.anchor=Top;ui.progress=ui.pos.scale=1;
    auto setup=[](uint32_t order,int units,int width) {
        ui.pos.layout=mi_hub_layout(order,units,width);
        ui.scroll=ui.scrollTarget=0;ui.snapAfter=0;ui.focus=Nothing;
        ui.first=0;ui.manualPage=false;ui.selected.clear();ui.quickShelf=false;
    };
    auto hit=[](float x,float y) {return ui.hit(point(x,y));};
    for(int n:{1,2,3}) {
        setup(defaultOrder,n,1920);
        assert(ui.width()==minWidth+MI_HUB_PITCH+MI_HUB_VOICE_WIDTH+unit*(n-1) && ui.capacity()==3*n-1 && ui.slots()==3*n-2);
        std::set<string> found;
        do {
            for(int i=0;i<ui.slots();i++) {
                int id=PreviewBase+i;
                if(!ui.tile(id))continue;
                assert(ui.hit(middle(id))==id);
                assert(found.insert(ui.file(id).id).second);
            }
            if(!ui.available(Next))break;
            choose(Next);
            assert(ui.available(Back));
        } while(true);
        assert(found.size()==ui.files.size());
        while(ui.available(Back))choose(Back);
        assert(!ui.first);
        POINT over=middle(PreviewBase);
        scrollWheel(-60,false,over);assert(!ui.first);
        scrollWheel(-60,false,over);assert(ui.first==ui.slots());
        scrollWheel(WHEEL_DELTA,false,over);assert(!ui.first);
        POINT elsewhere=middle(ClipBase);
        scrollWheel(WHEEL_DELTA,true,elsewhere);assert(ui.first==ui.slots());
        scrollWheel(-WHEEL_DELTA,true,elsewhere);assert(!ui.first);
        scrollWheel(-WHEEL_DELTA,false,elsewhere);assert(ui.first==ui.slots());
        scrollWheel(WHEEL_DELTA,false,elsewhere);assert(!ui.first);

        ui.selected.insert(ui.file(PreviewBase).id);
        assert(ui.hit(middle(Remove))==Remove && ui.hit(middle(Browse))==Browse);
        drawDrop(true);
        assert(ui.hit(middle(Empty))==Empty && !ui.tile(PreviewBase));
        drawDrop(false);
    }
    setup(0,1,1920);
    assert(!ui.hasShelf() && ui.width()==minWidth && hit(26,center)==Settings);
    for(int i=0;i<3;i++)assert(hit(gutter+unit*(i+.5f),center)==Layout+i);
    assert(!ui.tile(PreviewBase) && ui.rect(Browse).IsEmptyArea());
    navigate(VK_DOWN);assert(ui.focus==Settings);
    navigate(VK_DOWN);assert(ui.focus==Layout);
    navigate(VK_LEFT,true);assert(ui.focus==Settings);
    setup(0x54,3,1920);
    assert(!ui.hasShelf() && hit(gutter+unit/2,center)==Devices && hit(gutter+unit*1.5f,center)==Storage);
    navigate(VK_RIGHT);assert(ui.focus==Settings);
    navigate(VK_RIGHT);assert(ui.focus==Devices);
    assert(hit(gutter+unit*2.5f,center)==Layout);
    ui.action=record;invoked=0;
    navigate(VK_RETURN);assert(invoked==HUB_LINK);ui.action=nullptr;
    choose(Storage);assert(ui.hasShelf() && ui.slots()==1 && ui.bodyHeight()==height);
    assert(ui.hit(middle(ShelfReturn))==ShelfReturn && ui.hit(middle(PreviewBase))==PreviewBase);
    choose(ShelfReturn);assert(!ui.hasShelf());
    setup(0x54321,3,1920);
    assert(ui.width()==1064 && ui.pos.layout.maxScroll==unit);
    POINT track=middle(PreviewBase+2);
    assert(ui.hit(track)==PreviewBase+2);
    scrollWheel(-WHEEL_DELTA,false,track);
    assert(ui.scroll==unit && ui.hit(track)==PreviewBase+2);
    assert(ui.module(ShelfModule).Width==unit*2 && ui.module(ShelfModule).X==gutter);
    assert(ui.slots()==4 && !ui.tile(PreviewBase+4));
    assert(ui.file(PreviewBase).id=="four" && ui.file(PreviewBase+2).id=="six");
    for(int i=0;i<4;i++) {
        auto r=ui.rect(PreviewBase+i);
        assert(r.X>=gutter && r.GetRight()<=gutter+2*unit);
        assert(hit(r.X+10,r.Y+10)==PreviewBase+i);
    }
    assert(hit(gutter+2*unit-40,center-12)==Browse);
    assert(hit(gutter-4,80)==Nothing && hit(ui.width()-gutter+4,80)==Nothing);
    assert(hit(ui.width()-gutter-26,center)==Storage);
    scrollWheel(-WHEEL_DELTA,true,track);assert(ui.scroll==0);
    scrollWheel(36,true,track);scrollWheel(36,true,track);
    assert(fabsf(ui.scroll-unit*.6f)<.1f);
    assert(hit(26,center)==Settings && hit(ui.width()-19,center)!=Settings);
    assert(hit(29,center)==Settings && ui.hit(point(29,center),true)==Settings);
    assert(hit(gutter-4,80)==Nothing && hit(ui.width()-gutter+4,80)==Nothing);
    snapScroll(ui.snapAfter);assert(ui.scroll==unit);
    scrollWheel(WHEEL_DELTA,false,track);assert(ui.scroll==0);
    scrollWheel(WHEEL_DELTA,true,point(4,4));assert(!ui.scroll);
    revealModule(StorageModule);assert(ui.scroll==unit);
    revealModule(ShelfModule);assert(!ui.scroll);
    setup(custom.order,3,900);
    assert(ui.pos.layout.visible==3);
    assert(ui.module(ShelfModule).Width==unit*2 && ui.tile(PreviewBase) && !ui.tile(PreviewBase+4));
    scrollWheel(3*WHEEL_DELTA,true,track);
    assert(ui.module(ShelfModule).Width==unit && ui.tile(PreviewBase) && !ui.tile(PreviewBase+1));
    navigate(VK_RIGHT);assert(ui.focus==Settings);
    navigate(VK_RIGHT);assert(ui.focus==ClipBase && ui.scroll==0);
    setup(0x2,1,900);navigate(VK_DOWN);navigate(VK_RIGHT);
    assert(ui.focus==PortBase && ui.bodyHeight()==height);
    ui.focus=Nothing;ui.animated=true;ui.opening=false;ui.pos=was;
}
// No hidden or overlapping action may steal a click in any ordering.
static void testTargets(uint32_t order=0) {
    const int savedCount=ui.model.count,savedStart=ui.inputStart;
    ui.inputStart=0;
    for(int n:{1,2,3})for(int screen:{900,1150,1400,2560})for(int count:{1,2,3,4,8}) {
        ui.model.count=count;
        ui.pos.layout=mi_hub_layout_for_inputs(order,n,screen,count);
        for(int step=0;step<=ui.pos.layout.units;step++) {
            ui.scroll=ui.scrollTarget=float(mi_hub_clamp(ui.pos.layout,mi_hub_prefix(ui.pos.layout,step)));
            for(int id=Browse;id<End;id++) {
                auto r=ui.rect(id);
                if(r.IsEmptyArea() || !r.Intersect(ui.viewport()))continue;
                auto p=point(r.X+r.Width/2,r.Y+r.Height/2);
                if(r.Width<20){assert(ui.hit(p)==Nothing);continue;}
                assert(r.Height>=20 && r.GetBottom()<height);
                assert(ui.hit(p)==id);
            }
            if(ui.scroll==ui.pos.layout.maxScroll)break;
        }
    }
    ui.model.count=savedCount;ui.inputStart=savedStart;
    for(int id=1;id<=MI_HUB_LAST;id++)
        if(mi_hub_index(order,id)<0)testTargets(mi_hub_toggle(order,id));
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
    wcscpy(ui.model.monitorNames[0],ui.model.name);
    wcscpy(ui.model.monitorNames[1],L"DELL U2723QE");
    ui.model.monitorShared[0]=TRUE;ui.model.monitorPeer[0]=15;
    wcscpy(ui.model.monitorPeerLabel[0],L"USB-C");
    wcscpy(ui.model.clipStatus,L"已发送图片");
    wcscpy(ui.model.peerAddress,L"192.0.2.7");
    const HubPort ports[]={{16,L"DisplayPort",L"DP"},{17,L"HDMI 1",L"HDMI 1"},{18,L"HDMI 2",L"HDMI 2"},
        {15,L"USB-C",L"USB-C"},{1,L"VGA",L"VGA"},{2,L"DVI",L"DVI"},{3,L"自定义",L"自定义"},{4,L"会议室",L"会议室"}};
    memcpy(ui.model.ports,ports,sizeof ports);
    ui.model.count=4;
    testFrameClock();testTriggerAndDock();testMotion();testMembership();testControls();testMaterial();testSourceLamps();testAgentIcon();testKeys();testOle();
    ui.focus=Nothing; // A fresh reveal has no keyboard selection.
    ui.model.count=4;
    preview(L"hub-empty.png",1);
    ui.model.ready=false;ui.model.enabled=0;
    preview(L"hub-offline.png",1);
    ui.model.ready=TRUE;ui.model.enabled=7;
    sample={{"one",L"项目简报.pdf",L"C:\\one",5201200},{"two",L"设计稿.png",L"C:\\two",420117},
        {"three",L"产品资料.zip",L"C:\\three",90100123},{"four",L"会议记录.docx",L"C:\\four",104323}};
    rev++;refreshFiles();
    Clock deadline=GetTickCount64()+2000;
    for(auto &f:sample)while(!HubIcons::ready(f.name) && GetTickCount64()<deadline)Sleep(10);
    ui.model.clipKind=MI_CLIP_IMAGE;
    ui.model.voiceEnabled=TRUE;
    preview(L"hub-preview.png",2);
    ui.model.current=15;preview(L"hub-peer-active.png",2);
    ui.model.current=16;
    previewMenu();previewTrayMenu();
    ui.model.voiceEnabled=FALSE;
    preview(L"hub-voice-muted.png",1);
    ui.model.voiceEnabled=TRUE;
    preview(L"hub-default.png",1);
    ui.model.count=3;ui.pos.layout=mi_hub_layout_for_inputs(defaultOrder,2,1920,3);
    preview(L"hub-three.png",1);
    ui.model.count=2;ui.pos.layout=mi_hub_layout_for_inputs(defaultOrder,2,1920,2);
    preview(L"hub-two.png",1);
    ui.model.count=1;ui.pos.layout=mi_hub_layout_for_inputs(defaultOrder,2,1920,1);
    preview(L"hub-one.png",1);
    ui.model.count=4;ui.pos.layout=mi_hub_layout(defaultOrder,2,1920);
    preview(L"hub-preview-wide.png",1.08f);
    preview(L"hub-preview-125.png",1.25f);
    preview(L"hub-progress.png",1,.76f);
    motionSheet();
    ui.model.current=17;ui.model.enabled=5;
    preview(L"hub-transfer.png",1);
    ui.model.current=16;
    preview(L"hub-mixed.png",2);
    ui.model.current=18;
    preview(L"hub-hdmi.png",2);
    ui.model.current=16;
    preview(L"hub-mixed-small.png",1);
    ui.model.enabled=0;
    preview(L"hub-off.png",2);
    ui.model.enabled=5;
    ui.translucent=false;
    preview(L"hub-opaque.png",1);
    ui.translucent=true;
    ui.hot=Settings;ui.warmth[Settings]=1;
    preview(L"hub-settings-hover.png",2);
    ui.warmth[Settings]=0;
    ui.hot=ClipBase;ui.warmth[ui.hot]=1;
    preview(L"hub-key-hover.png",2);
    ui.warmth[ui.hot]=0;ui.hot=Nothing;
    ui.down=ClipBase+1;
    preview(L"hub-pressed.png",2);
    ui.down=Nothing;
    ui.model.enabled=7;
    ui.hot=PreviewBase;ui.warmth[ui.hot]=1;
    preview(L"hub-shelf.png",1);
    ui.warmth[ui.hot]=0;ui.hot=PortBase+3;ui.warmth[ui.hot]=1;
    ui.model.count=4;
    preview(L"hub-display.png",1);
    ui.model.displayCount=1;
    assert(ui.rect(PortBase).Width==MI_HUB_PITCH);
    preview(L"hub-one-monitor.png",1);
    ui.model.displayCount=2;
    ui.warmth[ui.hot]=0;ui.hot=ClipBase+1;ui.warmth[ui.hot]=1;ui.model.enabled=5;
    ui.model.clipKind=MI_CLIP_TEXT;
    preview(L"hub-clipboard.png",1);
    ui.model.clipKind=MI_CLIP_FILES;
    ui.warmth[ui.hot]=0;ui.hot=Nothing;ui.model.enabled=7;
    sample.push_back({"five",L"数据.csv",L"C:\\five",1234});sample.push_back({"six",L"照片.jpeg",L"C:\\six",3456789});
    sample.push_back({"seven",L"资料.txt",L"C:\\seven",2345});
    sample.push_back({"eight",L"笔记.md",L"C:\\eight",4567});sample.push_back({"nine",L"草图.png",L"C:\\nine",4});
    rev++;refreshFiles();ui.model.restore=TRUE;
    deadline=GetTickCount64()+2000;
    for(size_t i=4;i<8;i++)while(!HubIcons::ready(sample[i].name) && GetTickCount64()<deadline)Sleep(10);
    testLayout();
    ui.pos.layout=mi_hub_layout(0,1,1920);
    preview(L"hub-no-modules.png",1);
    ui.pos.layout=mi_hub_layout(0x23,1,1920);
    preview(L"hub-add.png",1);
    ui.pos.layout=mi_hub_layout(defaultOrder,1,1920);
    preview(L"hub-single.png",1);
    preview(L"hub-single-clipboard.png",1);
    ui.model.count=8;ui.inputStart=3;
    preview(L"hub-single-display.png",1);
    ui.inputStart=0;ui.model.count=4;
    ui.selected={"one"};
    preview(L"hub-single-shelf.png",1);
    ui.selected.clear();
    ui.pos.layout=mi_hub_layout(defaultOrder,3,1920);
    preview(L"hub-triple.png",1);
    ui.pos.layout=mi_hub_layout(0x54321,3,1920);
    preview(L"hub-overflow.png",1);
    ui.scroll=ui.scrollTarget=unit;
    preview(L"hub-scrolled.png",1);
    preview(L"hub-scrolled-display.png",1);
    ui.scroll=ui.scrollTarget=0;
    ui.selected={"one"};
    for(int i=0;i<=8;i++) {
        ui.model.count=i;ui.inputStart=i>4?3:0;ui.first=i%2;testPlacement();
    }
    ui.pos.anchor=Top;ui.pos.scale=1;ui.first=1;ui.manualPage=true;ui.inputStart=3;
    testTargets();
    sample.clear();rev++;refreshFiles();assert(ui.selected.empty() && ui.first==0);

    frames.shutdown();panelBuffer.clear();
    HubIcons::shutdown();
    GdiplusShutdown(token);
    puts("Hub variants, scrolling, navigation, geometry, consent, copy-only drag data, grouping, selection and hit targets passed.");
}
