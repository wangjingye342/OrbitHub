// Synthetic Unifying collections only. No devices are enumerated. Both
// "files" are event handles and every ReadFile / WriteFile is intercepted.
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <future>

namespace {
enum Table { Supported, Unsupported, Silent, Stale };
struct Read {
    OVERLAPPED *op=nullptr;
    BYTE *data=nullptr;
    bool cancelled=false;
};
struct Receiver {
    Table table=Supported;
    bool duplicate=false,other=false,offline=false,sleeping=false,wrongHost=false;
    int pairs=0,names=0,live=0,changes=0;
    DWORD elapsed=0;
    HANDLE file[2]={},events[3]={},ready=nullptr;
    Read reads[2];
} usb;

int pipeIndex(HANDLE file) {
    assert(file && (file==usb.file[0] || file==usb.file[1]));
    return int(file==usb.file[1]);
}
void checkEvent(int index,HANDLE event) {
    assert(event && (!usb.events[index] || usb.events[index]==event));
    usb.events[index]=event;
}
BOOL startRead(HANDLE file,void *data,DWORD n,DWORD *,OVERLAPPED *op) {
    int i=pipeIndex(file);
    assert(!usb.reads[i].op && n==(i?20u:7u));
    checkEvent(i,op->hEvent);
    usb.reads[i]={op,static_cast<BYTE *>(data)};
    SetLastError(ERROR_IO_PENDING);
    return FALSE;
}
BOOL cancel(HANDLE file,OVERLAPPED *op) {
    auto &read=usb.reads[pipeIndex(file)];
    assert(op==read.op && !read.cancelled);
    read.cancelled=true;
    return TRUE;
}
BOOL complete(HANDLE file,OVERLAPPED *op,DWORD *n,BOOL wait) {
    int i=pipeIndex(file);
    auto &read=usb.reads[i];
    if(read.op==op) {
        assert(bool(wait)==read.cancelled);
        read={};
        if(wait){*n=0;return FALSE;}
    } else assert(!wait && op->hEvent==usb.events[2]);
    *n=i?20:7;
    return TRUE;
}
DWORD nextReply(DWORD count,HANDLE *events,BOOL all,DWORD timeout) {
    assert(!all);
    if(!usb.ready){usb.elapsed+=timeout;return WAIT_TIMEOUT;}
    for(DWORD i=0;i<count;++i)if(events[i]==usb.ready){
        usb.ready=nullptr;
        return WAIT_OBJECT_0+i;
    }
    assert(false);return WAIT_FAILED;
}
BOOL writePacket(HANDLE file,const void *data,DWORD n,DWORD *,OVERLAPPED *op) {
    const auto *q=static_cast<const BYTE *>(data);
    assert(n==(pipeIndex(file)?20u:7u) && !usb.ready);
    checkEvent(2,op->hEvent);
    auto reply=[&](int len){
        auto &read=usb.reads[len==20];
        assert(read.op && !read.cancelled);
        usb.ready=read.op->hEvent;
        BYTE *r=read.data;
        std::memset(r,0,len);std::memcpy(r,q,4);
        r[0]=len==20?0x11:0x10;
        return r;
    };
    auto error=[&](BYTE code){
        BYTE *r=reply(usb.file[0]?7:20);
        r[2]=0x8f;r[3]=q[2];r[4]=q[3];r[5]=code;
    };
    if(q[1]==0xff) {
        assert(n==7 && q[2]==0x83 && q[3]==0xb5 && q[4]>=0x20 && q[4]<=0x25);
        ++usb.pairs;
        if(usb.table==Silent)return TRUE;
        if(usb.table==Unsupported)error(1);
        else if(q[4]==0x23 || (q[4]==0x25 && (usb.duplicate || usb.other || usb.offline))){
            auto *r=reply(20);
            r[4]=BYTE(q[4]+(usb.table==Stale)); // only accept the requested index
            r[7]=0x40;r[8]=(q[4]==0x25 && !usb.duplicate)?0x82:0x7b;r[11]=2;
        } else error(3);
    } else if(q[1]!=4 && !(q[1]==6 && (usb.duplicate || usb.other))) {
        error(8); // not attached
    } else if(q[2]==9 && (q[3]>>4)==1){
        assert(q[1]==4 && q[4]==1);
        ++usb.changes;
    } else if(q[2]==0 && q[4]==0x18 && q[5]==0x14){
        ++usb.live;
        if(usb.sleeping)usb.sleeping=false;
        else reply(n)[4]=9;
    } else if(q[2]==0 && q[4]==0 && q[5]==5) {
        ++usb.names;reply(n)[4]=4;
    } else if(q[2]==4) {
        const char name[]="MX Vertical";
        BYTE *r=reply(n);
        if(!(q[3]>>4))r[4]=sizeof(name)-1;
        else {
            assert(q[4]<sizeof(name)-1);
            std::memcpy(r+4,name+q[4],std::min<size_t>(n-4,sizeof(name)-1-q[4]));
        }
    } else {
        assert(q[2]==9 && !(q[3]>>4));
        auto *r=reply(n);r[4]=3;r[5]=usb.wrongHost?2:0;
    }
    return TRUE;
}
}
#define ReadFile startRead
#define WriteFile writePacket
#define CancelIoEx cancel
#define GetOverlappedResult complete
#define WaitForMultipleObjects nextReply
#define GetTickCount64() (usb.elapsed)
#undef NOMINMAX
#include "../windows/handoff_hid.cpp"
#undef ReadFile
#undef WriteFile
#undef CancelIoEx
#undef GetOverlappedResult
#undef WaitForMultipleObjects
#undef GetTickCount64

static void run(int code,int mask=3) {
    std::map<DEVINST,Device> devices;
    auto &d=devices[0];
    for(int i=0;i<2;++i)if(mask&(1<<i)){
        usb.file[i]=d.ports[i].file=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        assert(usb.file[i]);
        d.ports[i].length=i?20:7;
    }
    MIHandoff s={};
    s.local[0]=1;s.target[0]=2;s.mouse=MI_VERTICAL;s.keyboard=MI_K380;
    s.send=MI_HANDOFF_SEND_WITH_FALLBACK;s.source=&usb;
    discover(&s,devices,false);
    if(d.anotherMouse)s.result=MI_HANDOFF_OTHER_MOUSE;
    else mi_handoff_finish(&s);
    assert(s.result==code && usb.changes==(code==MI_HANDOFF_MOUSE_ONLY));
    assert(!usb.reads[0].op && !usb.reads[1].op && usb.live);
    if(mask!=3)assert(!usb.pairs && usb.names==1);
    else if(usb.table==Supported)assert(usb.pairs==6 && !usb.names);
    else {
        assert(usb.names==1 && usb.pairs==(usb.table==Stale?4:1));
        assert(usb.elapsed<=16);
    }
    usb={};
}
int main(){
    constexpr int sent=MI_HANDOFF_MOUSE_ONLY;
    run(sent);run(sent,1);run(sent,2);
    usb.table=Silent;run(sent);
    usb.table=Unsupported;run(sent);
    usb.table=Stale;run(sent);
    usb.sleeping=true;run(sent);
    usb.duplicate=true;run(MI_HANDOFF_DUPLICATE);
    usb.wrongHost=true;run(MI_HANDOFF_WRONG_HOST);
    usb.other=true;run(MI_HANDOFF_OTHER_MOUSE);
    usb.offline=true;run(sent);
    puts("Windows receiver: paired, single pipe, fallback, wake, duplicate and ambiguous pointer checks passed.");
}
