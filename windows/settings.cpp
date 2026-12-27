// settings.cpp — OrbitHub 侧边导航与分组设置
//
// 前四页用于多设备协同，后两页用于工具台和应用设置。
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <math.h>
#include <algorithm>
#include <stdio.h>
#include "settings.h"
#include "../shared/desk.h"
#include "glass.h"
#include "motion_clock.h"
#include "orbit_mark.h"
#include "device_settings.h"
#include "ui_theme.h"     // UiTheme / UiGetTheme

using namespace Gdiplus;

#define SET_CLASS  L"MISettingsWnd"
#define PICK_CLASS L"MIPickBoxWnd"

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
typedef HRESULT (WINAPI *PFN_DwmSet2)(HWND, DWORD, LPCVOID, DWORD);

// ---------------- 布局常量（DIP） ----------------
static const int SET_W      = 760;
static const int RAIL_W     = 186;
static const int TITLE_H    = 64;
static const int H_GROUP    = 22;
static const int H_ROW      = 44;
static const int H_SEP      = 10;
static const int PAD_X      = 26;
static const int CARD_X     = RAIL_W + PAD_X;
static const int CARD_W     = SET_W - CARD_X - PAD_X;
static const int PAD_TOP    = 2;
static const int PAD_BOT    = 22;
static const int CARD_GAP   = 17;
// Keep the original window size. Longer pages scroll below the fixed title.
static const int PAGE_H     = 626;
static const int TAB_COUNT  = STAB_COUNT;
static const int MAX_ROWS   = SETTINGS_MAX_ROWS;

static const WCHAR *TAB_NAMES[TAB_COUNT] = {
    L"设备与同步", L"键鼠切换", L"显示器", L"剪贴板与文件", L"工具台", L"通用"
};

typedef struct {
    BOOL   used;
    SetRow rows[MAX_ROWS];
    int    n;
    int    tab;            // 当前选中的标签页
    float tabPosition, switchProgress;
    float savedOffset[TAB_COUNT];
    float offset, targetOffset, maxOffset, viewportHeight, thumbGrab;
    bool draggingThumb;
    int slidingSwitch;
    int device; // one-based roster slot while viewing a device detail page
    float parentOffset;
    int maxWidth, maxHeight;
    SetActionFn cb;
    UiTheme th;
    float  scale;
    int    w, h;           // 像素
    int    pressedAction;
    int    focusRow;       // Tab 键选择的条目，-1 = 侧栏
    int    hover;          // 当前悬停的 rows 下标，-1 = 无
    int    hoverTab;       // 当前悬停的 tab 下标，-1 = 无
    BOOL   hoverClose;
    BOOL   tracking;
    RECT   rowDip[MAX_ROWS]; // 当前 tab 下每一行的 DIP 区域
    BOOL   rowVis[MAX_ROWS];
} SET;

static SET g_set;
static OrbitMotion::FrameClock settingFrames;
static constexpr UINT settingFrameMessage=WM_APP+0x389;
static double settingTick=0;
static BOOL g_setClassReady = FALSE;
static BOOL g_pickClassReady = FALSE;
static bool pickerOpen();

static int S(float v) { return (int)(v * g_set.scale + 0.5f); }

static void computeSize(void);

static int dpiOfMon(HMONITOR hm) {
    int d = 96;
    if (hm) {
        HMODULE s = LoadLibraryW(L"shcore.dll");
        if (s) {
            typedef HRESULT (WINAPI *PFN)(HMONITOR, int, UINT*, UINT*);
            PFN f = (PFN)GetProcAddress(s, "GetDpiForMonitor");
            if (f) {
                UINT x = 96, y = 96;
                if (SUCCEEDED(f(hm, 0, &x, &y)) && x > 0) d = (int)x;
            }
            FreeLibrary(s);
        }
    }
    return d;
}

static bool measureForMonitor(HMONITOR monitor,int dpi,MONITORINFO &mi) {
    g_set.scale = dpi>0 ? dpi/96.f : 1.f;
    g_set.maxWidth=g_set.maxHeight=0;
    mi.cbSize=sizeof(mi);
    const bool found=monitor && GetMonitorInfoW(monitor,&mi);
    if (found) {
        if (Glass::compactUltrawide(mi.rcMonitor,dpi)) g_set.scale=1.08f;
        g_set.maxHeight=mi.rcWork.bottom-mi.rcWork.top;
        g_set.maxWidth=mi.rcWork.right-mi.rcWork.left;
    }
    computeSize();
    return found;
}

static void applyDpi(HWND h, int dpi, RECT target) {
    MONITORINFO mi={};
    if (measureForMonitor(MonitorFromRect(&target,MONITOR_DEFAULTTONEAREST),dpi,mi)) {
        target.left=std::max(mi.rcWork.left,std::min(target.left,mi.rcWork.right-g_set.w));
        target.top=std::max(mi.rcWork.top,std::min(target.top,mi.rcWork.bottom-g_set.h));
    }
    SetWindowPos(h,NULL,target.left,target.top,g_set.w,g_set.h,SWP_NOZORDER|SWP_NOACTIVATE);
    InvalidateRect(h,NULL,FALSE);
}

static void Text2(Graphics &g, const WCHAR *s, Font *f, RectF rc, Color c, StringAlignment al) {
    SolidBrush br(c);
    StringFormat sf;
    sf.SetAlignment(al);
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    g.SetPixelOffsetMode(PixelOffsetModeDefault);
    g.DrawString(s, -1, f, rc, &sf, &br);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
}

// ---------------- 分页布局计算 ----------------
static RectF tabItemDip(float t) {
    // Interpolate the separator gap as well, so the focus bar never jumps.
    const float gap=20.f*std::clamp(t-3.f,0.f,1.f);
    return RectF(12, TITLE_H + 3.f + t * 42.f + gap, RAIL_W - 24, 38);
}

static bool detailPage(){return g_set.device>0 && g_set.tab==STAB_LINK;}
static RectF backButton(){return RectF(CARD_X-4,TITLE_H/2-15,30,30);}
static RectF closeBtnDip(void) {
    return RectF(SET_W - PAD_X - 28, TITLE_H / 2 - 15, 30, 30);
}

static int rowHeight(const SetRow &row) {
    if (row.member) return 36;
    if (row.detail[0]) return 58;
    if (row.kind==SR_SWITCH && row.value[0]) return 54;
    return H_ROW;
}

static void computeSize(void) {
    int y = TITLE_H + PAD_TOP;
    BOOL anyBefore = FALSE;
    BOOL inCard = FALSE;

    for (int i = 0; i < g_set.n; i++) {
        g_set.rowVis[i] = FALSE;
        ZeroMemory(&g_set.rowDip[i], sizeof(RECT));
        if (g_set.rows[i].tab != g_set.tab) continue;

        int kind = g_set.rows[i].kind;
        if (kind == SR_SEP) {
            if (inCard) { inCard = FALSE; }
            y += H_SEP;
            continue;
        }
        if (kind == SR_GROUP) {
            if (anyBefore) y += CARD_GAP;
            inCard = FALSE;
            g_set.rowVis[i] = TRUE;
            g_set.rowDip[i].left = CARD_X;
            g_set.rowDip[i].top = y;
            g_set.rowDip[i].right = SET_W - PAD_X;
            g_set.rowDip[i].bottom = y + H_GROUP;
            y += H_GROUP + 4;
            anyBefore = TRUE;
            continue;
        }

        // SR_ROW / SR_SWITCH
        inCard = TRUE;
        g_set.rowVis[i] = TRUE;
        g_set.rowDip[i].left = CARD_X;
        g_set.rowDip[i].top = y;
        g_set.rowDip[i].right = SET_W - PAD_X;
        y += rowHeight(g_set.rows[i]);
        g_set.rowDip[i].bottom = y;
        anyBefore = TRUE;
    }

    const int contentBottom=y;
    // Reserve the tallest page so the window stays still when changing tabs.
    int heights[TAB_COUNT] = {};
    for (int i=0; i<g_set.n; ++i) {
        const SetRow &row=g_set.rows[i];
        int &height=heights[row.tab];
        if (row.kind==SR_GROUP) height += (height ? CARD_GAP : 0) + H_GROUP + 4;
        else height += row.kind==SR_SEP ? H_SEP : rowHeight(row);
    }
    for (int content:heights) y=std::max(y,TITLE_H+PAD_TOP+content);
    y=std::max(y,(int)tabItemDip(TAB_COUNT-1).GetBottom());
    // Short work areas scroll content before reducing the type size.
    int hgt=std::min(PAGE_H,std::max(474,y+PAD_BOT));
    if(g_set.maxHeight>0)hgt=std::min(hgt,std::max(440,int(g_set.maxHeight/g_set.scale)));
    g_set.viewportHeight=float(hgt-TITLE_H);
    g_set.maxOffset=float(std::max(0,contentBottom+PAD_BOT-hgt));
    g_set.offset=std::min(g_set.offset,g_set.maxOffset);
    g_set.targetOffset=std::min(g_set.targetOffset,g_set.maxOffset);
    g_set.w = S((float)SET_W);
    if (g_set.maxWidth>0) g_set.w=std::min(g_set.w,g_set.maxWidth);
    if (g_set.maxHeight>0) g_set.w=std::min(g_set.w,g_set.maxHeight*SET_W/hgt);
    g_set.h = (g_set.w*hgt + SET_W/2)/SET_W;
}

static RectF scrollThumb() {
    if(g_set.maxOffset<=0)return {};
    const float view=g_set.viewportHeight;
    const float h=view*view/(view+g_set.maxOffset);
    return RectF(SET_W-12.f,TITLE_H+g_set.offset*(view-h)/g_set.maxOffset,4,h);
}

// ---------------- 绘制 ----------------
static void drawSwitch(Graphics &g, RECT r, BOOL on,float amount,BOOL enabled) {
    float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    RectF track((REAL)r.left, (REAL)r.top, w, h);
    bool dark=g_set.th.dark;
    const unsigned fill=on ? (dark ? 0x108cff : 0x0574dc)
                           : (dark ? 0x7b8999 : 0x7c8796);
    Glass::flat(g,track,h/2,Glass::rgb(fill,enabled ? 255 : 132));
    float pad = 2.f;
    float knob = h - pad * 2;
    float kx = track.X + pad + amount*(w-knob-2*pad);
    SolidBrush shadow(Color(38, 6, 12, 30));
    g.FillEllipse(&shadow,kx,track.Y+pad+1,knob,knob);
    SolidBrush kb(Color(enabled ? 255 : 180, 255, 255, 255));
    g.FillEllipse(&kb, kx, track.Y + pad, knob, knob);
}

static void drawCard(Graphics &g, int topY, int botY) {
    if (botY <= topY) return;
    RectF card(CARD_X, (REAL)topY, CARD_W, (REAL)(botY - topY));
    Glass::flat(g,card,12,Glass::rgb(g_set.th.dark?0x292c32:0xffffff),
                Glass::rgb(g_set.th.dark?0xffffff:0x1a2638,g_set.th.dark?13:21));
}

static float scOf(HWND h) {
    RECT cr;
    if (!h || !GetClientRect(h, &cr) || cr.right <= 0)
        return g_set.w > 0 ? (float)g_set.w / SET_W : g_set.scale;
    return (float)cr.right / (float)SET_W;
}

// Navigation marks on an 18-DIP grid, independent of installed symbol fonts.
static void drawSectionIcon(Graphics &g,int tab,float x,float y,Color color) {
    GraphicsState transform=g.Save();
    g.TranslateTransform(x,y);
    Pen pen(color,1.55f);
    pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    pen.SetLineJoin(LineJoinRound);
    if(tab==STAB_HUB || tab==STAB_DISPLAY) {
        GraphicsPath frame;
        Glass::outline(frame,RectF(1.25f,2.5f,15.5f,tab==STAB_HUB?13.f:10.5f),2.6f);
        g.DrawPath(&pen,&frame);
        if(tab==STAB_HUB) {
            g.DrawLine(&pen,1.5f,7.f,16.5f,7.f);
            g.DrawLine(&pen,7.f,7.f,7.f,15.5f);
        } else {
            g.DrawLine(&pen,9.f,13.f,9.f,16.f);
            g.DrawLine(&pen,5.7f,16.f,12.3f,16.f);
        }
    } else if(tab==STAB_HANDOFF) {
        GraphicsPath shell;
        Glass::outline(shell,RectF(3.5f,1.1f,11.f,15.8f),5.5f);
        g.DrawPath(&pen,&shell);
        g.DrawLine(&pen,9.f,4.3f,9.f,7.2f);
    } else if(tab==STAB_CLIP) {
        GraphicsPath clip;
        Glass::outline(clip,RectF(6.f,1.1f,6.f,3.5f),1.5f);
        g.DrawPath(&pen,&clip);
        GraphicsPath sheet;
        sheet.AddLine(5.5f,2.7f,4.3f,2.7f);
        sheet.AddArc(2.3f,2.7f,4.f,4.f,-90.f,-90.f);
        sheet.AddArc(2.3f,12.8f,4.f,4.f,180.f,-90.f);
        sheet.AddArc(11.7f,12.8f,4.f,4.f,90.f,-90.f);
        sheet.AddArc(11.7f,2.7f,4.f,4.f,0.f,-90.f);
        sheet.AddLine(13.7f,2.7f,12.5f,2.7f);
        g.DrawPath(&pen,&sheet);
        g.DrawLine(&pen,6.f,8.4f,12.f,8.4f);
        g.DrawLine(&pen,6.f,12.f,10.f,12.f);
    } else if(tab==STAB_LINK) {
        g.TranslateTransform(9.f,9.f);
        g.RotateTransform(-45.f);
        for(int side=0;side<2;side++) {
            g.DrawArc(&pen,2.f,-3.4f,6.8f,6.8f,-90.f,180.f);
            g.DrawLine(&pen,1.4f,-3.4f,5.4f,-3.4f);
            g.DrawLine(&pen,1.4f,3.4f,5.4f,3.4f);
            g.RotateTransform(180);
        }
        g.DrawLine(&pen,-3.f,0.f,3.f,0.f);
    } else {
        PointF pts[24];
        for(int i=0;i<24;i++) {
            float angle=i*3.14159265f/12.f;
            float radius=i%4==0 || i%4==3 ? 7.9f : 6.2f;
            pts[i]=PointF(9+radius*cosf(angle),9+radius*sinf(angle));
        }
        g.DrawPolygon(&pen,pts,24);
        g.DrawEllipse(&pen,6.2f,6.2f,5.6f,5.6f);
    }
    g.Restore(transform);
}

static void drawSettings(Graphics &g,int W,int H,float sc) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    g.ScaleTransform(sc, sc);
    const bool dark=g_set.th.dark;
    const Color main=Glass::rgb(dark?0xf3f5f8:0x1c2230);
    const Color sub=Glass::rgb(dark?0xc6cad2:0x475265);
    const Color hint=Glass::rgb(dark?0xaeb5c0:0x596479);
    const Color selected=Glass::rgb(dark?0x8ec6ff:0x0758b2);
    const Color hover=Glass::rgb(dark?0xffffff:0x162b4e,dark?13:11);
    const float height=H/sc;
    g.Clear(Glass::rgb(dark?0x1e2025:0xf7f8fa));
    SolidBrush rail(Glass::rgb(dark?0x17191e:0xedf0f5));
    g.FillRectangle(&rail,0.f,0.f,(REAL)RAIL_W,height);
    Pen split(Glass::rgb(dark?0xffffff:0x071828,dark?18:22),1/sc);
    g.DrawLine(&split,(REAL)RAIL_W,0.f,(REAL)RAIL_W,height);
    OrbitMark::draw(g,32.f,TITLE_H*.5f,25.f,main);

    const WCHAR *fam = L"Microsoft YaHei UI";
    { FontFamily ff(fam); if (!ff.IsAvailable()) fam = L"Segoe UI"; }
    FontFamily ff(fam);

    Font fBrand(L"Segoe UI",17.5f,FontStyleBold,UnitPixel);
    Font fTitle(&ff, 19.f, FontStyleBold, UnitPixel);
    Font fTab(&ff, 14.f, FontStyleRegular, UnitPixel);
    Font fTabSel(&ff, 14.f, FontStyleBold, UnitPixel);
    Font fGroup(&ff, 13.f, FontStyleBold, UnitPixel);
    Font fRow(&ff, 14.f, FontStyleRegular, UnitPixel);
    Font fVal(&ff, 13.5f, FontStyleRegular, UnitPixel);
    Font fHint(&ff, 12.5f, FontStyleRegular, UnitPixel);

    // ---- 标题栏 ----
    Text2(g,L"OrbitHub",&fBrand,RectF(48,-1,RAIL_W-50,TITLE_H),main,StringAlignmentNear);
    if(detailPage()){
        auto b=backButton();
        Glass::flat(g,b,8,hover);
        float cx=b.X+14,cy=b.Y+15;
        Pen arrow(selected,1.7f);
        arrow.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        g.DrawLine(&arrow,cx+2,cy-5,cx-3,cy);
        g.DrawLine(&arrow,cx-3,cy,cx+2,cy+5);
        Text2(g,L"设备专属设置",&fTitle,RectF(CARD_X+37,0,170,TITLE_H),main,StringAlignmentNear);
        // Keep the target visible even after the selector has scrolled away.
        if(g_set.offset>36){
            for(int i=0;i<g_set.n;++i)if(g_set.rows[i].id==SID_DEVICE_SWITCH){
                auto &r=g_set.rows[i];
                std::wstring title=std::wstring(1,WCHAR(L'A'+r.index))+L"   "+r.label;
                Color tint(BYTE(255*std::min(1.f,(g_set.offset-36)/22)),sub.GetRed(),sub.GetGreen(),sub.GetBlue());
                Text2(g,title.c_str(),&fTabSel,RectF(CARD_X+210,0,CARD_W-262,TITLE_H),tint,StringAlignmentFar);
                break;
            }
        }
    }else Text2(g,TAB_NAMES[g_set.tab],&fTitle,RectF(CARD_X-1,0,CARD_W-42,TITLE_H),main,StringAlignmentNear);

    // 关闭按钮
    {
        RectF crClose = closeBtnDip();
        if(g_set.hoverClose) Glass::flat(g,crClose,10,hover);
        float cx = crClose.X + crClose.Width / 2.0f;
        float cy = crClose.Y + crClose.Height / 2.0f;
        Pen pen(g_set.hoverClose ? main : sub, 1.5f);
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        g.DrawLine(&pen, (REAL)(cx - 4), (REAL)(cy - 4), (REAL)(cx + 4), (REAL)(cy + 4));
        g.DrawLine(&pen, (REAL)(cx + 4), (REAL)(cy - 4), (REAL)(cx - 4), (REAL)(cy + 4));
    }

    // The selection slides, while all hit targets and labels stay in place.
    {
        const float line=(tabItemDip(3).GetBottom()+tabItemDip(4).Y)*.5f;
        g.DrawLine(&split,23.f,line,float(RAIL_W-23),line);
        const RectF marker=tabItemDip(g_set.tabPosition);
        Glass::flat(g,marker,9,Glass::rgb(dark?0x29384e:0xd9e7fc));
        for(int t=0;t<TAB_COUNT;t++){
            auto ir=tabItemDip(t);
            bool sel=t==g_set.tab;
            if(!sel && t==g_set.hoverTab)Glass::flat(g,ir,9,hover);
            drawSectionIcon(g,t,ir.X+11,ir.Y+10,sel?selected:sub);
            Text2(g,TAB_NAMES[t],sel?&fTabSel:&fTab,RectF(ir.X+38,ir.Y,ir.Width-44,ir.Height),
                  sel?selected:main,StringAlignmentNear);
        }
        // Keep this computer identifiable while editing the other pages.
        const int self=mi_desk_self();
        if(self>=0 && height>=tabItemDip(TAB_COUNT-1).GetBottom()+84){
            int online=0;
            const int count=mi_desk_count();
            for(int i=0;i<count;i++)if(mi_desk_online(i))++online;
            WCHAR name[108]={},info[48]={};
            MultiByteToWideChar(CP_UTF8,0,mi_desk_name(self),-1,name,_countof(name));
            if(online>1)swprintf(info,_countof(info),L"%d 台设备在线",online);
            else wcscpy(info,L"本机");
            g.DrawLine(&split,23.f,height-76.f,float(RAIL_W-23),height-76.f);
            Text2(g,name,&fTabSel,RectF(21,height-64,RAIL_W-37,22),main,StringAlignmentNear);
            SolidBrush status(online>1?Glass::rgb(dark?0x5bd5ab:0x168564):hint);
            g.FillEllipse(&status,24.f,height-31.f,6.f,6.f);
            Text2(g,info,&fHint,RectF(36,height-40,RAIL_W-50,23),sub,StringAlignmentNear);
        }
    }

    const auto content=g.Save();
    if(g_set.maxOffset>0) {
        g.SetClip(RectF(RAIL_W,TITLE_H,SET_W-RAIL_W,g_set.viewportHeight),CombineModeIntersect);
        g.TranslateTransform(0,-g_set.offset);
    }
    {
        int i = 0;
        while (i < g_set.n) {
            if (!g_set.rowVis[i] ||
                (g_set.rows[i].kind != SR_ROW && g_set.rows[i].kind != SR_SWITCH)) {
                i++;
                continue;
            }
            int start = i;
            int topY = g_set.rowDip[i].top;
            int botY = g_set.rowDip[i].bottom;
            while (i + 1 < g_set.n && g_set.rowVis[i + 1] &&
                   (g_set.rows[i + 1].kind == SR_ROW || g_set.rows[i + 1].kind == SR_SWITCH)) {
                i++;
                botY = g_set.rowDip[i].bottom;
            }
            drawCard(g, topY, botY);

            // 卡片内行间细分割线
            Pen sep(dark ? Color(24, 255, 255, 255) : Color(24, 26, 49, 70), 1/sc);
            for (int k = start + 1; k <= i; k++) {
                float ly = (float)g_set.rowDip[k].top + 0.5f;
                g.DrawLine(&sep, (REAL)(CARD_X + 14), ly, (REAL)(SET_W - PAD_X - 14), ly);
            }
            i++;
        }
    }

    // ---- 画各行文字、开关与悬停态 ----
    for (int i = 0; i < g_set.n; i++) {
        if (!g_set.rowVis[i]) continue;
        SetRow *r = &g_set.rows[i];
        RECT rd = g_set.rowDip[i];
        int y = rd.top;
        int rh = rd.bottom - rd.top;

        if (r->kind == SR_GROUP) {
            Text2(g, r->label, &fGroup,
                  RectF((REAL)(CARD_X + 2), (REAL)y, (REAL)(r->value[0]?164:CARD_W-8), (REAL)rh),
                  sub, StringAlignmentNear);
            if (r->value[0])
                Text2(g,r->value,&fHint,RectF(CARD_X+172,(REAL)y,CARD_W-176,(REAL)rh),
                      hint,StringAlignmentFar);
            continue;
        }

        BOOL hov = (i == g_set.hover) && r->enabled;
        if (hov) {
            Glass::flat(g,RectF(CARD_X+4,(REAL)y+3,CARD_W-8,(REAL)rh-6),11,hover);
        }
        if (g_set.focusRow==i && r->enabled) {
            GraphicsPath focus;
            Glass::outline(focus,RectF(CARD_X+3,(REAL)y+2,CARD_W-6,(REAL)rh-4),12);
            Pen ring(selected,1.8f);
            g.DrawPath(&ring,&focus);
        }

        Color lc = r->primary && r->enabled ? selected : (r->enabled || !r->id ? main : hint);
        float textL = (REAL)(CARD_X + 13);
        float textR = (REAL)(SET_W - PAD_X - 14);

        if(r->member>=1 && r->member<=3){
            const int slot=r->member-1;
            static const unsigned hues[][3]={{0x126bbb,0x097463,0x734abc},{0x90ccff,0x76e4c5,0xcab2ff}};
            const unsigned hue=hues[dark][slot];
            const WCHAR tag[]={WCHAR(L'A'+slot),0};
            const float mid=y+rh*.5f;
            Glass::flat(g,RectF(textL+2,mid-11,22,22),6,Glass::rgb(hue,dark?36:26));
            Text2(g,tag,&fGroup,RectF(textL+2,mid-11.5f,22,22),Glass::rgb(hue),StringAlignmentCenter);
            Text2(g,r->label,&fRow,RectF(textL+32,y,textR-textL-180,rh),main,StringAlignmentNear);
            Text2(g,r->value,&fVal,RectF(textR-144,y,r->enabled?126:144,rh),r->on?sub:hint,StringAlignmentFar);
            if(r->enabled){
                Pen p(hint,1.3f);p.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                g.DrawLine(&p,textR-7,mid-4,textR-3,mid);
                g.DrawLine(&p,textR-3,mid,textR-7,mid+4);
            }
        } else if (r->kind == SR_SWITCH) {
            float width = textR - textL - 52;
            if (r->value[0]) {
                Text2(g,r->label,&fRow,RectF(textL,y+7,width,22),lc,StringAlignmentNear);
                Text2(g,r->value,&fHint,RectF(textL,y+29,width,19),hint,StringAlignmentNear);
            } else {
                Text2(g,r->label,&fRow,RectF(textL,y,width,rh),lc,StringAlignmentNear);
            }
            RECT sw;
            sw.left = (int)(textR - 36);
            sw.right = (int)textR;
            sw.top = (int)(y + (rh - 22) / 2.0f);
            sw.bottom = (int)(y + (rh + 22) / 2.0f);
            float progress=g_set.slidingSwitch && r->id==g_set.slidingSwitch ? g_set.switchProgress : 1;
            drawSwitch(g,sw,r->on,r->on ? progress : 1-progress,r->enabled);
        } else {
            float valRight = r->enabled ? (textR - 14) : textR;
            const float split = textL + (r->detail[0] ? 272.f : 156.f);
            if (r->detail[0]) {
                Text2(g,r->label,&fRow,RectF(textL,y+8,258,21),main,StringAlignmentNear);
                Text2(g,r->detail,&fHint,RectF(textL,y+29,268,20),hint,StringAlignmentNear);
            } else {
                Text2(g,r->label,&fRow,RectF(textL,y,split-textL-5,rh),lc,StringAlignmentNear);
            }
            if (r->value[0]) {
                Text2(g,r->value,&fVal,RectF(split,y,valRight-split,rh),
                      sub,StringAlignmentFar);
            }
            if (r->enabled) {
                // 右侧轻提示箭头 ›
                float cx = textR - 5.0f;
                float cy = y + rh / 2.0f;
                Pen cp(hint, 1.3f);
                cp.SetStartCap(LineCapRound);
                cp.SetEndCap(LineCapRound);
                g.DrawLine(&cp, cx - 3.0f, cy - 4.0f, cx + 1.0f, cy);
                g.DrawLine(&cp, cx + 1.0f, cy, cx - 3.0f, cy + 4.0f);
            }
        }
    }
    g.Restore(content);
    if(g_set.offset>0){
        g.DrawLine(&split,float(RAIL_W),float(TITLE_H),float(SET_W),float(TITLE_H));
    }
    if(g_set.maxOffset>0)
        Glass::flat(g,scrollThumb(),2,Glass::rgb(dark?0xd2dfef:0x293e54,g_set.draggingThumb?134:69));
}

static void paint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc0 = BeginPaint(h, &ps);

    RECT cr;
    GetClientRect(h, &cr);
    int W = cr.right > 0 ? cr.right : g_set.w;
    int H = cr.bottom > 0 ? cr.bottom : g_set.h;
    float sc = (float)W / (float)SET_W;

    HDC dc = CreateCompatibleDC(dc0);
    HBITMAP bmp = CreateCompatibleBitmap(dc0, W, H);
    HGDIOBJ old = SelectObject(dc, bmp);

    {
        Graphics g(dc);
        drawSettings(g,W,H,sc);
    }

    BitBlt(dc0, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

// ---------------- 命中 ----------------
static int hitTab(HWND h, int x, int y) {
    float sc = scOf(h);
    if (sc <= 0) sc = 1.0f;
    float dx = x / sc, dy = y / sc;
    for (int t = 0; t < TAB_COUNT; t++) {
        RectF r = tabItemDip(t);
        if (dx >= r.X && dx < r.X + r.Width && dy >= r.Y && dy < r.Y + r.Height) return t;
    }
    return -1;
}

static BOOL hitClose(HWND h, int x, int y) {
    float sc = scOf(h);
    if (sc <= 0) sc = 1.0f;
    float dx = x / sc, dy = y / sc;
    RectF r = closeBtnDip();
    return dx >= r.X && dx < r.X + r.Width && dy >= r.Y && dy < r.Y + r.Height;
}

static bool hitBack(HWND h,int x,int y){
    float sc=scOf(h);
    return detailPage() && sc>0 && backButton().Contains(x/sc,y/sc);
}
static int hitRow(HWND h, int x, int y) {
    float sc = scOf(h);
    if (sc <= 0) sc = 1.0f;
    float dx = x / sc, dy = y / sc;
    if(dy<TITLE_H || dy>=TITLE_H+g_set.viewportHeight)return -1;
    dy+=g_set.offset;
    for (int i = 0; i < g_set.n; i++) {
        if (!g_set.rowVis[i]) continue;
        if (g_set.rows[i].kind != SR_ROW && g_set.rows[i].kind != SR_SWITCH) continue;
        RECT r = g_set.rowDip[i];
        if (dx >= r.left && dx < r.right && dy >= r.top && dy < r.bottom) return i;
    }
    return -1;
}

// The tab rail and toggle share a single wake-up. Use elapsed time so a
// high-refresh display gets more samples, not a shorter slide.
static bool queueSettingFrame(HWND h) {
    return settingFrames.request(h,settingFrameMessage) || SetTimer(h,1,15,NULL)!=0;
}
static bool startSettingMotion(HWND h) {
    if(!Glass::motion())return false;
    settingFrames.configure(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST));
    if(!settingTick)settingTick=OrbitMotion::nowMs();
    if(queueSettingFrame(h))return true;
    settingTick=0;
    return false;
}
static bool advanceSettings(float elapsed) {
    const float step=1-expf(-elapsed/38.f);
    if(g_set.slidingSwitch) {
        g_set.switchProgress+=(1-g_set.switchProgress)*step;
        if(g_set.switchProgress>.99f) {
            g_set.switchProgress=1;
            g_set.slidingSwitch=0;
        }
    }
    g_set.tabPosition+=(g_set.tab-g_set.tabPosition)*step;
    if(fabsf(g_set.tab-g_set.tabPosition)<.009f)g_set.tabPosition=(float)g_set.tab;
    g_set.offset+=(g_set.targetOffset-g_set.offset)*step;
    if(fabsf(g_set.targetOffset-g_set.offset)<.25f)g_set.offset=g_set.targetOffset;
    return g_set.slidingSwitch || g_set.tabPosition!=g_set.tab || g_set.offset!=g_set.targetOffset;
}
static void stepSettings(HWND h) {
    if(!settingTick)return;
    const double now=OrbitMotion::nowMs();
    const bool more=advanceSettings(float(now-settingTick));
    settingTick=now;
    if(!more || !queueSettingFrame(h)) {
        g_set.tabPosition=(float)g_set.tab;g_set.slidingSwitch=0;
        g_set.offset=g_set.targetOffset;
        settingTick=0;
        settingFrames.stop();KillTimer(h,1);
    }
    InvalidateRect(h,NULL,FALSE);
}
static void movePage(HWND h,float offset,bool animate=false) {
    g_set.targetOffset=std::clamp(offset,0.f,g_set.maxOffset);
    g_set.hover=g_set.pressedAction=-1;
    if(g_set.offset!=g_set.targetOffset && (!animate || !startSettingMotion(h)))
        g_set.offset=g_set.targetOffset;
    if(h)InvalidateRect(h,NULL,FALSE);
}
static void revealFocus(HWND h) {
    if(g_set.focusRow<0 || !g_set.maxOffset)return;
    const RECT r=g_set.rowDip[g_set.focusRow];
    if(r.top-g_set.offset<TITLE_H+PAD_TOP)movePage(h,float(r.top-TITLE_H-PAD_TOP));
    else if(r.bottom-g_set.offset>TITLE_H+g_set.viewportHeight-PAD_BOT)
        movePage(h,r.bottom-TITLE_H-g_set.viewportHeight+PAD_BOT);
}
static void selectDevice(int target){
    if(!g_set.cb || target<0 || target>3 || target==g_set.device)return;
    if(!g_set.device)g_set.parentOffset=g_set.offset;
    g_set.offset=g_set.targetOffset=target?0:g_set.parentOffset;
    g_set.focusRow=g_set.hover=g_set.pressedAction=-1;
    g_set.slidingSwitch=0;g_set.draggingThumb=false;
    g_set.device=target;
    g_set.cb(SID_DEVICE_REFRESH,0,nullptr);
}
static void switchTab(HWND h, int tab) {
    if(detailPage())selectDevice(0);
    if (tab < 0 || tab >= TAB_COUNT || tab == g_set.tab) return;
    g_set.savedOffset[g_set.tab]=g_set.offset;
    g_set.tab = tab;
    g_set.offset=g_set.targetOffset=g_set.savedOffset[tab];
    g_set.draggingThumb=false;g_set.pressedAction=-1;
    g_set.focusRow = -1;
    if (!startSettingMotion(h)) g_set.tabPosition=(float)tab;
    g_set.hover = -1;
    int oldH = g_set.h;
    computeSize();
    if (g_set.h != oldH) {
        RECT r;
        GetWindowRect(h, &r);
        SetWindowPos(h, NULL, r.left, r.top, g_set.w, g_set.h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(h, NULL, FALSE);
}

static void activateRow(HWND h,int i) {
    if (i<0 || i>=g_set.n || !g_set.rowVis[i] || !g_set.rows[i].enabled || !g_set.cb) return;
    const SetRow row=g_set.rows[i]; // 回调可能启动模态消息循环，不能保留可变行的引用
    if (row.kind!=SR_ROW && row.kind!=SR_SWITCH) return;
    if(row.kind==SR_SWITCH && startSettingMotion(h)) {
        g_set.switchProgress=g_set.slidingSwitch==row.id ? 1-g_set.switchProgress : 0;
        g_set.slidingSwitch=row.id;
    }
    if(row.id==SID_DEVICE_OPEN){
        if(mi_desk_member(row.index))selectDevice(row.index+1);
    }else if(row.id==SID_DEVICE_SWITCH){
        selectDevice(OrbitDevice::pickDevice(h,row.index)+1);
    }else if(row.id>=SID_DEVICE_FIELD && row.id<SID_DEVICE_FIELD+int(MI_DEVICE_FIELDS)){
        const int value=OrbitDevice::pick(h,row);
        if(!OrbitDevice::apply(row,value)){
            g_set.slidingSwitch=0;
            MessageBoxW(h,L"设置或设备已更改，未保存。请确认后重试。",L"设备专属设置",MB_ICONINFORMATION);
        }
        if(g_set.used && g_set.cb)g_set.cb(SID_DEVICE_REFRESH,0,nullptr);
    }else g_set.cb(row.id,row.index,row.monitorKey);
}

static int nextFocus(int current,int step) {
    for (int i=current+step; i>=0 && i<g_set.n; i+=step) {
        const SetRow &row=g_set.rows[i];
        if (g_set.rowVis[i] && row.enabled && (row.kind==SR_ROW || row.kind==SR_SWITCH))
            return i;
    }
    return -1;
}

// ---------------- 窗口过程 ----------------
static LRESULT CALLBACK setProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEACTIVATE:
        // A dismissal click must never toggle a setting underneath the picker.
        if(pickerOpen())return MA_ACTIVATEANDEAT;
        break;
    case WM_MOUSEWHEEL:
        if(g_set.maxOffset>0 && !g_set.draggingThumb) {
            g_set.focusRow=-1;
            movePage(h,g_set.targetOffset-GET_WHEEL_DELTA_WPARAM(wp)*(2.f*H_ROW/WHEEL_DELTA),true);
        }
        return 0;
    case WM_MOUSEMOVE: {
        if(g_set.draggingThumb && g_set.maxOffset>0) {
            const float y=GET_Y_LPARAM(lp)/scOf(h)-TITLE_H-g_set.thumbGrab;
            movePage(h,y*g_set.maxOffset/(g_set.viewportHeight-scrollThumb().Height));
            return 0;
        }
        if (!g_set.tracking) {
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = h;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            g_set.tracking = TRUE;
        }
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        int i = hitRow(h, x, y);
        int t = hitTab(h, x, y);
        BOOL cl = hitClose(h, x, y);
        if (i != g_set.hover || t != g_set.hoverTab || cl != g_set.hoverClose) {
            g_set.hover = i;
            g_set.hoverTab = t;
            g_set.hoverClose = cl;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_set.tracking = FALSE;
        if (g_set.hover != -1 || g_set.hoverTab != -1 || g_set.hoverClose) {
            g_set.hover = -1;
            g_set.hoverTab = -1;
            g_set.hoverClose = FALSE;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        if(g_set.focusRow>=0) {
            g_set.focusRow=-1;
            InvalidateRect(h,NULL,FALSE);
        }
        if(g_set.maxOffset>0) {
            auto thumb=scrollThumb();
            thumb.Inflate(6.f,0.f);
            const float sc=scOf(h);
            if(thumb.Contains(x/sc,y/sc)) {
                g_set.draggingThumb=true;
                g_set.thumbGrab=y/sc-thumb.Y;
                SetCapture(h);
                movePage(h,g_set.offset);
                return 0;
            }
            if(g_set.offset!=g_set.targetOffset)movePage(h,g_set.offset);
        }
        int row=hitRow(h,x,y), t=hitTab(h,x,y);
        g_set.pressedAction=hitBack(h,x,y) ? -20 : hitClose(h,x,y) ? -2 : t>=0 ? -3-t : row;
        if (g_set.pressedAction!=-1) SetCapture(h);
        float sc = scOf(h);
        if (sc > 0 && y < (int)(TITLE_H * sc) && !hitClose(h, x, y) && !hitBack(h,x,y)) {
            ReleaseCapture();
            SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        }
        return 0;
    }
    case WM_CANCELMODE:
        if (GetCapture()==h) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        g_set.pressedAction=-1;
        g_set.draggingThumb=false;
        InvalidateRect(h,NULL,FALSE);
        return 0;
    case WM_LBUTTONUP: {
        if(g_set.draggingThumb) { ReleaseCapture(); return 0; }
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        const int pressed=g_set.pressedAction;
        g_set.pressedAction=-1;
        if (GetCapture()==h) ReleaseCapture();
        if(pressed==-20 && hitBack(h,x,y)){selectDevice(0);return 0;}
        if (pressed==-2 && hitClose(h, x, y)) { SettingsDismiss(); return 0; }
        int t = hitTab(h, x, y);
        if (t >= 0 && pressed==-3-t) { switchTab(h, t); return 0; }
        int i = hitRow(h, x, y);
        if (i >= 0 && pressed==i) activateRow(h,i);
        return 0;
    }
    case settingFrameMessage:
        if(settingFrames.consume(wp))stepSettings(h);
        return 0;
    case WM_TIMER:
        if(wp==1)stepSettings(h);
        return 0;
    case WM_DESTROY:
        settingTick=0;
        settingFrames.shutdown();
        KillTimer(h,1);
        return 0;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        UiGetTheme(&g_set.th);
        InvalidateRect(h,NULL,FALSE);
        return 0;
    case WM_KEYDOWN:
        if(g_set.maxOffset>0 && (wp==VK_PRIOR || wp==VK_NEXT || wp==VK_HOME || wp==VK_END)) {
            g_set.focusRow=-1;
            const float page=g_set.viewportHeight-H_ROW;
            movePage(h,wp==VK_HOME?0:wp==VK_END?g_set.maxOffset:
                     g_set.targetOffset+(wp==VK_NEXT?page:-page),true);
            return 0;
        }
        if (wp == VK_LEFT || wp == VK_RIGHT || wp==VK_UP || wp==VK_DOWN)
            switchTab(h,(g_set.tab + (wp == VK_LEFT || wp==VK_UP ? TAB_COUNT-1 : 1)) % TAB_COUNT);
        if (wp==VK_TAB) {
            bool back=GetKeyState(VK_SHIFT)<0;
            int current=back && g_set.focusRow==-1 ? g_set.n : g_set.focusRow;
            g_set.focusRow=nextFocus(current,back?-1:1);
            revealFocus(h);
            InvalidateRect(h,NULL,FALSE);
        }
        if ((wp==VK_RETURN || wp==VK_SPACE) && !(lp & (1L<<30))) activateRow(h,g_set.focusRow);
        if ((wp==VK_ESCAPE || wp==VK_BACK) && detailPage()){selectDevice(0);return 0;}
        if (wp == VK_ESCAPE) { SettingsDismiss(); return 0; }
        return 0;
    case WM_DPICHANGED:
        applyDpi(h, HIWORD(wp), *reinterpret_cast<const RECT *>(lp));
        return 0;
    case WM_CLOSE:
        SettingsDismiss();
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void ensureClass(void) {
    if (g_setClassReady) return;
    GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    GdiplusStartup(&token, &gsi, NULL);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = setProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = SET_CLASS;
    wc.style = CS_DROPSHADOW;
    RegisterClassExW(&wc);
    g_setClassReady = TRUE;
}

// ---------------- 对外接口 ----------------
void SettingsShow(HWND owner, const SetRow *rows, int n, SetActionFn fn, int initialTab) {
    ensureClass();
    if (g_set.used) SettingsDismiss();

    ZeroMemory(&g_set, sizeof(g_set));
    g_set.used = TRUE;
    g_set.cb = fn;
    g_set.pressedAction = -1;
    g_set.focusRow = -1;
    g_set.tab = initialTab>=0 && initialTab<STAB_COUNT ? initialTab : STAB_LINK;
    g_set.n = (n > MAX_ROWS) ? MAX_ROWS : n;
    for (int i = 0; i < g_set.n; i++) g_set.rows[i] = rows[i];
    g_set.hover = -1;
    g_set.hoverTab = -1;

    UiGetTheme(&g_set.th);

    int x, y;
    g_set.tabPosition=(float)g_set.tab;
    POINT pointer = {};
    GetCursorPos(&pointer);
    HMONITOR target = MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi={};
    if (measureForMonitor(target,dpiOfMon(target),mi)) {
        x = (mi.rcWork.left + mi.rcWork.right - g_set.w) / 2;
        y = (mi.rcWork.top + mi.rcWork.bottom - g_set.h) / 2;
        if (y < mi.rcWork.top) y = mi.rcWork.top;
        if (x < mi.rcWork.left) x = mi.rcWork.left;
    } else {
        POINT p;
        GetCursorPos(&p);
        x = p.x - g_set.w / 2;
        y = p.y - g_set.h / 2;
    }

    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, SET_CLASS, L"OrbitHub 设置",
                             WS_POPUP | WS_CLIPCHILDREN,
                             x, y, g_set.w, g_set.h, owner, NULL,
                             GetModuleHandleW(NULL), NULL);
    if (!h) { g_set.used = FALSE; return; }

    {
        HMODULE dw = LoadLibraryW(L"dwmapi.dll");
        if (dw) {
            PFN_DwmSet2 set = (PFN_DwmSet2)GetProcAddress(dw, "DwmSetWindowAttribute");
            if (set) {
                DWORD corner = 2;
                set(h, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
                BOOL dk = g_set.th.dark;
                set(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &dk, sizeof(dk));
            }
            FreeLibrary(dw);
        }
    }

    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    SetFocus(h);
}

static bool sameAction(const SetRow *rows,int n,int pos) {
    if (pos<0 || pos>=g_set.n || pos>=n) return false;
    const SetRow &before=g_set.rows[pos], &after=rows[pos];
    return after.enabled && before.enabled && before.id==after.id && before.tab==after.tab &&
           before.index==after.index && before.kind==after.kind &&
           !wcscmp(before.label,after.label) && !_wcsicmp(before.monitorKey,after.monitorKey);
}

static int projectDeviceRows(const SetRow *rows,int n,SetRow *out,int slot){
    int count=0;
    for(int i=0;i<n && count<MAX_ROWS;++i)if(rows[i].tab!=STAB_LINK)out[count++]=rows[i];
    int added=OrbitDevice::build(out+count,MAX_ROWS-count,slot);
    return added?count+added:0;
}
void SettingsUpdate(const SetRow *rows, int n) {
    HWND h = SettingsHandle();
    if (!h) return;

    SetRow projected[MAX_ROWS];
    if(g_set.device){
        int count=projectDeviceRows(rows,n,projected,g_set.device-1);
        if(count){n=count;rows=projected;}
        else{g_set.device=0;g_set.offset=g_set.targetOffset=g_set.parentOffset;}
    }
    if (!sameAction(rows,n,g_set.focusRow)) g_set.focusRow=-1;
    int pressed=g_set.pressedAction;
    if(pressed>=0 && (!sameAction(rows,n,pressed) || g_set.rows[pressed].token!=rows[pressed].token ||
        (rows[pressed].kind==SR_SWITCH && g_set.rows[pressed].on!=rows[pressed].on)))g_set.pressedAction=-1;
    g_set.n = (n > MAX_ROWS) ? MAX_ROWS : n;
    for (int i = 0; i < g_set.n; i++) g_set.rows[i] = rows[i];
    if (g_set.hover >= g_set.n) g_set.hover = -1;

    int oldH = g_set.h;
    computeSize();
    if (g_set.h != oldH) {
        RECT r;
        GetWindowRect(h, &r);
        SetWindowPos(h, NULL, r.left, r.top, g_set.w, g_set.h,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(h, NULL, FALSE);
}

void SettingsDismiss(void) {
    HWND h = FindWindowW(SET_CLASS, NULL);
    if (h) DestroyWindow(h);
    g_set.used = FALSE;
}

HWND SettingsHandle(void) {
    return g_set.used ? FindWindowW(SET_CLASS, NULL) : NULL;
}

BOOL SettingsIsOpen(void) {
    return SettingsHandle() != NULL;
}

// ============================================================
//  PickBox：通用单选列表
// ============================================================
typedef struct {
    BOOL  used;
    WCHAR title[64];
    const WCHAR *const *items;
    int   n;
    int   sel;
    int   hover, pressed;
    BOOL  done;
    UiTheme th;
    float scale;
    int   w, h;
} PICK;

static PICK g_pick;
static bool pickerOpen() { return g_pick.used && !g_pick.done; }
static constexpr int pickDismiss=-2;

#define PICK_W 300

static int P(float v) { return (int)(v * g_pick.scale + 0.5f); }

static float psc(HWND h) {
    RECT cr;
    if (!h || !GetClientRect(h, &cr) || cr.right <= 0) return g_pick.scale;
    return (float)cr.right / (float)PICK_W;
}

static int pickRow(int y,float scale) {
    if(scale<=0 || y<46*scale) return -1;
    int row=(int)((y-46*scale)/(34*scale));
    return row<g_pick.n ? row : -1;
}

static RectF pickClose() { return RectF(PICK_W-40,8,30,30); }

static int pickTarget(int x,int y,float scale) {
    if(scale<=0)return -1;
    if(pickClose().Contains(x/scale,y/scale))return pickDismiss;
    return x<9*scale || x>=(PICK_W-9)*scale ? -1 : pickRow(y,scale);
}

static int pickNext(int index,int count,bool back) {
    if(count<1)return -1;
    if(index<0 || index>=count)return back?count-1:0;
    return (index+(back?count-1:1))%count;
}

static void drawPicker(Graphics &g,float sc) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const bool dark=g_pick.th.dark;
    const Color main=Glass::rgb(dark?0xf3f5f8:0x1c2230);
    const Color accent=Glass::rgb(dark?0x8ec6ff:0x0758b2);
    g.Clear(Glass::rgb(dark?0x22252b:0xf7f8fa));
    g.ScaleTransform(sc,sc);
    const WCHAR *fam=L"Microsoft YaHei UI";
    { FontFamily ff(fam); if (!ff.IsAvailable()) fam=L"Segoe UI"; }
    FontFamily ff(fam);
    Font title(&ff,14.f,FontStyleBold,UnitPixel);
    Font row(&ff,13.5f,FontStyleRegular,UnitPixel);
    Text2(g,g_pick.title,&title,RectF(16,0,PICK_W-57,46),main,StringAlignmentNear);
    RectF close=pickClose();
    if(g_pick.hover==pickDismiss)
        Glass::flat(g,close,10,Glass::rgb(dark?0xffffff:0x0a315d,20));
    float cx=close.X+15,cy=close.Y+15;
    Pen pen(main,1.5f);
    pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    g.DrawLine(&pen,cx-4,cy-4,cx+4,cy+4);
    g.DrawLine(&pen,cx+4,cy-4,cx-4,cy+4);
    for(int i=0;i<g_pick.n;i++) {
        float y=46.f+i*34.f;
        bool on=i==g_pick.sel;
        RectF choice(9,y+1,PICK_W-18,32);
        if(on) Glass::flat(g,choice,10,Glass::rgb(0xffffff,dark?23:255));
        if(i==g_pick.hover)
            Glass::flat(g,choice,10,Glass::rgb(dark?0xffffff:0x0a315d,i==g_pick.pressed?31:17));
        Text2(g,g_pick.items[i],&row,RectF(18,y,238,34),on?accent:main,StringAlignmentNear);
        if(on) {
            Pen check(accent,1.8f);
            check.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
            check.SetLineJoin(LineJoinRound);
            PointF points[]={{266,y+17},{270,y+21},{278,y+13}};
            g.DrawLines(&check,points,3);
        }
    }
}

static void pickPaint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc0 = BeginPaint(h, &ps);

    RECT cr;
    GetClientRect(h, &cr);
    int W = cr.right > 0 ? cr.right : g_pick.w;
    int H = cr.bottom > 0 ? cr.bottom : g_pick.h;
    float sc = (float)W / (float)PICK_W;

    HDC dc = CreateCompatibleDC(dc0);
    HBITMAP bmp = CreateCompatibleBitmap(dc0, W, H);
    HGDIOBJ old = SelectObject(dc, bmp);

    {
        Graphics g(dc);
        drawPicker(g,sc);
    }

    BitBlt(dc0, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

static void finishPick(HWND h,int choice) {
    if(g_pick.done)return;
    g_pick.sel=choice>=0 && choice<g_pick.n ? choice : -1;
    g_pick.done=TRUE;
    if(GetCapture()==h)ReleaseCapture();
    DestroyWindow(h);
}

static LRESULT CALLBACK pickProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT: pickPaint(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:
        if(LOWORD(wp)==WA_INACTIVE && !g_pick.done) {
            g_pick.done=TRUE;
            g_pick.sel=-1;
            PostMessageW(h,WM_CLOSE,0,0);
        }
        return 0;
    case WM_MOUSELEAVE:
        g_pick.hover=-1;
        InvalidateRect(h,NULL,FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,h,0};
        TrackMouseEvent(&track);
        int i=pickTarget(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),psc(h));
        if (i != g_pick.hover) { g_pick.hover = i; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_LBUTTONDOWN:
        g_pick.pressed=pickTarget(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),psc(h));
        if(g_pick.pressed!=-1) SetCapture(h);
        InvalidateRect(h,NULL,FALSE);
        return 0;
    case WM_CAPTURECHANGED:
        g_pick.pressed=-1;
        InvalidateRect(h,NULL,FALSE);
        return 0;
    case WM_LBUTTONUP: {
        int i=pickTarget(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),psc(h));
        int pressed=g_pick.pressed;
        g_pick.pressed=-1;
        if(GetCapture()==h)ReleaseCapture();
        if(pressed!=-1 && pressed==i)finishPick(h,i);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp==VK_ESCAPE) finishPick(h,-1);
        else if(wp==VK_UP || wp==VK_DOWN || wp==VK_TAB || wp==VK_HOME || wp==VK_END) {
            int index=g_pick.hover>=0?g_pick.hover:g_pick.sel;
            bool back=wp==VK_UP || (wp==VK_TAB && GetKeyState(VK_SHIFT)<0);
            g_pick.hover=wp==VK_HOME ? 0 : wp==VK_END ? g_pick.n-1 : pickNext(index,g_pick.n,back);
            InvalidateRect(h,NULL,FALSE);
        } else if ((wp==VK_RETURN || wp==VK_SPACE) && !(lp&(1L<<30))) {
            int index=g_pick.hover==-1?g_pick.sel:g_pick.hover;
            if(index!=-1)finishPick(h,index);
        }
        return 0;
    case WM_CANCELMODE:
    case WM_CLOSE:
        finishPick(h,-1);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

int PickBox(HWND owner, const WCHAR *title, const WCHAR *const *items, int n, int sel) {
    if (g_pick.used || !items || n<=0) return -1;
    if (!g_pickClassReady) {
        GdiplusStartupInput gsi;
        ULONG_PTR token = 0;
        GdiplusStartup(&token, &gsi, NULL);
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = pickProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = PICK_CLASS;
        wc.style = CS_DROPSHADOW;
        RegisterClassExW(&wc);
        g_pickClassReady = TRUE;
    }

    ZeroMemory(&g_pick, sizeof(g_pick));
    g_pick.used = TRUE;
    wcsncpy(g_pick.title, title ? title : L"请选择", 63);
    g_pick.items = items;
    g_pick.n = n;
    g_pick.sel = sel>=0 && sel<n ? sel : -1;
    g_pick.pressed = g_pick.hover = -1;
    UiGetTheme(&g_pick.th);

    POINT p={};
    GetCursorPos(&p);
    RECT anchor;
    if(owner && IsWindowVisible(owner) && GetWindowRect(owner,&anchor) &&
       (!PtInRect(&anchor,p) || (owner==SettingsHandle() && g_set.focusRow>=0))) {
        p.x=anchor.left+(anchor.right-anchor.left)/2;
        p.y=anchor.top+(anchor.bottom-anchor.top)/2;
    }
    HMONITOR hm = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);

    int dpi = dpiOfMon(hm);
    if (dpi <= 0) dpi = 96;
    g_pick.scale = dpi / 96.0f;
    g_pick.w = P(PICK_W);
    g_pick.h = P(46 + n * 34 + 14);

    int x = p.x - g_pick.w / 2;
    int y = p.y - g_pick.h / 2;
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hm, &mi)) {
        if (x + g_pick.w > mi.rcWork.right)  x = mi.rcWork.right - g_pick.w - P(16);
        if (y + g_pick.h > mi.rcWork.bottom) y = mi.rcWork.bottom - g_pick.h - P(16);
        if (x < mi.rcWork.left) x = mi.rcWork.left + P(16);
        if (y < mi.rcWork.top)  y = mi.rcWork.top + P(16);
    }

    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, PICK_CLASS, g_pick.title,
                             WS_POPUP, x, y, g_pick.w, g_pick.h,
                             owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!h) {g_pick.used=FALSE; return -1;}

    {
        HMODULE dw = LoadLibraryW(L"dwmapi.dll");
        if (dw) {
            PFN_DwmSet2 set = (PFN_DwmSet2)GetProcAddress(dw, "DwmSetWindowAttribute");
            if (set) {
                DWORD corner = 2;
                set(h, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
                BOOL dk = g_pick.th.dark;
                set(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &dk, sizeof(dk));
            }
            FreeLibrary(dw);
        }
    }

    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    SetFocus(h);

    MSG msg;
    while (!g_pick.done && IsWindow(h)) {
        int result=GetMessageW(&msg,NULL,0,0);
        if(result<=0){if(!result)PostQuitMessage((int)msg.wParam);break;}
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(h)) DestroyWindow(h);

    int r = g_pick.done ? g_pick.sel : -1;
    g_pick.items = NULL;
    g_pick.used = FALSE;
    return r;
}

#include "handoff_record.h"
#include "desk_editor.h"
