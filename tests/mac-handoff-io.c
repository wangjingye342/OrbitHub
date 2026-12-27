// Exercise the actual Mac transport and shared routing without linking IOKit.
// cc -std=c11 -Wall -Wextra -Werror tests/mac-handoff-io.c shared/handoff.c
#define MI_HANDOFF_TEST_IOKIT 1
#include "../macos/handoff_hid.c"

static FakeDevice keyboard, receiver;
static struct {
    int length, address, host;
    IOReturn longError, writeError, switchError;
    bool staleOnly, noHost, includeID, delayed;
    int queries[2][2], pairReads, changes, failedDevice;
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
    receiver = (FakeDevice){.vendor=0x046d, .product=0xc52b};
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
    if (d == &receiver && q[2] == 0x83) {
        assert(n == 7 && q[1] == 255 && q[3] == 0xb5);
        assert(q[4] == 0x20 + fixture.pairReads && fixture.pairReads < 6);
        ++fixture.pairReads;
        if (q[4] == 0x23) {
            reply[0] = 17;
            reply[4] = q[4];
            reply[7] = 0x40;
            reply[8] = 0x7b;
            reply[11] = 2;
            enqueue(d, reply, false);
        } else {
            uint8_t empty[] = {16,255,0x8f,0x83,0xb5,3,0};
            enqueue(d, empty, false);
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
        assert(fixture.changes == (keys ? 0 : 1) && q[4] == (keys ? 0 : 1));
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
        reply[4] = (uint8_t)feature;
    } else {
        assert(q[2] == feature);
        if (keys && fixture.noHost) return kIOReturnSuccess;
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

int main(void) {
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

    // An extra keyboard collection without vendor reports must neither
    // shadow the usable one nor turn a missing reply into a missing device.
    for (int first=0; first<=1; ++first)
    for (int stale=0; stale<=1; ++stale) {
        both();
        FakeDevice sibling = {.vendor=0x046d, .product=0xb342};
        attachedCount = 3;
        attached[1+first] = &sibling;
        attached[2-first] = &keyboard;
        fixture.staleOnly = stale;
        check(1, stale ? MI_HANDOFF_KEYBOARD_REPLY : MI_HANDOFF_OK, stale ? 0 : 2);
        assert(!sibling.opened && !sibling.scheduled);
    }
    both(); keyboard.vendor = 0x1234; check(1, MI_HANDOFF_NO_KEYBOARD, 0);
    both(); keyboard.product = 0xffff; check(1, MI_HANDOFF_NO_KEYBOARD, 0);
    puts("Mac HID transport: Unifying + K380 probes, return path and failure handling passed.");
}
