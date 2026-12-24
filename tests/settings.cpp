// Offscreen test for LAN and clipboard preferences, using sample data only.
#include "../windows/settings.cpp"
#include "../windows/hub_settings.h"
#include <cassert>
int main() {
    PopupGetTheme(&g_set.th);
    g_set.hover=g_set.hoverTab=-1;
    g_set.scale=1.5f;
    g_set.tab=STAB_LINK;
    g_set.tabPosition=STAB_LINK;
    SetRow rows[]={
        {STAB_LINK,SR_GROUP,0,0,L"自动连接"},
        {STAB_LINK,SR_SWITCH,0,0,L"启用局域网联动",L"",TRUE,TRUE},
        {STAB_LINK,SR_ROW,0,0,L"共享显示器",L"主显示器 · LHC907D",FALSE,TRUE},
        {STAB_LINK,SR_GROUP,0,0,L"连接状态"},
        {STAB_LINK,SR_ROW,0,0,L"对端状态",L"在线 · 192.0.2.11"},
        {STAB_LINK,SR_ROW,0,0,L"本机地址",L"192.0.2.10:47823"},
        {STAB_LINK,SR_ROW,0,0,L"忘记此电脑",L"同时关闭联动",FALSE,TRUE},
        {STAB_LINK,SR_GROUP,0,0,L"剪贴板同步",L"两台电脑都需开启对应类型"},
        {STAB_LINK,SR_SWITCH,415,0,L"同步图片",L"仅同步开启后新复制的图片",TRUE,TRUE},
        {STAB_LINK,SR_SWITCH,417,0,L"同步文本",L"仅纯文本，最多 1 MB，可能包含密码和验证码",FALSE,TRUE},
        {STAB_LINK,SR_SWITCH,418,0,L"同步文件",L"合计 50 MB 以内自动发送，超出需确认。暂存 24 小时。",FALSE,TRUE},
        {STAB_LINK,SR_ROW,416,0,L"单张图片上限",L"30 MB",FALSE,TRUE},
        {STAB_LINK,SR_ROW,0,0,L"同步状态",L"等待复制内容"}
    };
    g_set.n=sizeof rows/sizeof rows[0];
    memcpy(g_set.rows,rows,sizeof rows);
    int hub = g_set.n;
    g_set.n += buildHubRows(g_set.rows+hub,L"Ctrl + Alt + 空格",L"顶部居中",
                           L"配对暂存区",L"3 项 · 18.6 MB / 4 GB",L"3 个模块 · 暂存区 2 格");
    int afterHub = g_set.n;
    assert(g_set.rows[hub+1].id == SID_LAYOUT && g_set.rows[hub+1].enabled);
    const SetRow other[] = {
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
        {STAB_GENERAL,SR_ROW,404,0,L"检查更新",L"检查新版",FALSE,TRUE},
        {STAB_GENERAL,SR_ROW,405,0,L"关于 OrbitHub",L"v3.0.0-beta.1",FALSE,TRUE},
        {STAB_GENERAL,SR_GROUP,0,0,L"配置与诊断"},
        {STAB_GENERAL,SR_ROW,403,0,L"编辑配置文件",L"inputs.ini",FALSE,TRUE},
        {STAB_GENERAL,SR_ROW,0,0,L"对端版本",L"v3.0.0-beta.1"},
        {STAB_GENERAL,SR_ROW,406,0,L"调试日志",L"点击打开",FALSE,TRUE}
    };
    assert(g_set.n + sizeof other / sizeof other[0] <= MAX_ROWS);
    memcpy(g_set.rows+g_set.n,other,sizeof other);
    g_set.n += sizeof other / sizeof other[0];
    computeSize();
    int h=g_set.h;
    for (int t=0;t<TAB_COUNT;t++) {
        g_set.tab=t;
        computeSize();
        assert(g_set.h==h && !!g_set.rowVis[0]==(t==STAB_LINK));
        RectF tab=tabItemDip(t);
        assert(hitTab(NULL,S(tab.X+tab.Width/2),S(tab.Y+tab.Height/2))==t);
    }
    g_set.tab=STAB_LINK;
    computeSize();
    assert(h<=S(720));
    for(int i=8;i<=10;i++) {
        const RECT r=g_set.rowDip[i];
        assert(r.bottom-r.top>H_ROW && g_set.rowDip[i+1].top==r.bottom);
        assert(hitRow(NULL,S(r.right-30),S((r.top+r.bottom)/2))==i);
    }
    assert(S(g_set.rowDip[12].bottom+PAD_BOT)<=h+1);
    Bitmap canvas(g_set.w,h,PixelFormat32bppPARGB);
    {
        Graphics g(&canvas);
        drawSettings(g,g_set.w,h,g_set.scale);
    }
    CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    assert(canvas.Save(L"settings.png",&png,NULL)==Ok);
    g_set.tab=STAB_HUB;
    g_set.tabPosition=STAB_HUB;
    computeSize();
    assert(g_set.h==h && S(g_set.rowDip[afterHub-1].bottom+PAD_BOT)<=h+1);
    for (int i=hub;i<afterHub;++i) {
        const SetRow &entry=g_set.rows[i];
        if (entry.kind==SR_GROUP) continue;
        const RECT r=g_set.rowDip[i];
        assert(hitRow(NULL,S(r.right-20),S((r.top+r.bottom)/2))==i);
        assert((entry.id!=0)==!!entry.enabled);
        if (entry.detail[0]) assert(r.bottom-r.top>H_ROW);
    }
    {
        Graphics g(&canvas);
        drawSettings(g,g_set.w,h,g_set.scale);
    }
    assert(canvas.Save(L"settings-hub.png",&png,NULL)==Ok);
    for (int t : {STAB_DISPLAY,STAB_GENERAL}) {
        g_set.tab=t;
        g_set.tabPosition=(float)t;
        computeSize();
        {
            Graphics g(&canvas);
            drawSettings(g,g_set.w,h,g_set.scale);
        }
        assert(canvas.Save(t==STAB_DISPLAY ? L"settings-display.png" : L"settings-general.png",&png,NULL)==Ok);
    }
    g_set.tab=STAB_LINK;
    g_set.maxHeight=600;
    computeSize();
    assert(g_set.h<=600);
    assert((g_set.rowDip[12].bottom+PAD_BOT)*g_set.w/SET_W<=g_set.h);
}
