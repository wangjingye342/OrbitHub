// Simulated HID++ vendor reports only. Never enumerate or write to hardware.
#include "../shared/handoff.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    int present,slot,length,channel,hosts,feature,failure;
    const char *name;
} Fake;
static Fake mouse,keyboard;
static int count,attempts[2],expected[2],duplicate,denied,unknown,sleeping;

static int exchange(void *ctx,const unsigned char *q,int n,unsigned char *r,int read) {
    Fake *f=(Fake *)ctx;
    assert(f->present && q[1]==f->slot && n==f->length && q[0]==(n==7?16:17));
    assert(q[3]&15);
    int fn=q[3]>>4;
    if(!read) {
        int target=expected[f==&keyboard];
        assert(target && !r && count<2);
        assert(fn==1 && q[2]==f->feature && q[4]+1==target);
        for(int i=5;i<n;i++)assert(q[i]==0);
        attempts[count++]=(f==&keyboard)?2:1;
        return !f->failure;
    }
    memcpy(r,q,4);
    if(!q[2]){
        assert(fn==0);
        int feature=(q[4]<<8)|q[5];
        assert(feature==0x1814 || feature==5);
        if(sleeping && ctx==&mouse){sleeping=0;return 0;}
        r[4]=(unsigned char)(feature==5?3:f->feature);
    } else if(q[2]==3) {
        int size=(int)strlen(f->name);
        if(!fn)r[4]=(unsigned char)size;
        else {
            assert(fn==1 && q[4]<size);
            int chunk=size-q[4];if(chunk>n-4)chunk=n-4;
            memcpy(r+4,f->name+q[4],chunk);
        }
    } else {
        assert(q[2]==f->feature && !fn);
        r[4]=(unsigned char)f->hosts;
        r[5]=(unsigned char)(f->channel-1);
    }
    return 1;
}
void mi_handoff_scan(MIHandoff *s) {
    assert(!count);
    s->permission=denied;
    if(mouse.present){
        mi_handoff_offer(s,&mouse,exchange,mouse.slot,mouse.length,unknown?0:s->mouse);
        if(duplicate)mi_handoff_offer(s,&mouse,exchange,mouse.slot,mouse.length,0);
    }
    if(keyboard.present)mi_handoff_offer(s,&keyboard,exchange,keyboard.slot,keyboard.length,MI_K380);
    mi_handoff_finish(s);
}
static void check(int m,int k,int model,int send,int code,int writes) {
    count=0;
    expected[0]=send?3-m:0;
    expected[1]=send?3-k:0;
    MIHandoffResult result=mi_handoff_run(m,k,model,send);
    assert(result.code==code);
    if(code==MI_HANDOFF_OK || code==MI_HANDOFF_WRONG_HOST || code==MI_HANDOFF_PARTIAL) {
        assert(result.mouse_host==mouse.channel && result.keyboard_host==keyboard.channel);
    }
    if(code==MI_HANDOFF_NO_MOUSE || code==MI_HANDOFF_OTHER_MOUSE)assert(!result.mouse_host);
    if(code==MI_HANDOFF_NO_KEYBOARD)assert(!result.keyboard_host);
    assert(count==writes);
    if(writes>=1)assert(attempts[0]==2);
    if(writes==2)assert(attempts[1]==1);
}
int main(void) {
    // A direct Bluetooth product ID should give the same useful mismatch
    // as a receiver name, without opening or sending I/O to the wrong mouse.
    for(int m=MI_VERTICAL;m<=MI_MASTER3;m+=2){
        MIHandoff scan={0};
        scan.mouse=m;
        assert(mi_handoff_accepts(&scan,0) && mi_handoff_accepts(&scan,m));
        assert(mi_handoff_accepts(&scan,MI_K380));
        assert(!mi_handoff_accepts(&scan,55) && !scan.other_mouse);
        int other=m==MI_VERTICAL?MI_MASTER3:MI_VERTICAL;
        assert(!mi_handoff_accepts(&scan,other) && scan.other_mouse==other);
        scan.found=2;
        mi_handoff_finish(&scan);
        assert(scan.result==MI_HANDOFF_OTHER_MOUSE);
    }
    unsigned char q[]={17,255,0,12,24,20,0},r[]={16,0,0,12,7,0,1};
    assert(mi_handoff_matches(q,r,7));
    assert(!mi_handoff_matches(q,r,6));
    r[1]=2;assert(!mi_handoff_matches(q,r,7));
    r[1]=255;r[3]=13;assert(!mi_handoff_matches(q,r,7));
    r[2]=0x8f;r[3]=0;r[4]=12;assert(mi_handoff_matches(q,r,7));
    for(int n=7;n<=20;n+=13)for(int m=1;m<=2;m++)for(int k=1;k<=2;k++) {
        // USB receiver slot 4 and direct Bluetooth hosts are independent
        // of the device's paired Easy-Switch channel.
        mouse=(Fake){1,4,n,m,3,10,0,"Wireless Mouse MX Vertical"};
        keyboard=(Fake){1,0,20,k,3,7,0,"Keyboard K380"};
        unknown=1;
        check(m,k,MI_VERTICAL,0,0,0);
        check(m,k,MI_VERTICAL,1,0,2);
        check(m,k,MI_VERTICAL,2,9,0);
        check(3,k,MI_VERTICAL,1,9,0);
        check(m,0,MI_VERTICAL,1,9,0);
        check(m,3,MI_VERTICAL,1,9,0);
        check(m,k,MI_K380,1,9,0);
        check(m,k,MI_MASTER3,1,10,0);
        sleeping=1;check(m,k,MI_VERTICAL,0,0,0);
        duplicate=1;check(m,k,MI_VERTICAL,1,5,0);duplicate=0;
        check(3-m,k,MI_VERTICAL,0,4,0);
        check(3-m,k,MI_VERTICAL,1,4,0);
        check(m,3-k,MI_VERTICAL,1,4,0);
        keyboard.channel=3;check(m,k,MI_VERTICAL,1,4,0);keyboard.channel=k;
        mouse.hosts=1;check(m,k,MI_VERTICAL,1,9,0);mouse.hosts=3;
        keyboard.present=0;check(m,k,MI_VERTICAL,1,2,0);
        mouse.present=0;check(m,k,MI_VERTICAL,1,3,0);
        denied=1;check(m,k,MI_VERTICAL,1,8,0);denied=0;
        keyboard.present=1;mouse.present=1;
        keyboard.failure=1;check(m,k,MI_VERTICAL,1,6,1);keyboard.failure=0;
        mouse.failure=1;check(m,k,MI_VERTICAL,1,7,2);mouse.failure=0;
        mouse.name="Wireless Mouse MX Master 3";check(m,k,MI_MASTER3,1,0,2);
        mouse.name="Wireless Mouse MX Master 3S";check(m,k,MI_MASTER3,1,1,0);
        unknown=0;mouse.slot=255;check(m,k,MI_VERTICAL,1,0,2);
        keyboard.feature=0;check(m,k,MI_VERTICAL,1,2,0);
    }
    puts("Handoff: independent mouse and keyboard channels, probes, transports, routing and failures passed.");
}
