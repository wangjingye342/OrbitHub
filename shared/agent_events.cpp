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
struct GravityTurn {
    string step;
    long long input,eligibleUntil;
    bool observed,settled,reused;
};
struct GravitySource {
    long long start=0,lastPoll=0;
    std::map<string,GravityTurn> seen;
};
struct Watch {
    string home;
    SQLite sql;
    std::deque<Event> pending;
    std::map<string,long long> codexSeen;
    std::map<string,GravitySource> gravitySources;
    std::map<string,long long> gravityEmitted;
    long long codexStart=0;
    explicit Watch(string home):home(std::move(home)){}
    bool codex(bool titles,long long now){
        Database history(sql,home+"/.codex/thread_history_1.sqlite");
        if(!history.db)return false;
        Database state(sql,home+"/.codex/state_5.sqlite");
        if(!state.db)return false;
        // Test optional columns separately. The name field is safe to use
        // when opted in; "title" may contain the prompt and is never read.
        Query rootColumn(history,"SELECT root_turn_id FROM thread_turns LIMIT 0");
        Query endColumn(history,"SELECT rollout_end_ordinal FROM thread_turns LIMIT 0");
        Query nameColumn(state,"SELECT name FROM threads LIMIT 0");
        Query pathColumn(state,"SELECT agent_path FROM threads LIMIT 0");
        constexpr auto childQuery="SELECT 1 FROM thread_spawn_edges WHERE child_thread_id=?1 LIMIT 1";
        Query edges(state,childQuery);
        string lookup="SELECT ";
        lookup+=titles && nameColumn.stmt ? "substr(name,1,80)" : "NULL";
        lookup+=",archived,coalesce(source,'') LIKE '%subagent%'";
        // Desktop root threads may identify themselves explicitly. Keep
        // nested paths, subagent sources and spawned threads excluded.
        if(pathColumn.stmt)lookup+=" OR coalesce(agent_path,'') NOT IN ('','/root')";
        lookup+=" FROM threads WHERE id=?1";
        Query schema(state,(lookup+" LIMIT 0").c_str());
        if(!schema.stmt)return false;

        // A running row is updated in place, sometimes after hundreds of
        // unrelated inserts. Filter on completion time before ordering.
        string query="SELECT thread_id,turn_id,status,"
            "CASE WHEN completed_at>100000000000 THEN completed_at/1000 ELSE completed_at END AS finished,"
            "final_agent_item_id IS NOT NULL,";
        query+=rootColumn.stmt ? "root_turn_id," : "NULL,";
        query+=endColumn.stmt ? "rollout_end_ordinal IS NOT NULL" : "0";
        query+=" FROM thread_turns WHERE status IN ('completed','failed') AND finished BETWEEN ";
        query+=std::to_string(now-90)+" AND "+std::to_string(now+5);
        if(rootColumn.stmt)query+=" AND (coalesce(root_turn_id,'')='' OR root_turn_id=turn_id)";
        query+=" ORDER BY finished DESC,rowid DESC";
        Query rows(history,query.c_str());
        std::vector<Event> updates;
        std::map<string,long long> seen;
        int rc;
        while((rc=rows.next())==row){
            auto when=rows.number(3);
            auto id=rows.text(1);
            if(id.empty() || id.size()>150 || codexSeen.count(id) || seen.count(id))continue;
            if(codexStart && when>=codexStart){
                const bool complete=rows.text(2)=="completed";
                // Some completed turns have an end marker without a final
                // message. Allow a short delay for split database writes.
                if(complete && !rows.number(4) && (!rows.number(6) || when>now-3))continue;
                const auto thread=rows.text(0);
                if(thread.empty())continue;
                Query meta(state,lookup.c_str());
                if(!meta.stmt || sql.bind_text(meta.stmt,1,thread.c_str(),-1,nullptr)!=0)return false;
                auto r=meta.next();
                string title;
                if(r==row){
                    if(meta.number(1) || meta.number(2))continue;
                    if(titles)title=meta.text(0);
                }else if(r==done){
                    // Some desktop turns have no corresponding threads row.
                    // Only accept an explicitly self-rooted turn, never an
                    // unknown/child one. Retry first to pick up a late name.
                    if(rows.text(5)!=id || when>now-3)continue;
                }else return false;
                if(edges.stmt){
                    Query child(state,childQuery);
                    if(!child.stmt || sql.bind_text(child.stmt,1,thread.c_str(),-1,nullptr)!=0)return false;
                    auto result=child.next();
                    if(result==row)continue;
                    if(result!=done)return false;
                }
                updates.push_back({"codex",complete?"complete":"failed",title,id});
            }
            seen.emplace(id,when);
        }
        if(rc!=done)return false;
        if(!codexStart)codexStart=now;
        // Retain IDs for the entire overlap window, including bursts of
        // same-second turns. Only commit the snapshot after a successful read.
        for(auto it=codexSeen.begin();it!=codexSeen.end();){
            if(it->second<now-90)it=codexSeen.erase(it);
            else ++it;
        }
        codexSeen.insert(seen.begin(),seen.end());
        for(auto i=updates.rbegin();i!=updates.rend();++i)pending.push_back(*i);
        return true;
    }
    // Antigravity App, standalone IDE and CLI/ACP have distinct data roots.
    // Look only at their summary metadata. Do not inspect trajectories or logs.
    bool gravitySource(GravitySource& source,const char* folder,bool titles,long long now){
        Database db(sql,home+"/.gemini/"+folder+"/conversation_summaries.db");
        if(!db.db)return false;
        Query schema(db,"PRAGMA table_info(conversation_summaries)");
        std::set<string> columns;
        int rc;
        while((rc=schema.next())==row)columns.insert(schema.text(1));
        const bool parent=columns.count("parent_conversation_id"),depth=columns.count("nesting_depth");
        const bool stepIndex=columns.count("last_user_input_step_index"),inputTime=columns.count("last_user_input_time");
        if(rc!=done || (!parent && !depth) || (!stepIndex && !inputTime))return false;
        // Dates may be ISO-8601 text or epoch numbers. Keep milliseconds for
        // distinguishing a new user input when the step index was reused.
        string query="SELECT conversation_id,status,not_fully_idle,killed,";
        query+=stepIndex?"last_user_input_step_index,":"NULL,";
        query+="coalesce(strftime('%s',last_modified_time),last_modified_time),";
        query+=inputTime?"coalesce(round((julianday(last_user_input_time)-2440587.5)*86400000),last_user_input_time)":"NULL";
        query+=" FROM conversation_summaries WHERE 1";
        if(parent)query+=" AND coalesce(parent_conversation_id,'')=''";
        if(depth)query+=" AND coalesce(nesting_depth,0)=0";
        query+=" ORDER BY last_modified_time DESC LIMIT 96";
        Query rows(db,query.c_str());
        std::map<string,GravityTurn> snapshot;
        std::vector<string> aliases;
        std::vector<Event> updates;
        while((rc=rows.next())==row){
            auto id=rows.text(0),status=rows.text(1),step=rows.text(4);
            auto modified=rows.number(5),input=rows.number(6);
            // Numeric timestamps may arrive as seconds, ms, us or ns.
            while(modified>100000000000LL)modified/=1000;
            while(input>100000000000000LL)input/=1000;
            if(input>0 && input<100000000000LL)input*=1000;
            if(input<0 || input>(now+5)*1000)input=0;
            if(step.empty() && input)step="t"+std::to_string(input);
            if(id.empty() || id.size()+step.size()>139)continue;

            auto prev=source.seen.find(id);
            const GravityTurn* old=prev==source.seen.end()?nullptr:&prev->second;
            bool cancelled=rows.number(3)!=0 || status=="CASCADE_RUN_STATUS_CANCELLED" ||
                status=="CASCADE_RUN_STATUS_CANCELED" || status=="CASCADE_RUN_STATUS_FAILED";
            // While the producer rewrites the summary both turn markers can
            // briefly be NULL. Do not lose a long run or re-arm history.
            // Never emit without a turn marker, even on a reported idle.
            if(step.empty()){
                if(old){
                    auto held=*old;
                    if(cancelled){held.observed=false;held.settled=true;}
                    if(source.lastPoll<now-90)held.observed=false;
                    snapshot[id]=held;
                }
                continue;
            }
            // A temporary null step must not re-announce the same user
            // input when its index is written later.
            bool same=old && (old->step==step || (input && input==old->input &&
                       (old->step.front()=='t' || step.front()=='t')));
            const bool reused=same && old->input && input>old->input;
            if(reused)same=false;
            if(same && !input)input=old->input;
            bool running=status=="CASCADE_RUN_STATUS_RUNNING" || rows.number(2)!=0;
            bool idle=status=="CASCADE_RUN_STATUS_IDLE" && !running;
            bool settled=cancelled || (same && old->settled);
            // Keep an observed run armed through intermediate statuses. A
            // background wake on an already settled turn cannot re-arm it.
            bool observed=same && old->observed && source.lastPoll>=now-90;
            bool fresh=modified>=now-90 && modified<=now+5;
            // A short turn may begin and end between two reads. For a newly
            // discovered conversation require a new user timestamp where
            // available, so an imported or renamed old chat stays silent.
            bool newInput=source.start && !same && (old || (input ? input/1000 : modified)>=source.start);
            // Transition and timestamp can arrive in separate transactions.
            // An observed run ending now is reliable even on a long job with
            // an old last_modified_time. Otherwise require a recent timestamp.
            auto until=newInput ? now+90 : (same ? old->eligibleUntil : 0);
            // A new input timestamp can precede the running state or step
            // change. Wait for a second sample on a reused, still-idle step.
            bool finished=idle && !settled && !reused && (observed || (fresh && until>=now));
            snapshot[id]={step,input,until,!settled && !idle && (running || observed),
                          settled || finished || (idle && until<now),reused || (same && old->reused)};
            if(!finished)continue;
            auto key=id+":"+step;
            if(snapshot[id].reused)key+="@"+std::to_string(input);
            if(gravityEmitted.count(key))continue;
            // A mirrored CLI summary may only have a timestamp. Match it
            // to one indexed turn, never merge two distinct indexed steps.
            if(input){
                auto timeKey=id+":t"+std::to_string(input);
                auto indexed=timeKey+"#indexed";
                if(step.front()=='t'){
                    if(gravityEmitted.count(indexed))continue;
                }else{
                    aliases.push_back(indexed);
                    if(!gravityEmitted.count(indexed) && gravityEmitted.count(timeKey))continue;
                }
            }
            string title;
            if(titles && columns.count("title")){
                Query meta(db,"SELECT substr(title,1,80) FROM conversation_summaries WHERE conversation_id=?1");
                if(meta.stmt && sql.bind_text(meta.stmt,1,id.c_str(),-1,nullptr)==0 && meta.next()==row)
                    title=meta.text(0);
            }
            updates.push_back({"antigravity","complete",title,key});
        }
        if(rc!=done)return false;
        if(!source.start)source.start=now;
        source.lastPoll=now;
        source.seen.swap(snapshot);
        for(const auto& key:aliases)gravityEmitted[key]=now;
        for(auto i=updates.rbegin();i!=updates.rend();++i){
            gravityEmitted[i->id]=now;
            pending.push_back(*i);
        }
        return true;
    }
    bool gravity(bool titles,long long now){
        // A CLI turn may also appear in the desktop app. Keep independent
        // baselines and coalesce the same conversation + turn across sources.
        for(auto it=gravityEmitted.begin();it!=gravityEmitted.end();){
            if(it->second<now-120)it=gravityEmitted.erase(it);
            else ++it;
        }
        int bit=1;
        gravityClients=0;
        for(auto folder:{"antigravity","antigravity-ide","antigravity-cli"}){
            if(gravitySource(gravitySources[folder],folder,titles,now))gravityClients|=bit;
            bit<<=1;
        }
        return gravityClients!=0;
    }
    int available=0,gravityClients=0;
    int poll(bool titles,char* agent,char* kind,char* title,char* id){
        if(pending.empty()){
            auto now=nowSeconds();
            bool a=codex(titles,now);
            bool b=gravity(titles,now);
            available=(a?1:0)|(b?2:0);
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
int oh_agents_sources(void* p){return p?static_cast<Watch*>(p)->available:0;}
int oh_agents_gravity_sources(void* p){return p?static_cast<Watch*>(p)->gravityClients:0;}
int oh_agents_poll(void* p,int titles,char* agent,char* kind,char* title,char* id){
    if(!agent || !kind || !title || !id)return -1;
    *agent=*kind=*title=*id=0;
    if(!p)return -1;
    try{return static_cast<Watch*>(p)->poll(titles!=0,agent,kind,title,id);}catch(...){return -1;}
}
}
