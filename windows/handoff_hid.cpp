// Logitech vendor collections only. No generic desktop, keyboard or mouse
// event collection is opened for report I/O.
#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
extern "C" {
#include <hidsdi.h>
}
#include <future>
#include <map>
#include <vector>
#include "../shared/handoff.h"

namespace {
struct Port {
    HANDLE file=INVALID_HANDLE_VALUE;
    int length=0;
    ~Port(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
};
struct Device {
    int hint=0;
    Port ports[2];
};
struct Pending {
    OVERLAPPED ov={};
    HANDLE file=INVALID_HANDLE_VALUE;
    unsigned char bytes[20]={};
    bool pending=false;
    Pending(){ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);}
    ~Pending(){
        if(pending) {
            CancelIoEx(file,&ov);
            DWORD n=0;GetOverlappedResult(file,&ov,&n,TRUE);
        }
        if(ov.hEvent)CloseHandle(ov.hEvent);
    }
    bool begin(Port &p,const unsigned char *data=nullptr) {
        if(!ov.hEvent || p.file==INVALID_HANDLE_VALUE)return false;
        file=p.file;
        HANDLE event=ov.hEvent;
        ResetEvent(event);ov={};ov.hEvent=event;
        DWORD count=0;
        BOOL result=data?WriteFile(file,data,p.length,&count,&ov):ReadFile(file,bytes,p.length,&count,&ov);
        if(!result && GetLastError()!=ERROR_IO_PENDING)return false;
        pending=true;
        if(result)SetEvent(event);
        return true;
    }
    int finish() {
        DWORD n=0;
        BOOL ok=GetOverlappedResult(file,&ov,&n,FALSE);
        if(ok || GetLastError()!=ERROR_IO_INCOMPLETE)pending=false;
        return ok?int(n):0;
    }
};

int exchangeReport(void *opaque,const unsigned char *out,int length,unsigned char *reply,int expect) {
    auto &d=*static_cast<Device *>(opaque);
    auto &port=d.ports[length==20];
    Pending read[2],write;
    HANDLE waits[2]={};
    int indices[2]={},count=0;
    if(expect){
        // A short request or a receiver error can arrive on the other pipe.
        for(int i=0;i<2;i++)if(read[i].begin(d.ports[i])){
            indices[count]=i; waits[count++]=read[i].ov.hEvent;
        }
        if(!count)return 0;
    }
    if(!write.begin(port,out) || WaitForSingleObject(write.ov.hEvent,220)!=WAIT_OBJECT_0 ||
       write.finish()!=length)return 0;
    if(!expect)return 1;
    const auto until=GetTickCount64()+(d.hint?450:240);
    for(;;) {
        const auto now=GetTickCount64();
        if(now>=until)return 0;
        DWORD index=WaitForMultipleObjects(count,waits,FALSE,DWORD(until-now));
        if(index>=DWORD(count))return 0;
        int i=indices[index];
        auto &op=read[i];
        int n=op.finish();
        if(!n)return 0;
        if(mi_handoff_matches(out,op.bytes,n)) {
            memcpy(reply,op.bytes,n);
            return 1;
        }
        if(!op.begin(d.ports[i]))return 0;
    }
}

void enumeratePorts(MIHandoff *s,std::map<DEVINST,Device> &devices) {
    GUID guid; HidD_GetHidGuid(&guid);
    auto list=SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_DEVICEINTERFACE|DIGCF_PRESENT);
    if(list==INVALID_HANDLE_VALUE)return;
    SP_DEVICE_INTERFACE_DATA id={};id.cbSize=sizeof(id);
    for(DWORD i=0;SetupDiEnumDeviceInterfaces(list,nullptr,&guid,i,&id);i++) {
        SP_DEVINFO_DATA item={};item.cbSize=sizeof(item);
        DWORD required=0;
        SetupDiGetDeviceInterfaceDetailW(list,&id,nullptr,0,&required,nullptr);
        if(!required || required>65536)continue;
        std::vector<BYTE> memory(required);
        auto detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(memory.data());
        detail->cbSize=sizeof(*detail);
        if(!SetupDiGetDeviceInterfaceDetailW(list,&id,detail,required,nullptr,&item))continue;
        const auto path=detail->DevicePath;
        // A metadata-only handle is enough to identify a top-level collection.
        HANDLE meta=CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if(meta==INVALID_HANDLE_VALUE)continue;
        HIDD_ATTRIBUTES attr={};attr.Size=sizeof(attr);
        HIDP_CAPS caps={};
        PHIDP_PREPARSED_DATA data=nullptr;
        if(HidD_GetAttributes(meta,&attr) && attr.VendorID==0x046d && HidD_GetPreparsedData(meta,&data)){
            HidP_GetCaps(data,&caps);
            HidD_FreePreparsedData(data);
        }
        CloseHandle(meta);
        const int n=caps.OutputReportByteLength;
        if((caps.UsagePage!=0xff00 && caps.UsagePage!=0xff43) || caps.InputReportByteLength!=n ||
           !(((caps.Usage&255)==1 && n==7) || ((caps.Usage&255)==2 && n==20)))continue;
        int hint=0;
        switch(attr.ProductID){
            case 0xb342: hint=MI_K380;break;
            case 0xb020: hint=MI_VERTICAL;break;
            case 0xb023: hint=MI_MASTER3;break;
            case 0xc52b: case 0xc532: break;
            default:continue;
        }
        if(hint && hint!=MI_K380 && hint!=s->mouse)continue;
        DEVINST parent;
        if(CM_Get_Parent(&parent,item.DevInst,0)!=CR_SUCCESS)continue;
        auto &d=devices[parent];
        auto &port=d.ports[n==20];
        if(port.file!=INVALID_HANDLE_VALUE)continue;
        port.file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                              nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(port.file==INVALID_HANDLE_VALUE){
            if(GetLastError()==ERROR_ACCESS_DENIED)s->permission=1;
            continue;
        }
        port.length=n;d.hint=hint;
    }
    SetupDiDestroyDeviceInfoList(list);
}
void discover(MIHandoff *s,std::map<DEVINST,Device> &devices,bool keyboard) {
    for(auto &entry:devices){
        auto &d=entry.second;
        if((d.hint==MI_K380)!=keyboard)continue;
        int n=d.ports[1].length?20:d.ports[0].length;
        if(!n)continue;
        if(d.hint){
            const int slot=d.hint==MI_K380?0:255;
            if(!mi_handoff_offer(s,&d,exchangeReport,slot,n,d.hint))
                mi_handoff_offer(s,&d,exchangeReport,255-slot,n,d.hint);
        } else {
            for(int slot=1;slot<=6;++slot)
                mi_handoff_offer(s,&d,exchangeReport,slot,n,0);
        }
    }
}
}
extern "C" void mi_handoff_scan(MIHandoff *s) {
    std::map<DEVINST,Device> devices;
    enumeratePorts(s,devices);
    // Overlap Bluetooth wake-up with receiver enumeration. Requests on
    // the same physical HID transport are always kept strictly serial.
    MIHandoff keyboard=*s;
    auto result=std::async(std::launch::async,[&]{discover(&keyboard,devices,true);});
    discover(s,devices,false);
    result.get();
    if(keyboard.found&s->found)s->error=MI_HANDOFF_DUPLICATE;
    if(keyboard.error)s->error=keyboard.error;
    if(keyboard.found&2)s->devices[1]=keyboard.devices[1];
    s->found|=keyboard.found;
    mi_handoff_finish(s);
}
