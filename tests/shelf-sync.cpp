// Exercise the production TCP protocol on private loopback ports. Compiling
// without the test transport is deliberately forbidden. No real broadcasts.
#ifndef MI_SHELF_TEST
#error Build this test and shelf_sync.cpp with -DMI_SHELF_TEST
#endif
#include "../shared/shelf.h"
#include "../shared/shelf_sync.hpp"
#include <algorithm>
#include <cassert>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <thread>

using namespace std::chrono_literals;
using namespace shelf;
namespace fs=std::filesystem;
using std::string;

struct Temp {
    fs::path path=fs::temp_directory_path()/("hub-sync-"+randomId());
    Temp() { if(!fs::create_directory(path))throw std::runtime_error("fresh test root required"); }
    ~Temp() {std::error_code ignored;fs::remove_all(path,ignored);}
};
void save(const fs::path& path,const string& bytes) {
    std::ofstream out(path,std::ios::binary);
    out.write(bytes.data(),std::streamsize(bytes.size()));
    assert(out);
}
string readFile(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    assert(in);
    return string(std::istreambuf_iterator<char>(in),{});
}
template<class F> void waitFor(F pred) {
    auto end=std::chrono::steady_clock::now()+14s;
    while(!pred() && std::chrono::steady_clock::now()<end)std::this_thread::sleep_for(30ms);
    assert(pred());
}
struct Node {
    Store store;
    std::atomic<bool> running{false};
    std::atomic<int> live{0},dead{0},online{0};
    std::thread worker;
    explicit Node(const fs::path& path):store(path.u8string()){}
    ~Node(){stop();}
    void start(string key,Network net) {
        running=true;
        worker=std::thread([this,key,net] {
            std::unique_ptr<Sync> sync;
            auto refresh=[&]{
                auto items=store.list();
                sync->refresh(items);
                int count=0;
                for(auto& item:items)if(!item.removed)++count;
                live=count;
                dead=int(items.size())-count;
            };
            sync.reset(new Sync(key,store,{[this]{return running.load();},refresh,[](const string&){}},net));
            refresh();
            while(running) {
                sync->tick("");
                assert(sync->ready());
                online=sync->peers();
                std::this_thread::sleep_for(10ms);
            }
        });
    }
    void stop(){ running=false; if(worker.joinable())worker.join(); }
};
int main(){
    auto key=string(mi_shelf_pair_key("0123456789ABCDEF0123"));
    assert(key==mi_shelf_pair_key("0123456789ABCDEF0123") && mi_shelf_valid_key(key.c_str()));
    assert(mi_shelf_pair_key("")==nullptr && !mi_shelf_valid_key("invalid"));
    string other=mi_shelf_new_key();
    assert(other.size()==32 && other!=key && other!=mi_shelf_new_key());
    Temp temp;
    auto input=temp.path/fs::u8path("桌面 报告.txt"),empty=temp.path/"empty.bin";
    string payload(384*1024+7,0);
    for(size_t i=0;i<payload.size();++i)payload[i]=char(i*13+73);
    save(input,payload);save(empty,"");
    // The native facade queues local work and invalidates stale selections
    // across settings changes. Local items never enter a new group.
    auto root=(temp.path/"facade").u8string();
    mi_shelf_configure(root.c_str(),"","");
    assert(mi_shelf_available()==128 && mi_shelf_pending_imports()==0);
    assert(mi_shelf_add((temp.path/"missing").u8string().c_str())==1);
    assert(mi_shelf_add(input.u8string().c_str())==1);
    waitFor([] {return mi_shelf_count()==1 && mi_shelf_pending_imports()==0;});
    assert(mi_shelf_available()==127);
    assert(string(mi_shelf_status()).find("未暂存")!=string::npos);
    assert(mi_shelf_size(0)==payload.size() && readFile(fs::u8path(mi_shelf_path(0)))==payload);
    string local=mi_shelf_id(0);
    mi_shelf_configure(root.c_str(),key.c_str(),"");
    assert(!mi_shelf_id(0) && !mi_shelf_remove(local.c_str()));
    assert(mi_shelf_count()==0);
    mi_shelf_configure(root.c_str(),"","");
    waitFor([] {return mi_shelf_count()==1;});
    assert(mi_shelf_remove(local.c_str())==1);
    waitFor([] {return mi_shelf_count()==0;});
    mi_shelf_stop();
    assert(mi_shelf_available()==0 && !mi_shelf_add(input.u8string().c_str()) && readFile(input)==payload);
    std::cout<<"Local snapshot, add, remove, restart and group isolation passed."<<std::endl;

    Node a(temp.path/"A"),b(temp.path/"B"),c(temp.path/"C"),d(temp.path/"D");
    auto big=randomId(),zero=randomId(),third=randomId();
    assert(a.store.ingest(big,input.u8string()));
    assert(b.store.ingest(zero,empty.u8string()));
    uint16_t start=uint16_t(19000+std::random_device{}()%18000);
    auto net=[&](int index) {
        Network n;
        n.port=uint16_t(start+index);
        for(int i=0;i<4;++i)if(i!=index)n.loopback.push_back(uint16_t(start+i));
        return n;
    };
    a.start(key,net(0));b.start(key,net(1));d.start(other,net(3));
    waitFor([&]{return a.live==2 && b.live==2;});
    // Late join with a same-name different object, and a wrong-key endpoint.
    assert(c.store.ingest(third,input.u8string()));
    c.start(key,net(2));
    waitFor([&]{return a.live==3 && b.live==3 && c.live==3 && a.online==2 && b.online==2 && c.online==2;});
    assert(d.live==0 && d.online==0);
    a.stop();b.stop();c.stop();d.stop();
    for(Node* n:{&a,&b,&c}) {
        auto items=n->store.list();
        assert(items.size()==3);
        for(auto& file:items) {
            assert(file.id==big || file.id==zero || file.id==third);
            assert(!file.removed && readFile(fs::u8path(file.path))==(file.id==zero?"":payload));
        }
    }
    std::cout<<"Authenticated three-way merge, late join, empty and multi-block files, same names and outsider isolation passed."<<std::endl;
    assert(a.store.remove(big));
    // Simulate reconnect after a removal. New ports avoid OS TIME_WAIT.
    start+=8;
    a.start(key,net(0));b.start(key,net(1));
    waitFor([&]{return b.dead==1 && b.live==2;});
    a.stop();
    c.start(key,net(2));
    waitFor([&]{return c.dead==1 && c.live==2;});
    b.stop();c.stop();
    assert(readFile(input)==payload);
    std::cout<<"Offline removal forwarded to the third peer without touching originals."<<std::endl;
}
