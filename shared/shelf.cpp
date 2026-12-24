#include "shelf.h"
#include "shelf_sync.hpp"
#include "monocypher/monocypher.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace shelf {
namespace {
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
struct Job { bool remove; std::string value; };
struct Config { std::string root,key,hint; };

// The worker is the only owner of Store and Sync. UI callbacks never wait
// for filesystem or network I/O. Changing the selected group invalidates
// queued work and interrupts any pending transfer before switching roots.
struct Engine {
    std::mutex lock;
    std::condition_variable signal;
    std::atomic<uint64_t> generation{0};
    Config config;
    std::deque<Job> queue;
    std::vector<Item> view;
    std::string message;
    Clock::time_point until{},errorUntil{};
    bool importing=false;
    size_t pendingLocked() const {
        return size_t(importing)+std::count_if(queue.begin(),queue.end(),
            [](const Job& job){return !job.remove;});
    }
    size_t availableLocked() const {
        if(config.root.empty() || !started)return 0;
        size_t used=std::max(queue.size(),view.size()+pendingLocked());
        return used<maxActive?maxActive-used:0;
    }
    int peers=0;
    bool permission=false,started=false,portError=false;
    uint64_t revision=0;
    void setStatus(uint64_t epoch,const std::string& text) {
        std::lock_guard<std::mutex> guard(lock);
        if(epoch!=generation || Clock::now()<errorUntil)return;
        message=text;
        until=Clock::now()+5s;
    }
    void run(uint64_t epoch,Config c) {
        auto current=[&]{return generation.load()==epoch;};
        auto status=[&](const std::string& text){setStatus(epoch,text);};
        auto root=c.root;
#ifdef _WIN32
        root+="\\";
#else
        root+="/";
#endif
        root+=c.key.empty()?"local":derive(c.key,"MonitorInput/shelf/directory/v1");
        Store store(root);
        std::unique_ptr<Sync> sync;
        auto refresh=[&]{
            auto items=store.list();
            if(sync)sync->refresh(items);
            items.erase(std::remove_if(items.begin(),items.end(),[](const Item& x){return x.removed;}),items.end());
            std::lock_guard<std::mutex> guard(lock);
            if(current()) {view.swap(items);++revision;}
        };
        if(!c.key.empty())sync.reset(new Sync(c.key,store,{current,refresh,status}));
        Clock::time_point sweep{},allGroups{};
        while(current()) {
            if(Clock::now()>=allGroups) {
                Store::cleanupAll(c.root);
                allGroups=Clock::now()+30min;
            }
            if(Clock::now()>=sweep) {
                store.cleanup();
                refresh();
                sweep=Clock::now()+5min;
            }
            Job job{};
            {
                std::unique_lock<std::mutex> guard(lock);
                if(!current())break;
                if(!queue.empty()) {
                    job=std::move(queue.front());
                    queue.pop_front();
                    importing=!job.remove;
                }
                c.hint=config.hint;
            }
            if(!job.value.empty()) {
                status(job.remove?"正在移除":"正在暂存文件");
                errno=0;
                bool ok=job.remove?store.remove(job.value):store.ingest(randomId(),job.value,current);
                bool denied=!ok && !job.remove && (errno==EACCES || errno==EPERM);
                if(ok)refresh();
                std::lock_guard<std::mutex> guard(lock);
                importing=false;
                if(!current())break;
                // Keep a failed import visible when the next item in a
                // multi-file drop succeeds, including during peer updates.
                if(!ok || Clock::now()>=errorUntil) {
                    permission=denied;
                    message=ok?(job.remove?"已移除暂存副本":sync?"已暂存，等待同步":"已暂存到本机"):
                        denied?"文件读取权限不足":job.remove?"无法移除，请重试":"有文件未暂存，请检查类型、大小和剩余空间";
                    until=Clock::now()+5s;
                    if(!ok)errorUntil=until;
                }
            }
            if(sync && current()) {
                sync->tick(c.hint);
                std::lock_guard<std::mutex> guard(lock);
                if(!current())break;
                peers=sync->peers();
                portError=!sync->ready();
            }
            std::unique_lock<std::mutex> guard(lock);
            auto wait=sync?40ms:30000ms;
            signal.wait_for(guard,wait,[&]{return !current() || !queue.empty();});
        }
    }
    void worker() {
        for(;;) {
            Config c;
            uint64_t epoch;
            {
                std::unique_lock<std::mutex> guard(lock);
                signal.wait(guard,[&]{return !config.root.empty();});
                c=config;
                epoch=generation;
            }
            try { run(epoch,std::move(c)); }
            catch(...) {
                setStatus(epoch,"暂存服务异常，正在重试");
                std::unique_lock<std::mutex> guard(lock);
                importing=false;
                signal.wait_for(guard,2s,[&]{return generation!=epoch;});
            }
        }
    }
    void select(Config c) {
        std::lock_guard<std::mutex> guard(lock);
        if(config.root==c.root && config.key==c.key && (started || c.root.empty())) {
            config.hint=c.hint;
            return;
        }
        ++generation;
        config=std::move(c);
        queue.clear();view.clear();message.clear();
        peers=0;permission=false;portError=false;errorUntil={};
        ++revision;
        if(!started && !config.root.empty()) {
            try {
                std::thread([this]{worker();}).detach();
                started=true;
            } catch(...) {
                message="暂存服务启动失败";
                until=Clock::now()+5s;
            }
        }
        signal.notify_one();
    }
    int submit(bool remove,const char* value) {
        if(!value || !*value || strlen(value)>32768)return 0;
        std::lock_guard<std::mutex> guard(lock);
        if(config.root.empty() || !started || queue.size()>=maxActive)return 0;
        if(remove && std::none_of(view.begin(),view.end(),[&](const Item& f){return f.id==value;}))return 0;
        queue.push_back({remove,value});
        signal.notify_one();
        return 1;
    }
};
// Keep synchronization primitives alive until process exit. Stopping a UI
// does not block it on a copy. A later restart uses a fresh generation.
Engine& engine(){static auto* instance=new Engine;return *instance;}
struct Snapshot { std::vector<Item> items;uint64_t epoch=0; };
thread_local Snapshot snapshot;
const Item* at(int index) {
    return snapshot.epoch==engine().generation && index>=0 && size_t(index)<snapshot.items.size()?
           &snapshot.items[size_t(index)]:nullptr;
}
std::string canonical(const char* key) {
    if(!key || strlen(key)!=32)return {};
    std::string s(key);
    for(auto& ch:s)if(ch>='A' && ch<='F')ch=char(ch-'A'+'a');
    return hexId(s)?s:std::string{};
}
}
}

using namespace shelf;
extern "C" {
const char* mi_shelf_pair_key(const char* code) {
    if(!code || strlen(code)!=20 || strspn(code,"0123456789ABCDEF")!=20)return nullptr;
    static thread_local std::string key;
    try {key=derive(code,"MonitorInput/shelf/paired/v1");return key.c_str();}catch(...){return nullptr;}
}
const char* mi_shelf_new_key(void) {
    static thread_local std::string key;
    try {key=randomId();return key.c_str();}catch(...){return nullptr;}
}
int mi_shelf_valid_key(const char* key){return !canonical(key).empty();}
void mi_shelf_configure(const char* root,const char* key,const char* hint) {
    if(!root || !*root || !key || (*key && !mi_shelf_valid_key(key))) {mi_shelf_stop();return;}
    engine().select({root,canonical(key),hint?hint:""});
}
void mi_shelf_stop(void){engine().select({});}
int mi_shelf_available(void) {
    auto& s=engine();
    std::lock_guard<std::mutex> guard(s.lock);
    return int(s.availableLocked());
}
int mi_shelf_pending_imports(void) {
    auto& s=engine();
    std::lock_guard<std::mutex> guard(s.lock);
    return int(s.pendingLocked());
}
int mi_shelf_add(const char* path){return engine().submit(false,path);}
int mi_shelf_remove(const char* id){return engine().submit(true,id);}
int mi_shelf_count(void) {
    auto& state=engine();
    std::lock_guard<std::mutex> guard(state.lock);
    snapshot.items=state.view;
    snapshot.epoch=state.generation.load();
    return int(snapshot.items.size());
}
const char* mi_shelf_id(int i){auto f=at(i);return f?f->id.c_str():nullptr;}
const char* mi_shelf_path(int i){auto f=at(i);return f?f->path.c_str():nullptr;}
const char* mi_shelf_name(int i){auto f=at(i);return f?f->name.c_str():nullptr;}
uint64_t mi_shelf_size(int i){auto f=at(i);return f?f->size:0;}
int mi_shelf_peers(void){auto& s=engine();std::lock_guard<std::mutex> guard(s.lock);return s.peers;}
int mi_shelf_needs_access(void){auto& s=engine();std::lock_guard<std::mutex> guard(s.lock);return s.permission;}
uint64_t mi_shelf_revision(void){auto& s=engine();std::lock_guard<std::mutex> guard(s.lock);return s.revision;}
const char* mi_shelf_status(void){
    static thread_local std::string result;
    auto& s=engine();
    std::lock_guard<std::mutex> guard(s.lock);
    if(Clock::now()<s.until && !s.message.empty()) result=s.message;
    else if(s.portError) result="同步端口 47824 被占用";
    else if(!s.config.key.empty() && !s.peers) result="等待其他设备上线";
    else result="";
    return result.c_str();
}
}
