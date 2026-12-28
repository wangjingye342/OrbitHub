#pragma once
#include "desk.h"
#include "handoff.h"
#include <stdio.h>

// Gate decisions are internal. A blocked edge is ordinary pointer movement
// and must never create a HUD or replace a previous device check.
enum {
    MI_EDGE_CLEAR, MI_EDGE_QUIET, MI_EDGE_NO_TARGET, MI_EDGE_NOT_SELECTED,
    MI_EDGE_SEAM, MI_EDGE_CORNER, MI_EDGE_MODIFIERS, MI_EDGE_TYPING,
    MI_EDGE_NEED_KEY, MI_EDGE_POINTER, MI_EDGE_CHANGED, MI_EDGE_RELEASE,
    MI_EDGE_SHORT, MI_EDGE_REARM, MI_EDGE_COOLDOWN, MI_EDGE_BUSY,
    MI_EDGE_MENU, MI_EDGE_AX, MI_EDGE_UNVERIFIED, MI_EDGE_INPUT,
    MI_EDGE_KEY_CONFLICT, MI_EDGE_INACTIVE, MI_EDGE_CANCELLED
};
enum { MI_EDGE_ARM=16, MI_EDGE_CORNER_SIZE=30, MI_EDGE_GAP_MS=550,
       MI_EDGE_HELD_MS=45, MI_EDGE_RELEASE_MS=1200, MI_EDGE_COOLDOWN_MS=850 };
// Start read-only device discovery during an established automatic dwell.
// This threshold never authorizes a ChangeHost or shortens the user's dwell.
static inline int mi_edge_prepare_ms(int dwell) { return dwell>272?dwell-240:32; }
// Platform-specific hit testing yields the area. Any rejection blocks sending.
static inline int mi_edge_reason(int area,int corner,int busy,int automatic,
                                 int held,int modifiers,int typing,int pointer) {
    if(area)return area;
    if(corner)return MI_EDGE_CORNER;
    if(busy)return busy;
    if(!automatic && !held)return MI_EDGE_NEED_KEY;
    if(!held && modifiers)return MI_EDGE_MODIFIERS;
    if(!held && typing)return MI_EDGE_TYPING;
    return pointer?MI_EDGE_CLEAR:MI_EDGE_POINTER;
}
// Touchpads, other mice and cancelled visits are not failed switches.
// The same codes still carry useful information for explicit detection.
static inline int mi_handoff_ignore_edge_result(int code) {
    return code==MI_HANDOFF_CANCELLED || code==MI_HANDOFF_OTHER_MOUSE ||
           code==MI_HANDOFF_NO_MOUSE || code==MI_HANDOFF_NONE;
}

// Discovery can fail before the final gesture callback. Drop stale failures
// if the user has already left. Never hide an actual or possible write.
static inline int mi_handoff_preflight_failure(int code) {
    switch (code) {
        case MI_HANDOFF_NO_KEYBOARD:
        case MI_HANDOFF_WRONG_HOST:
        case MI_HANDOFF_DUPLICATE:
        case MI_HANDOFF_UNSUPPORTED:
        case MI_HANDOFF_KEYBOARD_BUSY:
        case MI_HANDOFF_KEYBOARD_INTERFACE:
        case MI_HANDOFF_KEYBOARD_REPLY: return 1;
        default: return 0;
    }
}

typedef struct {
    uint64_t next[MI_HANDOFF_MOUSE_ONLY+1];
} MIHandoffNotices;

// Use the local monotonic clock, not the gesture cooldown. A duplicate
// warning must not delay a retry, a direct shortcut or a recovery notice.
static inline int mi_handoff_should_notify(MIHandoffNotices *s,uint64_t now,int code,int edge) {
    if(code==MI_HANDOFF_CANCELLED)return 0;
    if(code==MI_HANDOFF_OK || code==MI_HANDOFF_MOUSE_ONLY || code==MI_HANDOFF_PARTIAL) {
        for(int i=0;i<=MI_HANDOFF_MOUSE_ONLY;i++)s->next[i]=0;
        return 1;
    }
    if(!edge)return 1;
    if(mi_handoff_ignore_edge_result(code) || code<0 || code>MI_HANDOFF_MOUSE_ONLY)return 0;
    if(now<s->next[code])return 0;
    s->next[code]=now+30000;
    return 1;
}

static inline int mi_handoff_warn(int code,int location) {
    return code!=MI_HANDOFF_OK && !(code==MI_HANDOFF_MOUSE_ONLY && location==MI_K380_AT_TARGET);
}
static inline const char *mi_handoff_number(int n) {
    return n==1?"1":n==2?"2":n==3?"3":"未知";
}

// Neither device acknowledges arrival after it disconnects. Describe the
// command sent, and distinguish a recent peer observation from a guess.
static inline void mi_handoff_text(char *dst,size_t size,MIHandoffResult r,MIDeskRoute route,
                                   int sending,int location) {
    const char *mouse=route.mouse==MI_VERTICAL?"MX Vertical":"MX Master 3";
    const char *keyboard=route.keyboard==MI_K380?"K380":"MX Keys";
    const char *observedM=mi_handoff_number(r.mouse_host), *observedK=mi_handoff_number(r.keyboard_host);
    const char *fixed=NULL;
    switch (r.code) {
        case MI_HANDOFF_OK:
            if (sending) snprintf(dst,size,"已发送 · 鼠标 %d · 键盘 %d",route.mt,route.kt);
            else snprintf(dst,size,"鼠标 %s · 键盘 %s 已就绪",observedM,observedK);
            return;
        case MI_HANDOFF_MOUSE_ONLY: {
            const char *detail=location==MI_K380_AT_TARGET ? "目标端已检测到 K380" :
                location==MI_K380_ELSEWHERE ? "其他电脑检测到 K380" :
                location==MI_K380_ALL_DISCONNECTED ? "K380 未连接" : "K380 位置未知";
            snprintf(dst,size,"已发送 · 仅鼠标 %d · %s",route.mt,detail);
            return;
        }
        case MI_HANDOFF_NO_MOUSE: snprintf(dst,size,"未找到 %s",mouse);return;
        case MI_HANDOFF_NO_KEYBOARD: snprintf(dst,size,"未找到 %s",keyboard);return;
        case MI_HANDOFF_KEYBOARD_BUSY: snprintf(dst,size,"%s 被占用",keyboard);return;
        case MI_HANDOFF_KEYBOARD_INTERFACE: snprintf(dst,size,"%s 无切换接口",keyboard);return;
        case MI_HANDOFF_KEYBOARD_REPLY: snprintf(dst,size,"%s 未返回通道",keyboard);return;
        case MI_HANDOFF_KEYBOARD_WRITE: snprintf(dst,size,"无法访问 %s",keyboard);return;
        case MI_HANDOFF_NONE: fixed="未找到所选键鼠";break;
        case MI_HANDOFF_WRONG_HOST:
            snprintf(dst,size,sending?"未切换 · 实测鼠标 %s · 键盘 %s，请核对通道":"实测 鼠标 %s · 键盘 %s",observedM,observedK);
            return;
        case MI_HANDOFF_DUPLICATE: fixed="请断开多余的同型号设备";break;
        case MI_HANDOFF_FAILED: fixed="键鼠切换指令发送失败";break;
        case MI_HANDOFF_PARTIAL: snprintf(dst,size,"请手动切回鼠标 %d、键盘 %d",route.ml,route.kl);return;
        case MI_HANDOFF_PERMISSION:
            if (sending && r.mouse_host>0) {fixed="键鼠控制受限";break;}
            if ((r.mouse_host>0)!=(r.keyboard_host>0)) {
                snprintf(dst,size,"%s 访问受限",r.mouse_host>0?keyboard:mouse);return;
            }
            fixed="键鼠访问受限";break;
        case MI_HANDOFF_UNSUPPORTED: fixed="设备不支持目标通道";break;
        case MI_HANDOFF_OTHER_MOUSE:
            fixed=route.mouse==MI_VERTICAL?"仅发现 MX Master 3，未切换":"仅发现 MX Vertical，未切换";break;
        case MI_HANDOFF_CANCELLED: fixed="";break;
        default: fixed="键鼠暂不可用";break;
    }
    snprintf(dst,size,"%s",fixed);
}
