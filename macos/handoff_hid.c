// Only discovery overlaps across independent transports. ChangeHost stays
// on the caller's serial worker. The main loop passes a pointer snapshot.
#include "../shared/handoff.h"
#ifdef MI_HANDOFF_TEST_IOKIT
#include "../tests/mac-handoff-stubs.h"
#else
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDQueue.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/hid/IOHIDUsageTables.h>
#include <os/log.h>
#include <dispatch/dispatch.h>
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HANDOFF_MODE CFSTR("cn.monitorinput.switcher.handoff")
enum { PAIR_TABLE_MS = 16, REPLY_MS = 250, BLUETOOTH_REPLY_MS = 450, WAKE_RETRY_MS = 1000 };

typedef struct {
    MIHandoff *scan;
    IOHIDDeviceRef device;
    IOHIDQueueRef queue;
    unsigned char request[20], reply[20];
    int opened, waiting, failed, denied, hint, scheduled;
    int reports, direct, occupied, timeouts, written, other_mouse, wake_slot;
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

// No event tap or keyboard subscription. A gesture can take up to 500 ms
// to dwell plus 1.2 s for the user to release a held modifier.
static MIHandoffPointer last_pointer;
static double last_motion;
MIHandoffPointer mi_handoff_pointer(void) {
    double age = now_seconds() - last_motion;
    return age >= 0 && age <= 1.85 ? last_pointer : (MIHandoffPointer){0};
}

static IOHIDManagerRef pointer_manager;
// Borrowed only while the manager owns this device. No property queries
// on the high-frequency path unless the source changes.
static IOHIDDeviceRef motion_device;

#ifndef MI_HANDOFF_TEST_IOKIT
static CFDictionaryRef pointer_match(CFStringRef page_key, CFStringRef usage_key, int usage) {
    int page = kHIDPage_GenericDesktop;
    CFNumberRef p = CFNumberCreate(NULL, kCFNumberIntType, &page);
    CFNumberRef u = CFNumberCreate(NULL, kCFNumberIntType, &usage);
    const void *keys[] = { page_key, usage_key }, *values[] = { p, u };
    CFDictionaryRef result = p && u ? CFDictionaryCreate(NULL, keys, values, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks) : NULL;
    if (p) CFRelease(p);
    if (u) CFRelease(u);
    return result;
}
#endif

static void pointer_moved(void *context, IOReturn status, void *sender, IOHIDValueRef value) {
    (void)context;
    (void)sender;
    if (!pointer_manager || status != kIOReturnSuccess || !value) return;
    IOHIDElementRef e = IOHIDValueGetElement(value);
    if (!e || IOHIDElementGetUsagePage(e) != kHIDPage_GenericDesktop ||
        (IOHIDElementGetUsage(e) != kHIDUsage_GD_X && IOHIDElementGetUsage(e) != kHIDUsage_GD_Y) ||
        !IOHIDValueGetIntegerValue(value)) return;
    IOHIDDeviceRef device = IOHIDElementGetDevice(e);
    if (!device) return;
    if (motion_device != device) {
        CFTypeRef transport = IOHIDDeviceGetProperty(device, CFSTR(kIOHIDTransportKey));
        if (transport && CFEqual(transport, CFSTR("Virtual"))) return;
        int vendor = number(device, CFSTR(kIOHIDVendorIDKey));
        int product = vendor == 0x046d ? number(device, CFSTR(kIOHIDProductIDKey)) : -1;
        last_pointer = (MIHandoffPointer){product, number(device, CFSTR(kIOHIDLocationIDKey))};
        motion_device = device;
    }
    last_motion = now_seconds();
}

static void pointer_removed(void *context, IOReturn status, void *sender, IOHIDDeviceRef device) {
    (void)context;
    (void)status;
    (void)sender;
    if (device == motion_device) {
        motion_device = NULL;
        // Do not switch another device if this one disconnected mid-gesture.
        last_pointer = (MIHandoffPointer){-1,0};
    }
}

#ifndef MI_HANDOFF_TEST_IOKIT
void mi_handoff_watch_motion(int enabled) {
    if (enabled == (pointer_manager != NULL)) return;
    last_pointer = (MIHandoffPointer){0};
    if (!enabled) {
        motion_device = NULL;
        IOHIDManagerUnscheduleFromRunLoop(pointer_manager, CFRunLoopGetMain(), kCFRunLoopCommonModes);
        IOHIDManagerClose(pointer_manager, kIOHIDOptionsTypeNone);
        CFRelease(pointer_manager);
        pointer_manager = NULL;
        return;
    }
    CFDictionaryRef mouse = pointer_match(CFSTR(kIOHIDPrimaryUsagePageKey),
        CFSTR(kIOHIDPrimaryUsageKey), kHIDUsage_GD_Mouse);
    CFDictionaryRef x = pointer_match(CFSTR(kIOHIDElementUsagePageKey),
        CFSTR(kIOHIDElementUsageKey), kHIDUsage_GD_X);
    CFDictionaryRef y = pointer_match(CFSTR(kIOHIDElementUsagePageKey),
        CFSTR(kIOHIDElementUsageKey), kHIDUsage_GD_Y);
    const void *axes[] = { x, y };
    CFArrayRef matching = x && y ? CFArrayCreate(NULL, axes, 2, &kCFTypeArrayCallBacks) : NULL;
    if (mouse && matching) pointer_manager = IOHIDManagerCreate(NULL, kIOHIDOptionsTypeNone);
    if (pointer_manager) {
        IOHIDManagerSetDeviceMatching(pointer_manager, mouse);
        IOHIDManagerSetInputValueMatchingMultiple(pointer_manager, matching);
        IOHIDManagerRegisterDeviceRemovalCallback(pointer_manager, pointer_removed, NULL);
        IOHIDManagerRegisterInputValueCallback(pointer_manager, pointer_moved, NULL);
        IOHIDManagerScheduleWithRunLoop(pointer_manager, CFRunLoopGetMain(), kCFRunLoopCommonModes);
        if (IOHIDManagerOpen(pointer_manager, kIOHIDOptionsTypeNone) != kIOReturnSuccess)
            mi_handoff_watch_motion(0);
    }
    if (matching) CFRelease(matching);
    if (x) CFRelease(x);
    if (y) CFRelease(y);
    if (mouse) CFRelease(mouse);
}
#endif

static void note_error(Channel *ch, IOReturn status) {
    if (status == kIOReturnNotPermitted || status == kIOReturnNotPrivileged)
        ch->denied = 1;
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

    // A sleeping MX Vertical can take > 500 ms to answer through Unifying.
    // Only extend the existing GetFeature(0x1814) retry for the first slow
    // slot. A silent receiver must not add a second to every fallback slot.
    const int wake_query = !ch->direct && out[1] >= 1 && out[1] <= 6 &&
        !out[2] && !(out[3] >> 4) && out[4] == 0x18 && out[5] == 0x14;
    // Receiver-local 0x83/b5 normally takes 2–3 ms. macOS can coalesce
    // identical empty-slot errors. Switch to live slot queries promptly;
    // never infer "empty" from a timeout or shorten the radio wake budget.
    const int table = !ch->direct && out[1] == 255 && out[2] == 0x83 && out[3] == 0xb5;
    const int read_ms = table ? PAIR_TABLE_MS : ch->direct ? BLUETOOTH_REPLY_MS :
        (wake_query && ch->wake_slot == out[1] ? WAKE_RETRY_MS : REPLY_MS);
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
    if (!ch->failed && ch->waiting) {
        ++ch->timeouts;
        if (wake_query && !ch->wake_slot) ch->wake_slot = out[1];
    }
    if (ch->failed || ch->waiting) { ch->waiting = 0; return 0; }
    memcpy(reply, ch->reply, sizeof ch->reply);
    return 1;
}

static void schedule_channel(Channel *ch) {
    CFRunLoopRef loop = CFRunLoopGetCurrent();
    IOHIDDeviceScheduleWithRunLoop(ch->device, loop, HANDOFF_MODE);
    IOHIDQueueScheduleWithRunLoop(ch->queue, loop, HANDOFF_MODE);
    IOHIDQueueStart(ch->queue);
    ch->scheduled = 1;
}

static void unschedule_channel(Channel *ch) {
    if (!ch->scheduled) return;
    CFRunLoopRef loop = CFRunLoopGetCurrent();
    IOHIDQueueStop(ch->queue);
    IOHIDQueueUnscheduleFromRunLoop(ch->queue, loop, HANDOFF_MODE);
    IOHIDDeviceUnscheduleFromRunLoop(ch->device, loop, HANDOFF_MODE);
    ch->scheduled = 0;
}

static void close_channel(Channel *ch) {
    if (ch->queue) {
        unschedule_channel(ch);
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
            IOHIDQueueRegisterValueAvailableCallback(ch->queue, responses, ch);
            schedule_channel(ch);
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
        const int other = scan->other_mouse;
        scan->other_mouse = 0;
        ch->occupied = mi_handoff_receiver(scan, ch, exchange, length, ch->reports == 3);
        ch->other_mouse = scan->other_mouse;
        if (!ch->other_mouse) scan->other_mouse = other;
    }
}

// All collections of a receiver stay together. A direct Bluetooth keyboard
// is independent and can wake while we read the receiver and mouse. Keep
// the request counters, response queues and run loops private to each pass.
typedef struct {
    Channel *channels;
    CFIndex count;
    MIHandoff *scan[2];
} Discovery;

static void discover(void *context, size_t index) {
    Discovery *job = context;
    MIHandoff *scan = job->scan[index];
    for (CFIndex i = 0; i < job->count; ++i) {
        Channel *ch = &job->channels[i];
        if (ch->scan != scan) continue;
        probe(ch);
        unschedule_channel(ch);
    }
}

static void discover_devices(MIHandoff *scan, Channel *channels, CFIndex count, const void **refs) {
    MIHandoff keyboard = *scan;
    Discovery job = {channels, count, {scan, &keyboard}};
    int has[2] = {0};
    for (CFIndex i = 0; i < count; ++i) {
        IOHIDDeviceRef device = (IOHIDDeviceRef)refs[i];
        if (number(device, CFSTR(kIOHIDVendorIDKey)) != 0x046d) continue;
        int hint = mi_handoff_model(number(device, CFSTR(kIOHIDProductIDKey)));
        if (hint < 0) continue;
        int index = hint == scan->keyboard;
        channels[i].device = device;
        channels[i].scan = job.scan[index];
        has[index] = 1;
    }
    if (!has[0] || !has[1]) {
        for (CFIndex i = 0; i < count; ++i) if (channels[i].scan) {
            channels[i].scan = scan;
            probe(&channels[i]);
        }
        return;
    }
#ifdef MI_HANDOFF_TEST_IOKIT
    // The fake IOKit transport uses a single virtual clock.
    discover(&job, 0);
    discover(&job, 1);
#else
    dispatch_apply_f(2, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), &job, discover);
#endif
    if (keyboard.found & scan->found) scan->error = MI_HANDOFF_DUPLICATE;
    if (keyboard.error) scan->error = keyboard.error;
    if (keyboard.found & 2) scan->devices[1] = keyboard.devices[1];
    scan->found |= keyboard.found;
    scan->keyboard_blocked |= keyboard.keyboard_blocked;
    scan->request += keyboard.request;
    for (CFIndex i = 0; i < count; ++i) channels[i].scan = scan;
    // Restore just the selected queues on the serial caller before writes.
    if (scan->send != MI_HANDOFF_PROBE && !scan->error) {
        for (int i = 0; i < 2; ++i) {
            Channel *ch = scan->devices[i].ctx;
            if (ch && ch->queue && !ch->scheduled) schedule_channel(ch);
        }
    }
}

// The mouse collection and the HID++ collection are separate on Unifying.
// Compare their USB locations, not their interface addresses. When two
// supported mice share one receiver, a movement cannot identify the slot.
static int same_pointer(const MIHandoffPointer *source, const Channel *ch) {
    if (source->product != number(ch->device, CFSTR(kIOHIDProductIDKey))) return 0;
    if (ch->direct || !source->location) return 1;
    int location = number(ch->device, CFSTR(kIOHIDLocationIDKey));
    return !location || location == source->location;
}

static int other_pointer(const MIHandoffPointer *source, const MIHandoff *scan,
                         const Channel *channels, CFIndex count) {
    if (!source) return 0;
    // Input Monitoring can be absent on older installations. Keep the
    // single-mouse path usable but never guess between two known models.
    if (!source->product) return scan->other_mouse != 0;
    const Channel *selected = scan->devices[0].ctx;
    if (selected) return !same_pointer(source, selected) || selected->other_mouse;
    for (CFIndex i = 0; i < count; ++i)
        if (channels[i].other_mouse && same_pointer(source, &channels[i])) return 1;
    return 0;
}

// A Bluetooth device can expose a protected ordinary input collection next
// to a usable HID++ interface. Attribute access errors to the missing model,
// preferring direct vendor I/O evidence over a failed open on a sibling.
static int missing_access(const MIHandoff *scan, const Channel *channels, CFIndex count) {
    enum { MOUSE_BIT = 1, KEYBOARD_BIT = 2 };  // MIHandoff.found bits
    int denied = 0, inspected = 0;
    for (CFIndex i = 0; i < count; ++i) {
        const Channel *ch = &channels[i];
        if (!ch->direct) {
            // An unidentified Unifying receiver cannot explain a missing
            // Bluetooth-only K380.
            if (ch->denied) denied |= MOUSE_BIT | (scan->keyboard == MI_MX_KEYS ? KEYBOARD_BIT : 0);
            continue;
        }
        int role = ch->hint == scan->keyboard ? KEYBOARD_BIT : MOUSE_BIT;
        if (scan->found & role) continue;
        if (ch->reports) {
            if (ch->denied) return 1;
            inspected |= role;
        } else if (ch->denied) denied |= role;
    }
    return (denied & ~scan->found & ~inspected) != 0;
}

static CFSetRef copy_logitech_devices(IOHIDManagerRef manager) {
    if (!manager) return NULL;
    const int vid = 0x046d;
    CFNumberRef vendor = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &vid);
    const void *keys[] = { CFSTR(kIOHIDVendorIDKey) }, *values[] = { vendor };
    CFDictionaryRef match = vendor ? CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks) : NULL;
    if (match) IOHIDManagerSetDeviceMatching(manager, match);
    CFSetRef devices = match ? IOHIDManagerCopyDevices(manager) : NULL;
    if (match) CFRelease(match);
    if (vendor) CFRelease(vendor);
    return devices;
}

int mi_handoff_k380_presence(void) {
    IOHIDManagerRef manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDManagerOptionIndependentDevices);
    CFSetRef devices = copy_logitech_devices(manager);
    CFIndex count = devices ? CFSetGetCount(devices) : 0;
    const void **refs = count ? calloc((size_t)count, sizeof *refs) : NULL;
    int result = devices && (!count || refs) ? 1 : 0;
    if (refs) {
        CFSetGetValues(devices, refs);
        for (CFIndex i = 0; i < count; ++i) {
            IOHIDDeviceRef d = (IOHIDDeviceRef)refs[i];
            if (number(d, CFSTR(kIOHIDVendorIDKey)) != 0x046d ||
                mi_handoff_model(number(d, CFSTR(kIOHIDProductIDKey))) != MI_K380) continue;
            CFTypeRef transport = IOHIDDeviceGetProperty(d, CFSTR(kIOHIDTransportKey));
            if (transport && CFEqual(transport, CFSTR("Virtual"))) continue;
            result = 2;
            break;
        }
    }
    free(refs);
    if (devices) CFRelease(devices);
    if (manager) CFRelease(manager);
    return result;
}

// An enumerated keyboard can briefly linger after a Bluetooth handoff.
// Missing reports alone are not proof of disconnection: retain the more
// specific diagnostics for a busy, inaccessible or incompatible interface.
static int keyboard_diagnosis(MIHandoff *scan, const Channel *channels, CFIndex count) {
    int seen = 0, busy = 0, writes = 0, replies = 0, unavailable = 0;
    for (CFIndex i = 0; i < count; ++i) {
        const Channel *ch = &channels[i];
        if (ch->hint != scan->keyboard) continue;
        seen = 1;
        busy |= ch->last_error == kIOReturnExclusiveAccess;
        writes |= ch->reports != 0 || ch->last_error != kIOReturnSuccess;
        replies |= ch->written != 0;
        unavailable |= ch->timeouts || ch->last_error == kIOReturnTimeout ||
            ch->last_error == kIOReturnNotAttached || ch->last_error == kIOReturnNoDevice ||
            ch->last_error == kIOReturnNotResponding || ch->last_error == kIOReturnOffline;
    }
    if (seen && (busy || !unavailable)) scan->keyboard_blocked = 1;
    if (replies) return MI_HANDOFF_KEYBOARD_REPLY;
    if (busy) return MI_HANDOFF_KEYBOARD_BUSY;
    if (writes) return MI_HANDOFF_KEYBOARD_WRITE;
    return seen ? MI_HANDOFF_KEYBOARD_INTERFACE : MI_HANDOFF_NO_KEYBOARD;
}

void mi_handoff_scan(MIHandoff *scan) {
    const MIHandoffPointer *source = scan->source;
    if (source && source->product) {
        int hint = mi_handoff_model(source->product);
        if (hint && hint != scan->mouse) {
            scan->result = MI_HANDOFF_OTHER_MOUSE;
            return;
        }
    }
    const double started = now_seconds();
    IOHIDManagerRef manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDManagerOptionIndependentDevices);
    CFSetRef devices = copy_logitech_devices(manager);
    CFIndex count = devices ? CFSetGetCount(devices) : 0;
    const void **refs = count ? calloc((size_t)count, sizeof *refs) : NULL;
    Channel *channels = count ? calloc((size_t)count, sizeof *channels) : NULL;
    if (refs && channels) {
        CFSetGetValues(devices, refs);
        discover_devices(scan, channels, count, refs);
    }
    if (channels && other_pointer(source, scan, channels, count)) {
        scan->result = MI_HANDOFF_OTHER_MOUSE;
        goto cleanup;
    }
    // A receiver can disappear while inspecting the remaining slots. Do not
    // switch the Bluetooth keyboard if the selected mouse route is already lost.
    for (int i = 0; i < 2; ++i) {
        Channel *selected = scan->devices[i].ctx;
        if (selected && selected->failed && !scan->error)
            scan->error = selected->denied ? MI_HANDOFF_PERMISSION : MI_HANDOFF_FAILED;
    }
    // A denial on the requested model is more specific than finding a
    // different model. Never let it override a failure on a selected route.
    if (!scan->error && channels && missing_access(scan, channels, count))
        scan->error = MI_HANDOFF_PERMISSION;
    int diagnosis = scan->found == 1 && channels ?
        keyboard_diagnosis(scan, channels, count) : MI_HANDOFF_NO_KEYBOARD;
    mi_handoff_finish(scan);
    // A denied first ChangeHost is distinct from a timeout. Once the
    // keyboard has switched, preserve PARTIAL so the user can recover.
    Channel *first = scan->devices[scan->found == 3 ? 1 : 0].ctx;
    if (scan->result == MI_HANDOFF_FAILED && !scan->error && first && first->denied)
        scan->result = MI_HANDOFF_PERMISSION;
    if (scan->result == MI_HANDOFF_NO_KEYBOARD) scan->result = diagnosis;
    if (scan->result != MI_HANDOFF_OK && scan->result != MI_HANDOFF_OTHER_MOUSE &&
        scan->result != MI_HANDOFF_CANCELLED && scan->result != MI_HANDOFF_MOUSE_ONLY) {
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
cleanup:
    if (channels) for (CFIndex i = 0; i < count; ++i) close_channel(&channels[i]);
    if (devices) CFRelease(devices);
    if (manager) CFRelease(manager);
    free(channels);
    free(refs);
}
