// The real settings file, mirror and C ABI in a temporary profile. No HID,
// real registry/defaults, OS clipboard, installed monitors or remote traffic.
#ifndef MI_SHELF_TEST
#error Compile with -DMI_SHELF_TEST for loopback-only sockets
#endif
#include "../shared/desk.h"
#include "../shared/desk_model.hpp"
#include "../shared/handoff.h"
#include "../shared/hub_layout.h"
#include "../shared/shelf_sync.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <fstream>

int main(){
    namespace fs=std::filesystem;
    auto folder=fs::temp_directory_path()/("Orbit-test-"+shelf::randomId());
    auto root=(folder/"Shelf").u8string();
    auto configure=[&](const std::string& secret){
        mi_desk_configure(root.c_str(),secret.c_str(),"","MacBook",MI_VERTICAL,1,2);
    };
    configure("");
    assert(mi_desk_self()==0 && !mi_desk_prompt() && mi_desk_count()==2);
    MIDeskPrefs p{MI_HUB_DEFAULT_ORDER,2,1,0,1};
    assert(!mi_desk_prefs(&p));
    assert(mi_desk_set_role(MI_DESK_LOCAL) && mi_desk_set_count(3));
    {
        // Simulate a destination the app cannot replace, without changing
        // platform permissions. No failed edit may alter the live route.
        const auto settings=folder/"OrbitDesk.v1",backup=folder/"old";
        fs::rename(settings,backup);
        fs::create_directory(settings);
        auto expected=mi_desk_route(0,0,0);
        assert(!mi_desk_set_channel(0,MI_DESK_MOUSE,3));
        assert(!mi_desk_set_role(MI_DESK_FOLLOW) && mi_desk_role()==MI_DESK_LOCAL);
        assert(!mi_desk_set_count(2) && mi_desk_count()==3);
        assert(!mi_desk_set_model(MI_DESK_MOUSE,MI_MASTER3));
        assert(!mi_desk_set_layout(1) && !mi_desk_layout());
        auto now=mi_desk_route(0,0,0);
        assert(now.slot==expected.slot && now.ml==expected.ml && now.mt==expected.mt && now.mouse==expected.mouse);
        assert(std::string(mi_desk_status()).find("无法保存")!=std::string::npos);
        fs::remove(settings);
        fs::rename(backup,settings);
        // An explicit retry shouldn't wait for the background backoff.
        assert(mi_desk_set_count(3));
        assert(std::string(mi_desk_status()).find("无法保存")==std::string::npos);
    }
    assert(mi_desk_set_channel(2,MI_DESK_MOUSE,2));
    assert(mi_desk_channel(1,MI_DESK_MOUSE)==3 && mi_desk_channel(1,MI_DESK_KEYBOARD)==1);
    assert(mi_desk_set_channel(1,MI_DESK_MOUSE,2));
    assert(mi_desk_set_model(MI_DESK_MOUSE,MI_MASTER3));
    assert(mi_desk_set_channel(0,MI_DESK_MOUSE,3));
    assert(mi_desk_set_model(MI_DESK_MOUSE,MI_VERTICAL) && mi_desk_channel(0,MI_DESK_MOUSE)==1);
    assert(mi_desk_set_model(MI_DESK_KEYBOARD,MI_MX_KEYS));
    assert(mi_desk_set_channel(0,MI_DESK_KEYBOARD,3));
    assert(mi_desk_set_model(MI_DESK_KEYBOARD,MI_K380) && mi_desk_channel(0,MI_DESK_KEYBOARD)==2);
    assert(!mi_desk_set_channel(-1,1,1) && !mi_desk_set_channel(0,2,4));
    assert(!mi_desk_set_model(MI_DESK_KEYBOARD,MI_MASTER3));
    assert(mi_desk_set_count(2));
    MIDeskRect screens[]={{0,0,1440,900},{-1200,-2160,3840,2160}};
    mi_desk_screens(screens,2);
    assert(mi_desk_set_layout(1));
    // Leaving map mode restores native directions, entering it again
    // must reapply the mapped flags, not overwrite them with local choices.
    MIDeskTriggers triggers{3,0,1,0,1,14,3};
    assert(!mi_desk_triggers(&triggers));
    triggers.edge=0; triggers.chordEdge=1;
    assert(!mi_desk_triggers(&triggers));
    assert(mi_desk_set_layout(0));
    triggers.edge=3;triggers.chordEdge=0;
    assert(!mi_desk_triggers(&triggers) && triggers.edge==3 && !triggers.chordEdge);
    assert(mi_desk_set_layout(1) && mi_desk_triggers(&triggers));
    assert(!triggers.edge && triggers.chordEdge);
    auto revision=mi_desk_revision();
    auto before=mi_desk_bounds(1);
    MIDeskRect preview[3]{};
    assert(!mi_desk_preview_layout(-1,1200,-910,preview,3));
    assert(!mi_desk_preview_layout(2,1200,-910,preview,3));
    assert(!mi_desk_preview_layout(1,1200,-910,nullptr,3));
    assert(!mi_desk_preview_layout(1,1200,-910,preview,1));
    assert(mi_desk_preview_layout(1,1200,-910,preview,3)==2);
    auto proposal=preview[1];
    assert(proposal.x==1200 && proposal.y==-900 && proposal.w==before.w);
    assert(mi_desk_revision()==revision && mi_desk_bounds(1).x==before.x);
    assert(mi_desk_move(1,1200,-910));
    assert(mi_desk_bounds(1).x==proposal.x && mi_desk_bounds(1).y==proposal.y);
    auto top=mi_desk_route(3,500,-2160);
    assert(top.slot==1 && top.ml==1 && top.mt==2 && top.kl==2 && top.kt==1);
    assert(mi_desk_route(3,500,0).slot==-1 && mi_desk_route(4,500,-1).slot==-1);
    assert(mi_desk_route(3,-1000,-2160).slot==-1);
    assert(!mi_desk_prefs(&p));
    p.units=3;
    assert(!mi_desk_prefs(&p));
    assert(mi_desk_collapse(0)==0 && mi_desk_limit(50)==50);
    mi_desk_stop();
    configure("");
    p.units=2;
    assert(mi_desk_prefs(&p) && p.units==3);
    assert(mi_desk_collapse(1)==0 && mi_desk_limit(10)==50);
    assert(mi_desk_role()==MI_DESK_LOCAL && mi_desk_route(3,500,-2160).slot==1);
    assert(mi_desk_set_model(MI_DESK_MOUSE,MI_MASTER3) && mi_desk_channel(0,MI_DESK_MOUSE)==3);
    assert(mi_desk_set_model(MI_DESK_KEYBOARD,MI_MX_KEYS) && mi_desk_channel(0,MI_DESK_KEYBOARD)==3);
    auto key=shelf::randomId();
    configure(key);
    assert(mi_desk_set_role(MI_DESK_HOST));
    assert(mi_desk_route(0,0,0).slot==-1 && mi_desk_probe_route().slot==1);
    mi_desk_clip_toggle(2,0);
    assert(mi_desk_clip(7)==5 && mi_desk_clip(2)==0);
    mi_desk_clip_toggle(2,1);
    assert(mi_desk_clip(0)==0 && mi_desk_clip(5)==5);
    configure(shelf::randomId());
    assert(mi_desk_role()==MI_DESK_UNSET && mi_desk_prompt() && !mi_desk_prompt());
    assert(mi_desk_set_role(MI_DESK_FOLLOW) && mi_desk_self()==-1);
    mi_desk_stop();
    configure("");
    assert(mi_desk_role()==MI_DESK_FOLLOW && mi_desk_self()==-1 && mi_desk_route(0,0,0).slot==-1);
    mi_desk_stop();
    std::ifstream f(folder/"OrbitDesk.v1");
    std::string raw;
    assert(std::getline(f,raw) && raw.find(key)==std::string::npos);
    f.close();

    // Seed a prior installation without using the network, then let the
    // real C ABI save/reload it. A known rival must survive that round trip.
    desk::Model owner,peer,rival;
    owner.init(std::string(32,'a'),MI_VERTICAL,1,2);
    peer.init(std::string(32,'b'),MI_MASTER3,3,1);
    rival.init(std::string(32,'c'),MI_VERTICAL,2,1);
    const std::string trust(32,'e');
    owner.changeRole(MI_DESK_HOST,trust);peer.changeRole(MI_DESK_FOLLOW,trust);
    rival.changeRole(MI_DESK_HOST,trust);
    assert(owner.receive(peer.payload()) && peer.receive(owner.payload()));
    assert(!owner.receive(rival.payload()) && owner.conflict);
    auto seed=[&](const desk::Model& m,bool suffix){
        std::ofstream out(folder/"OrbitDesk.v1",std::ios::binary|std::ios::trunc);
        out.imbue(std::locale::classic());
        out<<"OrbitDesk1 "<<m.role<<' '<<std::quoted(m.trust)<<' '<<m.conflict;
        m.own.write(out);m.cfg.write(out);
        out<<" 0 0 0";
        if(suffix)out<<" R1 1 "<<rival.own.id;
        assert(out.good());
    };
    seed(owner,true);
    configure("");
    assert(mi_desk_role()==MI_DESK_HOST && mi_desk_route(0,0,0).slot==-1);
    mi_desk_screens(screens,2);
    mi_desk_stop();
    std::ifstream saved(folder/"OrbitDesk.v1",std::ios::binary);
    assert(std::getline(saved,raw) && raw.find(" R1 1 "+rival.own.id)!=std::string::npos);
    saved.close();
    configure("");
    assert(mi_desk_route(0,0,0).slot==-1);
    assert(mi_desk_set_role(MI_DESK_HOST) && mi_desk_route(0,0,0).slot==1);
    assert(mi_desk_member(1));
    mi_desk_stop();
    seed(owner,false); // a pre-extension conflict still permits manual recovery
    configure("");
    assert(mi_desk_role()==MI_DESK_HOST && mi_desk_route(0,0,0).slot==-1);
    assert(mi_desk_set_role(MI_DESK_HOST));
    mi_desk_stop();
    seed(peer,false);
    configure("");
    assert(mi_desk_role()==MI_DESK_FOLLOW && mi_desk_self()==1);
    configure(""); // a regular tick does not request a seed
    assert(mi_desk_self()==1);
    assert(mi_desk_set_role(MI_DESK_FOLLOW) && mi_desk_self()==-1);
    mi_desk_stop();
    configure("");
    assert(mi_desk_role()==MI_DESK_FOLLOW && mi_desk_self()==-1);
    mi_desk_stop();
    fs::remove_all(folder);
    std::cout<<"Profile restart, independent mouse/keyboard channels, stacked 4K display and consent passed.\n";
}
