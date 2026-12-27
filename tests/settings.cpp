// Offscreen test for LAN and clipboard preferences, using sample data only.
#include "../windows/settings.cpp"
#include "../windows/agent_settings.h"
#include "../windows/hub_settings.h"
#include <cassert>
// Keep the renderer independent of the network, real displays and Logitech HID.
static int members=3,me=0,spatial=1;
static MIDeskRect desktop[]={{0,0,4480,1080},{4480,0,1920,1080},{2560,-1080,1920,1080}};
static int channels[][2]={{2,1},{1,2},{3,3}};
static int role=MI_DESK_HOST;
int mi_desk_role(){return role;}
int mi_desk_count(){return members;}
int mi_desk_self(){return me;}
int mi_desk_set_count(int n){members=n;return 1;}
const char* mi_desk_name(int slot){
    const char *names[]={"Studio-PC","MacBook Pro","办公室"};
    return names[slot];
}
int mi_desk_member(int i){return i==me || (role==MI_DESK_HOST && i>=0 && i<3);}
int mi_desk_online(int slot){return slot<2;}
int mi_desk_channel(int slot,int kind){return channels[slot][kind-1];}
int mi_desk_set_channel(int slot,int kind,int value){
    for(int i=0;i<3;++i)if(channels[i][kind-1]==value){
        std::swap(channels[i][kind-1],channels[slot][kind-1]);return 1;
    }
    return 0;
}
int mi_desk_layout(){return spatial;}
int mi_desk_set_layout(int value){spatial=value;return 1;}
MIDeskRect mi_desk_bounds(int slot){return desktop[slot];}
static int deviceEdits=0;
static uint64_t activeToken=35;
int mi_device_os(int slot){return slot==0?1:2;}
int mi_device_pending(int slot){return slot==2;}
int mi_device_screen_count(int){return 2;}
int mi_device_port_code(int,int index){
    int values[]={0x10|256,0x11|512|(1<<16),0x12|512|(2<<16),0x0f|768};
    return index>=0 && index<4 ? values[index] : 0;
}
int mi_device_get(int slot,int field){
    static int data[]={1,3,0,2,0,1,1,1,1,0,15,1,1,2};
    static_assert(_countof(data)==MI_DEVICE_FIELDS);
    if(slot==0 && field==MI_DEVICE_HOVER)return 3;
    if(slot==0 && field==MI_DEVICE_PORT)return 16;
    return data[field];
}
uint64_t mi_device_token(int slot,int field){
    return field>=MI_DEVICE_STARTUP?0:activeToken*100+slot*20+field;
}
int mi_device_set(int slot,int field,int value,uint64_t token){
    if(!token || token!=mi_device_token(slot,field))return 0;
    ++deviceEdits;return 1;
}
static bool stacked=false;
int mi_desk_screen_count(int slot){if(stacked)return slot+1;return slot==0 ? 2 : slot==1 ? 1 : 0;}
MIDeskRect mi_desk_screen(int slot,int index){
    if(stacked)return index?MIDeskRect{240,1080,1440,900}:MIDeskRect{0,0,1920,1080};
    return {index==1?2560:0,0,slot==0 && !index?2560:1920,1080};
}
int mi_desk_preview_layout(int slot,int x,int y,MIDeskRect* out,int capacity){
    if(capacity<members)return 0;
    std::copy_n(desktop,members,out);
    out[slot].x=x;out[slot].y=y;
    return members;
}
int mi_desk_move(int slot,int x,int y){desktop[slot].x=x;desktop[slot].y=y;return 1;}
int mi_desk_reset_layout(){return 1;}
uint64_t mi_desk_revision(){return 1;}
static void checkPixel(Bitmap &image,int x,int y,unsigned rgb){
    Color pixel;
    assert(image.GetPixel(x,y,&pixel)==Ok && pixel.GetValue()==Glass::rgb(rgb).GetValue());
}

static void testDesk(const CLSID &png){
    using namespace OrbitDesk;
    Editor e;
    e.load();
    auto render=[&](const WCHAR *file,float scale){
        e.dark=g_set.th.dark;e.scale=scale;
        Bitmap view(int(e.width*scale),int(e.height*scale),PixelFormat32bppPARGB);
        {Graphics g(&view);e.paint(g);}
        checkPixel(view,4,4,0x202228);
        assert(view.Save(file,&png,NULL)==Ok);
        if(e.dragging())return;
        e.focus=-1;
        for(int i=0;i<=Done;++i){
            if(!e.visible(i))continue;
            e.advanceFocus(1);
            assert(e.focus==i);
            auto r=e.region(i);
            if(i>=Group && i<Mapping)r=e.monitor(r,e.zoom,i-Group,0);
            auto point=e.point(MAKELPARAM(int((r.X+r.Width/2)*scale),int((r.Y+r.Height/2)*scale)));
            assert(e.hit(point)==i);
        }
        e.focus=-1;e.advanceFocus(-1);assert(e.focus==Done);e.focus=-1;
    };
    render(L"settings-desk.png",1);
    render(L"settings-desk-150.png",1.5f);
    auto r=e.region(Group+1);
    e.pressed=Group+1;e.origin={r.X,r.Y};
    e.finish({r.X+1,r.Y+1});assert(desktop[1].x==4480);
    e.pressed=Group+1;
    MIDeskRect pending[3]{};
    e.offset={-1920*e.zoom,1080*e.zoom};
    assert(e.preview(pending) && pending[1].x==2560 && desktop[1].x==4480);
    render(L"settings-desk-preview.png",1);
    e.finish({r.X-1920*e.zoom,r.Y+1080*e.zoom});
    assert(desktop[1].x==2560 && desktop[1].y==1080);
    e.pressed=Group+1;desktop[0].x=40;
    e.finish({r.X-100,r.Y+5});
    assert(e.warning && desktop[1].x==2560);
    e.perform(e.channelId(2,MI_DESK_MOUSE,2));
    assert(channels[2][0]==3); // Hidden controls cannot change a binding.
    e.perform(KeysPage);assert(!e.visible(Group));
    e.perform(Mapping);assert(spatial);
    render(L"settings-desk-channels.png",1);
    e.perform(e.channelId(2,MI_DESK_MOUSE,2));
    assert(channels[2][0]==2 && channels[0][0]==3 && channels[2][1]==3);
    e.perform(e.channelId(1,MI_DESK_KEYBOARD,3));
    assert(channels[1][1]==3 && channels[2][1]==2 && channels[1][0]==1);
    e.perform(MapPage);
    e.perform(Mapping);assert(!spatial);
    e.perform(Two);assert(members==2);
    stacked=true;
    desktop[0]={0,0,1920,1080};desktop[1]={0,1080,1920,1980};
    e.load();
    auto mac=e.region(Group+1);
    assert(e.hit({mac.X+1,mac.GetBottom()-4})==-1);
    render(L"settings-desk-two.png",1);
    render(L"settings-desk-stack.png",1.5f);
    role=MI_DESK_LOCAL;e.load();
    assert(!wcscmp(e.mapName(1),L"对端") && !wcscmp(e.state(1),L"对端"));
    role=MI_DESK_FOLLOW;me=0;e.load();
    assert(!wcscmp(e.mapName(1),L"电脑 B") && !wcscmp(e.state(1),L"待加入"));
    me=-1;e.load();e.perform(Three);assert(members==2);
    render(L"settings-desk-waiting.png",1);
    e.advanceFocus(1);assert(e.focus==Done);
    e.advanceFocus(-1);assert(e.focus==Done);
    e.perform(Mapping);assert(!spatial);
}

static void runSettingsTests() {
    // A tab change and a switch travel equally far after the same wall
    // time, irrespective of how many refreshes have elapsed.
    for(int steps:{3,6,12}) {
        g_set.tab=2;g_set.tabPosition=0;g_set.slidingSwitch=415;g_set.switchProgress=0;
        for(int i=0;i<steps;i++)assert(advanceSettings(50.f/steps));
        const float position=1-expf(-50.f/38.f);
        assert(fabsf(g_set.tabPosition-2*position)<.0001f);
        assert(fabsf(g_set.switchProgress-position)<.0001f);
        g_set.tab=0;g_set.switchProgress=1-g_set.switchProgress;
        assert(advanceSettings(8) && g_set.tabPosition<2*position);
        assert(!advanceSettings(500) && g_set.tabPosition==0 && !g_set.slidingSwitch);
    }
    UiGetTheme(&g_set.th);
    g_set.hover=g_set.hoverTab=g_set.focusRow=-1;
    assert(g_set.th.dark && g_set.th.panel==RGB(32,34,40));
    assert(g_set.th.card==RGB(41,44,50) && g_set.th.field==RGB(25,27,32));
    g_set.scale=1.5f;
    g_set.tab=STAB_LINK;
    g_set.tabPosition=STAB_LINK;
    SetRow rows[]={
        {STAB_LINK,SR_GROUP,0,0,L"局域网联动"},
        {STAB_LINK,SR_SWITCH,401,0,L"连接另一台电脑",L"在线 · 192.0.2.11",TRUE,TRUE},
        {STAB_LINK,SR_ROW,410,0,L"共享显示器",L"泰坦军团 · LHC907D",FALSE,TRUE},
        {STAB_CLIP,SR_GROUP,0,0,L"剪贴板同步",L"开关随共享设置同步"},
        {STAB_CLIP,SR_SWITCH,415,0,L"同步图片",L"仅同步开启后新复制的图片",TRUE,TRUE},
        {STAB_CLIP,SR_SWITCH,417,0,L"同步文本",L"仅纯文本，最多 1 MB，可能包含密码和验证码",FALSE,TRUE},
        {STAB_CLIP,SR_SWITCH,418,0,L"同步文件",L"合计 50 MB 以内自动发送，超出需确认。暂存 24 小时。",FALSE,TRUE},
        {STAB_CLIP,SR_ROW,416,0,L"单张图片上限",L"30 MB",FALSE,TRUE},
        {STAB_CLIP,SR_ROW,0,0,L"同步状态",L"等待复制内容"}
    };
    g_set.n=sizeof rows/sizeof rows[0];
    memcpy(g_set.rows,rows,sizeof rows);
    int hub = g_set.n;
    auto hubRows=[&](const HubHandoffView &handoff) {
        return buildHubRows(g_set.rows+hub,L"Ctrl + Alt + 空格",L"顶部居中",
                            L"标准 · 240 × 7",L"全部屏幕",
                            L"配对暂存区",L"3 项 · 18.6 MB / 4 GB",L"3 个模块 · 中号暂存区",
                            &handoff);
    };
    const WCHAR ready[]=L"鼠标 2 · 键盘 1 已就绪";
    const HubHandoffView defaults={0,1,ready,0,1,0,1,L"Ctrl",L"Ctrl + Alt + K",2,3,1,1,
        L"2 台在线 · 任意设备均可编辑",L"本机 2 → B 1 → C 3",L"本机 1 → B 2 → C 3",L"泰坦军团"};
    const HubHandoffView modes={1,1,ready,4,1,2,1,L"Ctrl",L"鼠标中键",2,2,0,1,
        L"2 台在线 · 任意设备均可编辑",L"本机 2 → 对端 1",L"本机 1 → 对端 2"};
    g_set.n += hubRows(defaults);
    int afterHub = g_set.n;
    assert(afterHub-hub+20+13+8<=SETTINGS_MAX_ROWS);
    for(int i=0;i<3;i++){
        const SetRow &member=g_set.rows[afterHub-3+i];
        assert(member.member==i+1 && member.tab==STAB_LINK && member.id==SID_DEVICE_OPEN && member.enabled && member.index==i);
        assert(member.on==(i<2));
    }
    // Each command has just one destination. Assertions stay independent
    // of row order, so moving a group does not weaken a routing check.
    auto row=[&](int command)->const SetRow&{
        int at=-1;
        for(int i=hub;i<afterHub;i++)if(g_set.rows[i].id==command){assert(at==-1);at=i;}
        assert(at>=0 && g_set.rows[at].enabled);
        return g_set.rows[at];
    };
    for(int id:{SID_LAYOUT,SID_EDGE,SID_TRIGGER_SIZE,SID_TRIGGER_SCREENS,SID_HUB_OPEN,SID_HOTKEY})
        assert(row(id).tab==STAB_HUB);
    assert(SID_LAYOUT==424 && SID_HUB_OPEN==422 && !wcscmp(row(SID_TRIGGER_SIZE).value,L"标准 · 240 × 7"));
    assert(!wcscmp(row(SID_TRIGGER_SCREENS).value,L"全部屏幕"));
    assert(row(SID_HANDOFF_ROLE).tab==STAB_LINK && !wcscmp(row(SID_HANDOFF_ROLE).value,L"创建配置"));
    assert(row(SID_SHELF).tab==STAB_CLIP && row(SID_GROUP).tab==STAB_LINK);
    assert(wcsstr(row(SID_HANDOFF_DESK).detail,L"自动触边"));
    for(int id:{SID_HANDOFF_DESK,SID_HANDOFF_SCREENS,SID_HANDOFF_MOUSE,SID_HANDOFF_KEYBOARD,
                SID_HANDOFF_PROBE,SID_HANDOFF_EDGE,SID_HANDOFF_DWELL,SID_HANDOFF_CHORD_EDGE,
                SID_HANDOFF_CHORD_KEY,SID_HANDOFF_DIRECT,SID_HANDOFF_DIRECT_KEY,SID_HANDOFF})
        assert(row(id).tab==STAB_HANDOFF);
    assert(wcsstr(row(SID_HANDOFF_DESK).value,L"3 台"));
    assert(!wcscmp(row(SID_HANDOFF_SCREENS).value,L"泰坦军团"));
    assert(!wcscmp(row(SID_HANDOFF_KEYBOARD).value,L"K380"));
    assert(!wcscmp(row(SID_HANDOFF_MOUSE).value,L"MX Vertical"));
    assert(wcsstr(row(SID_HANDOFF_MOUSE).detail,L"本机 2 → B 1 → C 3"));
    assert(wcsstr(row(SID_HANDOFF_KEYBOARD).detail,L"本机 1 → B 2 → C 3"));
    assert(row(SID_HANDOFF).kind==SR_SWITCH && !row(SID_HANDOFF).on);
    assert(!wcscmp(row(SID_HANDOFF_PROBE).value,ready));
    assert(!wcscmp(row(SID_HANDOFF_EDGE).value,L"关闭"));
    assert(!wcscmp(row(SID_HANDOFF_DWELL).value,L"180 毫秒"));
    assert(!wcscmp(row(SID_HANDOFF_CHORD_EDGE).value,L"关闭"));
    assert(!wcscmp(row(SID_HANDOFF_CHORD_KEY).value,L"Ctrl"));
    assert(row(SID_HANDOFF_DIRECT).kind==SR_SWITCH && row(SID_HANDOFF_DIRECT).on);
    assert(!wcscmp(row(SID_HANDOFF_DIRECT_KEY).value,L"Ctrl + Alt + K"));
    const SetRow other[] = {
        {STAB_LINK,SR_GROUP,0,0,L"连接诊断"},
        {STAB_LINK,SR_ROW,0,0,L"本机地址",L"192.0.2.10:47823"},
        {STAB_LINK,SR_ROW,0,0,L"对端版本",L"v3.1.0"},
        {STAB_LINK,SR_ROW,413,0,L"忘记配对",L"同时关闭联动",FALSE,TRUE},
        {STAB_DISPLAY,SR_GROUP,0,0,L"显示器与本机端口"},
        {STAB_DISPLAY,SR_ROW,100,0,L"显示器 1 名称",L"泰坦军团",FALSE,TRUE},
        {STAB_DISPLAY,SR_ROW,200,0,L"本机连接端口",L"DP",FALSE,TRUE},
        {STAB_DISPLAY,SR_ROW,101,0,L"显示器 2 名称",L"副屏",FALSE,TRUE},
        {STAB_DISPLAY,SR_ROW,201,0,L"本机连接端口",L"HDMI 1",FALSE,TRUE},
        {STAB_DISPLAY,SR_GROUP,0,0,L"输入源与桌面"},
        {STAB_DISPLAY,SR_ROW,500,0,L"输入源名称",L"泰坦军团",FALSE,TRUE},
        {STAB_DISPLAY,SR_SWITCH,412,0,L"切走后自动复制桌面",L"",TRUE,TRUE},
        {STAB_GENERAL,SR_GROUP,0,0,L"应用与更新"},
        {STAB_GENERAL,SR_SWITCH,400,0,L"开机自动启动",L"",TRUE,TRUE},
        {STAB_GENERAL,SR_ROW,404,0,L"检查更新",L"",FALSE,TRUE},
        {STAB_GENERAL,SR_ROW,405,0,L"关于 OrbitHub",L"v3.1.0",FALSE,TRUE},
        {STAB_GENERAL,SR_GROUP,0,0,L"配置与诊断"},
        {STAB_GENERAL,SR_ROW,403,0,L"编辑配置文件",L"inputs.ini",FALSE,TRUE},
        {STAB_GENERAL,SR_ROW,406,0,L"调试日志",L"点击打开",FALSE,TRUE}
    };
    assert(g_set.n + sizeof other / sizeof other[0] <= MAX_ROWS);
    int head=int(_countof(other))-3;
    memcpy(g_set.rows+g_set.n,other,head*sizeof(SetRow));
    g_set.n+=head;
    SetRow disabledVoice[8]{};
    assert(buildVoiceRows(disabledVoice,OH_VOICE_TITLES|OH_VOICE_TOAST,L"",L"",L"未开启")==8);
    assert(!disabledVoice[2].enabled && !disabledVoice[3].enabled && !disabledVoice[5].enabled);
    assert(disabledVoice[1].enabled && disabledVoice[4].enabled && disabledVoice[6].enabled);
    int voice=buildVoiceRows(g_set.rows+g_set.n,OH_VOICE_ON|OH_VOICE_TITLES|OH_VOICE_TOAST|OH_VOICE_ATTENTION,L"已接入",L"正在连接",L"等待新任务");
    assert(voice==8 && g_set.rows[g_set.n+1].on && !g_set.rows[g_set.n+3].on);
    g_set.n+=voice;
    assert(g_set.n+3<=MAX_ROWS);
    memcpy(g_set.rows+g_set.n,other+head,3*sizeof(SetRow));
    g_set.n+=3;
    computeSize();
    int h=g_set.h;
    for (int t=0;t<TAB_COUNT;t++) {
        g_set.tab=t;
        computeSize();
        assert(g_set.h==h && !!g_set.rowVis[0]==(t==STAB_LINK));
        RectF tab=tabItemDip(t);
        assert(hitTab(NULL,S(tab.X+tab.Width/2),S(tab.Y+tab.Height/2))==t);
        assert(tab.X+tab.Width<RAIL_W && tab.Y>=TITLE_H);
        assert(hitRow(NULL,S(tab.X+tab.Width/2),S(tab.Y+tab.Height/2))==-1);
        if(t)assert(tab.Y>=tabItemDip(t-1).GetBottom());
        for(int i=0;i<g_set.n;i++)if(g_set.rowVis[i]) {
            const RECT r=g_set.rowDip[i];
            assert(r.left>=RAIL_W+PAD_X && r.right<=SET_W-PAD_X);
        }
    }
    g_set.tab=STAB_LINK;
    computeSize();
    assert(h<=S(720));
    CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    testDesk(png);
    members=3;me=0;role=MI_DESK_HOST;
    const WCHAR *slugs[]={L"devices",L"handoff",L"display",L"clip",L"hub",L"general"};
    static_assert(_countof(slugs)==TAB_COUNT);
    for(float scale:{1.f,1.25f,1.5f,2.f}){
        g_set.scale=scale;
        g_set.maxHeight=0;
        for(int tab=0;tab<TAB_COUNT;tab++){
            g_set.tab=tab;g_set.tabPosition=float(tab);g_set.offset=g_set.targetOffset=0;
            computeSize();
            assert(g_set.w==S(SET_W) && g_set.h<=S(PAGE_H)+1);
            if(tab==STAB_HANDOFF || tab==STAB_GENERAL)assert(g_set.maxOffset>0);
            else if(tab!=STAB_LINK)assert(!g_set.maxOffset);
            assert(hitRow(NULL,S(500),S(TITLE_H-1))==-1);
            int last=-1;
            for(int next=nextFocus(-1,1);next>=0;next=nextFocus(last,1)){
                assert(next>last && g_set.rows[next].enabled && g_set.rows[next].tab==tab);
                assert(nextFocus(next,-1)==last);
                last=next;
            }
            assert(last!=-1 && nextFocus(g_set.n,-1)==last);
            auto paintPage=[&](const WCHAR* suffix){
                Bitmap b(g_set.w,g_set.h,PixelFormat32bppPARGB);
                {Graphics g(&b);drawSettings(g,g_set.w,g_set.h,scOf(NULL));}
                checkPixel(b,4,4,0x191b20);
                checkPixel(b,S(RAIL_W+4),4,0x202228);
                if(!g_set.offset){
                    for(int i=0;i<g_set.n;++i)if(g_set.rowVis[i] && g_set.rows[i].kind==SR_SWITCH){
                        checkPixel(b,S(CARD_X+24),S(g_set.rowDip[i].top+5),0x292c32);
                        break;
                    }
                }
                WCHAR file[96];
                swprintf(file,96,L"settings-%ls-dark-%d%ls.png",slugs[tab],int(scale*100),suffix);
                assert(b.Save(file,&png,NULL)==Ok);
            };
            paintPage(L"");
            if(g_set.maxOffset>0){
                g_set.targetOffset=g_set.maxOffset;
                assert(advanceSettings(16) && g_set.offset>0 && g_set.offset<g_set.maxOffset);
                assert(!advanceSettings(1000) && g_set.offset==g_set.maxOffset);
                assert(fabsf(scrollThumb().GetBottom()-TITLE_H-g_set.viewportHeight)<.01f);
                paintPage(L"-scroll");
                movePage(NULL,0);
            }
            for(int i=0;i<g_set.n;i++)if(g_set.rowVis[i] && g_set.rows[i].kind!=SR_GROUP){
                g_set.focusRow=i;
                revealFocus(NULL);
                auto r=g_set.rowDip[i];
                assert(r.top-g_set.offset>=TITLE_H && r.bottom-g_set.offset<=TITLE_H+g_set.viewportHeight);
                assert(hitRow(NULL,S(r.right-20),S((r.top+r.bottom)/2-g_set.offset))==i);
                if(g_set.rows[i].detail[0])assert(r.bottom-r.top>H_ROW);
                const float offset=g_set.offset;
                computeSize();
                assert(g_set.offset==offset && g_set.targetOffset==offset);
            }
            g_set.focusRow=-1;
        }
    }
    assert(hubRows({1,3,L"检测中…",1,3,3,0,L"鼠标侧键",L"F8",4,2,0,2,
        L"2 台在线",L"本机 1 → 对端 2",L"本机 2 → 对端 1"})==afterHub-hub);
    assert(!wcscmp(row(SID_HANDOFF_KEYBOARD).value,L"MX Keys"));
    assert(row(SID_HANDOFF).on && !wcscmp(row(SID_HANDOFF_MOUSE).value,L"MX Master 3"));
    assert(wcsstr(row(SID_HANDOFF_MOUSE).detail,L"本机 1 → 对端 2"));
    assert(wcsstr(row(SID_HANDOFF_KEYBOARD).detail,L"本机 2 → 对端 1"));
    assert(wcsstr(row(SID_HANDOFF_EDGE).value,L"左边缘") && wcsstr(row(SID_HANDOFF_CHORD_EDGE).value,L"上边缘"));
    assert(!wcscmp(row(SID_HANDOFF_DWELL).value,L"500 毫秒") && !wcscmp(row(SID_HANDOFF_CHORD_KEY).value,L"鼠标侧键"));
    assert(!row(SID_HANDOFF_DIRECT).on && !wcscmp(row(SID_HANDOFF_DIRECT_KEY).value,L"F8"));
    assert(handoffDwellIndex(0)==0 && handoffDwellIndex(2)==2 && handoffDwellIndex(4)==1);
    assert(handoffEdgeIndex(-1)==0 && handoffEdgeIndex(5)==0);
    auto mapped=modes;mapped.mapped=1;
    assert(hubRows(mapped)==afterHub-hub && !row(SID_HANDOFF_DESK).detail[0]);
    assert(!wcscmp(row(SID_HANDOFF_EDGE).value,L"按屏幕摆放") && !wcscmp(row(SID_HANDOFF_CHORD_EDGE).value,L"按屏幕摆放"));
    assert(hubRows(modes)==afterHub-hub);
    assert(wcsstr(row(SID_HANDOFF_EDGE).value,L"下边缘") && wcsstr(row(SID_HANDOFF_CHORD_EDGE).value,L"右边缘"));
    assert(!wcscmp(row(SID_HANDOFF_CHORD_KEY).value,L"Ctrl") && !wcscmp(row(SID_HANDOFF_DIRECT_KEY).value,L"鼠标中键"));
    // Reuse the real detail-page model and hit testing, without native I/O.
    SET original=g_set;
    for(int slot:{0,1,2}){
        g_set=original;g_set.tab=STAB_LINK;g_set.tabPosition=STAB_LINK;
        g_set.scale=1;g_set.offset=g_set.targetOffset=0;g_set.device=slot+1;
        g_set.n=projectDeviceRows(original.rows,original.n,g_set.rows,slot);
        assert(g_set.n>0 && g_set.n<=SETTINGS_MAX_ROWS);
        computeSize();
        assert(hitBack(NULL,S(CARD_X+10),S(32)) && !hitBack(NULL,S(CARD_X+48),S(32)));
        assert(OrbitDevice::valueText(1,MI_DEVICE_PORT,15)==L"USB-C");
        assert(OrbitDevice::valueText(0,MI_DEVICE_PORT,17)==L"HDMI 1");
        assert(OrbitDevice::screenText(1,3)==L"B1、B2");
        for(int i=0;i<g_set.n;i++)if(g_set.rowVis[i]){
            const auto &entry=g_set.rows[i];
            assert(entry.index==slot && entry.id!=SID_DEVICE_OPEN);
            if(entry.id<SID_DEVICE_FIELD)continue;
            int field=entry.id-SID_DEVICE_FIELD;
            assert(!!entry.enabled==(field<MI_DEVICE_STARTUP));
            if(!slot)assert(field<MI_DEVICE_MENU || field>MI_DEVICE_MIRROR);
            if(field==MI_DEVICE_HANDOFF){
                assert(OrbitDevice::apply(entry,0) && OrbitDevice::apply(entry,1));
                ++activeToken;
                assert(!OrbitDevice::apply(entry,0));
            }
            if(!entry.enabled)assert(!OrbitDevice::apply(entry,0));
        }
        for(int page:{0,1}){
            g_set.offset=page?g_set.maxOffset:0;
            Bitmap bitmap(g_set.w,g_set.h,PixelFormat32bppPARGB);
            {Graphics g(&bitmap);drawSettings(g,g_set.w,g_set.h,1);}
            WCHAR out[96];
            swprintf(out,96,L"device-%d-dark-%d.png",slot,page);
            assert(bitmap.Save(out,&png,NULL)==Ok);
        }
    }
    assert(deviceEdits==3);
    g_set=original;
    // Short work areas retain readable text and use the actual fitted scale.
    for(int area:{400,600,720}){
        g_set.maxHeight=area;
        g_set.scale=1.5f;
        g_set.tab=STAB_HANDOFF;computeSize();
        assert(g_set.h<=area);
        const float sc=scOf(NULL);
        for(float y=0;y<g_set.maxOffset;y+=23.5f) {
            movePage(NULL,y);
            assert(hitRow(NULL,int(500*sc),int((TITLE_H-1)*sc))==-1);
            for(int i=hub;i<afterHub;++i)if(g_set.rowVis[i]){
                const RECT r=g_set.rowDip[i];
                if(r.top-y<TITLE_H || r.bottom-y>TITLE_H+g_set.viewportHeight)continue;
                const int pos=int(((r.top+r.bottom)/2-y)*sc);
                assert(hitRow(NULL,int((r.right-25)*sc),pos)==(g_set.rows[i].kind==SR_GROUP ? -1 : i));
            }
        }
    }
    const WCHAR *choices[]={L"10 MB",L"30 MB",L"50 MB"};
    g_pick.n=3;
    g_pick.items=choices;
    g_pick.sel=1;
    g_pick.hover=-1;
    UiGetTheme(&g_pick.th);
    assert(g_pick.th.dark && g_pick.th.panel==g_set.th.panel);
    wcscpy(g_pick.title,L"单张图片上限");
    assert(pickRow(45,1)==-1 && pickRow(46,1)==0);
    assert(pickTarget(0,49,1)==-1 && pickTarget(297,72,1)==-1);
    assert(pickTarget(10,49,1)==0 && pickTarget(20,125,1.5f)==1);
    assert(pickTarget(275,23,1)==pickDismiss && pickTarget(-50,50,1)==-1);
    assert(pickNext(-1,3,true)==2 && pickNext(-1,3,false)==0);
    assert(pickNext(2,3,false)==0 && pickNext(0,3,true)==2);
    assert(pickNext(-1,0,true)==-1);
    {
        SetRow cached={};
        cached.id=100; cached.enabled=TRUE;
        wcscpy(cached.monitorKey,L"ORBA123");
        g_set.n=1; g_set.rows[0]=cached;
        assert(sameAction(&cached,1,0));
        wcscpy(cached.monitorKey,L"ORBB123");
        assert(!sameAction(&cached,1,0));
        assert(!sameAction(&cached,0,0));
    }
    assert(pickRow(68,1.5f)==-1 && pickRow(69,1.5f)==0);
    assert(pickRow(171,1.5f)==2 && pickRow(222,1.5f)==-1);
    Bitmap picker(PICK_W*2,(46+3*34+14)*2,PixelFormat32bppPARGB);
    {
        Graphics g(&picker);
        drawPicker(g,2.f);
    }
    checkPixel(picker,4,4,0x202228);
    assert(picker.Save(L"settings-choices.png",&png,NULL)==Ok);
    for(bool direct:{false,true}) {
        OrbitHandoff::Recorder recorder;
        recorder.direct=direct;
        recorder.dark=g_set.th.dark;
        recorder.input(VK_CONTROL,MOD_CONTROL);
        assert(!!recorder.warning==direct);
        recorder.input('C',0);
        assert(!!recorder.warning==direct);
        recorder.input(OrbitHandoff::tiltLeft,0);
        assert(!!recorder.warning!=direct);
        recorder.input(VK_XBUTTON2,MOD_CONTROL);
        assert(!recorder.warning && recorder.binding.key==VK_XBUTTON2 && recorder.binding.mods==MOD_CONTROL);
        if(!direct)recorder.input(VK_CONTROL,MOD_CONTROL);
        assert(recorder.hit(MAKELPARAM(300,173))==2);
        Bitmap shot(recorder.width,recorder.height,PixelFormat32bppPARGB);
        {Graphics g(&shot);recorder.paint(g);}
        checkPixel(shot,4,4,0x202228);
        assert(shot.Save(direct?L"settings-record-direct.png":L"settings-record-chord.png",&png,NULL)==Ok);
    }
    g_pick.items=handoffEdges;
    g_pick.n=(int)_countof(handoffEdges);
    g_pick.sel=4;
    wcscpy(g_pick.title,L"自动触边");
    for(float scale:{1.f,1.5f}) {
        for(int i=0;i<g_pick.n;++i)assert(pickRow(int((46+34*i+17)*scale),scale)==i);
        assert(pickRow(int((46+34*g_pick.n)*scale),scale)==-1);
        Bitmap edges(int(PICK_W*scale),int((46+g_pick.n*34+14)*scale),PixelFormat32bppPARGB);
        {
            Graphics g(&edges);
            drawPicker(g,scale);
        }
        assert(edges.Save(scale==1.f?L"settings-edges.png":L"settings-edges-150.png",&png,NULL)==Ok);
    }
}

int main(){
    GdiplusStartupInput input;
    ULONG_PTR graphicsToken;
    assert(GdiplusStartup(&graphicsToken,&input,nullptr)==Ok);
    runSettingsTests();
    GdiplusShutdown(graphicsToken);
}
