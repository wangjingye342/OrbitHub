#include "ui_theme.h"

void UiGetTheme(UiTheme *t) {
    DWORD value=1,n=sizeof value;
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme",RRF_RT_REG_DWORD,NULL,&value,&n);
    const BOOL dark=!value;
    t->dark=dark;
    t->panel=dark?RGB(32,33,37):RGB(245,245,247);
    t->border=dark?RGB(66,68,74):RGB(213,214,220);
    t->textMain=dark?RGB(243,243,245):RGB(32,33,37);
    t->textSub=dark?RGB(177,179,187):RGB(100,104,112);
    t->accent=RGB(39,99,232);t->onAccent=RGB(255,255,255);
    t->field=dark?RGB(25,26,30):RGB(255,255,255);
    t->fieldBorder=t->border;
}
