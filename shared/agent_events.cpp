// Read-only, best-effort desktop integrations. No chat items, prompt text,
// previews, logs or answers are selected. Missing/incompatible schemas stay
// silent. A new source first establishes a baseline, never replays history.
#include "agent_events.h"
#include <chrono>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
struct sqlite3;
struct sqlite3_stmt;
#else
#include <sqlite3.h>
#endif

namespace {
using std::string;
struct SQLite {
#ifdef _WIN32
    HMODULE lib=LoadLibraryExW(L"winsqlite3.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    int (*open_v2)(const char*,sqlite3**,int,const char*)=nullptr;
    int (*close)(sqlite3*)=nullptr;
    int (*prepare_v2)(sqlite3*,const char*,int,sqlite3_stmt**,const char**)=nullptr;
    int (*step)(sqlite3_stmt*)=nullptr;
    int (*finalize)(sqlite3_stmt*)=nullptr;
    const unsigned char *(*column_text)(sqlite3_stmt*,int)=nullptr;
    long long (*column_int64)(sqlite3_stmt*,int)=nullptr;
    int (*bind_text)(sqlite3_stmt*,int,const char*,int,void(*)(void*))=nullptr;
    bool ready=false;
    SQLite(){
        if(!lib)return;
#define OH_LOAD(api) do { auto addr=GetProcAddress(lib,"sqlite3_" #api); if(!addr)return; std::memcpy(&api,&addr,sizeof(addr)); } while(0)
        OH_LOAD(open_v2); OH_LOAD(close); OH_LOAD(prepare_v2); OH_LOAD(step); OH_LOAD(finalize);
        OH_LOAD(column_text); OH_LOAD(column_int64); OH_LOAD(bind_text);
#undef OH_LOAD
        ready=true;
    }
    ~SQLite(){if(lib)FreeLibrary(lib);}
#else
    static constexpr bool ready=true;
#define OH_SQL(api) static constexpr auto api=sqlite3_##api
    OH_SQL(open_v2); OH_SQL(close); OH_SQL(prepare_v2); OH_SQL(step); OH_SQL(finalize);
    OH_SQL(column_text); OH_SQL(column_int64); OH_SQL(bind_text);
#undef OH_SQL
#endif
};
struct Database {
    SQLite& api;
    sqlite3* db=nullptr;
    Database(SQLite& api,const string& path):api(api){
        if(api.ready && api.open_v2(path.c_str(),&db,1,nullptr)!=0){ // SQLITE_OPEN_READONLY
            if(db)api.close(db);
            db=nullptr;
        }
    }
    ~Database(){if(db)api.close(db);}
    Database(const Database&)=delete;
};
struct Query {
    SQLite& api;
    sqlite3_stmt* stmt=nullptr;
    Query(Database& src,const char* sql):api(src.api){
        if(src.db) api.prepare_v2(src.db,sql,-1,&stmt,nullptr);
    }
    Query(const Query&)=delete;
    ~Query(){if(stmt)api.finalize(stmt);}
    int next(){return stmt?api.step(stmt):-1;}
    string text(int i)const{
        auto p=api.column_text(stmt,i);
        return p?reinterpret_cast<const char*>(p):"";
    }
    long long number(int i)const{return api.column_int64(stmt,i);}
};
constexpr int row=100,done=101;
long long nowSeconds(){
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
struct Event {string agent,kind,title,id;};
struct Session {string step;bool active,settled;};
struct Watch {
    string home;
    SQLite sql;
    std::deque<Event> pending;
    std::set<string> codexSeen;
    std::deque<string> codexOrder;
    std::map<string,Session> gravitySeen;
    long long codexStart=0;
    bool gravityReady=false;
    explicit Watch(string home):home(std::move(home)){}
    bool codex(bool titles,long long now){
        Database history(sql,home+"/.codex/thread_history_1.sqlite");
        if(!history.db)return false;
        Database state(sql,home+"/.codex/state_5.sqlite");
        if(!state.db)return false;
        Query rows(history,
            "SELECT thread_id, turn_id, status, completed_at, final_agent_item_id IS NOT NULL "
            "FROM thread_turns ORDER BY rowid DESC LIMIT 256");
        std::vector<Event> updates;
        std::set<string> seen;
        std::vector<string> accepted;
        int rc;
        while((rc=rows.next())==row){
            auto status=rows.text(2);
            if(status!="completed" && status!="failed")continue;
            auto when=rows.number(3);
            // Some builds use milliseconds, others use epoch seconds.
            if(when>100000000000LL)when/=1000;
            if(when<now-90 || when>now+5)continue;
            string id=rows.text(1);
            if(id.empty() || id.size()>150 || codexSeen.count(id) || seen.count(id))continue;
            if(!codexStart || when<codexStart){
                seen.insert(id);
                accepted.push_back(id);
                continue;
            }
            if(status=="completed" && !rows.number(4))continue;
            const auto thread=rows.text(0);
            // name is the explicit/generated conversation name. title may
            // be the first prompt, so never use it as a fallback.
            Query meta(state,titles ?
                "SELECT substr(name,1,80) FROM threads WHERE id=?1 AND archived=0 "
                "AND coalesce(agent_path,'')='' AND source NOT LIKE '%subagent%'":
                "SELECT 1 FROM threads WHERE id=?1 AND archived=0 "
                "AND coalesce(agent_path,'')='' AND source NOT LIKE '%subagent%'");
            if(!meta.stmt || sql.bind_text(meta.stmt,1,thread.c_str(),-1,nullptr)!=0)return false;
            auto r=meta.next();
            if(r==row){
                updates.push_back({"codex",status=="completed"?"complete":"failed",titles?meta.text(0):"",id});
                seen.insert(id);
                accepted.push_back(id);
            }else if(r!=done)return false;
        }
        if(rc!=done)return false;
        if(!codexStart)codexStart=now;
        // Evict oldest IDs only after a successful read. Advancing the time
        // baseline on eviction would lose later turns in the same second.
        for(auto i=accepted.rbegin();i!=accepted.rend();++i){
            codexSeen.insert(*i);
            codexOrder.push_back(*i);
            if(codexOrder.size()>512){
                codexSeen.erase(codexOrder.front());
                codexOrder.pop_front();
            }
        }
        for(auto i=updates.rbegin();i!=updates.rend();++i)pending.push_back(*i);
        return true;
    }
    bool gravity(bool titles,long long now){
        Database db(sql,home+"/.gemini/antigravity/conversation_summaries.db");
        if(!db.db)return false;
        string query="SELECT conversation_id,status,not_fully_idle,killed,last_user_input_step_index,"
            "strftime('%s',last_modified_time),";
        query+=titles?"substr(title,1,80)":"NULL";
        query+=" FROM conversation_summaries WHERE coalesce(parent_conversation_id,'')='' "
               "AND coalesce(nesting_depth,0)=0 ORDER BY last_modified_time DESC LIMIT 96";
        Query rows(db,query.c_str());
        std::map<string,Session> snapshot;
        std::vector<Event> updates;
        int rc;
        while((rc=rows.next())==row){
            auto id=rows.text(0),status=rows.text(1),step=rows.text(4);
            if(id.empty() || step.empty() || id.size()+step.size()>148)continue;
            bool killed=rows.number(3)!=0;
            bool running=status=="CASCADE_RUN_STATUS_RUNNING" || rows.number(2)!=0;
            bool idle=status=="CASCADE_RUN_STATUS_IDLE" && !running && !killed;
            auto old=gravitySeen.find(id);
            // A background job can briefly wake an already idle conversation.
            // Only a new user step may re-arm a finished or cancelled turn.
            bool same=old!=gravitySeen.end() && old->second.step==step;
            bool settled=same && old->second.settled;
            bool finished=old!=gravitySeen.end() && !settled && (!same || old->second.active);
            snapshot[id]={step,running && !killed,settled || idle || killed};
            if(!gravityReady || !idle || !finished || rows.number(5)<now-90 || rows.number(5)>now+5)continue;
            updates.push_back({"antigravity","complete",titles?rows.text(6):"",id+":"+step});
        }
        if(rc!=done)return false;
        gravityReady=true;
        gravitySeen.swap(snapshot);
        for(auto i=updates.rbegin();i!=updates.rend();++i)pending.push_back(*i);
        return true;
    }
    bool available=false;
    int poll(bool titles,char* agent,char* kind,char* title,char* id){
        if(pending.empty()){
            auto now=nowSeconds();
            bool a=codex(titles,now);
            bool b=gravity(titles,now);
            available=a||b;
        }
        if(pending.empty())return available?0:-1;
        const Event& e=pending.front();
        std::strcpy(agent,e.agent.c_str()); std::strcpy(kind,e.kind.c_str());
        std::strcpy(title,titles && e.title.size()<512 ? e.title.c_str() : "");
        std::strcpy(id,e.id.c_str());
        pending.pop_front();return 1;
    }
};
}
extern "C" {
void* oh_agents_open(const char* home){
    if(!home || !*home)return nullptr;
    try{return new Watch(home);}catch(...){return nullptr;}
}
void oh_agents_close(void* p){delete static_cast<Watch*>(p);}
int oh_agents_poll(void* p,int titles,char* agent,char* kind,char* title,char* id){
    if(!agent || !kind || !title || !id)return -1;
    *agent=*kind=*title=*id=0;
    if(!p)return -1;
    try{return static_cast<Watch*>(p)->poll(titles!=0,agent,kind,title,id);}catch(...){return -1;}
}
}
