// Real C ABI with a private, offline profile, plus three independent replicas.
// No live settings, displays, HID, clipboard or register access.
#ifndef MI_SHELF_TEST
#error Must use loopback-only transport
#endif
#include "../shared/desk_model.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
using namespace desk;

static void init(Model& m,char name,int role){
    m.init(string(32,name),1,1,2);m.changeRole(role,string(32,'d'));
}
static void enroll(Model& m,int os){
    int me=m.self();
    auto& row=m.data.devices.rows[me];
    row.os=os;row.incarnation=string(32,char('1'+me));row.screens=2;
    row.ports={15+3*256,16+256};
    for(int f=0;f<MI_DEVICE_FIELDS;++f)if(row.allowed(f,0))
        assert(row.cells[f].assign(me,0,DeviceRow::contextual(f)?99:0,true));
}
static void replicas(){
    Model a,b,c;
    init(a,'a',MI_DESK_HOST);init(b,'b',MI_DESK_FOLLOW);init(c,'c',MI_DESK_FOLLOW);
    assert(a.receive(b.payload()) && a.receive(c.payload()));
    assert(b.receive(a.payload()) && c.receive(a.payload()));
    enroll(a,1);enroll(b,2);enroll(c,1);
    auto exchange=[&]{
        const string x=a.payload(),y=b.payload(),z=c.payload();
        assert(a.receive(y) && a.receive(z) && b.receive(x) && b.receive(z) && c.receive(x) && c.receive(y));
    };
    exchange();
    auto mac=[](Model& m)->DeviceRow&{return m.data.devices.rows[1];};
    auto old=b.payload();
    // Two machines edit the same temporarily offline Mac. An older owner
    // heartbeat cannot overwrite either unacknowledged preference.
    assert(mac(a).cells[MI_DEVICE_HDR].assign(0,1,99,false));
    assert(mac(c).cells[MI_DEVICE_HOVER].assign(2,2,0,false));
    assert(a.receive(c.payload()) && c.receive(a.payload()) && a.receive(old));
    assert(mac(a).pending() && mac(c).pending());
    assert(b.receive(a.payload()));
    assert(mac(b).pending() && mac(b).cells[MI_DEVICE_HDR].value==1 && mac(b).cells[MI_DEVICE_HOVER].value==2);
    mac(b).cells[MI_DEVICE_HDR].confirmed=true;
    assert(a.receive(b.payload()) && mac(a).pending());
    mac(b).cells[MI_DEVICE_HOVER].confirmed=true;
    exchange();exchange();
    assert(!mac(a).pending() && !mac(b).pending() && !mac(c).pending());
    // Same-field races have a deterministic winner. Another device may
    // relay an edit but may not acknowledge it for the target.
    assert(mac(a).cells[MI_DEVICE_EDGE].assign(0,3,0,false));
    assert(mac(c).cells[MI_DEVICE_EDGE].assign(2,4,0,true));
    exchange();
    assert(mac(a).cells[MI_DEVICE_EDGE].value==4 && mac(a).pending());
    assert(mac(b).cells[MI_DEVICE_EDGE].value==4 && mac(b).pending());
    mac(b).cells[MI_DEVICE_EDGE].confirmed=true;
    exchange();assert(!mac(a).pending() && !mac(c).pending());
    // Context changes invalidate pending requests. No stale screen indexes.
    assert(mac(a).cells[MI_DEVICE_HUB_SCREENS].assign(0,2,99,false));
    assert(mac(b).cells[MI_DEVICE_HUB_SCREENS].assign(1,1,100,true));
    exchange();
    assert(mac(a).cells[MI_DEVICE_HUB_SCREENS].value==1 && !mac(a).pending());
    assert(mac(b).cells[MI_DEVICE_HUB_SCREENS].value==1);
    // A row's incarnation changes when its owner re-enrolls.
    const auto oldEdit=a.payload();
    mac(b).incarnation=string(32,'8');
    assert(b.receive(oldEdit) && mac(b).incarnation==string(32,'8'));
    assert(mac(a).cells[MI_DEVICE_STARTUP].assign(0,1,0,false));
    Message bad;assert(!bad.decode(a.payload()));
    assert(a.receive(b.payload()));
    auto wire=a.payload();
    Message msg;
    assert(msg.decode(wire) && msg.extended);
    auto bare=wire.substr(0,wire.find('\n'));
    assert(msg.decode(bare) && !msg.extended && c.receive(bare) && c.legacy[0]);
    assert(c.receive(wire) && !c.legacy[0]);
    assert(!msg.decode(wire+" junk") && !msg.decode(bare+"\nP2 2 00 -1"));
    // Make sure the maximum geometry, node label, settings and display
    // names fit even for a three-member profile using Chinese labels.
    a.own.name=string(96,'a');a.own.screens.assign(16,{-12000,-12000,16384,16384});
    string longName,shortName;
    for(int i=0;i<47;++i)longName+="图";
    for(int i=0;i<23;++i)shortName+="字";
    for(int i=1;i<=16;i++)assert(a.data.labels.set("LHC907D",i,longName,shortName,0));
    assert(a.data.labels.set("LHC907D",0,longName,"",0));
    wire=a.payload();
    assert(wire.size()<16384 && msg.decode(wire));
    a.changeRole(MI_DESK_LOCAL,"");
    assert(!a.data.devices.rows[0].os && !a.data.devices.rows[1].os && a.data.labels.screen.empty());
}

static void native(){
    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/("Orbit-native-"+shelf::randomId());
    string path=(dir/"Shelf").u8string();
    auto start=[&]{mi_desk_configure(path.c_str(),"","","Test",1,1,2,"");};
    start();
    assert(!mi_device_token(0,MI_DEVICE_HOVER));
    assert(mi_device_sync(MI_DEVICE_HANDOFF,0,"")==0);
    assert(mi_device_os(0)>0 && mi_device_os(1)==0);
    auto token=mi_device_token(0,MI_DEVICE_HANDOFF);
    assert(token && !mi_device_set(1,MI_DEVICE_HANDOFF,1,token));
    assert(!mi_device_set(0,MI_DEVICE_HANDOFF,2,token));
    assert(mi_device_set(0,MI_DEVICE_HANDOFF,1,token));
    assert(!mi_device_set(0,MI_DEVICE_HANDOFF,0,token) && mi_device_pending(0));
    assert(mi_device_sync(MI_DEVICE_HANDOFF,0,"")==1 && mi_device_pending(0));
    mi_desk_stop();start();
    assert(mi_device_get(0,MI_DEVICE_HANDOFF)==1 && mi_device_pending(0));
    assert(mi_device_sync(MI_DEVICE_HANDOFF,0,"")==1 && mi_device_sync(MI_DEVICE_HANDOFF,1,"")==1);
    assert(!mi_device_pending(0) && mi_device_sync(MI_DEVICE_HANDOFF,0,"")==0);
    assert(mi_device_sync(MI_DEVICE_STARTUP,1,"")==1 && !mi_device_token(0,MI_DEVICE_STARTUP));
    assert(mi_device_sync(MI_DEVICE_HOVER,0,"")==0);
    assert(!mi_device_set(0,MI_DEVICE_HOVER,mi_device_os(0)==1?2:7,mi_device_token(0,MI_DEVICE_HOVER)));
    mi_device_screen_count_sync(2);
    const string screen="TEST-PRIVATE-ID-"+string(9000,'z');
    assert(mi_device_sync(MI_DEVICE_HUB_SCREENS,0,screen.c_str())==0);
    token=mi_device_token(0,MI_DEVICE_HUB_SCREENS);
    assert(!mi_device_set(0,MI_DEVICE_HUB_SCREENS,4,token));
    assert(mi_device_set(0,MI_DEVICE_HUB_SCREENS,2,token));
    assert(mi_device_sync(MI_DEVICE_HUB_SCREENS,0,"new screen")==0 && !mi_device_pending(0));
    const int ports[]={15+3*256,16+256};
    assert(mi_device_port_sync(0,"AAA0001",ports,2)==0 && mi_device_port_code(0,0)==ports[0]);
    token=mi_device_token(0,MI_DEVICE_PORT);
    assert(!mi_device_set(0,MI_DEVICE_PORT,17,token) && mi_device_set(0,MI_DEVICE_PORT,15,token));
    assert(mi_device_port_sync(0,"AAA0001",ports,2)==15);
    assert(mi_device_port_sync(-1,"",nullptr,0)==-1 && mi_device_pending(0));
    const int relabelled[]={16+2*256+65536,15+256};
    assert(mi_device_port_sync(0,"AAA0001",relabelled,2)==15);
    assert(mi_device_port_sync(0,"BBB0002",ports,2)==0 && !mi_device_pending(0));
    assert(mi_device_port_sync(-1,"",nullptr,0)==-1 && !mi_device_token(0,MI_DEVICE_PORT));
    assert(!mi_desk_label_set("AAA0001",0,"Display",""));
    auto key=shelf::randomId();
    mi_desk_configure(path.c_str(),key.c_str(),"","Test",1,1,2,"");
    assert(mi_desk_set_role(MI_DESK_HOST));
    assert(!mi_device_set(0,MI_DEVICE_HANDOFF,1,token));
    mi_desk_label_screen("AAA0001");
    assert(mi_desk_label_set("AAA0001",0,"Display",""));
    assert(mi_desk_label_set("AAA0001",15,"USB-C","C"));
    assert(mi_device_sync(MI_DEVICE_EDGE,3,"")==3);
    assert(mi_device_sync(MI_DEVICE_HUB_SCREENS,0,"")==-1);
    mi_device_screen_count_sync(2);
    assert(mi_device_sync(MI_DEVICE_HUB_SCREENS,0,screen.c_str())==0);
    mi_desk_stop();start();
    assert(mi_desk_role()==MI_DESK_HOST && mi_device_get(0,MI_DEVICE_EDGE)==3);
    assert(string(mi_desk_label_get("AAA0001",15,1))=="C");
    mi_desk_label_screen("BBB0002");
    assert(string(mi_desk_label_get("AAA0001",0,0)).empty());
    mi_desk_stop();
    std::ifstream in(dir/"OrbitDesk.v1");
    string raw;assert(std::getline(in,raw) && raw.find("TEST-PRIVATE-ID")==string::npos);
    in.close();
    std::ifstream extra(dir/"OrbitDevices.v1");
    assert(std::getline(extra,raw) && raw.find("TEST-PRIVATE-ID")==string::npos);extra.close();
    { std::ofstream bad(dir/"OrbitDevices.v1");bad<<"truncated"; }
    start();assert(mi_desk_role()==MI_DESK_HOST && mi_desk_self()==0);
    assert(mi_device_get(0,MI_DEVICE_EDGE)==-1);
    mi_desk_stop();
    fs::remove_all(dir);
}
int main(){
    replicas();native();
    std::cout<<"Device settings: concurrent offline edits, native acknowledgments, restart, stale screen and pair isolation passed.\n";
}
