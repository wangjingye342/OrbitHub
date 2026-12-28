#include "handoff.h"
#include <string.h>

// Logitech HID++ 2.0 Root.GetFeature -> ChangeHost (0x1814).
// The receiver slot in byte 1 is unrelated to the host channel in byte 4.
// Never infer a device's feature index from a previous connection.
static int direct(int n) { return n==0 || n==255; }

int mi_handoff_model(int product) {
    switch(product) {
        case 0xb020: return MI_VERTICAL;
        case 0xb023: return MI_MASTER3;
        case 0xb342: return MI_K380;
        // Original MX Keys, not the S or Mini. HID++ 0x1814 / 0x0005:
        // https://github.com/pwr-Solaar/Solaar/issues/1070
        case 0xb35b: return MI_MX_KEYS;
        case 0xc52b: case 0xc532: return 0; // Unifying receiver
        default: return -1;
    }
}

int mi_handoff_matches(const unsigned char *q,const unsigned char *r,int n) {
    if(!q || !r || !((n==7 && r[0]==0x10) || (n==20 && r[0]==0x11)))return 0;
    if(q[2]==0x83 && q[3]==0xb5) {
        // The 1.0 pairing register has no software ID. A positive response
        // must echo this receiver's exact subregister, not an earlier slot.
        if(q[1]!=255 || r[1]!=255)return 0;
        if(r[2]==0x8f)return n==7 && r[3]==q[2] && r[4]==q[3];
        return n==20 && r[2]==q[2] && r[3]==q[3] && r[4]==q[4];
    }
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
static int lookup(MIHandoff *s,MIHandoffRoute r,int code,int hint) {
    unsigned char reply[20];
    if(request(s,r,0,0,code>>8,code&255,reply) && reply[4] && reply[4]<0x80)return reply[4];
    // An explicit rejection or missing feature is not a lost Bluetooth
    // reply. Other address/report formats can still yield a working route.
    if(hint==MI_K380 && reply[0])s->keyboard_blocked=1;
    return 0;
}

static int receiver_model(MIHandoff *s,MIHandoffRoute r) {
    // Read only the device's public model name. Never use the name of the
    // receiver or the first occupied slot as a proxy for a selected mouse.
    int name=lookup(s,r,0x0005,0);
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
    if(!strcmp(text,"wireless mouse mx vertical") || !strcmp(text,"mx vertical wireless mouse") ||
       !strcmp(text,"mx vertical") ||
       !strcmp(text,"mx vertical advanced ergonomic mouse"))return MI_VERTICAL;
    if(!strcmp(text,"wireless mouse mx master 3") || !strcmp(text,"mx master 3 wireless mouse") ||
       !strcmp(text,"mx master 3"))return MI_MASTER3;
    if(!strcmp(text,"bluetooth multi-device keyboard k380") || !strcmp(text,"keyboard k380"))return MI_K380;
    if(!strcmp(text,"mx keys wireless keyboard") || !strcmp(text,"mx keys keyboard") ||
       !strcmp(text,"mx keys"))return MI_MX_KEYS;
    return 0;
}

int mi_handoff_accepts(MIHandoff *s,int hint) {
    if(!hint || hint==s->keyboard || hint==s->mouse)return 1;
    if(hint==MI_MASTER3 || hint==MI_VERTICAL)s->other_mouse=hint;
    return 0;
}

int mi_handoff_offer(MIHandoff *s,void *ctx,MIHandoffIO io,int slot,int length,int hint) {
    if(!io || (!direct(slot) && (slot<1 || slot>6)) || (length!=7 && length!=20))return 0;
    if(!mi_handoff_accepts(s,hint))return 0;
    MIHandoffRoute r={ctx,io,slot,length,0,0,0};
    r.feature=lookup(s,r,0x1814,hint);
    if(!r.feature)return 0;
    int model=hint ? hint : receiver_model(s,r);
    if(!model || !mi_handoff_accepts(s,model))return 0;
    int i=model==s->keyboard,bit=1<<i;
    if(s->found&bit) {s->error=MI_HANDOFF_DUPLICATE;return 1;}
    unsigned char reply[20];
    if(!request(s,r,r.feature,0,0,0,reply)){
        if(model==MI_K380 && reply[0])s->keyboard_blocked=1;
        return 0;
    }
    if(reply[4]<2 || reply[4]>3 || reply[5]>=reply[4])
        s->error=MI_HANDOFF_UNSUPPORTED;
    else {r.host=reply[5]+1;r.hosts=reply[4];}
    s->devices[i]=r;
    s->found|=bit;
    return 1;
}

// Logitech HID++ 1.0 for Unifying Receivers, 4.5.1. Read only 0x20..0x25,
// never extended pairing data. A receiver slot and an Easy-Switch channel
// are independent. The paired WPID and device kind identify the product,
// while live HID++ 2.0 queries still have to confirm its feature and host.
// https://github.com/pwr-Solaar/Solaar/blob/master/lib/logitech_receiver/descriptors.py
static int paired_model(const unsigned char *r) {
    int pid=(r[7]<<8)|r[8], kind=r[11];
    if(kind==2 && pid==0x407b)return MI_VERTICAL;
    if(kind==2 && pid==0x4082)return MI_MASTER3;
    if(kind==1 && pid==0x408a)return MI_MX_KEYS;
    return -1;
}

// Pairing survives a channel change. Only a matching HID++ 1.0
// UNKNOWN_DEVICE response to a read-only GetFeature proves this slot is
// unavailable. A timeout, busy receiver or malformed reply stays ambiguous.
static int receiver_absent(MIHandoff *s,void *ctx,MIHandoffIO io,int length,int slot) {
    unsigned char q[20]={length==20?0x11:0x10,(unsigned char)slot,0,
                         (unsigned char)(8+(s->request++ % 8)),0x18,0x14};
    unsigned char r[20]={0};
    return io(ctx,q,length,r,1) && mi_handoff_matches(q,r,7) && r[2]==0x8f && r[5]==8;
}

int mi_handoff_receiver(MIHandoff *s,void *ctx,MIHandoffIO io,int length,int both_reports) {
    if(!s || !io || (length!=7 && length!=20))return -1;
    int occupied=both_reports?0:-1;
    int other[6]={0};
    for(int slot=1;slot<=6;slot++) {
        int hint=0;
        if(occupied>=0) {
            unsigned char q[7]={0x10,0xff,0x83,0xb5,(unsigned char)(0x1f+slot),0,0};
            unsigned char r[20]={0};
            if(!io(ctx,q,7,r,1) || !mi_handoff_matches(q,r,r[0]==0x11?20:7)) {
                occupied=-1;
            } else if(r[2]==0x8f) {
                if(r[5]==3)continue; // invalid pairing index: empty slot
                occupied=-1;
            } else {
                ++occupied;
                hint=paired_model(r);
                if(hint<0)continue;
                if(s->source && hint!=s->mouse &&
                   (hint==MI_VERTICAL || hint==MI_MASTER3)) {
                    other[slot-1]=hint;
                    continue;
                }
            }
        }
        // Unsupported register, lost reply or single report interface:
        // fall back to per-slot exact names. Do not reuse any previous PID.
        mi_handoff_offer(s,ctx,io,slot,length,hint);
    }
    // Only a receiver that also hosts our chosen mouse needs a live check.
    // Defer it until after scanning so the result is independent of slot order.
    for(int i=0;i<6 && !s->other_mouse;i++)if(other[i]) {
        if(s->devices[0].ctx!=ctx || !receiver_absent(s,ctx,io,length,i+1))
            s->other_mouse=other[i];
    }
    return occupied;
}

void mi_handoff_finish(MIHandoff *s) {
    if(s->error){s->result=s->error;return;}
    // Decide before the first write, while the transport still owns the
    // verified routes. Never fall back after a failed keyboard ChangeHost.
    int mouse_only=s->send==MI_HANDOFF_SEND_WITH_FALLBACK && s->keyboard==MI_K380 &&
                   s->found==1 && !s->permission && !s->keyboard_blocked;
    if(s->found!=3 && !mouse_only){
        if(s->found==2 && s->other_mouse){s->result=MI_HANDOFF_OTHER_MOUSE;return;}
        s->result=s->permission?MI_HANDOFF_PERMISSION:(3 ^ s->found);
        return;
    }
    int count=mouse_only?1:2;
    for(int i=0;i<count;i++) {
        if(s->devices[i].host!=s->local[i]){s->result=MI_HANDOFF_WRONG_HOST;return;}
        if(s->target[i]<1 || s->target[i]>s->devices[i].hosts || s->target[i]==s->local[i]) {
            s->result=MI_HANDOFF_UNSUPPORTED;
            return;
        }
    }
    s->result=MI_HANDOFF_OK;
    if(s->send!=MI_HANDOFF_SEND && s->send!=MI_HANDOFF_SEND_WITH_FALLBACK)return;
    // Recheck the gesture after potentially slow device wake-up. Never
    // cancel between writes and leave only the keyboard on the other host.
    if(s->confirm && !s->confirm(s->confirm_context)){
        s->result=MI_HANDOFF_CANCELLED;
        return;
    }
    // ChangeHost has no reliable reply after a radio disconnect.
    // Do not replay or silently try a different slot.
    // Keyboard first, so the local mouse remains available on failure.
    for(int i=count-1;i>=0;i--) {
        MIHandoffRoute r=s->devices[i];
        if(!request(s,r,r.feature,1,s->target[i]-1,0,NULL)){
            s->result=i==count-1?MI_HANDOFF_FAILED:MI_HANDOFF_PARTIAL;
            return;
        }
    }
    if(mouse_only)s->result=MI_HANDOFF_MOUSE_ONLY;
}

static int valid_channels(int local,int target) {
    return local>=1 && local<=3 && target>=1 && target<=3 && local!=target;
}

MIHandoffResult mi_handoff_route(int mouse_local,int keyboard_local,int mouse_target,
                                 int keyboard_target,int mouse,int keyboard,int send) {
    return mi_handoff_route_from(mouse_local,keyboard_local,mouse_target,keyboard_target,
                                 mouse,keyboard,send,NULL);
}

MIHandoffResult mi_handoff_route_from(int mouse_local,int keyboard_local,int mouse_target,
                                      int keyboard_target,int mouse,int keyboard,int send,
                                      const void *source) {
    return mi_handoff_route_guarded(mouse_local,keyboard_local,mouse_target,keyboard_target,
                                    mouse,keyboard,send,source,NULL,NULL);
}

MIHandoffResult mi_handoff_route_guarded(int mouse_local,int keyboard_local,int mouse_target,
                                         int keyboard_target,int mouse,int keyboard,int send,
                                         const void *source,int (*confirm)(void *),void *context) {
    MIHandoffResult result={MI_HANDOFF_UNSUPPORTED,0,0};
    if((mouse!=MI_VERTICAL && mouse!=MI_MASTER3) ||
       (keyboard!=MI_K380 && keyboard!=MI_MX_KEYS) ||
       !valid_channels(mouse_local,mouse_target) || !valid_channels(keyboard_local,keyboard_target) ||
       (send!=MI_HANDOFF_PROBE && send!=MI_HANDOFF_SEND &&
        !(send==MI_HANDOFF_SEND_WITH_FALLBACK && keyboard==MI_K380)))return result;
    MIHandoff s={0};
    s.local[0]=mouse_local;s.local[1]=keyboard_local;
    s.target[0]=mouse_target;s.target[1]=keyboard_target;
    s.mouse=mouse;s.keyboard=keyboard;s.send=send;s.result=MI_HANDOFF_FAILED;
    s.source=source;
    s.confirm=confirm;
    s.confirm_context=context;
    mi_handoff_scan(&s);
    result.code=s.result;
    result.mouse_host=s.devices[0].host;
    result.keyboard_host=s.devices[1].host;
    return result;
}

MIHandoffResult mi_handoff_run(int mouse_local,int keyboard_local,int mouse,int send) {
    if((mouse_local!=1 && mouse_local!=2) || (keyboard_local!=1 && keyboard_local!=2) ||
       (send!=MI_HANDOFF_PROBE && send!=MI_HANDOFF_SEND)) {
        MIHandoffResult result={MI_HANDOFF_UNSUPPORTED,0,0};
        return result;
    }
    return mi_handoff_route(mouse_local,keyboard_local,3-mouse_local,3-keyboard_local,mouse,MI_K380,send);
}
