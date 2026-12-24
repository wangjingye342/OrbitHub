#pragma once

#include <stdint.h>

// Shared logical geometry for AppKit and Win32. Stable IDs, not display
// indexes, are saved. Each nibble is one module, first item in the low
// bits. Zero is a valid, intentionally empty workspace. Never renumber IDs.
enum {
    MI_HUB_SHELF = 1, MI_HUB_DISPLAY, MI_HUB_CLIPBOARD, MI_HUB_DEVICE,
    MI_HUB_CAPACITY, MI_HUB_LAST = MI_HUB_CAPACITY
};
#define MI_HUB_DEFAULT_ORDER 0x321u
#define MI_HUB_UNIT 172
#define MI_HUB_MARGIN 26
#define MI_HUB_MIN_UNITS 3
#define MI_HUB_MAX_UNITS 6

#if defined(__cplusplus)
static_assert(MI_HUB_LAST <= 8, "Migrate saved layout before adding a ninth module");
#else
_Static_assert(MI_HUB_LAST <= 8, "Migrate saved layout before adding a ninth module");
#endif

typedef struct {
    uint32_t order;
    int shelfUnits, count, units, visible;
    double width, maxScroll;
} MIHubLayout;

static inline int mi_hub_id(uint32_t order, int index) {
    return (index < 0 || index >= 8) ? 0 : (int)((order >> (4 * index)) & 15u);
}
static inline uint32_t mi_hub_clean(uint32_t order) {
    unsigned seen = 0;
    for (uint32_t rest = order; rest; rest >>= 4) {
        unsigned id = rest & 15u;
        if (!id || id > MI_HUB_LAST || (seen & (1u << id))) return MI_HUB_DEFAULT_ORDER;
        seen |= 1u << id;
    }
    return order;
}
static inline int mi_hub_count(uint32_t order) {
    int count = 0;
    for (; order; order >>= 4) ++count;
    return count;
}
static inline int mi_hub_index(uint32_t order, int id) {
    if (id < 1 || id > MI_HUB_LAST) return -1;
    for (int i = 0; order; ++i, order >>= 4)
        if ((int)(order & 15u) == id) return i;
    return -1;
}
static inline uint32_t mi_hub_toggle(uint32_t order, int id) {
    order = mi_hub_clean(order);
    if (id < 1 || id > MI_HUB_LAST) return order;
    uint32_t result = 0;
    int out = 0, count = mi_hub_count(order);
    for (int i = 0; i < count; ++i) {
        int current = mi_hub_id(order, i);
        if (current != id) result |= (uint32_t)current << (4 * out++);
    }
    if (out == count && out < 8) result |= (uint32_t)id << (4 * out);
    return result;
}
static inline uint32_t mi_hub_move(uint32_t order, int id, int delta) {
    order = mi_hub_clean(order);
    int i = mi_hub_index(order, id);
    if (i < 0 || delta <= -8 || delta >= 8) return order;
    const int target = i + delta;
    if (target < 0 || target >= mi_hub_count(order)) return order;
    int step = delta > 0 ? 1 : -1;
    while (i != target) {
        int j = i + step;
        uint32_t swap = (uint32_t)(id ^ mi_hub_id(order, j));
        order ^= (swap << (4 * i)) | (swap << (4 * j));
        i = j;
    }
    return order;
}

// The viewport grows by whole units up to 72% of the available logical
// width. A very small desktop scales the minimum footprint as a whole.
// Unused cells are add targets, and never count as saved modules.
static inline MIHubLayout mi_hub_layout(uint32_t order, int shelfUnits, double available) {
    MIHubLayout l;
    l.order = mi_hub_clean(order);
    l.shelfUnits = (shelfUnits >= 1 && shelfUnits <= 3) ? shelfUnits : 2;
    l.count = mi_hub_count(l.order);
    l.units = l.count + (mi_hub_index(l.order, MI_HUB_SHELF) >= 0 ? l.shelfUnits - 1 : 0);
    l.visible = MI_HUB_MIN_UNITS;
    while (l.visible < MI_HUB_MAX_UNITS && l.visible < l.units &&
           2 * MI_HUB_MARGIN + (l.visible + 1) * MI_HUB_UNIT <= available * 0.72)
        ++l.visible;
    l.width = 2 * MI_HUB_MARGIN + l.visible * MI_HUB_UNIT;
    l.maxScroll = l.units > l.visible ? (l.units - l.visible) * MI_HUB_UNIT : 0;
    return l;
}
static inline double mi_hub_clamp(MIHubLayout l, double scroll) {
    if (!(scroll > 0)) return 0;
    return scroll > l.maxScroll ? l.maxScroll : scroll;
}
static inline double mi_hub_width(MIHubLayout l, int index) {
    return MI_HUB_UNIT * (mi_hub_id(l.order, index) == MI_HUB_SHELF ? l.shelfUnits : 1);
}
static inline double mi_hub_x(MIHubLayout l, int index, double scroll) {
    int shelf = mi_hub_index(l.order, MI_HUB_SHELF);
    int before = shelf >= 0 && shelf < index ? l.shelfUnits - 1 : 0;
    return MI_HUB_MARGIN + ((double)index + before) * MI_HUB_UNIT - mi_hub_clamp(l, scroll);
}
static inline double mi_hub_reveal(MIHubLayout l, int index, double scroll) {
    scroll = mi_hub_clamp(l, scroll);
    if (index < 0 || index >= l.count) return scroll;
    double left = mi_hub_x(l, index, 0) - MI_HUB_MARGIN;
    double right = left + mi_hub_width(l, index);
    if (left < scroll) return left;
    if (right > scroll + l.visible * MI_HUB_UNIT) return right - l.visible * MI_HUB_UNIT;
    return scroll;
}
