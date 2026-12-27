// Pure, deterministic C tests of the geometry imported by both native UIs.
#include "../shared/hub_layout.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static int layouts;
static void checkOrder(uint32_t order) {
    assert(mi_hub_clean(order)==order);
    assert(mi_hub_upgrade_order(order,1)==order);
    assert(mi_hub_upgrade_order(order,0)==(order==0x321 ? 0x6321 : order));
    ++layouts;
    const int n=mi_hub_count(order);
    for (int i=0; i<n; ++i) {
        const int id=mi_hub_id(order,i);
        assert(mi_hub_index(order,id)==i);
        uint32_t shorter=mi_hub_toggle(order,id);
        assert(mi_hub_index(shorter,id)==-1 && mi_hub_count(shorter)==n-1);
        assert(mi_hub_move(mi_hub_toggle(shorter,id),id,i-(n-1))==order);
        for (int j=0; j<n; ++j) {
            uint32_t moved=mi_hub_move(order,id,j-i);
            assert(mi_hub_id(moved,j)==id && mi_hub_move(moved,id,i-j)==order);
        }
        assert(mi_hub_move(order,id,INT_MAX)==order);
        assert(mi_hub_move(order,id,INT_MIN)==order);
    }
    for (int shelf=1;shelf<=3;++shelf) {
        const int desktop[]={480,700,768,1024,1080,1280,1366,1440,1512,1920,2560,5120};
        for(int inputs=0;inputs<=8;inputs++)for (unsigned w=0;w<sizeof desktop/sizeof desktop[0];++w) {
            MIHubLayout l=mi_hub_layout_for_inputs(order,shelf,desktop[w],inputs);
            int cells=n+(mi_hub_index(order,MI_HUB_SHELF)<0?0:shelf-1);
            assert(l.count==n && l.units==cells && l.shelfUnits==shelf);
            assert(l.visible>=3 && l.visible<=6);
            assert(l.width>=MI_HUB_FIXED_WIDTH+160+2*64);
            if (l.visible>3) assert(l.width<=desktop[w]*.72);
            if (cells>l.visible && l.visible<6 && l.width<=desktop[w]*.72)
                assert(MI_HUB_FIXED_WIDTH+mi_hub_prefix(l,l.visible+1)>desktop[w]*.72);
            int ports=inputs==0?3:inputs>4?4:inputs;
            assert(l.contentWidth==cells*160+(mi_hub_index(order,MI_HUB_DISPLAY)<0?0:(ports-3)*48)
                                  -(mi_hub_index(order,MI_HUB_VOICE)<0?0:96));
            double view=l.width-MI_HUB_FIXED_WIDTH;
            assert(l.maxScroll==(l.contentWidth>view?l.contentWidth-view:0));
            for(int i=0;i<=10;i++) {
                double snap=mi_hub_snap(l,l.maxScroll*i/10.);
                assert(snap>=0 && snap<=l.maxScroll && mi_hub_snap(l,snap)==snap);
            }
            assert(mi_hub_snap(l,l.maxScroll)==l.maxScroll);
            assert(mi_hub_clamp(l,-123)==0 && mi_hub_clamp(l,5000)==l.maxScroll);
            double x=MI_HUB_LEADING;
            int cell=0;
            for (int i=0;i<n;++i) {
                assert(mi_hub_x(l,i,0)==x);
                assert(mi_hub_prefix(l,cell)==x-MI_HUB_LEADING);
                const int id=mi_hub_id(order,i);
                if(id==MI_HUB_DISPLAY)assert(mi_hub_width(l,i)==16+48*ports);
                if(id==MI_HUB_CLIPBOARD)assert(mi_hub_width(l,i)==16+48*3);
                if(id==MI_HUB_VOICE)assert(mi_hub_width(l,i)==16+48);
                if(id==MI_HUB_SHELF)for(int j=1;j<shelf;++j)
                    assert(mi_hub_prefix(l,cell+j)==x-MI_HUB_LEADING+160*j);
                cell+=id==MI_HUB_SHELF?shelf:1;
                x+=mi_hub_width(l,i);
                for (int j=0;j<=4;++j) {
                    double reveal=mi_hub_reveal(l,i,l.maxScroll*j/4);
                    assert(reveal>=0 && reveal<=l.maxScroll);
                    double start=mi_hub_x(l,i,reveal);
                    assert(start>=MI_HUB_LEADING && start+mi_hub_width(l,i)<=l.width-MI_HUB_TRAILING);
                    assert(mi_hub_reveal(l,i,reveal)==reveal);
                }
            }
            assert(x==MI_HUB_LEADING+l.contentWidth);
            assert(mi_hub_x(l,n,0)==x);
            if(cells>=MI_HUB_MIN_UNITS) {
                assert(x-l.maxScroll+MI_HUB_TRAILING==l.width);
                assert(l.width-(x-l.maxScroll-MI_HUB_KEY_INSET)==MI_HUB_MARGIN);
            }
        }
    }
    // Enumerate every possible visible subset in every order.
    for (int id=1;id<=MI_HUB_LAST;++id)
        if(mi_hub_index(order,id)<0)checkOrder(mi_hub_toggle(order,id));
}
int main(void) {
    assert(mi_hub_clean(0)==0);
    assert(MI_HUB_VOICE==6 && MI_HUB_LEGACY_ORDER==0x321 && MI_HUB_DEFAULT_ORDER==0x6321);
    assert(mi_hub_clean(0x401)==0x6321 && mi_hub_clean(0x112)==0x6321);
    assert(mi_hub_clean(UINT32_MAX)==0x6321 && mi_hub_upgrade_order(0x661,0)==0x6321);
    assert(mi_hub_toggle(MI_HUB_DEFAULT_ORDER,MI_HUB_VOICE)==0x321);
    assert(mi_hub_layout(UINT32_MAX,999,1920).shelfUnits==2);
    assert(MI_HUB_MARGIN==12 && MI_HUB_BAR_HEIGHT==68 && MI_HUB_PITCH==48);
    assert(mi_hub_layout(MI_HUB_DEFAULT_ORDER,2,1920).width==808);
    assert(mi_hub_layout_for_inputs(MI_HUB_DEFAULT_ORDER,2,1920,3).width==760);
    assert(mi_hub_layout(MI_HUB_LEGACY_ORDER,2,1920).width==744);
    assert(mi_hub_layout_for_inputs(MI_HUB_LEGACY_ORDER,2,1920,3).width==696);
    // One complete key extends beyond the 72% cap on this screen.
    MIHubLayout narrow=mi_hub_layout(MI_HUB_DEFAULT_ORDER,2,1080);
    assert(narrow.width==744 && narrow.maxScroll==64);
    assert(mi_hub_reveal(narrow,3,0)==64 && mi_hub_snap(narrow,33)==64);
    assert(mi_hub_x(narrow,3,64)+MI_HUB_KEY_INSET+MI_HUB_PITCH==narrow.width-12);
    // The voice slot keeps its width throughout a display transition, even
    // when moved before the display or immediately before a large shelf.
    for(int i=0;i<=48;++i) {
        double animated=160+i;
        MIHubLayout before=mi_hub_layout_sized(0x3216,3,1920,4,animated);
        MIHubLayout after=mi_hub_layout_sized(0x3162,3,1920,4,animated);
        assert(before.width==after.width && before.width==56+64+480+animated+160);
        assert(mi_hub_x(before,2,0)==52+64+480 && mi_hub_x(before,3,0)==52+64+480+animated);
        assert(mi_hub_x(after,1,0)==52+animated && mi_hub_x(after,2,0)==52+animated+64);
    }
    assert(mi_hub_layout(0x54321,3,1920).maxScroll==160);
    checkOrder(0);
    assert(layouts==1957);
    printf("Shared hub layout: %d orders, 3 shelf sizes, 0-8 ports, 12 desktop widths, migration, reorder, visibility and scroll bounds passed.\n",layouts);
}
