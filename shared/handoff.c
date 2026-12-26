#include "handoff.h"
#include <string.h>

// Logitech HID++ 2.0 Root.GetFeature -> ChangeHost (0x1814).
// The receiver slot in byte 1 is unrelated to the host channel in byte 4.
// Never infer a device's feature index from a previous connection.
static int direct(int n) { return n==0 || n==255; }

int mi_handoff_matches(const unsigned char *q,const unsigned char *r,int n) {
    if(!q || !r || !((n==7 && r[0]==0x10) || (n==20 && r[0]==0x11)))return 0;
    if(r[1]!=q[1] && !(direct(r[1]) && direct(q[1])))return 0;
    if(r[2]==0xff || r[2]==0x8f)return r[3]==q[2] && r[4]==q[3];
    return r[2]==q[2] && r[3]==q[3];
}

static int request(MIHandoff *s, MIHandoffRoute r, int feature,int fn,int a,int b,
                   unsigned char *reply) {
    // Non-zero software ID separates responses from unsolicited events.
    unsigned char q[20]={0};
    q[0]=r.length==20?0x11:0x10;
    q[1]=(unsigned char)r.slot;
    q[2]=(unsigned char)feature;
    q[3]=(unsigned char)((fn<<4) | (8+(s->request++ % 8)));
    q[4]=(unsigned char)a;
    q[5]=(unsigned char)b;
    if(reply)memset(reply,0,20);
    if(!r.io(r.ctx,q,r.length,reply,reply!=NULL)) {
        // A sleeping receiver device can miss its very first query. Retry
        // that read once with a new ID, never a channel change or a NAK.
        if(!reply || feature || fn || a!=0x18 || b!=0x14 || direct(r.slot))return 0;
        q[3]=(unsigned char)(8+(s->request++ % 8));
        if(!r.io(r.ctx,q,r.length,reply,1))return 0;
    }
    return !reply || (reply[2]!=0xff && reply[2]!=0x8f &&
                       mi_handoff_matches(q,reply,reply[0]==0x11?20:7));
}
static int lookup(MIHandoff *s,MIHandoffRoute r,int code) {
    unsigned char reply[20];
    if(!request(s,r,0,0,code>>8,code&255,reply))return 0;
    return reply[4] < 0x80 ? reply[4] : 0;
}

static int receiver_model(MIHandoff *s,MIHandoffRoute r) {
    // Read only the device's public model name. Never use the name of the
    // receiver or the first occupied slot as a proxy for a selected mouse.
    int name=lookup(s,r,0x0005);
    unsigned char b[20];
    if(!name || !request(s,r,name,0,0,0,b))return 0;
    char text[81]={0};
    int length=b[4];
    if(!length || length>80)return 0;
    for(int at=0;at<length;) {
        if(!request(s,r,name,1,at,0,b))return 0;
        int n=b[0]==0x11 ? 16 : 3;
        if(n>length-at)n=length-at;
        for(int j=0;j<n;j++){
            unsigned char c=b[4+j];
            if(c==0)return 0;
            text[at++]=(char)(c>='A' && c<='Z'?c+32:c);
        }
    }
    while(length && text[length-1]==' ')text[--length]=0;
    if(!strcmp(text,"wireless mouse mx vertical") || !strcmp(text,"mx vertical") ||
       !strcmp(text,"mx vertical advanced ergonomic mouse"))return MI_VERTICAL;
    if(!strcmp(text,"wireless mouse mx master 3") || !strcmp(text,"mx master 3"))return MI_MASTER3;
    if(!strcmp(text,"bluetooth multi-device keyboard k380") || !strcmp(text,"keyboard k380"))return MI_K380;
    return 0;
}

int mi_handoff_accepts(MIHandoff *s,int hint) {
    if(!hint || hint==MI_K380 || hint==s->mouse)return 1;
    if(hint==MI_MASTER3 || hint==MI_VERTICAL)s->other_mouse=hint;
    return 0;
}

int mi_handoff_offer(MIHandoff *s,void *ctx,MIHandoffIO io,int slot,int length,int hint) {
    if(!io || (!direct(slot) && (slot<1 || slot>6)) || (length!=7 && length!=20))return 0;
    if(!mi_handoff_accepts(s,hint))return 0;
    MIHandoffRoute r={ctx,io,slot,length,0,0};
    r.feature=lookup(s,r,0x1814);
    if(!r.feature)return 0;
    int model=hint ? hint : receiver_model(s,r);
    if(!model || !mi_handoff_accepts(s,model))return 0;
    int i=model==MI_K380,bit=1<<i;
    if(s->found&bit) {s->error=MI_HANDOFF_DUPLICATE;return 1;}
    unsigned char reply[20];
    if(!request(s,r,r.feature,0,0,0,reply))return 0;
    if(reply[4]<2 || reply[4]>3 || reply[5]>=reply[4])
        s->error=MI_HANDOFF_UNSUPPORTED;
    else r.host=reply[5]+1;
    s->devices[i]=r;
    s->found|=bit;
    return 1;
}

void mi_handoff_finish(MIHandoff *s) {
    if(s->error){s->result=s->error;return;}
    if(s->found!=3){
        if(s->found==2 && s->other_mouse){s->result=MI_HANDOFF_OTHER_MOUSE;return;}
        s->result=s->permission?MI_HANDOFF_PERMISSION:(3 ^ s->found);
        return;
    }
    for(int i=0;i<2;i++) {
        if(s->devices[i].host!=s->local[i]){s->result=MI_HANDOFF_WRONG_HOST;return;}
    }
    s->result=MI_HANDOFF_OK;
    if(s->send!=MI_HANDOFF_SEND)return;
    // Both preflights must pass. ChangeHost has no reliable reply after
    // a radio disconnect. Do not replay or silently try a different slot.
    // Keyboard first, so the local mouse remains available on failure.
    for(int i=1;i>=0;i--) {
        MIHandoffRoute r=s->devices[i];
        int target=3-r.host; // The other paired channel, independently for each device.
        if(!request(s,r,r.feature,1,target-1,0,NULL)){
            s->result=i?MI_HANDOFF_FAILED:MI_HANDOFF_PARTIAL;
            return;
        }
    }
}

MIHandoffResult mi_handoff_run(int mouse_local,int keyboard_local,int mouse,int send) {
    MIHandoffResult result={MI_HANDOFF_UNSUPPORTED,0,0};
    if((mouse!=MI_VERTICAL && mouse!=MI_MASTER3) ||
       (mouse_local!=1 && mouse_local!=2) || (keyboard_local!=1 && keyboard_local!=2) ||
       (send!=MI_HANDOFF_PROBE && send!=MI_HANDOFF_SEND))return result;
    MIHandoff s={0};
    s.local[0]=mouse_local;s.local[1]=keyboard_local;
    s.mouse=mouse;s.send=send;s.result=MI_HANDOFF_FAILED;
    mi_handoff_scan(&s);
    result.code=s.result;
    result.mouse_host=s.devices[0].host;
    result.keyboard_host=s.devices[1].host;
    return result;
}
