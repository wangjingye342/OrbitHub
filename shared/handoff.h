#pragma once

// Local HID++ Easy-Switch support. No keyboard or mouse input is forwarded.
#ifdef __cplusplus
extern "C" {
#endif
enum {
    MI_HANDOFF_OK=0, MI_HANDOFF_NO_MOUSE=1, MI_HANDOFF_NO_KEYBOARD=2, MI_HANDOFF_NONE=3,
    MI_HANDOFF_WRONG_HOST=4, MI_HANDOFF_DUPLICATE=5, MI_HANDOFF_FAILED=6,
    MI_HANDOFF_PARTIAL=7, MI_HANDOFF_PERMISSION=8, MI_HANDOFF_UNSUPPORTED=9,
    MI_HANDOFF_OTHER_MOUSE=10,
    // A selected Bluetooth keyboard was enumerated but could not be verified.
    MI_HANDOFF_KEYBOARD_BUSY=11, MI_HANDOFF_KEYBOARD_INTERFACE=12,
    MI_HANDOFF_KEYBOARD_REPLY=13, MI_HANDOFF_KEYBOARD_WRITE=14,
    MI_HANDOFF_CANCELLED=15,
    // Only the verified mouse received ChangeHost. The keyboard host is
    // unknown locally. A peer's status may explain this, never authorize it.
    MI_HANDOFF_MOUSE_ONLY=16
};
enum { MI_VERTICAL=1, MI_K380=2, MI_MASTER3=3, MI_MX_KEYS=4 };
// Hosts are the one-based channels observed before any change, 0 if unknown.
typedef struct { int code, mouse_host, keyboard_host; } MIHandoffResult;
enum { MI_HANDOFF_PROBE=0, MI_HANDOFF_SEND=1, MI_HANDOFF_SEND_WITH_FALLBACK=2 };
// A local, metadata-only snapshot. Never opens report I/O, listens for
// keystrokes, or infers the current channel from Bluetooth pairing records.
// 0 = cannot tell, 1 = not enumerated, 2 = K380 interface detected.
int mi_handoff_k380_presence(void);
// Separate one-based local and destination channels for both devices. Probe
// validates the route without changing either channel. SEND requires both
// devices. SEND_WITH_FALLBACK is opt-in for a missing or unresponsive K380.
MIHandoffResult mi_handoff_route(int mouse_local,int keyboard_local,int mouse_target,
                                 int keyboard_target,int mouse,int keyboard,int send);
// A non-NULL platform-specific pointer snapshot applies the same source
// checks to both edge probes and sends. NULL leaves manual checks and
// shortcuts independent of pointer motion. Borrowed only during the scan.
MIHandoffResult mi_handoff_route_from(int mouse_local,int keyboard_local,int mouse_target,
                                      int keyboard_target,int mouse,int keyboard,int send,
                                      const void *source);
// Optional confirmation runs synchronously once after route validation
// and before the first ChangeHost. Return zero to cancel all writes.
// Probes never call confirm. The context is borrowed for this call only.
MIHandoffResult mi_handoff_route_guarded(int mouse_local,int keyboard_local,int mouse_target,
                                         int keyboard_target,int mouse,int keyboard,int send,
                                         const void *source,int (*confirm)(void *),void *context);
#if defined(__APPLE__) || defined(MI_HANDOFF_TEST_IOKIT)
typedef struct { int product, location; } MIHandoffPointer;
void mi_handoff_watch_motion(int enabled);
MIHandoffPointer mi_handoff_pointer(void);
#endif
// Legacy 1 <-> 2 configuration with a K380.
MIHandoffResult mi_handoff_run(int mouse_local,int keyboard_local,int mouse,int send);

typedef int (*MIHandoffIO)(void *ctx,const unsigned char *out,int length,
                            unsigned char *reply,int expect_reply);
typedef struct {
    void *ctx;
    MIHandoffIO io;
    int slot, length, feature, host, hosts;
} MIHandoffRoute;
typedef struct {
    int local[2],target[2],send,mouse,keyboard,found,permission,error,result,other_mouse;
    unsigned int request;
    MIHandoffRoute devices[2];
    const void *source;
    int (*confirm)(void *);
    void *confirm_context;
    // A busy, inaccessible or incompatible interface is not a lost link.
    int keyboard_blocked;
} MIHandoff;
int mi_handoff_matches(const unsigned char *out,const unsigned char *in,int length);
// Logitech product ID to direct model, 0 for a receiver, -1 for unsupported.
int mi_handoff_model(int product);
// Permit a receiver (unknown until queried) or the two selected models.
int mi_handoff_accepts(MIHandoff *scan,int hint);
int mi_handoff_offer(MIHandoff *scan,void *ctx,MIHandoffIO io,int slot,int length,int hint);
// Inspect all six Unifying slots. With both short and long reports available
// first read the local pairing table. Returns occupied slots, -1 on fallback.
int mi_handoff_receiver(MIHandoff *scan,void *ctx,MIHandoffIO io,int length,int both_reports);
void mi_handoff_finish(MIHandoff *scan);
// Implemented by the native transport. All offered routes stay valid until finish.
void mi_handoff_scan(MIHandoff *scan);
#ifdef __cplusplus
}
#endif
