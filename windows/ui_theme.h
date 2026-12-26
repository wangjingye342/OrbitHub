#pragma once
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

// 供其它自绘窗口复用同一套配色
typedef struct {
    BOOL     dark;
    COLORREF panel, border, textMain, textSub, accent, onAccent;
    COLORREF field, fieldBorder;
} UiTheme;

void UiGetTheme(UiTheme *t);

#ifdef __cplusplus
}
#endif
