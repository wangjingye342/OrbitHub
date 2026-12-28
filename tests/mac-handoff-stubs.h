// Host-independent substitute for the small part of IOKit used by
// handoff_hid.c. No OS device handle, user input or real clock is involved.
#pragma once
#ifndef MI_HANDOFF_TEST_IOKIT
#error "For the Mac handoff test only"
#endif
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef int IOReturn, SInt32, IOHIDReportType, IOHIDElementType;
typedef long CFIndex;
typedef const char *CFStringRef;
typedef const void *CFTypeRef;
typedef const int *CFNumberRef;
typedef int *CFRunLoopRef;
enum {
    kIOReturnSuccess, kIOReturnNotPermitted, kIOReturnNotPrivileged,
    kIOReturnExclusiveAccess, kIOReturnUnsupported, kIOReturnBadArgument,
    kIOReturnTimeout, kIOReturnError, kIOReturnNotAttached, kIOReturnNoDevice,
    kIOReturnNotResponding, kIOReturnOffline,
    kIOHIDElementTypeInput_Misc = 1, kIOHIDElementTypeInput_ScanCodes = 4,
    kIOHIDElementTypeOutput, kIOHIDReportTypeOutput = 1,
    kIOHIDOptionsTypeNone = 0, kIOHIDManagerOptionIndependentDevices = 1,
    kCFRunLoopRunFinished, kCFRunLoopRunStopped, kCFRunLoopRunTimedOut,
    kCFRunLoopRunHandledSource, kCFNumberIntType
};
#define kIOHIDProductIDKey "ProductID"
#define kIOHIDVendorIDKey "VendorID"
#define kIOHIDLocationIDKey "LocationID"
#define kIOHIDTransportKey "Transport"
#define CFEqual(a,b) (strcmp((a),(b)) == 0)
enum { kHIDPage_GenericDesktop = 1, kHIDUsage_GD_X = 48, kHIDUsage_GD_Y = 49 };
#define CFSTR(x) (x)
#define kCFAllocatorDefault NULL
#define os_log_error(log, ...) ((void)sizeof(printf(__VA_ARGS__)))

// Every Create/Copy must have a matching release, even on rejected interfaces.
typedef struct { int held; } FakeRef;
static FakeRef managerRef, matchRef, setRef, vendorRef;
static int liveRefs, openedDevices;
static bool enumerationFailed;
static void *acquire(FakeRef *ref) {
    assert(!ref->held);
    ref->held = 1;
    ++liveRefs;
    return ref;
}
static void CFRelease(const void *object) {
    FakeRef *ref = (FakeRef *)object;
    assert(ref && ref->held && liveRefs > 0);
    ref->held = 0;
    --liveRefs;
}
typedef FakeRef *IOHIDManagerRef, *CFDictionaryRef, *CFSetRef;
static int kCFTypeDictionaryKeyCallBacks, kCFTypeDictionaryValueCallBacks;
static int CFNumberGetTypeID(void) { return 1; }
static int CFGetTypeID(CFTypeRef value) { return value ? 1 : 0; }
static int CFNumberGetValue(CFNumberRef value, int type, int *out) {
    assert(type == kCFNumberIntType);
    *out = *value;
    return 1;
}
static CFNumberRef CFNumberCreate(void *alloc, int type, const int *value) {
    assert(!alloc && type == kCFNumberIntType && *value == 0x046d);
    acquire(&vendorRef);
    vendorRef.held = *value;
    return &vendorRef.held;
}
static CFDictionaryRef CFDictionaryCreate(void *alloc, const void **keys,
        const void **values, CFIndex count, const void *keyCB, const void *valueCB) {
    assert(!alloc && count == 1 && !strcmp(keys[0], kIOHIDVendorIDKey));
    assert(values[0] == &vendorRef.held && keyCB && valueCB);
    return acquire(&matchRef);
}
static IOHIDManagerRef IOHIDManagerCreate(void *alloc, int flags) {
    assert(!alloc && flags == kIOHIDManagerOptionIndependentDevices);
    return acquire(&managerRef);
}
static void IOHIDManagerSetDeviceMatching(IOHIDManagerRef manager, CFDictionaryRef match) {
    assert(manager == &managerRef && match == &matchRef);
}
static CFSetRef IOHIDManagerCopyDevices(IOHIDManagerRef manager) {
    assert(manager == &managerRef);
    if (enumerationFailed) return NULL;
    return acquire(&setRef);
}

typedef struct {
    unsigned page, id, bits, count;
    IOHIDElementType type;
} FakeElement, *IOHIDElementRef;
typedef struct {
    FakeRef ref;
    FakeElement items[8];
    int count;
} FakeArray, *CFArrayRef;
typedef struct {
    FakeRef ref;
    IOHIDElementRef element;
    unsigned char bytes[20];
    CFIndex length;
} FakeValue, *IOHIDValueRef;
typedef struct {
    FakeRef ref;
    int running, scheduled;
    bool rejectElements, delayed;
    uint64_t readyNS;
    IOHIDElementRef inputs[2];
    void (*callback)(void *, IOReturn, void *);
    void *context;
    FakeValue values[8];
    int head, tail;
} FakeQueue, *IOHIDQueueRef;
typedef struct {
    int vendor, product, opened, scheduled, location;
    IOReturn openError;
    bool noElements, noQueue, virtualMouse;
    FakeArray elements;
    FakeQueue queue;
} FakeDevice, *IOHIDDeviceRef;
static FakeDevice *attached[4];
static int attachedCount;
static CFIndex CFSetGetCount(CFSetRef set) { assert(set == &setRef); return attachedCount; }
static void CFSetGetValues(CFSetRef set, const void **out) {
    assert(set == &setRef);
    for (int i=0; i<attachedCount; ++i) out[i] = attached[i];
}
static CFTypeRef IOHIDDeviceGetProperty(IOHIDDeviceRef d, CFStringRef key) {
    if (!strcmp(key, kIOHIDTransportKey)) return d->virtualMouse ? "Virtual" : "USB";
    if (!strcmp(key, kIOHIDProductIDKey)) return &d->product;
    if (!strcmp(key, kIOHIDLocationIDKey)) return &d->location;
    assert(!strcmp(key, kIOHIDVendorIDKey));
    return &d->vendor;
}
static IOReturn IOHIDDeviceOpen(IOHIDDeviceRef d, int flags) {
    assert(!d->opened && flags == kIOHIDOptionsTypeNone);
    ++openedDevices;
    if (d->openError == kIOReturnSuccess || d->openError == kIOReturnExclusiveAccess)
        d->opened = 1;
    return d->openError;
}
static IOReturn IOHIDDeviceClose(IOHIDDeviceRef d, int flags) {
    assert(d->opened && !flags);
    assert(!d->scheduled && !d->queue.running && !d->queue.scheduled);
    d->opened = 0;
    return kIOReturnSuccess;
}
static CFArrayRef IOHIDDeviceCopyMatchingElements(IOHIDDeviceRef d, void *filter, int flags) {
    assert(!filter && !flags);
    // A protected keyboard can return NULL here, hiding the actual TCC error.
    if (d->noElements || d->openError == kIOReturnNotPermitted ||
        d->openError == kIOReturnNotPrivileged) return NULL;
    return acquire(&d->elements.ref);
}
static CFIndex CFArrayGetCount(CFArrayRef a) { return a->count; }
static const void *CFArrayGetValueAtIndex(CFArrayRef a, CFIndex i) {
    assert(i >= 0 && i < a->count);
    return &a->items[i];
}
static uint32_t IOHIDElementGetUsagePage(IOHIDElementRef e) { return e->page; }
// Synthetic motion tests only. The fake element's id carries the axis usage.
static IOHIDDeviceRef movingDevice;
static IOHIDDeviceRef IOHIDElementGetDevice(IOHIDElementRef e) { assert(e); return movingDevice; }
static uint32_t IOHIDElementGetUsage(IOHIDElementRef e) { return e->id; }
static CFIndex IOHIDValueGetIntegerValue(IOHIDValueRef v) { return v->bytes[0]; }
static uint32_t IOHIDElementGetReportID(IOHIDElementRef e) { return e->id; }
static uint32_t IOHIDElementGetReportCount(IOHIDElementRef e) { return e->count; }
static uint32_t IOHIDElementGetReportSize(IOHIDElementRef e) { return e->bits; }
static IOHIDElementType IOHIDElementGetType(IOHIDElementRef e) { return e->type; }
static IOHIDElementRef IOHIDValueGetElement(IOHIDValueRef v) { return v->element; }
static CFIndex IOHIDValueGetLength(IOHIDValueRef v) { return v->length; }
static const uint8_t *IOHIDValueGetBytePtr(IOHIDValueRef v) { return v->bytes; }
static IOHIDQueueRef IOHIDQueueCreate(void *alloc, IOHIDDeviceRef d, CFIndex depth, int flags) {
    assert(!alloc && d->opened && depth > 0 && !flags);
    if (d->noQueue) return NULL;
    return acquire(&d->queue.ref);
}
static void IOHIDQueueAddElement(IOHIDQueueRef q, IOHIDElementRef e) {
    // Subscribing to an ordinary keyboard element must fail this test.
    assert(q->ref.held && (e->page == 0xff00 || e->page == 0xff43));
    assert(e->type == kIOHIDElementTypeInput_Misc && (e->id == 16 || e->id == 17));
    if (!q->rejectElements) q->inputs[e->id-16] = e;
}
static inline bool IOHIDQueueContainsElement(IOHIDQueueRef q, IOHIDElementRef e) {
    return e && (q->inputs[0] == e || q->inputs[1] == e);
}
static void IOHIDQueueRegisterValueAvailableCallback(IOHIDQueueRef q,
        void (*callback)(void *, IOReturn, void *), void *context) {
    q->callback = callback;
    q->context = context;
}
static void IOHIDQueueStart(IOHIDQueueRef q) {
    assert(!q->running && q->ref.held && q->callback && q->scheduled);
    q->running = 1;
}
static void IOHIDQueueStop(IOHIDQueueRef q) { assert(q->running); q->running = 0; }
static IOHIDValueRef IOHIDQueueCopyNextValue(IOHIDQueueRef q) {
    assert(q->running);
    if (q->head == q->tail || q->delayed) return NULL;
    FakeValue *value = &q->values[q->head++];
    if (q->head == q->tail) q->head = q->tail = 0;
    return acquire(&value->ref);
}
static int currentLoop;
static CFRunLoopRef CFRunLoopGetCurrent(void) { return &currentLoop; }
static void changeSchedule(int *state, int on, CFRunLoopRef loop, CFStringRef mode) {
    assert(loop == &currentLoop && mode && *state != on);
    *state = on;
}
#define IOHIDDeviceScheduleWithRunLoop(d,l,m) changeSchedule(&(d)->scheduled,1,l,m)
#define IOHIDDeviceUnscheduleFromRunLoop(d,l,m) changeSchedule(&(d)->scheduled,0,l,m)
#define IOHIDQueueScheduleWithRunLoop(q,l,m) changeSchedule(&(q)->scheduled,1,l,m)
#define IOHIDQueueUnscheduleFromRunLoop(q,l,m) changeSchedule(&(q)->scheduled,0,l,m)

static uint64_t tickNS;
static int testClock(struct timespec *t) {
    t->tv_sec = (time_t)(tickNS / 1000000000);
    t->tv_nsec = (long)(tickNS % 1000000000);
    return 0;
}
#define clock_gettime(clock, t) testClock(t)
static SInt32 CFRunLoopRunInMode(CFStringRef mode, double seconds, bool once) {
    assert(mode && seconds > 0 && once);
    for (int i=0; i<attachedCount; ++i) {
        FakeQueue *q = &attached[i]->queue;
        if (q->running && q->scheduled && q->head < q->tail) {
            if (q->readyNS > tickNS + (uint64_t)(seconds * 1e9)) continue;
            if (q->readyNS > tickNS) tickNS = q->readyNS;
            q->delayed = false;
            q->callback(q->context, kIOReturnSuccess, q);
            return kCFRunLoopRunHandledSource;
        }
    }
    tickNS += (uint64_t)(seconds * 1e9) + 1;
    return kCFRunLoopRunTimedOut;
}
static IOReturn IOHIDDeviceSetReport(IOHIDDeviceRef, IOHIDReportType,
                                     CFIndex, const uint8_t *, CFIndex);
