#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
#define WM_CLIPHUD (WM_APP + 13)
void ClipHud_Init(HWND owner,HMONITOR (*monitor)(void));
void ClipHud_Dispatch(void);
// UI thread only. Clipboard transfers and confirmations take priority.
void ClipHud_Handoff(const WCHAR *text,BOOL warning);
void ClipHud_Reset(void);
void ClipHud_Shutdown(void);
#ifdef __cplusplus
}
#endif
