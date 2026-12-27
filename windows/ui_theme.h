#pragma once
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

// 供其它自绘窗口复用同一套配色
typedef struct {
    BOOL     dark;
    COLORREF panel, border, textMain, textSub, accent, onAccent;
    COLORREF field, fieldBorder, card;
} UiTheme;

void UiGetTheme(UiTheme *t);

#ifdef __cplusplus
}

// Shared sRGB values for the hub, settings and their secondary windows.
namespace OrbitPalette {
constexpr unsigned panel=0x202228, rail=0x191b20, card=0x292c32;
constexpr unsigned selection=0x29384e, selectedText=0x8ec6ff;
constexpr unsigned mainText=0xf3f5f8, secondary=0xc6cad2, hint=0xaeb5c0;
}
#endif
