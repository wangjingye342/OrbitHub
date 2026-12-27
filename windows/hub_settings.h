#pragma once
#include "settings.h"
#include "../shared/desk.h"
#include <wchar.h>

enum { SID_HOTKEY = 419, SID_EDGE, SID_SHELF, SID_HUB_OPEN, SID_LAYOUT=424,  // 423 is retired. Keep --cmd IDs stable.
       SID_TRIGGER_SIZE, SID_TRIGGER_SCREENS, SID_HANDOFF, SID_HANDOFF_MOUSE_CHANNEL,
       SID_HANDOFF_EDGE, SID_HANDOFF_PROBE, SID_HANDOFF_MOUSE, SID_HANDOFF_KEYBOARD_CHANNEL,
       SID_HANDOFF_DWELL, SID_HANDOFF_CHORD_EDGE, SID_HANDOFF_CHORD_KEY,
       SID_HANDOFF_DIRECT, SID_HANDOFF_DIRECT_KEY, SID_HANDOFF_KEYBOARD,
       SID_HANDOFF_ROLE, SID_HANDOFF_DESK, SID_HANDOFF_SCREENS, SID_GROUP, SID_HANDOFF_END };

static const WCHAR *const handoffMapping[] = {L"关闭",L"按屏幕摆放"};
static const WCHAR *const handoffRoles[] = {L"未设置",L"创建配置",L"加入并同步",L"仅本机"};
static const WCHAR *const handoffEdges[] = {
    L"关闭", L"左边缘 · 最左侧屏幕", L"右边缘 · 最右侧屏幕",
    L"上边缘 · 最上方屏幕", L"下边缘 · 最下方屏幕"
};
static const WCHAR *const handoffDwells[] = {L"100 毫秒", L"180 毫秒", L"300 毫秒", L"500 毫秒"};
static const WCHAR *const handoffMice[] = {L"MX Vertical", L"MX Master 3"};
static const WCHAR *const handoffKeyboards[] = {L"K380", L"MX Keys"};

typedef struct {
    int enabled, mouse;
    const WCHAR *status;
    int edge, dwell, chordEdge, direct;
    const WCHAR *chordKey, *directKey;
    int keyboard, devices, mapped, role;
    const WCHAR *deskStatus, *mouseRoute, *keyboardRoute, *screens;
} HubHandoffView;

static int handoffEdgeIndex(int edge) {
    return edge>=0 && edge<(int)_countof(handoffEdges) ? edge : 0;
}

static int handoffDwellIndex(int dwell) {
    return dwell>=0 && dwell<(int)_countof(handoffDwells) ? dwell : 1;
}

// Shared with the offscreen renderer. The caller supplies a single snapshot.
static inline int buildHubRows(SetRow *rows, const WCHAR *hotkey, const WCHAR *edge,
                        const WCHAR *triggerSize, const WCHAR *triggerScreens,
                        const WCHAR *scope, const WCHAR *capacity, const WCHAR *layout,
                        const HubHandoffView *h) {
    const BOOL sharing=h->role==MI_DESK_HOST || h->role==MI_DESK_FOLLOW;
    const WCHAR *scopeHint=sharing?L"共享设置":L"仅本机";
    const struct {
        int tab, id;
        const WCHAR *label, *value, *detail;
    } entries[] = {
        {STAB_HUB, 0, L"布局与呼出", NULL, scopeHint},
        {STAB_HUB, SID_LAYOUT, L"模块布局", layout, NULL},
        {STAB_HUB, SID_HOTKEY, L"全局快捷键", hotkey, NULL},
        {STAB_HUB, SID_TRIGGER_SIZE, L"触发区域", triggerSize, NULL},
        {STAB_HUB, 0, L"本机触发", NULL, L"可在「设备与同步」按设备调整"},
        {STAB_HUB, SID_EDGE, L"边缘悬停", edge, NULL},
        {STAB_HUB, SID_TRIGGER_SCREENS, L"触发屏幕", triggerScreens, NULL},

        {STAB_HANDOFF, 0, L"本机键鼠", NULL, L"可在「设备与同步」按设备调整"},
        {STAB_HANDOFF, SID_HANDOFF, L"启用键鼠切换", L"仅作用于本机，可用设备通道键切回", NULL},
        {STAB_HANDOFF, SID_HANDOFF_SCREENS, L"键鼠触边屏幕", h->screens ? h->screens : L"全部屏幕", NULL},
        {STAB_HANDOFF, SID_HANDOFF_PROBE, L"检测设备", h->status && *h->status ? h->status : L"尚未检测", NULL},
        {STAB_HANDOFF, 0, L"型号与通道", NULL, scopeHint},
        {STAB_HANDOFF, SID_HANDOFF_MOUSE, L"联动鼠标", handoffMice[h->mouse==3], h->mouseRoute},
        {STAB_HANDOFF, SID_HANDOFF_KEYBOARD, L"联动键盘", handoffKeyboards[h->keyboard==4], h->keyboardRoute},
        {STAB_HANDOFF, SID_HANDOFF_DESK, L"屏幕排列与通道", h->devices==3
          ? (h->mapped ? L"3 台电脑 · 按屏幕摆放" : L"3 台电脑 · 自定方向")
          : (h->mapped ? L"2 台电脑 · 按屏幕摆放" : L"2 台电脑 · 自定方向"),
          h->mapped && !h->edge && !h->chordEdge ? L"需开启「自动触边」或「按键触边」" : NULL},
        {STAB_HANDOFF, 0, L"快捷键", NULL, scopeHint},
        {STAB_HANDOFF, SID_HANDOFF_DIRECT, L"启用直接切换",
         h->devices==3 ? L"松开后按 A → B → C 循环切换，优先在线电脑" : L"支持键盘组合键、鼠标中键或侧键，松开后切换", NULL},
        {STAB_HANDOFF, SID_HANDOFF_DIRECT_KEY, L"切换快捷键", h->directKey && *h->directKey ? h->directKey : L"点击录制", NULL},
        {STAB_HANDOFF, 0, L"触边", NULL, h->mapped ? scopeHint : (sharing?L"方向按设备设置 · 时间与按键共享":L"仅本机")},
        {STAB_HANDOFF, SID_HANDOFF_EDGE, L"自动触边", h->mapped && h->edge ? handoffMapping[1] : handoffEdges[handoffEdgeIndex(h->edge)], NULL},
        {STAB_HANDOFF, SID_HANDOFF_DWELL, L"停留时间", handoffDwells[handoffDwellIndex(h->dwell)], L"仅用于自动触边"},
        {STAB_HANDOFF, SID_HANDOFF_CHORD_EDGE, L"按键触边", h->mapped && h->chordEdge ? handoffMapping[1] : handoffEdges[handoffEdgeIndex(h->chordEdge)],
         L"按住指定键移至边缘，松开后切换"},
        {STAB_HANDOFF, SID_HANDOFF_CHORD_KEY, L"触边按键", h->chordKey && *h->chordKey ? h->chordKey : L"点击录制", NULL},

        {STAB_CLIP, 0, L"文件暂存区", NULL, capacity},
        {STAB_CLIP, SID_SHELF, L"同步范围", scope, L"配对电脑或共享组，暂存副本保留 7 天"},

        {STAB_HUB, 0, L"快捷入口", NULL, NULL},
        {STAB_HUB, SID_HUB_OPEN, L"打开工具台", L"左键单击托盘图标", NULL},

        {STAB_LINK, 0, L"设置同步", NULL, h->deskStatus},
        {STAB_LINK, SID_HANDOFF_ROLE, L"设置来源", handoffRoles[h->role>=1 && h->role<=3 ? h->role : 0],
         h->role==0 ? L"一台创建配置，其他电脑选择加入" : NULL},
        {STAB_LINK, SID_GROUP, L"管理共享组", scope, NULL},

    };
    int n = 0;
    for (; n < (int)(sizeof entries / sizeof entries[0]); ++n) {
        SetRow *r = rows+n;
        ZeroMemory(r, sizeof *r);
        r->tab = entries[n].tab;
        r->kind = entries[n].value ? SR_ROW : SR_GROUP;
        r->id = entries[n].id;
        if (r->id==SID_HANDOFF || r->id==SID_HANDOFF_DIRECT) {
            r->kind = SR_SWITCH;
            r->on = (r->id==SID_HANDOFF ? h->enabled : h->direct) != 0;
        }
        r->enabled = r->id != 0;
        wcsncpy(r->label, entries[n].label, 63);
        if (entries[n].value) wcsncpy(r->value, entries[n].value, 71);
        if (entries[n].detail) {
            if (r->kind==SR_GROUP) wcsncpy(r->value, entries[n].detail, 71);
            else wcsncpy(r->detail, entries[n].detail, 95);
        }
    }
    int self=mi_desk_self();
    if(self>=0 && mi_desk_member(self)){
        SetRow *group=rows+n++;
        ZeroMemory(group,sizeof *group);
        group->tab=STAB_LINK;group->kind=SR_GROUP;
        wcscpy(group->label,L"设备专属设置");
        wcscpy(group->value,sharing ? L"选择要调整的电脑" : L"本机");
        for(int i=0;i<3;++i)if(mi_desk_member(i)){
            SetRow *r=rows+n++;
            ZeroMemory(r,sizeof *r);
            r->tab=STAB_LINK;r->kind=SR_ROW;r->member=i+1;
            r->id=SID_DEVICE_OPEN;r->index=i;r->enabled=TRUE;
            r->on=mi_desk_online(i);
            WCHAR name[108]={0};
            MultiByteToWideChar(CP_UTF8,0,mi_desk_name(i),-1,name,_countof(name));
            wcsncpy(r->label,name,_countof(r->label)-1);
            wcscpy(r->value,i==self?L"本机":r->on?L"在线":L"离线");
        }
    }
    return n;
}
