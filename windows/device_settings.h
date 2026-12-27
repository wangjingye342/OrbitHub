#pragma once
#include "hub_settings.h"
#include "hub_trigger.h"
#include <string>

// Detail pages are projections of the authenticated roster. This code never
// touches another computer's registry, files, access grants or update client.
namespace OrbitDevice {
using std::wstring;
inline wstring name(int slot){
    WCHAR title[108]={};
    MultiByteToWideChar(CP_UTF8,0,mi_desk_name(slot),-1,title,_countof(title));
    return *title ? title : (wstring(L"电脑 ")+WCHAR(L'A'+slot));
}
inline wstring platform(int os){return os==1?L"Windows":os==2?L"macOS":L"";}
inline wstring state(int i){
    if(i==mi_desk_self())return L"本机";
    return mi_desk_online(i)?L"在线":L"离线";
}
inline wstring port(int packed){
    if(!packed)return L"自动识别";
    int kind=(packed>>8)&255,number=packed>>16;
    const WCHAR *prefix=kind==1?L"DP":kind==2?L"HDMI":kind==3?L"USB-C":nullptr;
    if(!prefix){
        WCHAR value[24];swprintf(value,24,L"输入源 0x%02X",packed&255);return value;
    }
    return wstring(prefix)+(number?L" "+std::to_wstring(number):L"");
}
inline wstring screenText(int slot,int mask){
    if(!mask)return L"全部屏幕";
    wstring label;
    for(int i=0;i<16;++i)if(mask&(1<<i)){
        if(!label.empty())label+=L"、";
        label+=WCHAR(L'A'+slot);
        label+=std::to_wstring(i+1);
    }
    return label;
}
inline constexpr const WCHAR *hoverNames[]={L"顶部居中",L"关闭",L"仅刘海",L"顶部靠左",L"顶部靠右",L"左侧居中",L"右侧居中",L"底部居中"};
inline wstring valueText(int slot,int field,int value){
    switch(field){
    case MI_DEVICE_PORT:
        if(value<0)return L"未找到共享显示器";
        if(!value)return port(0);
        for(int i=0;i<16;++i){
            int item=mi_device_port_code(slot,i);
            if(!item)break;
            if((item&255)==value)return port(item);
        }
        return port(value);
    case MI_DEVICE_HANDOFF_SCREENS:case MI_DEVICE_HUB_SCREENS:
        return value<0 ? L"屏幕暂不可用" : screenText(slot,value);
    case MI_DEVICE_HOVER:
        if(value==0 && mi_device_os(slot)==2)return L"刘海或顶部中央";
        return value>=0 && value<8?hoverNames[value]:L"暂不可用";
    case MI_DEVICE_MIRROR:return value<0?L"暂不可用":value?L"镜像到内建屏":L"扩展桌面";
    case MI_DEVICE_EDGE:case MI_DEVICE_CHORD_EDGE:
        return value>=0 && value<=4?handoffEdges[value]:L"暂不可用";
    case MI_DEVICE_SHELF:
        return value==2?L"共享组":value==1?L"配对暂存区":value==0?L"仅本机":L"暂不可用";
    default:return value<0?L"暂不可用":value?L"已开启":L"已关闭";
    }
}
inline bool isSwitch(int field){
    return field==MI_DEVICE_HANDOFF || field==MI_DEVICE_MENU || field==MI_DEVICE_SWAP ||
        field==MI_DEVICE_HDR;
}
inline int build(SetRow *out,int capacity,int slot){
    if(slot<0 || slot>=3 || !mi_desk_member(slot) || capacity<24)return 0;
    int n=0;
    auto add=[&](int kind,const WCHAR *label,const wstring &value)->SetRow&{
        auto &r=out[n++];r={};r.tab=STAB_LINK;r.kind=kind;r.index=slot;
        lstrcpynW(r.label,label,_countof(r.label));
        lstrcpynW(r.value,value.c_str(),_countof(r.value));
        return r;
    };
    auto group=[&](const WCHAR *title,const WCHAR *hint=L""){add(SR_GROUP,title,hint);};
    auto pref=[&](int f,const WCHAR *title){
        auto token=mi_device_token(slot,f);
        int value=mi_device_get(slot,f);
        if(value<0 || token!=mi_device_token(slot,f))token=0;
        const bool toggle=isSwitch(f) && value>=0;
        SetRow &r=add(toggle?SR_SWITCH:SR_ROW,title,toggle?L"":valueText(slot,f,value));
        r.id=SID_DEVICE_FIELD+f;r.token=token;r.deviceValue=value;
        r.on=value==1;r.enabled=token!=0;
    };
    int os=mi_device_os(slot);
    bool local=slot==mi_desk_self(),online=mi_desk_online(slot);
    auto sync=mi_device_pending(slot) ? (local?L"等待应用更改":online?L"等待设备确认":L"离线 · 重连后生效") :
        !os?L"等待同步":!online?L"离线 · 显示上次设置":local?L"更改仅作用于本机":L"已同步";
    group(L"当前设备",sync);
    SetRow &member=add(SR_ROW,name(slot).c_str(),os?platform(os)+L" · "+state(slot):state(slot));
    member.id=SID_DEVICE_SWITCH;member.member=slot+1;member.on=online;
    for(int i=0;i<3;++i)if(i!=slot && mi_desk_member(i))member.enabled=TRUE;
    if(!os){
        group(L"设备设置暂不可用");
        add(SR_ROW,L"核对设备版本",L"请更新这台电脑的 OrbitHub 并保持在线");
        return n;
    }
    group(L"工具台");
    pref(MI_DEVICE_HOVER,L"悬停位置");
    pref(MI_DEVICE_HUB_SCREENS,L"触发屏幕");
    if(os==2)pref(MI_DEVICE_MENU,L"显示菜单栏图标");
    group(L"键鼠切换",mi_desk_layout()?L"手动方向在关闭屏幕排列后生效":L"");
    pref(MI_DEVICE_HANDOFF,L"启用键鼠切换");
    pref(MI_DEVICE_HANDOFF_SCREENS,L"键鼠触边屏幕");
    pref(MI_DEVICE_EDGE,L"自动触边方向");
    pref(MI_DEVICE_CHORD_EDGE,L"按键触边方向");
    if(os==2)pref(MI_DEVICE_SWAP,L"兼容互换键位");
    group(L"显示器",L"只调整偏好，不切换输入源");
    pref(MI_DEVICE_PORT,L"共享屏连接端口");
    if(os==2){
        pref(MI_DEVICE_MIRROR,L"切回时的桌面");
        pref(MI_DEVICE_HDR,L"切回时开启 HDR");
    }
    group(L"需在设备上操作",local?L"在对应设置页面更改":L"请在目标电脑上更改");
    pref(MI_DEVICE_STARTUP,L"开机自动启动");
    pref(MI_DEVICE_LINK,L"局域网联动");
    pref(MI_DEVICE_SHELF,L"暂存区同步范围");
    add(SR_ROW,L"设备与同步",L"设置来源、配对与共享组");
    add(SR_ROW,L"显示器",L"选择共享屏、管理其他显示器");
    add(SR_ROW,L"键鼠切换",L"检测设备");
    add(SR_ROW,L"通用",os==2?L"系统权限、配置文件、更新与日志":L"更新、配置文件与日志");
    return n;
}
inline int pickDevice(HWND owner,int slot){
    int codes[3],n=0,current=-1;
    wstring captions[3];
    const WCHAR *names[3];
    for(int i=0;i<3;++i)if(mi_desk_member(i)){
        captions[n]=wstring(1,WCHAR(L'A'+i))+L"  "+name(i)+L" · "+state(i);
        names[n]=captions[n].c_str();codes[n]=i;
        if(i==slot)current=n;
        ++n;
    }
    int pick=PickBox(owner,L"选择设备",names,n,current);
    return pick>=0 && pick<n && mi_desk_member(codes[pick])?codes[pick]:slot;
}
inline int pickScreens(HWND owner,const SetRow &row){
    int slot=row.index,count=mi_device_screen_count(slot);
    if(count<=0 || count>16 || row.deviceValue<0 || (row.deviceValue>>count))return -1;
    std::vector<HubTrigger::Screen> screens;
    HubTrigger::Keys selected;
    for(int i=0;i<count;++i){
        auto r=mi_desk_screen(slot,i);
        wstring key=screenText(slot,1<<i);
        wstring info=r.w>0 && r.h>0?std::to_wstring(r.w)+L" × "+std::to_wstring(r.h):L"";
        screens.push_back({nullptr,L"",key,info,{key}});
        if(row.deviceValue&(1<<i))selected.insert(key);
    }
    HubTrigger::Draft draft(true,0,selected,screens);
    draft.handoff=row.id==SID_DEVICE_FIELD+int(MI_DEVICE_HANDOFF_SCREENS);
    if(!HubTrigger::show(owner,draft))return -1;
    int mask=0;
    for(int i=0;i<count;++i)if(screens[i].selected(draft.selected))mask|=1<<i;
    return mask;
}
inline int pick(HWND owner,const SetRow &row){
    int slot=row.index,field=row.id-SID_DEVICE_FIELD,old=row.deviceValue;
    if(isSwitch(field))return !old;
    if(field==MI_DEVICE_HANDOFF_SCREENS || field==MI_DEVICE_HUB_SCREENS)return pickScreens(owner,row);
    int values[17],count=0,current=-1;
    wstring text[17];
    const WCHAR *items[17];
    auto add=[&](int value,const wstring &label){
        if(value==old)current=count;
        text[count]=label;items[count]=text[count].c_str();values[count++]=value;
    };
    if(field==MI_DEVICE_PORT){
        add(0,port(0));
        for(int i=0;i<16;++i){
            int item=mi_device_port_code(slot,i);if(!item)break;
            add(item&255,port(item));
        }
    }else if(field==MI_DEVICE_HOVER){
        const bool mac=mi_device_os(slot)==2;
        add(0,mac?L"刘海或顶部中央":hoverNames[0]);
        if(mac)add(2,hoverNames[2]);
        else for(int i=3;i<8;++i)add(i,hoverNames[i]);
        add(1,hoverNames[1]);
    }else if(field==MI_DEVICE_MIRROR){
        add(0,L"扩展桌面");add(1,L"镜像到内建屏");
    }else if(field==MI_DEVICE_EDGE || field==MI_DEVICE_CHORD_EDGE){
        for(int i=0;i<=4;++i)add(i,handoffEdges[i]);
    }
    if(!count)return -1;
    int choice=PickBox(owner,row.label,items,count,current);
    return choice>=0 && choice<count?values[choice]:-1;
}
inline bool apply(const SetRow &row,int desired){
    if(desired<0 || desired==row.deviceValue)return true;
    int field=row.id-SID_DEVICE_FIELD;
    return row.enabled && row.token && field>=0 && field<MI_DEVICE_FIELDS &&
           mi_device_set(row.index,field,desired,row.token);
}
} // namespace OrbitDevice
