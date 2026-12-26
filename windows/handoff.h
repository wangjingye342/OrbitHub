#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
void HandoffInit(HWND hwnd,UINT statusMessage);
void HandoffShutdown(void);
void HandoffResetGesture(void);
BOOL HandoffOwnsEdge(HMONITOR monitor, const RECT *screen, POINT cursor);
int HandoffEnabled(void);
int HandoffLocal(void);
int HandoffKeyboardLocal(void);
int HandoffEdge(void);
int HandoffMouse(void);
int HandoffDwell(void);
int HandoffChordEdge(void);
int HandoffDirect(void);
const WCHAR *HandoffBindingName(int direct);
void HandoffTriggers(HWND owner,int dwell,int chordEdge,int direct);
void HandoffRecord(HWND owner,int direct);
const WCHAR *HandoffStatus(void);
void HandoffConfigure(HWND owner,int enabled,int edge);
void HandoffDeskPrompt(HWND owner);
void HandoffDeskRefresh(void);
void HandoffDeskDwell(int index);
void HandoffDeskTick(void);
void HandoffDeskOpen(HWND owner,int kind);
void HandoffProbe(void);
#ifdef __cplusplus
}
#endif
