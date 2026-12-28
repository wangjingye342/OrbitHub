// Exercise the actual Mac transport and shared routing without linking IOKit.
// cc -std=c11 -Wall -Wextra -Werror tests/mac-handoff-io.c shared/handoff.c
#define MI_HANDOFF_TEST_IOKIT 1
#include "../macos/handoff_hid.c"

static FakeDevice keyboard, receiver;
static struct {
    int length, address, host;
    IOReturn longError, writeError, switchError, lastSlotError;
    bool staleOnly, noHost, includeID, delayed, otherOnly, sharedReceiver;
    bool silentReceiver, silentLastEntry, mouseOnly, noFeature, rejectHost;
    uint64_t mouseWakeNS;
    int mouseQueries;
    int queries[2][2], pairReads, changes, failedDevice, otherStatus, otherChecks;
} fixture;

static void reports(FakeDevice *device, int id, unsigned bits, unsigned count) {
    unsigned page = device == &receiver ? 0xff00 : 0xff43;
    FakeArray *a = &device->elements;
    assert(a->count + 2 <= 8);
    a->items[a->count++] = (FakeElement){page,id,bits,count,kIOHIDElementTypeInput_Misc};
    a->items[a->count++] = (FakeElement){page,id,bits,count,kIOHIDElementTypeOutput};
}

static void setup(void) {
    memset(&fixture, 0, sizeof fixture);
    fixture.length = 20;
    fixture.host = 2;
    receiver = (FakeDevice){.vendor=0x046d, .product=0xc52b, .location=0x1234};
    keyboard = (FakeDevice){.vendor=0x046d, .product=0xb342};
    // The MX Vertical is paired in USB receiver slot 4, Easy-Switch channel 1.
    reports(&receiver, 16, 48, 6);
    reports(&receiver, 17, 152, 19);
    // Ordinary input and an unrelated vendor report must never be subscribed.
    keyboard.elements.items[0] = (FakeElement){7,17,8,19,kIOHIDElementTypeInput_Misc};
    keyboard.elements.items[1] = (FakeElement){0xff43,255,8,6,kIOHIDElementTypeInput_Misc};
    keyboard.elements.count = 2;
    attachedCount = 2;
    attached[0] = &receiver;
    attached[1] = &keyboard;
    tickNS = 0;
}
static void both(void) {
    setup();
    reports(&keyboard, 16, 8, 6);
    reports(&keyboard, 17, 8, 19);
}

static FakeValue *enqueue(FakeDevice *d, const uint8_t *packet, bool full) {
    FakeQueue *q = &d->queue;
    assert(q->running && q->tail < 8);
    FakeValue *v = &q->values[q->tail++];
    assert(!v->ref.held);
    v->element = q->inputs[packet[0] - 16];
    assert(v->element);
    v->length = packet[0] == 17 ? 20 : 7;
    if (!full) {
        ++packet;
        --v->length;
    }
    memcpy(v->bytes, packet, (size_t)v->length);
    q->delayed = fixture.delayed;
    return v;
}

static IOReturn IOHIDDeviceSetReport(IOHIDDeviceRef d, IOHIDReportType type,
                                    CFIndex id, const uint8_t *q, CFIndex n) {
    assert(d->opened && d->scheduled && d->queue.running);
    assert(type == kIOHIDReportTypeOutput && q[0] == id);
    assert((id == 16 && n == 7) || (id == 17 && n == 20));
    assert(d->queue.inputs[id - 16]);
    uint8_t reply[20] = {q[0], q[1], q[2], q[3]};
    if (d == &receiver && fixture.silentLastEntry && q[1] == 6) {
        assert(!q[2] && !(q[3] >> 4) && q[4] == 0x18 && q[5] == 0x14);
        ++fixture.otherChecks;
        uint8_t error[] = {16,6,0x8f,0,q[3],8,0};
        enqueue(d,error,false);
        return kIOReturnSuccess;
    }
    if (d == &receiver && fixture.silentReceiver) {
        if (q[2] != 0x83) {
            assert(!q[2] && !(q[3] >> 4) && q[4] == 0x18 && q[5] == 0x14);
            ++fixture.mouseQueries;
        }
        return kIOReturnSuccess;
    }
    if (d == &receiver && q[2] == 0x83) {
        assert(n == 7 && q[1] == 255 && q[3] == 0xb5);
        assert(q[4] == 0x20 + fixture.pairReads && fixture.pairReads < 6);
        ++fixture.pairReads;
        if (q[4] == 0x25 && fixture.silentLastEntry) return kIOReturnSuccess;
        if (q[4] == 0x25 && fixture.lastSlotError) return fixture.lastSlotError;
        if (q[4] == 0x23 || (fixture.sharedReceiver && q[4] == 0x24)) {
            reply[0] = 17;
            reply[4] = q[4];
            reply[7] = 0x40;
            reply[8] = fixture.otherOnly || q[4] == 0x24 ? 0x82 : 0x7b;
            reply[11] = 2;
            enqueue(d, reply, false);
        } else {
            uint8_t empty[] = {16,255,0x8f,0x83,0xb5,3,0};
            enqueue(d, empty, false);
        }
        return kIOReturnSuccess;
    }
    if (d == &receiver && fixture.sharedReceiver && q[1] == 5) {
        // The unselected mouse may only receive a read-only GetFeature.
        assert(q[2] == 0 && (q[3] >> 4) == 0 && q[4] == 0x18 && q[5] == 0x14);
        ++fixture.otherChecks;
        if (fixture.otherStatus < 0) return kIOReturnSuccess; // lost reply
        if (fixture.otherStatus) {
            uint8_t error[] = {16,5,0x8f,q[2],q[3],(uint8_t)fixture.otherStatus,0};
            enqueue(d,error,false);
        } else {
            reply[4] = 10;
            enqueue(d,reply,false);
        }
        return kIOReturnSuccess;
    }
    bool keys = d == &keyboard;
    assert(keys ? (q[1] == 0 || q[1] == 255) : q[1] == 4);
    int feature = keys ? 7 : 10;
    assert(q[3] & 15);
    if (q[3] >> 4) {
        // One write per device, keyboard first. Never retry ChangeHost, even
        // when the connection drops while returning the write result.
        assert(q[3] >> 4 == 1 && q[2] == feature);
        assert(!fixture.mouseOnly || !keys);
        assert(fixture.changes == (keys || fixture.mouseOnly ? 0 : 1) && q[4] == (keys ? 0 : 1));
        if (keys) assert(n == fixture.length && q[1] == fixture.address);
        for (int i=5; i<n; ++i) assert(!q[i]);
        ++fixture.changes;
        return fixture.failedDevice == (keys ? 1 : 2) ? fixture.switchError : kIOReturnSuccess;
    }
    if (keys) {
        ++fixture.queries[n == 20][q[1] == 255];
        if (fixture.writeError) return fixture.writeError;
        if (n == 20 && fixture.longError) return fixture.longError;
        if (n != fixture.length || q[1] != fixture.address) return kIOReturnSuccess;
        // A direct device may reply on the other direct address.
        reply[1] ^= 255;
    }
    if (!q[2]) {
        assert(q[4] == 0x18 && q[5] == 0x14);
        reply[4] = keys && fixture.noFeature ? 0 : (uint8_t)feature;
        if (!keys && fixture.mouseWakeNS) {
            ++fixture.mouseQueries;
            // The receiver delivers both GetFeature replies together after
            // the mouse wakes. Only the current software ID is valid.
            if (fixture.mouseQueries == 1) reply[4] = 99;
            enqueue(d, reply, false);
            d->queue.delayed = true;
            d->queue.readyNS = fixture.mouseWakeNS;
            return kIOReturnSuccess;
        }
    } else {
        assert(q[2] == feature);
        if (keys && fixture.noHost) return kIOReturnSuccess;
        if (keys && fixture.rejectHost) {
            uint8_t error[20] = {17,q[1],0xff,q[2],q[3],3,0};
            enqueue(d,error,false);
            return kIOReturnSuccess;
        }
        reply[4] = 3;
        reply[5] = keys ? (uint8_t)(fixture.host-1) : 0;
    }
    if (keys) {
        // Wrong software ID, wrong device, short payload, wrong report ID.
        // None can stand in for a reply to the current request.
        reply[3] ^= 1;
        enqueue(d, reply, false);
        reply[3] ^= 1;
        enqueue(d, reply, false)->bytes[0] = 4;
        --enqueue(d, reply, false)->length;
        enqueue(d, reply, true)->bytes[0] ^= 1;
        if (fixture.staleOnly) return kIOReturnSuccess;
    }
    enqueue(d, reply, fixture.includeID);
    return kIOReturnSuccess;
}

static void check(int send, int code, int writes) {
    MIHandoffResult r = mi_handoff_route(1,2,2,1,MI_VERTICAL,MI_K380,send);
    if (r.code != code) fprintf(stderr, "handoff result %d, expected %d\n", r.code, code);
    assert(r.code == code && fixture.changes == writes && fixture.pairReads == 6);
    assert(r.mouse_host == 1);
    if (code == MI_HANDOFF_OK || code == MI_HANDOFF_WRONG_HOST || writes)
        assert(r.keyboard_host == fixture.host);
    else assert(!r.keyboard_host);
    assert(!liveRefs && !keyboard.opened && !receiver.opened);
    assert(!keyboard.scheduled && !receiver.scheduled);
}

static void edge(int product, int location, int code, int reads) {
    MIHandoffPointer source = {product, location};
    // Every edge preflight must make the same source decision as the
    // corresponding gesture, including a non-NULL unknown source.
    MIHandoffResult probe = mi_handoff_route_from(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_PROBE,&source);
    assert(probe.code == code && !fixture.changes && fixture.pairReads == reads);
    assert(!liveRefs && !keyboard.opened && !receiver.opened);
    assert(!keyboard.scheduled && !receiver.scheduled);
    int checks = fixture.otherChecks;
    fixture.otherChecks = fixture.pairReads = 0;
    MIHandoffResult r = mi_handoff_route_from(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_SEND,&source);
    assert(probe.mouse_host == r.mouse_host && probe.keyboard_host == r.keyboard_host);
    assert(fixture.otherChecks == checks);
    assert(r.code == code && fixture.changes == (code == MI_HANDOFF_OK ? 2 : 0));
    assert(fixture.pairReads == reads);
    assert(!liveRefs && !keyboard.opened && !receiver.opened);
    assert(!keyboard.scheduled && !receiver.scheduled);
}

static void test_edges(void) {
    both();
    FakeDevice bt = {.vendor=0x046d,.product=0xb023};
    FakeDevice virtual = {.virtualMouse=true};
    FakeElement axis = {.page=1,.id=48};
    FakeValue sample = {.element=&axis,.bytes={1}};
    movingDevice = &receiver;
    pointer_moved(NULL,0,NULL,&sample);
    assert(!mi_handoff_pointer().product); // disabled
    pointer_manager = &managerRef;
    pointer_moved(NULL,0,NULL,&sample);
    assert(mi_handoff_pointer().location == 0x1234);
    movingDevice = &virtual;
    pointer_moved(NULL,0,NULL,&sample);
    movingDevice = &bt;
    axis.page = 7;
    pointer_moved(NULL,0,NULL,&sample);
    axis.page = 1; axis.id = 56;
    pointer_moved(NULL,0,NULL,&sample);
    axis.id = 49; sample.bytes[0] = 0;
    pointer_moved(NULL,0,NULL,&sample);
    assert(mi_handoff_pointer().product == 0xc52b); // ignore virtual, keyboard, wheel, idle
    pointer_removed(NULL,0,NULL,&receiver);
    assert(mi_handoff_pointer().product == -1);
    sample.bytes[0] = 1;
    tickNS = 1000000000ULL;
    pointer_moved(NULL,0,NULL,&sample);
    tickNS = 0;
    assert(!mi_handoff_pointer().product); // clock regression
    tickNS = 2800000000ULL;
    assert(mi_handoff_pointer().product == 0xb023); // held key release
    tickNS = 3000000000ULL;
    assert(!mi_handoff_pointer().product);
    pointer_removed(NULL,0,NULL,&bt);
    movingDevice = NULL;
    pointer_manager = NULL;

    // Both selected devices are usable. A different mouse must not switch
    // either one. Unrelated direct devices need no vendor queries at all.
    both(); edge(0xb023,0,MI_HANDOFF_OTHER_MOUSE,0);
    both(); edge(-1,0,MI_HANDOFF_OTHER_MOUSE,0);
    both(); edge(0xc52b,0x4321,MI_HANDOFF_OTHER_MOUSE,6);
    both(); edge(0xc532,0x1234,MI_HANDOFF_OTHER_MOUSE,6);
    both(); edge(0xb020,0,MI_HANDOFF_OTHER_MOUSE,6);
    both(); fixture.sharedReceiver = true; edge(0xc52b,0x1234,MI_HANDOFF_OTHER_MOUSE,6);
    assert(fixture.otherChecks == 1);
    // The receiver retains a paired mouse after it switches to another host.
    // Only a positive offline response removes the source ambiguity.
    both(); fixture.sharedReceiver = true; fixture.otherStatus = 8;
    edge(0xc52b,0x1234,MI_HANDOFF_OK,6);
    assert(fixture.otherChecks == 1);
    both(); fixture.sharedReceiver = true; fixture.otherStatus = 7;
    edge(0xc52b,0x1234,MI_HANDOFF_OTHER_MOUSE,6);
    both(); fixture.sharedReceiver = true; fixture.otherStatus = -1;
    edge(0xc52b,0x1234,MI_HANDOFF_OTHER_MOUSE,6);
    both(); fixture.otherOnly = true; keyboard.openError = kIOReturnNotPermitted;
    edge(0xc52b,0x1234,MI_HANDOFF_OTHER_MOUSE,6);
    both(); edge(0xc52b,0x1234,MI_HANDOFF_OK,6);
    both(); edge(0xc52b,0,MI_HANDOFF_OK,6);
    both(); edge(0,0,MI_HANDOFF_OK,6);
    both(); attached[attachedCount++] = &bt; edge(0,0,MI_HANDOFF_OTHER_MOUSE,6);
    both(); attached[attachedCount++] = &bt; edge(0xc52b,0x1234,MI_HANDOFF_OK,6);
    both(); keyboard.openError = kIOReturnNotPermitted;
    edge(0xc52b,0x1234,MI_HANDOFF_PERMISSION,6);
    // Input Monitoring denied: no motion source, readable Vertical on
    // channel 1, protected K380. Never send a mouse-only handoff.
    both(); keyboard.openError = kIOReturnNotPermitted;
    MIHandoffPointer unknown = {0};
    MIHandoffResult blocked = mi_handoff_route_from(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_SEND,&unknown);
    assert(blocked.code == MI_HANDOFF_PERMISSION && blocked.mouse_host == 1 && !blocked.keyboard_host);
    assert(!fixture.changes && !liveRefs && !keyboard.opened && !receiver.opened);
    // Grant recovery is probe-only. A later, new gesture may switch.
    both(); check(MI_HANDOFF_PROBE,MI_HANDOFF_OK,0);
    both(); edge(0xc52b,0x1234,MI_HANDOFF_OK,6);
    // Direct shortcuts and manual checks are not edge gestures.
    both(); fixture.sharedReceiver = true; check(MI_HANDOFF_PROBE,MI_HANDOFF_OK,0);
    assert(!fixture.otherChecks);
    both(); fixture.sharedReceiver = true; check(MI_HANDOFF_SEND,MI_HANDOFF_OK,2);
    assert(!fixture.otherChecks);
    both(); fixture.otherOnly = true;
    MIHandoffResult r = mi_handoff_route(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_PROBE);
    assert(r.code == MI_HANDOFF_OTHER_MOUSE && !fixture.changes && !liveRefs);
}

typedef struct { int allow, calls; } EdgeConfirmation;

static int confirm_edge(void *context) {
    EdgeConfirmation *confirmation = context;
    assert(confirmation && !confirmation->calls && !fixture.changes);
    assert(fixture.pairReads == 6 && (fixture.mouseOnly || fixture.queries[1][0] == 2));
    assert(tickNS >= fixture.mouseWakeNS);
    ++confirmation->calls;
    return confirmation->allow;
}

static void guarded(int operation, int allow, int code, int calls, int writes) {
    MIHandoffPointer source = {0xc52b, 0x1234};
    EdgeConfirmation confirmation = {allow, 0};
    MIHandoffResult r = mi_handoff_route_guarded(1,2,2,1,MI_VERTICAL,MI_K380,operation,
                                                  &source,confirm_edge,&confirmation);
    assert(r.code == code && confirmation.calls == calls && fixture.changes == writes);
    if (calls) assert(r.mouse_host == 1 && r.keyboard_host == (fixture.mouseOnly ? 0 : 2));
    assert(!liveRefs && !keyboard.opened && !receiver.opened);
    assert(!keyboard.scheduled && !receiver.scheduled);
}

static void test_confirmation(void) {
    // During slow receiver wake-up the edge may become occupied. Only the
    // final confirmation may authorize the pair of ChangeHost requests.
    both(); fixture.mouseWakeNS = 1100000000;
    guarded(MI_HANDOFF_SEND,0,MI_HANDOFF_CANCELLED,1,0);
    both(); guarded(MI_HANDOFF_SEND,1,MI_HANDOFF_OK,1,2);
    both(); fixture.failedDevice = 1; fixture.switchError = kIOReturnNotAttached;
    guarded(MI_HANDOFF_SEND,1,MI_HANDOFF_FAILED,1,1);
    both(); fixture.failedDevice = 2; fixture.switchError = kIOReturnNotAttached;
    guarded(MI_HANDOFF_SEND,1,MI_HANDOFF_PARTIAL,1,2);
    // A probe or failed preflight never requests confirmation.
    both(); guarded(MI_HANDOFF_PROBE,0,MI_HANDOFF_OK,0,0);
    both(); fixture.sharedReceiver = true;
    guarded(MI_HANDOFF_SEND,1,MI_HANDOFF_OTHER_MOUSE,0,0);
    both(); keyboard.openError = kIOReturnNotPermitted;
    guarded(MI_HANDOFF_SEND,1,MI_HANDOFF_PERMISSION,0,0);
    both(); fixture.host = 3;
    guarded(MI_HANDOFF_SEND,1,MI_HANDOFF_WRONG_HOST,0,0);
}

static void test_mouse_return(void) {
    const int send = MI_HANDOFF_SEND_WITH_FALLBACK;
    both(); guarded(send,1,MI_HANDOFF_OK,1,2);
    both(); guarded(send,0,MI_HANDOFF_CANCELLED,1,0);
    both(); fixture.host = 3; guarded(send,1,MI_HANDOFF_WRONG_HOST,0,0);
    both(); fixture.failedDevice = 1; fixture.switchError = kIOReturnNotAttached;
    guarded(send,1,MI_HANDOFF_FAILED,1,1);
    both(); fixture.failedDevice = 2; fixture.switchError = kIOReturnNotAttached;
    guarded(send,1,MI_HANDOFF_PARTIAL,1,2);
    both(); attachedCount = 1; fixture.mouseOnly = true;
    guarded(send,0,MI_HANDOFF_CANCELLED,1,0);
    both(); attachedCount = 1; fixture.mouseOnly = true;
    guarded(send,1,MI_HANDOFF_MOUSE_ONLY,1,1);
    both(); attachedCount = 1; fixture.mouseOnly = true;
    fixture.failedDevice = 2; fixture.switchError = kIOReturnNotAttached;
    guarded(send,1,MI_HANDOFF_FAILED,1,1);
    both(); attachedCount = 1; fixture.mouseOnly = true;
    fixture.failedDevice = 2; fixture.switchError = kIOReturnNotPermitted;
    guarded(send,1,MI_HANDOFF_PERMISSION,1,1);
    both(); attachedCount = 1; fixture.sharedReceiver = true;
    guarded(send,1,MI_HANDOFF_OTHER_MOUSE,0,0);
    both(); attachedCount = 1; fixture.lastSlotError = kIOReturnNotAttached;
    guarded(send,1,MI_HANDOFF_FAILED,0,0);
    both(); keyboard.openError = kIOReturnNotPermitted;
    guarded(send,1,MI_HANDOFF_PERMISSION,0,0);
    both(); keyboard.openError = kIOReturnExclusiveAccess;
    guarded(send,1,MI_HANDOFF_KEYBOARD_BUSY,0,0);
    both(); keyboard.noQueue = true;
    guarded(send,1,MI_HANDOFF_KEYBOARD_INTERFACE,0,0);
    both(); fixture.writeError = kIOReturnNotPrivileged;
    guarded(send,1,MI_HANDOFF_PERMISSION,0,0);
    both(); fixture.writeError = kIOReturnUnsupported;
    guarded(send,1,MI_HANDOFF_KEYBOARD_WRITE,0,0);
    // An actual negative feature response outranks timeouts from attempts
    // on alternate addresses. Silence on all addresses permits return.
    both(); fixture.noFeature = true;
    guarded(send,1,MI_HANDOFF_KEYBOARD_REPLY,0,0);
    both(); fixture.rejectHost = true;
    guarded(send,1,MI_HANDOFF_KEYBOARD_REPLY,0,0);
    both(); fixture.noHost = true; fixture.mouseOnly = true;
    guarded(send,1,MI_HANDOFF_MOUSE_ONLY,1,1);
    both(); fixture.staleOnly = true; fixture.mouseOnly = true;
    guarded(send,1,MI_HANDOFF_MOUSE_ONLY,1,1);
    both(); fixture.writeError = kIOReturnNotAttached; fixture.mouseOnly = true;
    guarded(send,1,MI_HANDOFF_MOUSE_ONLY,1,1);
    both(); fixture.writeError = kIOReturnTimeout; fixture.mouseOnly = true;
    guarded(send,1,MI_HANDOFF_MOUSE_ONLY,1,1);
    both(); keyboard.openError = kIOReturnNoDevice; fixture.mouseOnly = true;
    guarded(send,1,MI_HANDOFF_MOUSE_ONLY,1,1);
    // Metadata reads never open a device or send a report.
    both();
    int opened = openedDevices;
    assert(mi_handoff_k380_presence() == 2);
    keyboard.virtualMouse = true;
    assert(mi_handoff_k380_presence() == 1);
    keyboard.virtualMouse = false;
    keyboard.vendor = 0x1234;
    assert(mi_handoff_k380_presence() == 1);
    attachedCount = 0;
    assert(mi_handoff_k380_presence() == 1);
    enumerationFailed = true;
    assert(mi_handoff_k380_presence() == 0);
    enumerationFailed = false;
    assert(!liveRefs && openedDevices == opened && !fixture.changes && !fixture.pairReads);
}

int main(void) {
    test_edges();
    test_confirmation();
    test_mouse_return();
    // A coalesced empty-slot response must still cause a live slot read,
    // without spending a full wireless timeout on a local USB register.
    both(); fixture.silentLastEntry = true;
    check(MI_HANDOFF_SEND, MI_HANDOFF_OK, 2);
    assert(fixture.otherChecks == 1 && tickNS > 0 && tickNS < 25000000ULL);
    for (int send=0; send<=1; ++send) {
        both(); fixture.mouseWakeNS = send ? 1100000000 : 700000000;
        check(send, MI_HANDOFF_OK, 2*send);
        assert(fixture.mouseQueries == 2 && tickNS == fixture.mouseWakeNS);
    }
    both(); fixture.mouseWakeNS = 2000000000;
    MIHandoffResult asleep = mi_handoff_route(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_SEND);
    assert(asleep.code == MI_HANDOFF_NO_MOUSE && fixture.mouseQueries == 2);
    assert(tickNS < fixture.mouseWakeNS && !fixture.changes && !liveRefs);
    // The six-slot fallback has just one extended wait for the whole receiver.
    both(); fixture.silentReceiver = true;
    MIHandoffResult silent = mi_handoff_route(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_SEND);
    assert(silent.code == MI_HANDOFF_NO_MOUSE && fixture.mouseQueries == 12);
    assert(tickNS < 4100000000ULL && !fixture.changes && !liveRefs);
    for (int folded=0; folded<=1; ++folded)
    for (int full=0; full<=1; ++full)
    for (int address=0; address<=255; address+=255)
    for (int length=7; length<=20; length+=13)
    for (int send=0; send<=1; ++send) {
        setup();
        unsigned payload = (unsigned)length - 1;
        reports(&keyboard, length == 7 ? 16 : 17, folded ? 8*payload : 8, payload);
        fixture.length = length;
        fixture.address = address;
        fixture.includeID = full;
        fixture.delayed = folded;
        check(send, MI_HANDOFF_OK, 2*send);
        assert(fixture.queries[length == 20][address == 255] == 2);
    }
    // Both sizes advertised but only the short report at address 255 works.
    IOReturn errors[] = {kIOReturnSuccess, kIOReturnTimeout, kIOReturnBadArgument,
                         kIOReturnUnsupported};
    for (unsigned i=0; i<sizeof errors/sizeof errors[0]; ++i) {
        both();
        fixture.length = 7;
        fixture.address = 255;
        fixture.longError = errors[i];
        check(MI_HANDOFF_SEND, MI_HANDOFF_OK, 2);
        assert(fixture.queries[1][0] == 1 && fixture.queries[0][0] == 1);
        assert(fixture.queries[0][1] == 2);
    }
    both(); attachedCount = 1; check(1, MI_HANDOFF_NO_KEYBOARD, 0);
    both(); keyboard.openError = kIOReturnNotPermitted; check(0, MI_HANDOFF_PERMISSION, 0);
    both(); keyboard.openError = kIOReturnNotPrivileged; check(1, MI_HANDOFF_PERMISSION, 0);
    both(); keyboard.openError = kIOReturnExclusiveAccess; check(1, MI_HANDOFF_KEYBOARD_BUSY, 0);
    both(); keyboard.noElements = true; check(1, MI_HANDOFF_KEYBOARD_INTERFACE, 0);
    both(); keyboard.noQueue = true; check(1, MI_HANDOFF_KEYBOARD_INTERFACE, 0);
    both(); keyboard.queue.rejectElements = true; check(1, MI_HANDOFF_KEYBOARD_INTERFACE, 0);
    setup(); reports(&keyboard,17,8,1); check(1, MI_HANDOFF_KEYBOARD_INTERFACE, 0);
    both(); fixture.writeError = kIOReturnNotPermitted; check(1, MI_HANDOFF_PERMISSION, 0);
    both(); fixture.writeError = kIOReturnUnsupported; check(1, MI_HANDOFF_KEYBOARD_WRITE, 0);
    both(); fixture.noHost = true; check(1, MI_HANDOFF_KEYBOARD_REPLY, 0);
    both(); fixture.staleOnly = true; check(1, MI_HANDOFF_KEYBOARD_REPLY, 0);
    both(); fixture.host = 3; check(1, MI_HANDOFF_WRONG_HOST, 0);
    both(); fixture.failedDevice = 1; fixture.switchError = kIOReturnTimeout;
    check(1, MI_HANDOFF_FAILED, 1);
    both(); fixture.failedDevice = 2; fixture.switchError = kIOReturnTimeout;
    check(1, MI_HANDOFF_PARTIAL, 2);
    both(); fixture.failedDevice = 1; fixture.switchError = kIOReturnNotPrivileged;
    check(1, MI_HANDOFF_PERMISSION, 1);
    both(); fixture.failedDevice = 2; fixture.switchError = kIOReturnNotPermitted;
    check(1, MI_HANDOFF_PARTIAL, 2);

    // An extra keyboard collection without vendor reports must neither
    // shadow the usable one nor turn a missing reply into a missing device.
    for (int first=0; first<=1; ++first)
    for (int denied=0; denied<=1; ++denied)
    for (int stale=0; stale<=1; ++stale) {
        both();
        FakeDevice sibling = {.vendor=0x046d, .product=0xb342,
                              .openError=denied ? kIOReturnNotPermitted : kIOReturnSuccess};
        attachedCount = 3;
        attached[1+first] = &sibling;
        attached[2-first] = &keyboard;
        fixture.staleOnly = stale;
        check(1, stale ? MI_HANDOFF_KEYBOARD_REPLY : MI_HANDOFF_OK, stale ? 0 : 2);
        assert(!sibling.opened && !sibling.scheduled);
    }
    // The receiver has already identified the mouse. A protected collection
    // with the same mouse PID must not change the keyboard's diagnosis.
    FakeDevice deniedMouse = {.vendor=0x046d, .product=0xb020, .openError=kIOReturnNotPermitted};
    both(); attached[1] = &deniedMouse;
    check(1, MI_HANDOFF_NO_KEYBOARD, 0);
    both(); attached[attachedCount++] = &deniedMouse; keyboard.openError = kIOReturnExclusiveAccess;
    check(1, MI_HANDOFF_KEYBOARD_BUSY, 0);
    both(); attached[attachedCount++] = &deniedMouse; keyboard.noQueue = true;
    check(1, MI_HANDOFF_KEYBOARD_INTERFACE, 0);
    both(); attached[attachedCount++] = &deniedMouse; fixture.writeError = kIOReturnNotPrivileged;
    check(1, MI_HANDOFF_PERMISSION, 0);
    FakeDevice deniedKeys = {.vendor=0x046d, .product=0xb342, .openError=kIOReturnNotPrivileged};
    both(); attached[attachedCount++] = &deniedKeys; fixture.writeError = kIOReturnUnsupported;
    check(1, MI_HANDOFF_KEYBOARD_WRITE, 0);
    both(); attached[attachedCount++] = &deniedKeys; fixture.writeError = kIOReturnNotPermitted;
    check(1, MI_HANDOFF_PERMISSION, 0);
    // A receiver dropping out after its mouse was verified must not be
    // confused with the open error on an unrelated keyboard collection.
    both(); attached[attachedCount++] = &deniedKeys; fixture.lastSlotError = kIOReturnNotAttached;
    MIHandoffResult lost = mi_handoff_route(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_SEND);
    assert(lost.code == MI_HANDOFF_FAILED && lost.mouse_host == 1 && lost.keyboard_host == 2);
    assert(!fixture.changes && !liveRefs && !receiver.opened && !keyboard.opened);
    both(); attached[0] = &keyboard; attached[1] = &deniedKeys;
    MIHandoffResult r = mi_handoff_route(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_SEND);
    assert(r.code == MI_HANDOFF_NO_MOUSE && !r.mouse_host && r.keyboard_host == 2);
    assert(!fixture.changes && !liveRefs && !keyboard.opened && !deniedKeys.opened);
    // An unselected model does not supersede an actual denial on the
    // selected mouse. No ChangeHost should be sent to the working keyboard.
    FakeDevice otherMouse = {.vendor=0x046d, .product=0xb023};
    both(); attached[0] = &deniedMouse; attached[attachedCount++] = &otherMouse;
    r = mi_handoff_route(1,2,2,1,MI_VERTICAL,MI_K380,MI_HANDOFF_SEND);
    assert(r.code == MI_HANDOFF_PERMISSION && !r.mouse_host && r.keyboard_host == 2);
    assert(!fixture.changes && !liveRefs && !keyboard.opened && !deniedMouse.opened);
    both(); keyboard.vendor = 0x1234; check(1, MI_HANDOFF_NO_KEYBOARD, 0);
    both(); keyboard.product = 0xffff; check(1, MI_HANDOFF_NO_KEYBOARD, 0);
    puts("Mac HID transport: Unifying + K380 probes, return path and failure handling passed.");
}
