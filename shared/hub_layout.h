#pragma once

#include <stdint.h>
#include "hub_icon_fit.h"

// Shared logical geometry for AppKit and Win32. Stable IDs, not display
// indexes, are saved. Each nibble is one module, first item in the low
// bits. Zero is a valid, intentionally empty workspace. Never renumber IDs.
enum {
    MI_HUB_SHELF = 1, MI_HUB_DISPLAY, MI_HUB_CLIPBOARD, MI_HUB_DEVICE,
    MI_HUB_CAPACITY, MI_HUB_VOICE, MI_HUB_LAST = MI_HUB_VOICE
};
#define MI_HUB_LEGACY_ORDER 0x321u
#define MI_HUB_DEFAULT_ORDER 0x6321u
// Compact toolbar design tokens, in logical points before per-display scale.
// Keep Win32 and AppKit in sync. See docs/design/OrbitHub.md.
#define MI_HUB_BAR_HEIGHT 68
#define MI_HUB_BAR_RADIUS 14
#define MI_HUB_KEY_HEIGHT 44
#define MI_HUB_KEY_RADIUS 10
#define MI_HUB_KEY_INSET 8
#define MI_HUB_KEY_GAP 0
#define MI_HUB_LAMP_INSET 6
#define MI_HUB_LAMP_WIDTH 12
#define MI_HUB_CLIP_SCALE 0.90
#define MI_HUB_CLIP_TINT 0.22
#define MI_HUB_LEAVE_MS 100
// Dock controls always use one pitch, regardless of module or monitor.
// A shelf page keeps three positions; an input group sizes to its ports.
#define MI_HUB_PITCH 48
#define MI_HUB_VOICE_WIDTH (MI_HUB_PITCH + 2 * MI_HUB_KEY_INSET)
#define MI_HUB_UNIT 160
#if MI_HUB_UNIT != (3 * MI_HUB_PITCH + 2 * MI_HUB_KEY_INSET)
#error "Keep three dock positions in a shelf segment"
#endif
// The final group supplies 8 of the 12 points on the right. Orbit's ink
// spans 28 points in its 52-point cell. Screen anchoring is separate.
#define MI_HUB_MARGIN 12
#define MI_HUB_MARK_SIZE 32.5
#define MI_HUB_LEADING 52
#define MI_HUB_TRAILING 4
#if MI_HUB_BAR_HEIGHT != MI_HUB_KEY_HEIGHT + 2 * MI_HUB_MARGIN || \
    MI_HUB_LEADING != 28 + 2 * MI_HUB_MARGIN || MI_HUB_TRAILING + MI_HUB_KEY_INSET != MI_HUB_MARGIN
#error "Keep equal margins around the Orbit mark and button groups"
#endif
#define MI_HUB_FIXED_WIDTH (MI_HUB_LEADING + MI_HUB_TRAILING)
#define MI_HUB_MIN_UNITS 3
#define MI_HUB_MAX_UNITS 6

#if defined(__cplusplus)
static_assert(MI_HUB_LAST <= 8, "Migrate saved layout before adding a ninth module");
#else
_Static_assert(MI_HUB_LAST <= 8, "Migrate saved layout before adding a ninth module");
#endif

typedef struct {
    uint32_t order;
    int shelfUnits, count, units, visible, inputs;
    double width, maxScroll, contentWidth, displayWidth;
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
// Apply this only when loading local settings. Removing the voice button
// deliberately recreates the old default, so persist the migration marker.
static inline uint32_t mi_hub_upgrade_order(uint32_t order, int migrated) {
    order=mi_hub_clean(order);
    return !migrated && order==MI_HUB_LEGACY_ORDER ? MI_HUB_DEFAULT_ORDER : order;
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

static inline int mi_hub_input_slots(int count) {
    return count<=0 ? 3 : (count>4 ? 4 : count);
}
static inline double mi_hub_width(MIHubLayout l, int index) {
    int id=mi_hub_id(l.order,index);
    if (id==MI_HUB_DISPLAY) return l.displayWidth;
    if (id==MI_HUB_VOICE) return MI_HUB_VOICE_WIDTH;
    return MI_HUB_UNIT * (id==MI_HUB_SHELF ? l.shelfUnits : 1);
}
// Calculate the prefix in physical layout points. Only the shelf has
// internal scroll stops. Extra empty slots preserve the existing add controls.
static inline double mi_hub_prefix(MIHubLayout l,int cells) {
    double width=0;
    for(int i=0;i<l.count && cells>0;++i) {
        int span=mi_hub_id(l.order,i)==MI_HUB_SHELF ? l.shelfUnits : 1;
        if(cells<span)break;
        width+=mi_hub_width(l,i);
        cells-=span;
    }
    return width+cells*MI_HUB_UNIT;
}
static inline double mi_hub_display_width(int inputs) {
    return mi_hub_input_slots(inputs)*MI_HUB_PITCH + 2*MI_HUB_KEY_INSET;
}
static inline MIHubLayout mi_hub_layout_sized(uint32_t order,int shelfUnits,double available,int inputs,double displayWidth) {
    MIHubLayout l={0};
    l.order=mi_hub_clean(order);
    l.shelfUnits=shelfUnits>=1 && shelfUnits<=3 ? shelfUnits : 2;
    l.inputs=inputs;
    l.displayWidth=displayWidth;
    l.count=mi_hub_count(l.order);
    const int hasShelf=mi_hub_index(l.order,MI_HUB_SHELF)>=0;
    l.units=l.count+(hasShelf ? l.shelfUnits-1 : 0);
    l.visible=MI_HUB_MIN_UNITS;
    double view=mi_hub_prefix(l,l.visible);
    if(hasShelf && view<l.shelfUnits*MI_HUB_UNIT)
        view=l.shelfUnits*MI_HUB_UNIT;
    // Two single-key groups can make even four cells narrower than a
    // large shelf. Keep the shelf accessible while honouring the growth cap.
    while(l.visible<MI_HUB_MAX_UNITS && l.visible<l.units &&
          MI_HUB_FIXED_WIDTH+view<=available*.72) {
        double next=mi_hub_prefix(l,l.visible+1);
        if(MI_HUB_FIXED_WIDTH+next>available*.72)break;
        if(next>view)view=next;
        ++l.visible;
    }
    l.width=MI_HUB_FIXED_WIDTH+view;
    l.contentWidth=mi_hub_prefix(l,l.units);
    l.maxScroll=l.contentWidth>view ? l.contentWidth-view : 0;
    return l;
}
static inline MIHubLayout mi_hub_layout_for_inputs(uint32_t order,int shelfUnits,double available,int inputs) {
    return mi_hub_layout_sized(order,shelfUnits,available,inputs,mi_hub_display_width(inputs));
}
static inline MIHubLayout mi_hub_layout(uint32_t order,int shelfUnits,double available) {
    return mi_hub_layout_for_inputs(order,shelfUnits,available,4);
}
static inline double mi_hub_clamp(MIHubLayout l, double scroll) {
    if (!(scroll > 0)) return 0;
    return scroll > l.maxScroll ? l.maxScroll : scroll;
}
static inline double mi_hub_x(MIHubLayout l,int index,double scroll) {
    int shelf=mi_hub_index(l.order,MI_HUB_SHELF);
    int before=shelf>=0 && shelf<index ? l.shelfUnits-1 : 0;
    return MI_HUB_LEADING+mi_hub_prefix(l,index+before)-mi_hub_clamp(l,scroll);
}
static inline double mi_hub_snap(MIHubLayout l,double scroll) {
    scroll=mi_hub_clamp(l,scroll);
    double previous=0;
    for(int i=1;i<=l.units;++i) {
        double next=mi_hub_clamp(l,mi_hub_prefix(l,i));
        if(scroll<=next)return scroll-previous<next-scroll ? previous : next;
        previous=next;
    }
    return l.maxScroll;
}
static inline double mi_hub_reveal(MIHubLayout l, int index, double scroll) {
    scroll = mi_hub_clamp(l, scroll);
    if (index < 0 || index >= l.count) return scroll;
    double left = mi_hub_x(l, index, 0) - MI_HUB_LEADING;
    double right = left + mi_hub_width(l, index);
    if (left < scroll) return left;
    double view=l.width-MI_HUB_FIXED_WIDTH;
    if (right>scroll+view) return mi_hub_clamp(l,right-view);
    return scroll;
}
