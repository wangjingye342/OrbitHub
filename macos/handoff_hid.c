// Local Easy-Switch transport, used only for an explicit probe or handoff.
// All device lifetimes and callbacks belong to the caller's serial worker.
#include "../shared/handoff.h"
#ifdef MI_HANDOFF_TEST_IOKIT
#include "../tests/mac-handoff-stubs.h"
#else
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDQueue.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <os/log.h>
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HANDOFF_MODE CFSTR("cn.monitorinput.switcher.handoff")
enum { REPLY_MS = 250, BLUETOOTH_REPLY_MS = 450 };

typedef struct {
    MIHandoff *scan;
    IOHIDDeviceRef device;
    IOHIDQueueRef queue;
    unsigned char request[20], reply[20];
    int opened, waiting, failed, hint;
    int reports, direct, occupied, timeouts, written;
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
    if (ch->failed || !out || (expect_reply && !reply) ||
        !((out[0] == 0x10 && length == 7) || (out[0] == 0x11 && length == 20))) return 0;
    ch->waiting = 0;
    responses(ch, kIOReturnSuccess, NULL); // discard earlier vendor notifications
    if (ch->failed) return 0;
    memcpy(ch->request, out, (size_t)length);
    ch->waiting = expect_reply;

    // Bluetooth can deliver the reply without ever completing the async
    // SetReport callback. Write synchronously on the serial HID worker,
    // never on the main thread. Only read-only discovery can try another
    // format. A ChangeHost must never be replayed after radio disconnect.
    IOReturn result = IOHIDDeviceSetReport(ch->device, kIOHIDReportTypeOutput,
                                           out[0], ch->request, length);
    if (result != kIOReturnSuccess) {
        ch->waiting = 0;
        if (expect_reply && ch->direct && (result == kIOReturnUnsupported ||
            result == kIOReturnBadArgument || result == kIOReturnTimeout)) {
            ch->last_error = result;
        } else note_error(ch, result);
        return 0;
    }
    ++ch->written;
    if (!expect_reply) return 1;

    const int read_ms = ch->direct ? BLUETOOTH_REPLY_MS : REPLY_MS;
    const double deadline = now_seconds() + read_ms * .001;
    // A fast reply may be queued before SetReport returns.
    responses(ch, kIOReturnSuccess, NULL);
    while (!ch->failed && ch->waiting) {
        double remaining = deadline - now_seconds();
        if (remaining <= 0) break;
        SInt32 why = CFRunLoopRunInMode(HANDOFF_MODE, remaining, true);
        if (ch->waiting && !ch->failed) responses(ch, kIOReturnSuccess, NULL);
        if (why == kCFRunLoopRunFinished || why == kCFRunLoopRunStopped) break;
    }
    if (!ch->failed && ch->waiting) ++ch->timeouts;
    if (ch->failed || ch->waiting) { ch->waiting = 0; return 0; }
    memcpy(reply, ch->reply, sizeof ch->reply);
    return 1;
}

static void close_channel(Channel *ch) {
    if (ch->queue) {
        CFRunLoopRef loop = CFRunLoopGetCurrent();
        IOHIDQueueStop(ch->queue);
        IOHIDQueueUnscheduleFromRunLoop(ch->queue, loop, HANDOFF_MODE);
        IOHIDDeviceUnscheduleFromRunLoop(ch->device, loop, HANDOFF_MODE);
        CFRelease(ch->queue);
        ch->queue = NULL;
    }
    if (ch->opened) IOHIDDeviceClose(ch->device, kIOHIDOptionsTypeNone);
    ch->opened = 0;
}

static int open_device(Channel *ch) {
    if (ch->opened) return 1;
    IOReturn status = IOHIDDeviceOpen(ch->device, kIOHIDOptionsTypeNone);
    // IOHIDLib considers an exclusive-access response an open connection,
    // but drops input until the seizing client leaves. Never seize it.
    ch->opened = status == kIOReturnSuccess || status == kIOReturnExclusiveAccess;
    if (status != kIOReturnSuccess) note_error(ch, status);
    return status == kIOReturnSuccess;
}

static int complete_element(uint32_t id, uint32_t bits, uint32_t count) {
    // Apple IOHIDElementPrivate::valueElement can fold all the bytes into
    // reportSize while IOHIDElementGetReportCount still returns rawReportCount.
    // For a long HID++ value both (8,19) and (152,19) denote 19 bytes.
    // Validate the actual byte length and request ID again in responses().
    unsigned payload = id == 0x11 ? 19 : 6;
    uint64_t total = (uint64_t)bits * count;
    if (total == payload * 8 || total == (payload + 1) * 8) return 1;
    return (bits == payload * 8 && count == payload) ||
           (bits == (payload + 1) * 8 && count == payload + 1);
}

static int open_channel(Channel *ch) {
    // For an exact Bluetooth model, check the open result first. A denied
    // CopyMatchingElements just returns NULL and hides the permission error.
    // For a USB receiver never open its ordinary mouse/keyboard interfaces.
    if (ch->direct && !open_device(ch)) return 0;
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
        uint32_t bits = IOHIDElementGetReportSize(e);
        if (!complete_element(id, bits, IOHIDElementGetReportCount(e))) continue;
        // A usage range can also expose individual bytes with the raw count.
        // Prefer a single, complete element regardless of enumeration order.
        if (!reports[ix] || bits > IOHIDElementGetReportSize(reports[ix])) reports[ix] = e;
        input |= 1u << ix;
    }
    if ((input & output) && open_device(ch)) {
        ch->queue = IOHIDQueueCreate(kCFAllocatorDefault, ch->device, 24, 0);
        if (ch->queue) {
            for (int i = 0; i < 2; ++i) {
                if (!reports[i]) continue;
                IOHIDQueueAddElement(ch->queue, reports[i]);
                if (!IOHIDQueueContainsElement(ch->queue, reports[i])) input &= ~(1u << i);
            }
            CFRunLoopRef loop = CFRunLoopGetCurrent();
            IOHIDDeviceScheduleWithRunLoop(ch->device, loop, HANDOFF_MODE);
            IOHIDQueueRegisterValueAvailableCallback(ch->queue, responses, ch);
            IOHIDQueueScheduleWithRunLoop(ch->queue, loop, HANDOFF_MODE);
            IOHIDQueueStart(ch->queue);
        }
    }
    CFRelease(all);
    if (!ch->queue || !(input & output)) return 0;
    ch->reports = (int)(input & output);
    return (ch->reports & 2) ? 20 : 7;
}

static void probe(Channel *ch) {
    const int hint = mi_handoff_model(number(ch->device, CFSTR(kIOHIDProductIDKey)));
    MIHandoff *scan = ch->scan;
    if (hint < 0 || !mi_handoff_accepts(scan, hint)) return;
    ch->hint = hint;
    ch->direct = hint != 0;
    int length = open_channel(ch);
    if (!length) { close_channel(ch); return; }
    if (hint) {
        const int first = hint == MI_K380 ? 0 : 255;
        // Prefer the same format as Windows. Some Bluetooth stacks advertise
        // both sizes but only deliver replies to the short form. Retain the
        // exact length and address that returned a verified current channel.
        for (int n = length; n && !ch->failed; n = n == 20 && (ch->reports & 1) ? 7 : 0) {
            if (mi_handoff_offer(scan, ch, exchange, first, n, hint)) return;
            if (!ch->failed && mi_handoff_offer(scan, ch, exchange, 255-first, n, hint)) return;
        }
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
    if (scan->result == MI_HANDOFF_NO_KEYBOARD && channels) {
        // Report the furthest point reached on any matching interface. A
        // sibling lacking vendor reports is not evidence of disconnection.
        int seen = 0, busy = 0, writes = 0, replies = 0;
        for (CFIndex i = 0; i < count; ++i) {
            const Channel *ch = &channels[i];
            if (ch->hint != scan->keyboard) continue;
            seen = 1;
            busy |= ch->last_error == kIOReturnExclusiveAccess;
            writes |= ch->reports != 0 || ch->last_error != kIOReturnSuccess;
            replies |= ch->written != 0;
        }
        if (replies) scan->result = MI_HANDOFF_KEYBOARD_REPLY;
        else if (busy) scan->result = MI_HANDOFF_KEYBOARD_BUSY;
        else if (writes) scan->result = MI_HANDOFF_KEYBOARD_WRITE;
        else if (seen) scan->result = MI_HANDOFF_KEYBOARD_INTERFACE;
    }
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
