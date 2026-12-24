#pragma once
#include "settings.h"
#include <wchar.h>

enum { SID_HOTKEY = 419, SID_EDGE, SID_SHELF, SID_HUB_OPEN, SID_HUB_CLASSIC, SID_LAYOUT };

// Shared with the offscreen renderer. The caller supplies a single snapshot.
static int buildHubRows(SetRow *rows, const WCHAR *hotkey, const WCHAR *edge,
                        const WCHAR *scope, const WCHAR *capacity, const WCHAR *layout) {
    const struct {
        int id;
        const WCHAR *label, *value, *detail;
    } entries[] = {
        {0, L"布局与呼出方式", NULL, NULL},
        {SID_LAYOUT, L"模块布局", layout, L"添加、排列模块，调整暂存区宽度"},
        {SID_HOTKEY, L"全局快捷键", hotkey, L"再次按下快捷键，或点按工具台外部收起"},
        {SID_EDGE, L"边缘悬停", edge, L"在选定位置停留，移开指针后收起"},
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
        r->enabled = r->id != 0;
        wcsncpy(r->label, entries[n].label, 63);
        if (entries[n].value) wcsncpy(r->value, entries[n].value, 71);
        if (entries[n].detail) wcsncpy(r->detail, entries[n].detail, 95);
    }
    return n;
}
