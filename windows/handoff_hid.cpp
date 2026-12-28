// Logitech vendor collections only. No generic desktop, keyboard or mouse
// event collection is opened for report I/O.
#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
extern "C" {
#include <hidsdi.h>
}
#include <chrono>
#include <future>
#include <map>
#include <vector>
#include "../shared/handoff.h"

namespace {
bool disconnected(DWORD error) {
    return error==ERROR_DEVICE_NOT_CONNECTED || error==ERROR_NO_SUCH_DEVICE ||
           error==ERROR_DEV_NOT_EXIST || error==ERROR_FILE_NOT_FOUND;
}
bool unavailable(DWORD error) {
    return disconnected(error) || error==ERROR_NOT_READY || error==ERROR_TIMEOUT || error==ERROR_SEM_TIMEOUT;
}
bool denied(DWORD error) {
    return error==ERROR_ACCESS_DENIED || error==ERROR_SHARING_VIOLATION || error==ERROR_PRIVILEGE_NOT_HELD;
}

// A scan issues several small requests to the same receiver. Keep event
// handles for the lifetime of that scan only. Every Pending still owns its
// OVERLAPPED and drains any cancelled I/O before the next request begins.
struct Signal {
    HANDLE event=nullptr;
    Signal()=default;
    Signal(const Signal&)=delete;
    Signal& operator=(const Signal&)=delete;
    ~Signal(){if(event)CloseHandle(event);}
    HANDLE prepare(){
        if(!event)event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        else if(!ResetEvent(event))return nullptr;
        return event;
    }
};
struct Port {
    HANDLE file=INVALID_HANDLE_VALUE;
    int length=0;
    Signal input;
    ~Port(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
};
struct Device {
    int hint=0;
    bool fromSource=false,anotherMouse=false;
    bool blocked=false,inaccessible=false,removed=false;
    Port ports[2];
    Signal output;
    int failed(DWORD error) {
        if(denied(error))inaccessible=true;
        if(disconnected(error))removed=true;
        if(!unavailable(error))blocked=true;
        return 0;
    }
};
// Raw mouse events and vendor HID++ reports use distinct collections. Match
// their physical device on the worker, once per edge crossing, not per event.
bool containerFor(DEVINST node,GUID &container) {
    DEVPROPTYPE type=0;
    ULONG size=sizeof(container);
    return CM_Get_DevNode_PropertyW(node,&DEVPKEY_Device_ContainerId,&type,
            reinterpret_cast<PBYTE>(&container),&size,0)==CR_SUCCESS &&
           type==DEVPROP_TYPE_GUID && size==sizeof(container) && container!=GUID{};
}
bool rawPath(HANDLE source,std::vector<WCHAR> &name) {
    UINT n=0;
    if(!source || GetRawInputDeviceInfoW(source,RIDI_DEVICENAME,nullptr,&n)!=0 || !n || n>32768)return false;
    name.resize(n+1);
    return GetRawInputDeviceInfoW(source,RIDI_DEVICENAME,name.data(),&n)!=UINT(-1);
}
bool sourceContainer(HANDLE source,GUID &container) {
    std::vector<WCHAR> name;
    if(!rawPath(source,name))return false;
    WCHAR id[MAX_DEVICE_ID_LEN]={};
    DEVPROPTYPE type=0;
    ULONG size=sizeof(id);
    DEVINST node;
    return CM_Get_Device_Interface_PropertyW(name.data(),&DEVPKEY_Device_InstanceId,&type,
            reinterpret_cast<PBYTE>(id),&size,0)==CR_SUCCESS && type==DEVPROP_TYPE_STRING &&
           CM_Locate_DevNodeW(&node,id,CM_LOCATE_DEVNODE_NORMAL)==CR_SUCCESS && containerFor(node,container);
}
struct Pending {
    OVERLAPPED ov={};
    HANDLE file=INVALID_HANDLE_VALUE;
    unsigned char bytes[20]={};
    bool pending=false;
    ~Pending(){
        if(pending) {
            CancelIoEx(file,&ov);
            DWORD n=0;GetOverlappedResult(file,&ov,&n,TRUE);
        }
    }
    bool begin(Port &p,Signal &signal,const unsigned char *data=nullptr) {
        if(p.file==INVALID_HANDLE_VALUE){
            SetLastError(ERROR_INVALID_HANDLE);
            return false;
        }
        file=p.file;
        ov={};
        ov.hEvent=signal.prepare();
        if(!ov.hEvent)return false;
        DWORD count=0;
        BOOL result=data?WriteFile(file,data,p.length,&count,&ov):ReadFile(file,bytes,p.length,&count,&ov);
        if(!result && GetLastError()!=ERROR_IO_PENDING)return false;
        pending=true;
        if(result)SetEvent(ov.hEvent);
        return true;
    }
    int finish(Device &device) {
        DWORD n=0;
        BOOL ok=GetOverlappedResult(file,&ov,&n,FALSE);
        DWORD error=ok?ERROR_SUCCESS:GetLastError();
        if(error!=ERROR_IO_INCOMPLETE)pending=false;
        if(!ok)return device.failed(error);
        return n?int(n):device.failed(ERROR_INVALID_DATA);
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
        for(int i=0;i<2;i++)if(d.ports[i].file!=INVALID_HANDLE_VALUE){
            if(!read[i].begin(d.ports[i],d.ports[i].input)){d.failed(GetLastError());continue;}
            indices[count]=i; waits[count++]=read[i].ov.hEvent;
        }
        if(!count)return 0;
    }
    // The pairing table is local to USB. Bound this optional query without
    // shortening a live radio wake-up or a ChangeHost write. An unsupported
    // register falls back to full discovery for this and all remaining slots.
    const bool table=expect && !d.hint && length==7 && out[1]==255 && out[2]==0x83 && out[3]==0xb5;
    constexpr DWORD tableMs=16;
    // One coarse system tick can be as long as the table budget itself.
    using Clock=std::chrono::steady_clock;
    const auto tableDeadline=table?Clock::now()+std::chrono::milliseconds(tableMs):Clock::time_point{};
    if(!write.begin(port,d.output,out))return d.failed(GetLastError());
    DWORD ready=WaitForSingleObject(write.ov.hEvent,table?tableMs:220);
    if(ready!=WAIT_OBJECT_0)return d.failed(ready==WAIT_TIMEOUT?ERROR_TIMEOUT:GetLastError());
    int sent=write.finish(d);
    if(sent!=length)return sent?d.failed(ERROR_INVALID_DATA):0;
    if(!expect)return 1;
    const auto until=table?0:GetTickCount64()+(d.hint?450:240);
    for(;;) {
        DWORD wait;
        if(table) {
            auto left=std::chrono::ceil<std::chrono::milliseconds>(tableDeadline-Clock::now()).count();
            if(left<=0)return 0;
            wait=DWORD(left);
        } else {
            const auto now=GetTickCount64();
            if(now>=until)return 0;
            wait=DWORD(until-now);
        }
        DWORD index=WaitForMultipleObjects(count,waits,FALSE,wait);
        if(index>=DWORD(count))return d.failed(index==WAIT_TIMEOUT?ERROR_TIMEOUT:GetLastError());
        int i=indices[index];
        auto &op=read[i];
        int n=op.finish(d);
        if(!n)return 0;
        if(mi_handoff_matches(out,op.bytes,n)) {
            memcpy(reply,op.bytes,n);
            return 1;
        }
        if(!op.begin(d.ports[i],d.ports[i].input))return d.failed(GetLastError());
    }
}

bool enumeratePorts(MIHandoff *s,std::map<DEVINST,Device> &devices,const GUID *source) {
    bool recognized=!source;
    bool sawK380=false,openedK380=false,lostK380=false;
    GUID guid; HidD_GetHidGuid(&guid);
    auto list=SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_DEVICEINTERFACE|DIGCF_PRESENT);
    if(list==INVALID_HANDLE_VALUE)return recognized;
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
        if(HidD_GetAttributes(meta,&attr) && attr.VendorID==0x046d){
            if(mi_handoff_model(attr.ProductID)==MI_K380)sawK380=true;
            if(HidD_GetPreparsedData(meta,&data)){
                HidP_GetCaps(data,&caps);
                HidD_FreePreparsedData(data);
            }
        }
        CloseHandle(meta);
        const int n=caps.OutputReportByteLength;
        if((caps.UsagePage!=0xff00 && caps.UsagePage!=0xff43) || caps.InputReportByteLength!=n ||
           !(((caps.Usage&255)==1 && n==7) || ((caps.Usage&255)==2 && n==20)))continue;
        const int hint=mi_handoff_model(attr.ProductID);
        if(hint<0 || !mi_handoff_accepts(s,hint))continue;
        DEVINST parent;
        if(CM_Get_Parent(&parent,item.DevInst,0)!=CR_SUCCESS)continue;
        auto &d=devices[parent];
        if(source && (!hint || hint==s->mouse)) {
            GUID container;
            if(containerFor(item.DevInst,container) && container==*source)
                recognized=d.fromSource=true;
        }
        auto &port=d.ports[n==20];
        if(port.file!=INVALID_HANDLE_VALUE)continue;
        port.file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                              nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(port.file==INVALID_HANDLE_VALUE){
            DWORD error=GetLastError();
            if(error==ERROR_ACCESS_DENIED || (hint==MI_K380 && denied(error)))s->permission=1;
            if(hint==MI_K380 && unavailable(error))lostK380=true;
            continue;
        }
        port.length=n;d.hint=hint;
        if(hint==MI_K380)openedK380=true;
    }
    SetupDiDestroyDeviceInfoList(list);
    if(sawK380 && !openedK380 && !lostK380)s->keyboard_blocked=1;
    return recognized;
}
void discover(MIHandoff *s,std::map<DEVINST,Device> &devices,bool keyboard) {
    for(auto &entry:devices){
        auto &d=entry.second;
        if((d.hint==s->keyboard)!=keyboard)continue;
        int n=d.ports[1].length?20:d.ports[0].length;
        if(!n)continue;
        if(d.hint){
            const int slot=d.hint==MI_K380?0:255;
            if(!mi_handoff_offer(s,&d,exchangeReport,slot,n,d.hint) && !d.removed && !d.inaccessible)
                mi_handoff_offer(s,&d,exchangeReport,255-slot,n,d.hint);
        } else {
            // One Unifying receiver can expose multiple mice as the very
            // same Windows pointer. Never guess which of two active mice moved.
            const int other=s->other_mouse;
            s->other_mouse=0;
            // The short register request can return a long response. Only
            // use that path with both collections on this physical receiver.
            // The shared scanner still verifies the active host, ambiguous
            // pointers and duplicates, and handles single-pipe receivers.
            mi_handoff_receiver(s,&d,exchangeReport,n,d.ports[0].length==7 && d.ports[1].length==20);
            d.anotherMouse=s->other_mouse!=0;
            if(!d.anotherMouse)s->other_mouse=other;
        }
    }
}
}

// Read only attributes of current keyboard collections, never Bluetooth
// pairing records (which persist after switching away) or input reports.
extern "C" int mi_handoff_k380_presence(void) {
    try {
        UINT count=0;
        if(GetRawInputDeviceList(nullptr,&count,sizeof(RAWINPUTDEVICELIST))!=0)return 0;
        if(!count)return 1;
        std::vector<RAWINPUTDEVICELIST> attached(count);
        UINT n=GetRawInputDeviceList(attached.data(),&count,sizeof(RAWINPUTDEVICELIST));
        if(n==UINT(-1) || n>attached.size())return 0;
        int state=1;
        for(UINT i=0;i<n;++i) {
            if(attached[i].dwType!=RIM_TYPEKEYBOARD)continue;
            std::vector<WCHAR> name;
            if(!rawPath(attached[i].hDevice,name)){state=0;continue;}
            HANDLE meta=CreateFileW(name.data(),0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
            if(meta==INVALID_HANDLE_VALUE){state=0;continue;}
            HIDD_ATTRIBUTES attr={};attr.Size=sizeof(attr);
            BOOL ok=HidD_GetAttributes(meta,&attr);
            CloseHandle(meta);
            if(!ok){state=0;continue;}
            if(attr.VendorID==0x046d && mi_handoff_model(attr.ProductID)==MI_K380)return 2;
        }
        return state;
    } catch(...) { return 0; }
}

extern "C" void mi_handoff_scan(MIHandoff *s) {
    std::map<DEVINST,Device> devices;
    GUID source;
    if((s->source && !sourceContainer(*static_cast<const HANDLE *>(s->source),source)) ||
       !enumeratePorts(s,devices,s->source?&source:nullptr)) {
        s->result=MI_HANDOFF_OTHER_MOUSE;
        return;
    }
    // Overlap Bluetooth wake-up with receiver enumeration. Requests on
    // the same physical HID transport are always kept strictly serial.
    bool directKeyboard=false,other=false;
    for(const auto &entry:devices) {
        const auto &d=entry.second;
        if(!d.ports[0].length && !d.ports[1].length)continue;
        if(d.hint==s->keyboard)directKeyboard=true;
        else other=true;
    }
    if(directKeyboard && other) {
        MIHandoff keyboard=*s;
        auto result=std::async(std::launch::async,[&]{discover(&keyboard,devices,true);});
        discover(s,devices,false);
        result.get();
        if(keyboard.found&s->found)s->error=MI_HANDOFF_DUPLICATE;
        if(keyboard.error)s->error=keyboard.error;
        if(keyboard.keyboard_blocked)s->keyboard_blocked=1;
        if(keyboard.found&2)s->devices[1]=keyboard.devices[1];
        s->found|=keyboard.found;
    } else discover(s,devices,directKeyboard);
    for(const auto &entry:devices)if(entry.second.hint==MI_K380){
        if(entry.second.inaccessible)s->permission=1;
        if(entry.second.blocked)s->keyboard_blocked=1;
    }
    const auto *mouse=static_cast<const Device *>(s->devices[0].ctx);
    if(s->source) {
        // Apply the source check even when the keyboard is asleep. A missing
        // keyboard must not turn an unrelated mouse gesture into a warning.
        if(mouse ? (!mouse->fromSource || mouse->anotherMouse) : s->other_mouse!=0) {
            s->result=MI_HANDOFF_OTHER_MOUSE;
            return;
        }
    }
    // The selected receiver may have disappeared while the remaining
    // slots were being checked. Do not send the keyboard on its own.
    if(!s->error && mouse && (mouse->removed || mouse->inaccessible))
        s->error=mouse->inaccessible?MI_HANDOFF_PERMISSION:MI_HANDOFF_FAILED;
    mi_handoff_finish(s);
    const auto *first=static_cast<const Device *>(s->devices[s->found==3?1:0].ctx);
    if(s->result==MI_HANDOFF_FAILED && !s->error && first && first->inaccessible)
        s->result=MI_HANDOFF_PERMISSION;
}
