#pragma once
#include "settings.h"
#include <wchar.h>

enum { SID_HOTKEY = 419, SID_EDGE, SID_SHELF, SID_HUB_OPEN, SID_HUB_CLASSIC, SID_LAYOUT,
       SID_TRIGGER_SIZE, SID_TRIGGER_SCREENS, SID_HANDOFF, SID_HANDOFF_MOUSE_CHANNEL,
       SID_HANDOFF_EDGE, SID_HANDOFF_PROBE, SID_HANDOFF_MOUSE, SID_HANDOFF_KEYBOARD_CHANNEL,
       SID_HANDOFF_DWELL, SID_HANDOFF_CHORD_EDGE, SID_HANDOFF_CHORD_KEY,
       SID_HANDOFF_DIRECT, SID_HANDOFF_DIRECT_KEY, SID_HANDOFF_END };

static const WCHAR *const handoffChannels[] = {L"本机 1 → 对端 2", L"本机 2 → 对端 1"};
static const WCHAR *const handoffEdges[] = {
    L"关闭", L"左边缘 · 最左侧屏幕", L"右边缘 · 最右侧屏幕",
    L"上边缘 · 最上方屏幕", L"下边缘 · 最下方屏幕"
};
static const WCHAR *const handoffDwells[] = {L"100 毫秒", L"180 毫秒", L"300 毫秒", L"500 毫秒"};
static const WCHAR *const handoffMice[] = {L"MX Vertical", L"MX Master 3"};

typedef struct {
    int enabled, mouseChannel, keyboardChannel, mouse;
    const WCHAR *status;
    int edge, dwell, chordEdge, direct;
    const WCHAR *chordKey, *directKey;
} HubHandoffView;

static int handoffEdgeIndex(int edge) {
    return edge>=0 && edge<(int)_countof(handoffEdges) ? edge : 0;
}

static int handoffDwellIndex(int dwell) {
    return dwell>=0 && dwell<(int)_countof(handoffDwells) ? dwell : 1;
}

// Shared with the offscreen renderer. The caller supplies a single snapshot.
static int buildHubRows(SetRow *rows, const WCHAR *hotkey, const WCHAR *edge,
                        const WCHAR *triggerSize, const WCHAR *triggerScreens,
                        const WCHAR *scope, const WCHAR *capacity, const WCHAR *layout,
                        const HubHandoffView *h) {
    const struct {
        int id;
        const WCHAR *label, *value, *detail;
    } entries[] = {
        {0, L"布局与呼出方式", NULL, NULL},
        {SID_LAYOUT, L"模块布局", layout, NULL},
        {SID_HOTKEY, L"全局快捷键", hotkey, NULL},
        {SID_EDGE, L"边缘悬停", edge, NULL},
        {SID_TRIGGER_SIZE, L"触发区域", triggerSize, NULL},
        {SID_TRIGGER_SCREENS, L"触发屏幕", triggerScreens, NULL},
        {0, L"键鼠切换（实验）", NULL, L"先配对两台电脑，键鼠通道号可不同"},
        {SID_HANDOFF, L"启用键鼠切换", L"同时切换鼠标和 K380 键盘，可用设备通道键切回", NULL},
        {SID_HANDOFF_MOUSE, L"联动鼠标", handoffMice[h->mouse==3], NULL},
        {SID_HANDOFF_MOUSE_CHANNEL, L"鼠标通道", handoffChannels[h->mouseChannel==2], NULL},
        {SID_HANDOFF_KEYBOARD_CHANNEL, L"键盘通道", handoffChannels[h->keyboardChannel==2], NULL},
        {SID_HANDOFF_PROBE, L"检测设备", h->status && *h->status ? h->status : L"尚未检测", NULL},
        {0, L"切换方式", NULL, L"三种方式可同时启用 · 触边仅限桌面最外侧"},
        {SID_HANDOFF_EDGE, L"自动触边", handoffEdges[handoffEdgeIndex(h->edge)], NULL},
        {SID_HANDOFF_DWELL, L"停留时间", handoffDwells[handoffDwellIndex(h->dwell)], L"仅用于自动触边"},
        {SID_HANDOFF_CHORD_EDGE, L"按键触边", handoffEdges[handoffEdgeIndex(h->chordEdge)],
         L"按住指定键移至边缘，松开后切换"},
        {SID_HANDOFF_CHORD_KEY, L"触边按键", h->chordKey && *h->chordKey ? h->chordKey : L"点击录制", NULL},
        {SID_HANDOFF_DIRECT, L"直接快捷键", L"支持键盘组合键、鼠标中键或侧键，松开后切换", NULL},
        {SID_HANDOFF_DIRECT_KEY, L"切换快捷键", h->directKey && *h->directKey ? h->directKey : L"点击录制", NULL},
        {0, L"文件暂存区", NULL, NULL},
        {SID_SHELF, L"同步范围", scope, L"与配对电脑同步，或邀请其他设备加入"},
        {0, L"保留时间", L"7 天", L"到期只清理暂存副本，原文件保留"},
        {0, L"暂存容量", capacity, L"每个空间最多 128 项，单个文件最多 2 GB"},
        {0, L"快捷入口", NULL, NULL},
        {SID_HUB_OPEN, L"打开工具台", L"左键单击托盘图标", NULL},
        {SID_HUB_CLASSIC, L"经典显示器面板", L"右键单击托盘图标", NULL},
    };
    int n = 0;
    for (; n < (int)(sizeof entries / sizeof entries[0]); ++n) {
        SetRow *r = rows+n;
        ZeroMemory(r, sizeof *r);
        r->tab = STAB_HUB;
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
    return n;
}
