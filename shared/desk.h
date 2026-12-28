#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// UI-thread C ABI. UTF-8 strings are borrowed until the next string call.
// In the local layout slot 0 = this computer. In synced layouts 0 = host,
// 1/2 = followers, and mi_desk_self() is the current computer's slot.
enum { MI_DESK_UNSET=0, MI_DESK_HOST=1, MI_DESK_FOLLOW=2, MI_DESK_LOCAL=3 };
enum { MI_DESK_MOUSE=1, MI_DESK_KEYBOARD=2 };
typedef struct { int x,y,w,h; } MIDeskRect;
typedef struct { int mouse,keyboard,ml,kl,mt,kt,slot; } MIDeskRoute;
// Load private settings at first call; update only trust source and hint later.
// root = same absolute UTF8 root as mi_shelf_configure. secret = group key
// when an invitation group is selected, else paired key if link is enabled.
void mi_desk_configure(const char *root,const char *secret,const char *hint,const char *name,
                       int mouse,int ml,int kl,const char *binding);
void mi_desk_stop(void);
void mi_desk_screens(const MIDeskRect *rects,int count); // top-left coordinates, y grows down
int mi_desk_role(void);
int mi_desk_set_role(int role);
int mi_desk_prompt(void); // once, when a trusted connection exists, before sharing
int mi_desk_self(void); // -1 when waiting for a host
int mi_desk_count(void); // 2 or 3
int mi_desk_set_count(int count);
const char *mi_desk_name(int slot);
const char *mi_desk_status(void);
int mi_desk_online(int slot);
int mi_desk_member(int slot); // registered computer, not a placeholder
// Transient K380 presence, never a saved preference or permission to send
// a HID command. Report on change and periodically while detection is active.
// Use UNKNOWN during a handoff, on lost access or if detection is ambiguous.
enum { MI_K380_UNKNOWN=0, MI_K380_DISCONNECTED=1, MI_K380_CONNECTED=2 };
void mi_desk_k380_report(int state);
// Optional metadata-only sampler. It runs off the UI thread and outside
// the desk lock. Pass NULL before switching or when handoff is disabled.
void mi_desk_k380_watch(int (*presence)(void));
// After a local miss, consult only recent direct reports from joined peers.
// No network wait. The last result requires an explicit miss from every peer.
enum { MI_K380_LOCATION_UNKNOWN=0, MI_K380_AT_TARGET=1,
       MI_K380_ELSEWHERE=2, MI_K380_ALL_DISCONNECTED=3 };
int mi_desk_k380_location(int target);
int mi_desk_model(int kind);
int mi_desk_set_model(int kind,int model);
int mi_desk_channel(int slot,int kind);
// Swap with occupant; the two columns are independent. Returns 0 on rejection.
int mi_desk_set_channel(int slot,int kind,int channel);
int mi_desk_layout(void); // use map to route eligible outer edges
int mi_desk_set_layout(int enabled);
int mi_desk_screen_count(int slot);
MIDeskRect mi_desk_screen(int slot,int screen); // relative to device's local desktop origin
MIDeskRect mi_desk_bounds(int slot); // arranged desktop in map coordinates
// All snapped group bounds in the current map, before origin normalization.
// Returns the number of groups or 0 on failure. Does not change preferences.
int mi_desk_preview_layout(int slot,int x,int y,MIDeskRect *out,int capacity);
int mi_desk_move(int slot,int x,int y); // snap group to nearest exposed edge
int mi_desk_reset_layout(void);
uint64_t mi_desk_revision(void);
// side 0=direct,1..4=left/right/top/bottom. In map mode resolve by
// the current mouse point in native desktop coordinates. Otherwise cycles.
MIDeskRoute mi_desk_route(int side,int x,int y); // slot=-1 if not reachable
// Read local hardware only. This result must never be used for MI_HANDOFF_SEND.
MIDeskRoute mi_desk_probe_route(void);
// Poll from the UI thread. On first join seed from the host, then all
// members can edit. Local differences are merged before remote ones apply.
typedef struct { uint32_t order; int units,size,shortcut,dwell; } MIDeskPrefs;
int mi_desk_prefs(MIDeskPrefs *prefs); // in/out, 1 if local values need updating
// Keys: USB keyboard usage, 0 for modifiers only, 0x1000 + mouse button
// (middle = 2). Modifiers: Ctrl 1, Alt/Option 2, Shift 4, Win/Command 8.
typedef struct { int edge,chordEdge,direct,chordKey,chordMods,directKey,directMods; } MIDeskTriggers;
int mi_desk_triggers(MIDeskTriggers *state);
// Confirm only values actually accepted by the platform, without consuming
// another edit which might have arrived during application.
void mi_desk_ack_prefs(const MIDeskPrefs *actual);
void mi_desk_ack_triggers(const MIDeskTriggers *actual);
// Shared monitor labels, 0 for monitor name or a known VCP input ID.
void mi_desk_label_screen(const char *model);
int mi_desk_label_set(const char *model,int code,const char *title,const char *shortName);
const char *mi_desk_label_get(const char *model,int code,int shortName);
// Bits 1/2/4 = images/text/files. binding is the local mi_clip_binding for
// the current peer, never carried by a profile message. Read-only queries
// do not seed defaults. A group editor with no paired peer sees the common
// switch values, but sync returns an empty mask and never starts a transfer.
int mi_desk_clip_shared(const char *binding);
int mi_desk_clip(int local,const char *binding);
int mi_desk_clip_sync(int local,const char *binding);
int mi_desk_clip_toggle(int kind,int on,const char *binding);
int mi_desk_collapse(int on);
int mi_desk_limit(int megabytes); // 10, 30 or 50. Returns the merged value.
// Device preferences. A slot is an index into the current authenticated
// roster, never a durable identity. Capture the token when presenting a row.
enum {
    MI_DEVICE_HANDOFF, MI_DEVICE_EDGE, MI_DEVICE_CHORD_EDGE, MI_DEVICE_HOVER,
    MI_DEVICE_HUB_SCREENS, MI_DEVICE_HANDOFF_SCREENS, MI_DEVICE_MENU,
    MI_DEVICE_SWAP, MI_DEVICE_HDR, MI_DEVICE_MIRROR, MI_DEVICE_PORT,
    MI_DEVICE_STARTUP, MI_DEVICE_LINK, MI_DEVICE_SHELF, MI_DEVICE_FIELDS
};
int mi_device_os(int slot); // 0 unavailable, 1 Windows, 2 macOS
// Report the actual local preference. On receiving a change, persist the
// returned value then report the actual value again. -1 = unavailable.
// Context identifies a specific screen or ordered set; it stays on this host.
int mi_device_sync(int field,int local,const char *context);
void mi_device_screen_count_sync(int count);
int mi_device_screen_count(int slot);
int mi_device_port_sync(int local,const char *context,const int *codes,int count);
int mi_device_port_code(int slot,int index); // 0 = end
int mi_device_get(int slot,int field); // -1 = unsupported or not reported
uint64_t mi_device_token(int slot,int field); // 0 = read-only
int mi_device_set(int slot,int field,int value,uint64_t token);
int mi_device_pending(int slot); // an edit is waiting for native confirmation
int mi_desk_hover(int mode); // legacy local adapter
#ifdef __cplusplus
}
#endif
