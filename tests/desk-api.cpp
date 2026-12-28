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
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <thread>

static std::atomic<int> sampling{0};
static int keyboardSample(){
    // Re-enter the API to verify metadata enumeration never holds the desk
    // mutex. Disabling while in flight must cancel this old observation.
    assert(mi_desk_self()==1);
    mi_desk_k380_watch(nullptr);
    ++sampling;
    return MI_K380_CONNECTED;
}

int main(){
    namespace fs=std::filesystem;
    auto folder=fs::temp_directory_path()/("Orbit-test-"+shelf::randomId());
    auto root=(folder/"Shelf").u8string();
    const std::string firstPeer(32,'A'),secondPeer(32,'B');
    const char* binding=firstPeer.c_str();
    auto configure=[&](const std::string& secret){
        mi_desk_configure(root.c_str(),secret.c_str(),"","MacBook",MI_VERTICAL,1,2,binding);
    };
    configure("");
    mi_desk_k380_report(MI_K380_CONNECTED);
    assert(mi_desk_k380_location(1)==MI_K380_LOCATION_UNKNOWN);
    assert(mi_desk_self()==0 && !mi_desk_prompt() && mi_desk_count()==2);
    MIDeskPrefs p{MI_HUB_DEFAULT_ORDER,2,1,0,1};
    assert(!mi_desk_prefs(&p));
    assert(mi_desk_set_role(MI_DESK_LOCAL) && mi_desk_set_count(3));
    // Layout-only changes for the local voice key must not dirty a shared
    // profile. Its native position survives receiving an older saved order.
    assert(!mi_desk_prefs(&p));
    auto cleanRevision=mi_desk_revision();
    for(uint32_t order:{0x321u,0x3261u,0x6321u}){
        p.order=order;
        assert(!mi_desk_prefs(&p) && p.order==order && mi_desk_revision()==cleanRevision);
    }
    p.order=0x2163;
    assert(!mi_desk_prefs(&p));
    mi_desk_stop();configure("");
    p.order=MI_HUB_DEFAULT_ORDER;
    assert(mi_desk_prefs(&p) && p.order==0x6213);
    mi_desk_ack_prefs(&p);
    // Immediate undo after applying a remote order must not get lost.
    p.order=MI_HUB_DEFAULT_ORDER;
    assert(!mi_desk_prefs(&p));
    mi_desk_stop();configure("");
    p.order=0x213;
    assert(mi_desk_prefs(&p) && p.order==0x321);
    mi_desk_ack_prefs(&p);
    p.order=MI_HUB_DEFAULT_ORDER;
    assert(!mi_desk_prefs(&p));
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
    // Adding or hiding a third slot must not reset a stacked pair or
    // move its working trigger to another side of the desktop.
    for(int count:{3,2}){
        assert(mi_desk_set_count(count) && mi_desk_count()==count);
        assert(desk::same(mi_desk_bounds(1),proposal));
        assert(mi_desk_route(3,500,-2160).slot==1);
        if(count==3){
            auto third=mi_desk_bounds(2);
            for(int i=0;i<2;++i)assert(!desk::Model::overlaps(third,mi_desk_bounds(i)));
            assert(desk::Model::touches(third,mi_desk_bounds(0)) ||
                   desk::Model::touches(third,mi_desk_bounds(1)));
        }
    }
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
    // Confirm a just-applied setting before the next poll. A quick undo
    // to the previous value is a real edit, even with no intervening tick.
    mi_desk_ack_prefs(&p);
    p.units=2;assert(!mi_desk_prefs(&p));
    mi_desk_stop();configure("");
    p.units=3;assert(mi_desk_prefs(&p) && p.units==2);
    mi_desk_ack_prefs(&p);
    assert(mi_desk_limit(10)==50 && mi_desk_limit(10)==10);
    mi_desk_stop();configure("");
    assert(mi_desk_limit(50)==10);
    assert(mi_desk_limit(50)==50);
    mi_desk_stop();configure("");
    assert(mi_desk_collapse(1)==0 && mi_desk_limit(10)==50);
    assert(mi_desk_role()==MI_DESK_LOCAL && mi_desk_route(3,500,-2160).slot==1);
    assert(mi_desk_set_model(MI_DESK_MOUSE,MI_MASTER3) && mi_desk_channel(0,MI_DESK_MOUSE)==3);
    assert(mi_desk_set_model(MI_DESK_KEYBOARD,MI_MX_KEYS) && mi_desk_channel(0,MI_DESK_KEYBOARD)==3);
    auto key=shelf::randomId();
    // The group can exist before the user has paired a clipboard peer.
    binding="";
    configure(key);assert(mi_desk_set_role(MI_DESK_HOST));
    assert(!mi_desk_clip_shared(binding));
    binding=firstPeer.c_str();configure(key);
    assert(mi_desk_clip_shared(binding));
    assert(mi_desk_set_role(MI_DESK_LOCAL));
    configure(key);
    assert(!mi_desk_clip_shared(binding) && mi_desk_clip_sync(5,binding)==5);
    assert(mi_desk_clip_toggle(2,1,binding) && mi_desk_clip(0,binding)==0);
    assert(mi_desk_set_role(MI_DESK_HOST));
    assert(mi_desk_route(0,0,0).slot==-1 && mi_desk_probe_route().slot==1);
    assert(mi_desk_clip_shared(binding));
    assert(!mi_desk_clip_shared(nullptr) && !mi_desk_clip_shared("") && mi_desk_clip(7,"")==0);
    assert(!mi_desk_clip_toggle(3,1,binding) && !mi_desk_clip_toggle(4,-1,binding));
    assert(!mi_desk_clip_toggle(2,1,secondPeer.c_str()));
    assert(mi_desk_clip(0,binding)==0 && mi_desk_clip(7,binding)==7);
    assert(mi_desk_clip_toggle(2,0,binding));
    assert(mi_desk_clip(7,binding)==5 && mi_desk_clip(2,binding)==0);
    assert(mi_desk_clip_toggle(2,1,binding));
    assert(mi_desk_clip(0,binding)==2 && mi_desk_clip_sync(1,binding)==3);
    assert(mi_desk_clip_sync(7,binding)==3 && mi_desk_clip(0,binding)==3);
    configure(""); // offline edits survive restarts, stale native values never undo them
    assert(mi_desk_clip_shared(binding) && mi_desk_clip_toggle(4,1,binding));
    mi_desk_stop();
    configure(key);
    assert(mi_desk_clip_sync(0,binding)==7);
    {
        auto path=folder/"OrbitDesk.v1",backup=folder/"saved";
        std::ifstream saved(path);
        std::string data;
        assert(std::getline(saved,data) && data.find(" C1 ")!=std::string::npos);
        assert(data.find(firstPeer)==std::string::npos && data.find(key)==std::string::npos);
        saved.close();
        fs::rename(path,backup);fs::create_directory(path);
        assert(!mi_desk_clip_toggle(1,0,binding) && mi_desk_clip(0,binding)==7);
        fs::remove(path);fs::rename(backup,path);
        assert(mi_desk_clip_toggle(1,0,binding) && mi_desk_clip(7,binding)==6);
    }
    // A replaced clipboard peer cannot inherit the persistent invitation group's grants.
    binding=secondPeer.c_str();
    configure(key);
    assert(!mi_desk_clip_shared(binding) && mi_desk_clip_sync(0,binding)==0);
    assert(!mi_desk_clip_toggle(4,0,firstPeer.c_str()));
    mi_desk_stop();configure(key);
    assert(!mi_desk_clip_shared(binding) && mi_desk_clip_sync(1,binding)==1);
    assert(mi_desk_set_role(MI_DESK_HOST) && mi_desk_clip_shared(binding));
    assert(mi_desk_clip(0,binding)==6);
    configure(shelf::randomId());
    assert(mi_desk_role()==MI_DESK_UNSET && mi_desk_prompt() && !mi_desk_prompt());
    assert(!mi_desk_clip_shared(binding) && mi_desk_clip_sync(0,binding)==0);
    assert(mi_desk_set_role(MI_DESK_HOST) && mi_desk_clip_sync(0,binding)==0);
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
    const auto trust=shelf::derive(key,"OrbitHub/desk/trust/v1");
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
    configure(key);
    assert(!mi_desk_clip_shared(binding));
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
    // 3.1.1 follower: explicit image ON and file OFF win, text was never edited.
    assert(peer.set(desk::ClipImage,{1}) && peer.set(desk::ClipFiles,{0}));
    seed(peer,false);
    configure(key);
    auto activated=desk::Clock::now();
    mi_desk_k380_watch(keyboardSample);
    for(int i=0;i<400 && !sampling;i++){
        mi_desk_k380_watch(keyboardSample); // repeated configuration is idempotent
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(sampling==1 && desk::Clock::now()-activated>=std::chrono::milliseconds(500));
    mi_desk_k380_watch(nullptr);
    assert(mi_desk_k380_location(0)==MI_K380_LOCATION_UNKNOWN);
    assert(mi_desk_clip_shared(binding) && mi_desk_clip_sync(4,binding)==1);
    assert(mi_desk_clip_sync(6,binding)==3);
    // Shared controls on an unpaired member do not grant content access.
    binding="";configure(key);
    assert(mi_desk_clip_shared(binding) && mi_desk_clip(0,binding)==1);
    assert(mi_desk_clip_toggle(2,1,binding) && mi_desk_clip(0,binding)==3);
    assert(mi_desk_clip_sync(7,binding)==0 && !mi_desk_clip_shared(nullptr));
    mi_desk_stop();configure("");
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
