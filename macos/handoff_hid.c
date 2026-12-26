// Local Easy-Switch transport, used only for an explicit probe or handoff.
// All device lifetimes and callbacks belong to the caller's serial worker.
#include "../shared/handoff.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDQueue.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HANDOFF_MODE CFSTR("cn.monitorinput.switcher.handoff")
enum { WRITE_MS = 200, REPLY_MS = 250 };

typedef struct {
    MIHandoff *scan;
    IOHIDDeviceRef device;
    IOHIDQueueRef queue;
    unsigned char request[20], reply[20];
    int writing, waiting, failed;
} Channel;

static double now_seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec * 1e-9;
}

static int number(IOHIDDeviceRef device, CFStringRef key) {
    CFTypeRef value = IOHIDDeviceGetProperty(device, key);
    int result = 0;
    if (value && CFGetTypeID(value) == CFNumberGetTypeID())
        CFNumberGetValue((CFNumberRef)value, kCFNumberIntType, &result);
    return result;
}

static void note_error(Channel *ch, IOReturn status) {
    if (status == kIOReturnNotPermitted || status == kIOReturnNotPrivileged)
        ch->scan->permission = 1;
    ch->failed = 1;
}

static void written(void *ctx, IOReturn status, void *sender, IOHIDReportType type,
                    uint32_t reportID, uint8_t *report, CFIndex length) {
    (void)sender; (void)type; (void)reportID; (void)report; (void)length;
    Channel *ch = ctx;
    if (status != kIOReturnSuccess) note_error(ch, status);
    ch->writing = 0;
}

// A queue entry contains the element's bytes, excluding the report ID.
// Do not register a device-wide input callback on a Bluetooth keyboard.
static void responses(void *ctx, IOReturn status, void *sender) {
    (void)sender;
    Channel *ch = ctx;
    if (status != kIOReturnSuccess) { note_error(ch, status); return; }
    for (int i=0; i<32; ++i) {
        IOHIDValueRef value = IOHIDQueueCopyNextValue(ch->queue);
        if (!value) break;
        IOHIDElementRef element = IOHIDValueGetElement(value);
        uint32_t id = IOHIDElementGetReportID(element);
        CFIndex size = IOHIDValueGetLength(value);
        if (ch->waiting && ((id == 0x10 && size == 6) || (id == 0x11 && size == 19))) {
            unsigned char packet[20] = { (unsigned char)id };
            memcpy(packet+1, IOHIDValueGetBytePtr(value), (size_t)size);
            if (mi_handoff_matches(ch->request, packet, (int)size+1)) {
                memcpy(ch->reply, packet, sizeof packet);
                ch->waiting = 0;
            }
        }
        CFRelease(value);
    }
}

static int exchange(void *ctx, const unsigned char *out, int length,
                    unsigned char *reply, int expect_reply) {
    Channel *ch = ctx;
    if (ch->failed || ch->writing || !out || (expect_reply && !reply) ||
        !((out[0] == 0x10 && length == 7) || (out[0] == 0x11 && length == 20))) return 0;
    ch->waiting = 0;
    responses(ch, kIOReturnSuccess, NULL); // discard earlier vendor notifications
    memcpy(ch->request, out, (size_t)length);
    ch->waiting = expect_reply;
    ch->writing = 1;
    // IOKit takes a timeout in milliseconds, CFRunLoop takes seconds.
    const double deadline = now_seconds() + (expect_reply ? REPLY_MS : WRITE_MS) * .001;
    IOReturn result = IOHIDDeviceSetReportWithCallback(ch->device, kIOHIDReportTypeOutput,
        out[0], ch->request, length, WRITE_MS, written, ch);
    if (result != kIOReturnSuccess) { note_error(ch, result); return 0; }
    while (!ch->failed && (ch->writing || ch->waiting)) {
        double remaining = deadline - now_seconds();
        if (remaining <= 0) break;
        SInt32 why = CFRunLoopRunInMode(HANDOFF_MODE, remaining, true);
        if (why == kCFRunLoopRunFinished || why == kCFRunLoopRunStopped) break;
    }
    // Never recycle the buffer for a pending write. Missing replies from
    // unused receiver slots, in contrast, must not block the next slot.
    if (ch->writing) ch->failed = 1;
    if (ch->failed || ch->waiting) return 0;
    if (expect_reply) memcpy(reply, ch->reply, sizeof ch->reply);
    return 1;
}

static void close_channel(Channel *ch) {
    if (!ch->queue) return;
    CFRunLoopRef loop = CFRunLoopGetCurrent();
    IOHIDQueueStop(ch->queue);
    IOHIDQueueUnscheduleFromRunLoop(ch->queue, loop, HANDOFF_MODE);
    IOHIDDeviceUnscheduleFromRunLoop(ch->device, loop, HANDOFF_MODE);
    CFRelease(ch->queue);
    IOHIDDeviceClose(ch->device, kIOHIDOptionsTypeNone);
}

static int open_channel(Channel *ch) {
    // Match report elements, not primary usage. A composite Bluetooth
    // device may advertise the mouse or keyboard collection first.
    CFArrayRef all = IOHIDDeviceCopyMatchingElements(ch->device, NULL, 0);
    if (!all) return 0;
    unsigned input = 0, output = 0;
    IOHIDElementRef reports[2] = { NULL, NULL };
    for (CFIndex i = 0; i < CFArrayGetCount(all); ++i) {
        IOHIDElementRef e = (IOHIDElementRef)CFArrayGetValueAtIndex(all, i);
        uint32_t page = IOHIDElementGetUsagePage(e), id = IOHIDElementGetReportID(e);
        if ((page != 0xff00 && page != 0xff43) || (id != 0x10 && id != 0x11)) continue;
        unsigned ix = id-0x10;
        IOHIDElementType type = IOHIDElementGetType(e);
        if (type == kIOHIDElementTypeOutput) output |= 1u << ix;
        if (type < kIOHIDElementTypeInput_Misc || type > kIOHIDElementTypeInput_ScanCodes) continue;
        uint32_t bits = IOHIDElementGetReportSize(e), count = IOHIDElementGetReportCount(e);
        uint32_t payload = ix ? 19 : 6;
        if (bits != payload*8 && !(bits == 8 && count == payload)) continue;
        reports[ix] = e;
        input |= 1u << ix;
    }
    if (input & output) {
        IOReturn status = IOHIDDeviceOpen(ch->device, kIOHIDOptionsTypeNone);
        if (status != kIOReturnSuccess) note_error(ch, status);
        else {
            ch->queue = IOHIDQueueCreate(kCFAllocatorDefault, ch->device, 24, 0);
            if (ch->queue) {
                for (int i = 0; i < 2; ++i)
                    if (reports[i]) IOHIDQueueAddElement(ch->queue, reports[i]);
                CFRunLoopRef loop = CFRunLoopGetCurrent();
                IOHIDDeviceScheduleWithRunLoop(ch->device, loop, HANDOFF_MODE);
                IOHIDQueueRegisterValueAvailableCallback(ch->queue, responses, ch);
                IOHIDQueueScheduleWithRunLoop(ch->queue, loop, HANDOFF_MODE);
                IOHIDQueueStart(ch->queue);
            } else IOHIDDeviceClose(ch->device, kIOHIDOptionsTypeNone);
        }
    }
    CFRelease(all);
    if (!ch->queue) return 0;
    return (input & output & 2) ? 20 : 7;
}

static void probe(Channel *ch) {
    int hint;
    switch (number(ch->device, CFSTR(kIOHIDProductIDKey))) {
        case 0xb020: hint = MI_VERTICAL; break;
        case 0xb023: hint = MI_MASTER3; break;
        case 0xb342: hint = MI_K380; break;
        case 0xc52b: case 0xc532: hint = 0; break; // Unifying receiver
        default: return;
    }
    MIHandoff *scan = ch->scan;
    if (hint && hint != MI_K380 && hint != scan->mouse) return;
    int length = open_channel(ch);
    if (!length) return;
    if (hint) {
        int slot = hint == MI_K380 ? 0 : 255;
        if (!mi_handoff_offer(scan, ch, exchange, slot, length, hint) && !ch->failed)
            mi_handoff_offer(scan, ch, exchange, 255-slot, length, hint);
    } else {
        for (int slot = 1; slot <= 6 && !ch->failed; ++slot)
            mi_handoff_offer(scan, ch, exchange, slot, length, 0);
    }
}

void mi_handoff_scan(MIHandoff *scan) {
    const int vid = 0x046d;
    IOHIDManagerRef manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDManagerOptionIndependentDevices);
    CFNumberRef vendor = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &vid);
    const void *keys[] = { CFSTR(kIOHIDVendorIDKey) }, *values[] = { vendor };
    CFDictionaryRef match = vendor ? CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks) : NULL;
    if (manager && match) IOHIDManagerSetDeviceMatching(manager, match);
    CFSetRef devices = manager && match ? IOHIDManagerCopyDevices(manager) : NULL;
    CFIndex count = devices ? CFSetGetCount(devices) : 0;
    const void **refs = count ? calloc((size_t)count, sizeof *refs) : NULL;
    Channel *channels = count ? calloc((size_t)count, sizeof *channels) : NULL;
    if (refs && channels) {
        CFSetGetValues(devices, refs);
        for (CFIndex i = 0; i < count; ++i) {
            channels[i].scan = scan;
            channels[i].device = (IOHIDDeviceRef)refs[i];
            if (number(channels[i].device, CFSTR(kIOHIDVendorIDKey)) == vid)
                probe(&channels[i]);
        }
    }
    mi_handoff_finish(scan);
    if (channels) for (CFIndex i = 0; i < count; ++i) close_channel(&channels[i]);
    if (devices) CFRelease(devices);
    if (manager) CFRelease(manager);
    if (match) CFRelease(match);
    if (vendor) CFRelease(vendor);
    free(channels);
    free(refs);
}
