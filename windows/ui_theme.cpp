#include "ui_theme.h"

static constexpr COLORREF nativeColor(unsigned rgb) {
    return RGB(rgb>>16, rgb>>8, rgb);
}

void UiGetTheme(UiTheme *t) {
    // OrbitHub's own windows stay dark even when Windows apps use light mode.
    t->dark=TRUE;
    t->panel=nativeColor(OrbitPalette::panel);
    t->border=RGB(66,69,77);
    t->textMain=nativeColor(OrbitPalette::mainText);
    t->textSub=nativeColor(OrbitPalette::hint);
    t->accent=RGB(39,99,232);
    t->onAccent=RGB(255,255,255);
    t->field=nativeColor(OrbitPalette::rail);
    t->fieldBorder=RGB(76,82,91);
    t->card=nativeColor(OrbitPalette::card);
}
