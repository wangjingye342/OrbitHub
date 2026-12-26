#pragma once

// Local HID++ Easy-Switch support. No keyboard or mouse input is forwarded.
#ifdef __cplusplus
extern "C" {
#endif
enum {
    MI_HANDOFF_OK=0, MI_HANDOFF_NO_MOUSE=1, MI_HANDOFF_NO_KEYBOARD=2, MI_HANDOFF_NONE=3,
    MI_HANDOFF_WRONG_HOST=4, MI_HANDOFF_DUPLICATE=5, MI_HANDOFF_FAILED=6,
    MI_HANDOFF_PARTIAL=7, MI_HANDOFF_PERMISSION=8, MI_HANDOFF_UNSUPPORTED=9,
    MI_HANDOFF_OTHER_MOUSE=10
};
enum { MI_VERTICAL=1, MI_K380=2, MI_MASTER3=3 };
// Hosts are the one-based channels observed before any change, 0 if unknown.
typedef struct { int code, mouse_host, keyboard_host; } MIHandoffResult;
enum { MI_HANDOFF_PROBE=0, MI_HANDOFF_SEND=1 };
// Each device has its own local channel. Only an explicit send can switch it.
MIHandoffResult mi_handoff_run(int mouse_local,int keyboard_local,int mouse,int send);

typedef int (*MIHandoffIO)(void *ctx,const unsigned char *out,int length,
                            unsigned char *reply,int expect_reply);
typedef struct {
    void *ctx;
    MIHandoffIO io;
    int slot, length, feature, host;
} MIHandoffRoute;
typedef struct {
    int local[2],send,mouse,found,permission,error,result,other_mouse;
    unsigned int request;
    MIHandoffRoute devices[2];
} MIHandoff;
int mi_handoff_matches(const unsigned char *out,const unsigned char *in,int length);
// Permit a receiver (unknown until queried), the keyboard or the chosen mouse.
int mi_handoff_accepts(MIHandoff *scan,int hint);
int mi_handoff_offer(MIHandoff *scan,void *ctx,MIHandoffIO io,int slot,int length,int hint);
void mi_handoff_finish(MIHandoff *scan);
// Implemented by the native transport. All offered routes stay valid until finish.
void mi_handoff_scan(MIHandoff *scan);
#ifdef __cplusplus
}
#endif
