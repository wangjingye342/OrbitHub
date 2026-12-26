// Local Easy-Switch transport, used only for an explicit probe or handoff.
// All device lifetimes and callbacks belong to the caller's serial worker.
#include "../shared/handoff.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDQueue.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <os/log.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HANDOFF_MODE CFSTR("cn.monitorinput.switcher.handoff")
enum { WRITE_MS = 200, REPLY_MS = 250, BLUETOOTH_REPLY_MS = 450 };

typedef struct {
    MIHandoff *scan;
    IOHIDDeviceRef device;
    IOHIDQueueRef queue;
    unsigned char request[20], reply[20];
    int writing, waiting, failed;
    int reports, direct, occupied, timeouts;
    IOReturn last_error;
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
    ch->last_error = status;
}

static void written(void *ctx, IOReturn status, void *sender, IOHIDReportType type,
                    uint32_t reportID, uint8_t *report, CFIndex length) {
    (void)sender; (void)type; (void)reportID; (void)report; (void)length;
    Channel *ch = ctx;
    if (status != kIOReturnSuccess) note_error(ch, status);
    ch->writing = 0;
}

// A vendor element normally contains only the payload. Some interfaces
// expose a complete report. Only accept an exact size and matching ID.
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
        int n = id == 0x10 ? 7 : id == 0x11 ? 20 : 0;
        const uint8_t *bytes = IOHIDValueGetBytePtr(value);
        if (ch->waiting && n && bytes && (size == n-1 || (size == n && bytes[0] == id))) {
            unsigned char packet[20] = { (unsigned char)id };
            memcpy(packet+1, bytes+(size == n), (size_t)n-1);
            if (mi_handoff_matches(ch->request, packet, n)) {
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
    if (ch->failed) return 0;
    memcpy(ch->request, out, (size_t)length);
    ch->waiting = expect_reply;
    ch->writing = 1;
    // IOKit takes a timeout in milliseconds, CFRunLoop takes seconds.
    // Match the Windows wake-up allowance for Bluetooth keyboards without
    // charging that delay to USB slots or ever repeating a switch command.
    const int read_ms = ch->direct ? BLUETOOTH_REPLY_MS : REPLY_MS;
    const double deadline = now_seconds() + (expect_reply ? read_ms : WRITE_MS) * .001;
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
    if (ch->writing) note_error(ch, kIOReturnTimeout);
    if (!ch->failed && ch->waiting) ++ch->timeouts;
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
        uint64_t total = (uint64_t)bits * count;
        if (total != payload*8 && total != (payload+1)*8) continue;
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
    ch->reports = (int)(input & output);
    return (input & output & 2) ? 20 : 7;
}

static void probe(Channel *ch) {
    const int hint = mi_handoff_model(number(ch->device, CFSTR(kIOHIDProductIDKey)));
    MIHandoff *scan = ch->scan;
    if (hint < 0 || !mi_handoff_accepts(scan, hint)) return;
    ch->direct = hint != 0;
    int length = open_channel(ch);
    if (!length) return;
    if (hint) {
        int slot = hint == MI_K380 ? 0 : 255;
        if (!mi_handoff_offer(scan, ch, exchange, slot, length, hint) && !ch->failed)
            mi_handoff_offer(scan, ch, exchange, 255-slot, length, hint);
    } else {
        ch->occupied = mi_handoff_receiver(scan, ch, exchange, length, ch->reports == 3);
    }
}

void mi_handoff_scan(MIHandoff *scan) {
    const double started = now_seconds();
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
    // A receiver can disappear while inspecting the remaining slots. Do not
    // switch the Bluetooth keyboard if the selected mouse route is already lost.
    for (int i = 0; i < 2; ++i) {
        Channel *selected = scan->devices[i].ctx;
        if (selected && selected->failed && !scan->error)
            scan->error = scan->permission ? MI_HANDOFF_PERMISSION : MI_HANDOFF_FAILED;
    }
    mi_handoff_finish(scan);
    if (scan->result != MI_HANDOFF_OK) {
        int direct = 0, receivers = 0, slots = 0, fallback = 0, timeouts = 0;
        unsigned error = 0;
        if (channels) for (CFIndex i = 0; i < count; ++i) {
            Channel *ch = &channels[i];
            if (ch->reports) {
                if (ch->direct) ++direct;
                else {
                    ++receivers;
                    if (ch->occupied < 0) ++fallback;
                    else slots += ch->occupied;
                }
            }
            timeouts += ch->timeouts;
            if (ch->last_error) error = (unsigned)ch->last_error;
        }
        // Only protocol state and counts. No serials, input data or names.
        os_log_error(OS_LOG_DEFAULT, "OrbitHub handoff result=%d found=%d direct=%d receivers=%d "
                     "paired=%d fallback=%d timeouts=%d io=0x%x elapsed=%dms", scan->result,
                     scan->found, direct, receivers, slots, fallback, timeouts, error,
                     (int)((now_seconds()-started)*1000));
    }
    if (channels) for (CFIndex i = 0; i < count; ++i) close_channel(&channels[i]);
    if (devices) CFRelease(devices);
    if (manager) CFRelease(manager);
    if (match) CFRelease(match);
    if (vendor) CFRelease(vendor);
    free(channels);
    free(refs);
}
