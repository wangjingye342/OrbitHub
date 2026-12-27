#pragma once
#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// 设置窗口的行模型。数据由调用方（tray.c）填，这里只负责画和派发点击。
enum {
    SR_GROUP,    // 分组小标题，value 可显示右侧说明
    SR_ROW,      // 普通行：左标签 + 右侧灰值
    SR_SWITCH,   // 开关行
    SR_SEP       // 分隔线
};

// 设置窗口的标签页（与 macOS 端保持一致）
enum {
    STAB_LINK, STAB_HANDOFF, STAB_DISPLAY, STAB_CLIP, STAB_HUB, STAB_GENERAL, STAB_COUNT
};

#define SETTINGS_MAX_ROWS 116
enum { SID_DEVICE_OPEN=600, SID_DEVICE_SWITCH, SID_DEVICE_REFRESH, SID_DEVICE_FIELD=610 };

typedef struct {
    int   tab;           // 所属标签页：STAB_*
    int   kind;
    int   id;            // 点击时回传的动作 id
    int   index;         // 附带索引（哪台显示器 / 哪一路输入）
    WCHAR label[64];
    WCHAR value[72];
    BOOL  on;            // SR_SWITCH 用
    BOOL  enabled;
    BOOL  primary;
    int   member;        // 设置组内的计算机编号 1..3，其他行 0
    WCHAR detail[96];    // 普通行的补充说明
    uint64_t token;       // rendered target + revision for device-specific writes
    int deviceValue;      // value shown before the action (including mask or port)
    WCHAR monitorKey[32]; // 显示器操作只对打开这一行时的设备生效
} SetRow;

typedef void (*SetActionFn)(int id, int index, const WCHAR *monitorKey);

// 打开（或重建）设置窗口。rows 会被拷进内部缓冲，调用方不用保活
void SettingsShow(HWND owner, const SetRow *rows, int n, SetActionFn fn, int initialTab);
// 状态变了以后原地刷新（窗口位置不动）
void SettingsUpdate(const SetRow *rows, int n);
void SettingsDismiss(void);
BOOL SettingsIsOpen(void);
HWND SettingsHandle(void);

// 通用单选列表：返回选中的下标，取消返回 -1
int PickBox(HWND owner, const WCHAR *title, const WCHAR *const *items, int n, int sel);
void SettingsDesk(HWND owner,int kind);

#ifdef __cplusplus
}
#endif
