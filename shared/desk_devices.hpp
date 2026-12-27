#pragma once
#include "desk.h"
#include <array>
#include <cstdint>
#include <istream>
#include <ostream>
#include <string>
#include <tuple>

namespace desk {
// A row is owned by one installation. Only its owner can declare support,
// change the set of screens/ports, or acknowledge a native write. Each
// preference has its own logical clock, so simultaneous edits to different
// preferences (even on one offline computer) survive independently.
struct DeviceCell {
    uint64_t version=0, context=0;
    int writer=0,value=-1;
    bool confirmed=false;
    auto stamp()const{return std::make_pair(version,writer);}
    static constexpr uint64_t ceiling=uint64_t(1)<<60;
    bool assign(int slot,int next,uint64_t scope,bool applied){
        if(version>=ceiling-1)return false;
        ++version;writer=slot;value=next;context=scope;confirmed=applied;
        return true;
    }
};

struct DeviceRow {
    std::string incarnation; // randomly generated when enrolling, not a machine identifier
    int os=0,screens=0,unavailable=0; // sleeping or not yet enumerated
    bool hidden(int field)const{return (unavailable&(1<<field))!=0;}
    std::array<int,16> ports{};
    std::array<DeviceCell,MI_DEVICE_FIELDS> cells{};
    static bool writable(int field){return field>=0 && field<MI_DEVICE_STARTUP;}
    static bool screenField(int field){
        return field==MI_DEVICE_HUB_SCREENS || field==MI_DEVICE_HANDOFF_SCREENS;
    }
    static bool contextual(int field){
        return screenField(field) || field==MI_DEVICE_HDR || field==MI_DEVICE_MIRROR || field==MI_DEVICE_PORT;
    }
    static bool validPorts(const std::array<int,16>& codes){
        bool seen[256]={},ended=false;
        for(int code:codes){
            if(!code){ended=true;continue;}
            int id=code&255;
            if(ended || !id || seen[id] || code<0 || (code>>16)>16 || ((code>>8)&255)>3)return false;
            seen[id]=true;
        }
        return true;
    }
    bool allowed(int field,int value)const{
        if(!os || field<0 || field>=MI_DEVICE_FIELDS || value<0)return false;
        switch(field){
            case MI_DEVICE_EDGE:case MI_DEVICE_CHORD_EDGE:return value<=4;
            case MI_DEVICE_HOVER:return value<=1 || (os==2 ? value==2 : value>=3 && value<=7);
            case MI_DEVICE_HUB_SCREENS:case MI_DEVICE_HANDOFF_SCREENS:
                return screens>0 && screens<=16 && value<(1<<screens);
            case MI_DEVICE_MENU:case MI_DEVICE_SWAP:case MI_DEVICE_HDR:case MI_DEVICE_MIRROR:
                return os==2 && value<=1;
            case MI_DEVICE_PORT:
                if(!ports[0])return false;
                if(!value)return true;
                for(int entry:ports)if((entry&255)==value)return true;
                return false;
            case MI_DEVICE_SHELF:return value<=2;
            default:return value<=1;
        }
    }
    bool pending()const{
        for(auto& c:cells)if(c.value>=0 && !c.confirmed)return true;
        return false;
    }
    void write(std::ostream& out)const{
        out<<' '<<os;
        if(!os)return;
        out<<' '<<incarnation<<' '<<screens<<' '<<unavailable;
        for(int code:ports)out<<' '<<code;
        for(auto& c:cells){
            out<<' '<<c.version;
            if(c.version)out<<' '<<c.writer<<' '<<c.context<<' '<<c.value<<' '<<c.confirmed;
        }
    }
    bool read(std::istream& in,int owner,int members){
        if(!(in>>os) || os<0 || os>2)return false;
        if(!os)return true;
        if(owner>=members || !(in>>incarnation>>screens>>unavailable) || screens<0 || screens>16 ||
           unavailable<0 || unavailable>=(1<<MI_DEVICE_FIELDS) ||
           incarnation.size()!=32 || incarnation.find_first_not_of("0123456789abcdef")!=std::string::npos)return false;
        for(int& port:ports)if(!(in>>port))return false;
        if(!validPorts(ports))return false;
        for(int f=0;f<MI_DEVICE_FIELDS;++f){
            auto& c=cells[f];
            if(!(in>>c.version) || c.version>=DeviceCell::ceiling)return false;
            if(!c.version)continue;
            if(!(in>>c.writer>>c.context>>c.value>>c.confirmed) || c.writer<0 || c.writer>=members)return false;
            if(c.value==-1){
                if(!c.confirmed || c.writer!=owner || c.context)return false;
            }else if(!allowed(f,c.value) || contextual(f)!=(c.context!=0))return false;
            if(!writable(f) && (!c.confirmed || c.writer!=owner))return false;
        }
        return true;
    }
    bool merge(const DeviceRow& remote,int owner,int sender){
        if(!remote.os)return false;
        bool authority=sender==owner;
        // A relay cannot enroll a device, replace a row, spoof the target's
        // capabilities, or move a preference to different hardware.
        if(incarnation!=remote.incarnation || os!=remote.os){
            if(!authority)return false;
            *this=remote;return true;
        }
        bool changed=false;
        if(authority && (screens!=remote.screens || ports!=remote.ports)){
            screens=remote.screens;ports=remote.ports;changed=true;
        }
        if(authority && unavailable!=remote.unavailable){unavailable=remote.unavailable;changed=true;}
        for(int f=0;f<MI_DEVICE_FIELDS;f++){
            auto& cell=cells[f];
            const auto& src=remote.cells[f];
            if(!authority){
                if(!writable(f) || cell.value<0 || !allowed(f,src.value) ||
                   src.context!=cell.context || src.writer==owner ||
                   src.version>cell.version+1000000000u)continue;
            }
            if((authority && (src.context!=cell.context || (cell.value<0)!=(src.value<0))) ||
               src.stamp()>cell.stamp()){
                cell=src;
                if(!authority)cell.confirmed=false;
                changed=true;
            }else if(authority && cell.stamp()==src.stamp() && cell.value==src.value &&
                     !cell.confirmed && src.confirmed){
                cell.confirmed=true;changed=true;
            }
        }
        return changed;
    }
};

struct DeviceTable {
    std::array<DeviceRow,3> rows{};
    void write(std::ostream& out)const{
        for(auto& row:rows)row.write(out);
    }
    bool read(std::istream& in,int members){
        for(int i=0;i<3;++i)if(!rows[i].read(in,i,members))return false;
        return true;
    }
    bool merge(const DeviceTable& remote,int from){
        bool changed=false;
        for(int i=0;i<3;++i)changed|=rows[i].merge(remote.rows[i],i,from);
        return changed;
    }
};
}
