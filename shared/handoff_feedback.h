#pragma once
#include "desk.h"
#include "handoff.h"
#include <stdio.h>

// Shared by AppKit and Win32. An edge contact can either start a hardware
// operation (whose completion owns the HUD) or explain one rejection.
// Ignore initial parked pointers, deliberate toolbar use and ordinary drags.
enum {
    MI_EDGE_CLEAR, MI_EDGE_QUIET, MI_EDGE_NO_TARGET, MI_EDGE_NOT_SELECTED,
    MI_EDGE_SEAM, MI_EDGE_CORNER, MI_EDGE_MODIFIERS, MI_EDGE_TYPING,
    MI_EDGE_NEED_KEY, MI_EDGE_POINTER, MI_EDGE_CHANGED, MI_EDGE_RELEASE,
    MI_EDGE_SHORT, MI_EDGE_REARM, MI_EDGE_COOLDOWN, MI_EDGE_BUSY,
    MI_EDGE_MENU, MI_EDGE_AX, MI_EDGE_UNVERIFIED, MI_EDGE_INPUT,
    MI_EDGE_KEY_CONFLICT, MI_EDGE_INACTIVE, MI_EDGE_CANCELLED
};
enum { MI_EDGE_ARM=16, MI_EDGE_REPORT_ARM=4, MI_EDGE_CORNER_SIZE=30, MI_EDGE_GAP_MS=550,
       MI_EDGE_HELD_MS=45, MI_EDGE_RELEASE_MS=1200, MI_EDGE_COOLDOWN_MS=850 };
// Start read-only device discovery during an established automatic dwell.
// This threshold never authorizes a ChangeHost or shortens the user's dwell.
static inline int mi_edge_prepare_ms(int dwell) { return dwell>272?dwell-240:32; }
// Platform-specific hit testing yields the area. Resolve competing
// conditions in one order so both clients explain the same gesture.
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
static inline const char *mi_edge_text(int reason) {
    switch(reason) {
        case MI_EDGE_NO_TARGET: return "未切换 · 这个位置没有相邻电脑";
        case MI_EDGE_NOT_SELECTED: return "未切换 · 此屏幕未启用触边";
        case MI_EDGE_SEAM: return "未切换 · 请移到桌面外沿";
        case MI_EDGE_CORNER: return "未切换 · 请避开屏幕四角";
        case MI_EDGE_MODIFIERS: return "未切换 · 请松开其他按键";
        case MI_EDGE_TYPING: return "未切换 · 正在输入，请稍后再试";
        case MI_EDGE_NEED_KEY: return "未切换 · 请先按住触边按键";
        case MI_EDGE_POINTER: return "未切换 · 请使用所选鼠标";
        case MI_EDGE_CHANGED: return "未切换 · 目标或通道已变更";
        case MI_EDGE_RELEASE: return "未切换 · 请在边缘松开触边按键";
        case MI_EDGE_SHORT: return "未切换 · 触边停留时间不足";
        case MI_EDGE_REARM: return "未切换 · 请先移回屏内再触边";
        case MI_EDGE_COOLDOWN: return "未切换 · 上次切换刚结束";
        case MI_EDGE_BUSY: return "未切换 · 正在检查设备";
        case MI_EDGE_MENU: return "未切换 · 请避开菜单和图标";
        case MI_EDGE_AX: return "未切换 · 请在权限检查中开启辅助功能";
        case MI_EDGE_UNVERIFIED: return "未切换 · 无法确认菜单栏空白";
        case MI_EDGE_INPUT: return "未切换 · 请在权限检查中开启输入监控";
        case MI_EDGE_KEY_CONFLICT: return "未切换 · 触边按键与工具台快捷键冲突";
        case MI_EDGE_INACTIVE: return "未切换 · 请先点一下这块屏幕再触边";
        case MI_EDGE_CANCELLED: return "未切换 · 触边手势已取消";
        default: return "";
    }
}

typedef struct {
    uint64_t last, began;
    int armed, touching, reason;
} MIEdgeFeedback;

// Only an interior approach counts. Preserve the first failure through
// subsequent polls even after the platform's switch gate has disarmed.
// No timer or callback is retained after leaving the edge.
static inline int mi_edge_feedback(MIEdgeFeedback *s,uint64_t now,int distance,int reason,int dwell) {
    if (s->last && (now<s->last || now-s->last>MI_EDGE_GAP_MS)) {
        s->armed=s->touching=s->reason=0;
    }
    s->last=now;
    if (distance>1) {
        int result=MI_EDGE_CLEAR;
        if (s->touching && reason!=MI_EDGE_QUIET && now-s->began>=65) {
            if (s->reason) result=s->reason;
            else if (now-s->began<(uint64_t)dwell) result=MI_EDGE_SHORT;
            else result=MI_EDGE_CANCELLED;
        }
        s->touching=s->reason=0;
        // A short retreat is enough to explain a second push, but never
        // enough to arm the hardware gate. Ignore one-pixel pointer jitter.
        if (distance>=MI_EDGE_REPORT_ARM) s->armed=1;
        return result;
    }
    if (reason==MI_EDGE_QUIET) {s->armed=s->touching=s->reason=0;return MI_EDGE_CLEAR;}
    if (!s->armed) return MI_EDGE_CLEAR;
    if (!s->touching) {s->touching=1;s->began=now;}
    if (!s->reason) s->reason=reason;
    int delay=dwell<80?80:dwell>180?180:dwell;
    if (!s->reason || now-s->began<(uint64_t)delay) return MI_EDGE_CLEAR;
    s->armed=s->touching=0;
    int result=s->reason;
    s->reason=0;
    return result;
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
        case MI_HANDOFF_CANCELLED: fixed=mi_edge_text(MI_EDGE_CANCELLED);break;
        default: fixed="键鼠暂不可用";break;
    }
    snprintf(dst,size,"%s",fixed);
}
