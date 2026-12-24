#pragma once
#include "popup.h"

#ifdef __cplusplus
extern "C" {
#endif

// Only the tray owns display routing and clipboard consent. The hub renders
// snapshots and returns user actions with their original target identity.
typedef struct {
    BOOL online, ready, restore;
    int enabled, displayCount, selected, count;
    WCHAR clipStatus[96], name[64], key[32], peerAddress[32];
    char binding[33];
    DWORD current, local, peer;
    PopupItem ports[8];
} HubSnapshot;
enum { HUB_SETTINGS=1, HUB_LINK, HUB_CLASSIC, HUB_INPUT, HUB_CYCLE, HUB_CLIP, HUB_RESTORE };

typedef BOOL (*HubRead)(HubSnapshot *);
typedef void (*HubAction)(int action, DWORD value, const HubSnapshot *target);

BOOL Hub_Init(HWND owner, HubRead read, HubAction action, HMONITOR (*visibleMonitor)(void));
void Hub_UpdatePeer(BOOL linkOn, const char *pin, const char *code, const char *onlineIP);
void Hub_Shutdown(void);
void Hub_Toggle(void);
void Hub_Dismiss(void);
void Hub_ChooseHotkey(HWND owner);
void Hub_ChooseEdge(HWND owner);
void Hub_ManageShelf(HWND owner);
void Hub_EditLayout(HWND owner);
const WCHAR *Hub_LayoutName(void);
const WCHAR *Hub_EdgeName(void);
const WCHAR *Hub_Scope(void);
const WCHAR *Hub_Shortcut(void);

#ifdef __cplusplus
}
#endif
