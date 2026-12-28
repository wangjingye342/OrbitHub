#pragma once
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

// Only the tray owns display routing and clipboard settings. The hub renders
// snapshots and returns user actions with their original target identity.
enum { HUB_MAX_MONITORS = 8 };
typedef struct {
    DWORD code;
    WCHAR label[48], shortName[24];
} HubPort;
typedef struct {
    BOOL online, ready, restore, clipShared;
    int enabled, displayCount, selected, count;
    int clipKind; // Declared MI_CLIP_* format, or 0. Independent of sync consent.
    WCHAR clipStatus[96], name[64], key[32], peerAddress[32];
    char binding[33];
    DWORD current, local, peer;
    HubPort ports[8];
    // Indexed by the same zero-based display index as selected. A private
    // display never inherits the peer's port from an unrelated shared screen.
    WCHAR monitorNames[HUB_MAX_MONITORS][64];
    BOOL monitorShared[HUB_MAX_MONITORS];
    DWORD monitorPeer[HUB_MAX_MONITORS];
    WCHAR monitorPeerLabel[HUB_MAX_MONITORS][64];
    // Capture the actual outputs, since model keys alone can be identical.
    WCHAR monitorKeys[HUB_MAX_MONITORS][32], monitorDevices[HUB_MAX_MONITORS][64];
    HMONITOR monitorHandles[HUB_MAX_MONITORS];
    BOOL monitorHidden[HUB_MAX_MONITORS];
    BOOL voiceEnabled; // Local speech preference, independent of the LAN connection.
} HubSnapshot;
enum { HUB_SETTINGS=1, HUB_LINK, HUB_INPUT=4, HUB_CYCLE, HUB_CLIP, HUB_RESTORE,
       HUB_DISPLAY_SETTINGS, HUB_SELECT_MONITOR, HUB_CLIP_SETTINGS, HUB_VOICE, HUB_VOICE_SETTINGS }; // select by zero-based index, no input switch

typedef BOOL (*HubRead)(HubSnapshot *, BOOL showClipType);
typedef void (*HubAction)(int action, DWORD value, const HubSnapshot *target);

BOOL Hub_Init(HWND owner, HubRead read, HubAction action, HMONITOR (*visibleMonitor)(void));
void Hub_UpdatePeer(BOOL linkOn, const char *pin, const char *code, const char *onlineIP);
void Hub_ClipboardChanged(void);
void Hub_SyncPreferences(void);
int Hub_PackedPort(const HubSnapshot *snapshot,int index);
void Hub_Shutdown(void);
void Hub_Toggle(void);
enum { HUB_TRAY_OPEN=1, HUB_TRAY_SETTINGS, HUB_TRAY_RESCAN, HUB_TRAY_EXIT };
int Hub_TrayMenu(HWND owner, POINT anchor, BOOL keyboard);
void Hub_Dismiss(void);
void Hub_ChooseHotkey(HWND owner);
void Hub_ChooseEdge(HWND owner);
void Hub_ChooseSize(HWND owner);
void Hub_ChooseScreens(HWND owner);
void Hub_ChooseHandoffScreens(HWND owner);
const WCHAR *Hub_HandoffScreensName(void);
int Hub_HandoffBlock(HMONITOR monitor,const RECT *frame,POINT point);
const WCHAR *Hub_SizeName(void);
const WCHAR *Hub_ScreensName(void);
void Hub_ManageShelf(HWND owner);
void Hub_EditLayout(HWND owner);
const WCHAR *Hub_LayoutName(void);
const WCHAR *Hub_EdgeName(void);
const WCHAR *Hub_Scope(void);
const WCHAR *Hub_Shortcut(void);

#ifdef __cplusplus
}
#endif
