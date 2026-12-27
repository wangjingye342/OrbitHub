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
#ifdef __APPLE__
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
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
#ifdef __APPLE__
    string snapshotPath;
    struct stat snapshotInfo{};
    static bool standalone(const string& path,struct stat& info){
        if(lstat(path.c_str(),&info) || !S_ISREG(info.st_mode))return false;
        struct stat sidecar{};
        for(auto suffix:{"-wal","-shm","-journal"}){
            if(!lstat((path+suffix).c_str(),&sidecar) || errno!=ENOENT)return false;
        }
        return true;
    }
    void openStandaloneWAL(const string& path){
        // Apple's read-only SQLite can open a cleanly closed WAL database
        // but return CANTOPEN on the first schema read without its sidecars.
        // Never bypass a live WAL, a recovery journal or a busy writer.
        if(path.empty() || path.front()!='/' || !standalone(path,snapshotInfo))return;
        unsigned char header[20]{};
        auto file=std::fopen(path.c_str(),"rb");
        if(!file)return;
        auto bytes=std::fread(header,1,sizeof header,file);
        std::fclose(file);
        if(bytes!=sizeof header || std::memcmp(header,"SQLite format 3",16) ||
                header[18]!=2 || header[19]!=2)return;
        string uri="file:";
        constexpr char hex[]="0123456789ABCDEF";
        for(unsigned char c:path){
            if(c=='%' || c=='?' || c=='#'){
                uri+='%';uri+=hex[c>>4];uri+=hex[c&15];
            }else uri+=c;
        }
        uri+="?mode=ro&immutable=1";
        if(api.open_v2(uri.c_str(),&db,SQLITE_OPEN_READONLY|SQLITE_OPEN_URI,nullptr)!=SQLITE_OK){
            if(db)api.close(db);
            db=nullptr;
        }else snapshotPath=path;
    }
#endif
    Database(SQLite& api,const string& path):api(api){
        if(api.ready && api.open_v2(path.c_str(),&db,1,nullptr)!=0){ // SQLITE_OPEN_READONLY
            if(db)api.close(db);
            db=nullptr;
        }
#ifdef __APPLE__
        if(db && sqlite3_exec(db,"PRAGMA schema_version",nullptr,nullptr,nullptr)==SQLITE_CANTOPEN){
            api.close(db);
            db=nullptr;
            openStandaloneWAL(path);
        }
#endif
    }
    bool stable()const{
#ifdef __APPLE__
        // Reopen on every poll and discard the entire sample if a writer
        // appeared or replaced the file while this one-off snapshot was read.
        if(!snapshotPath.empty()){
            struct stat info{};
            return standalone(snapshotPath,info) && info.st_dev==snapshotInfo.st_dev &&
                info.st_ino==snapshotInfo.st_ino && info.st_size==snapshotInfo.st_size &&
                info.st_mtimespec.tv_sec==snapshotInfo.st_mtimespec.tv_sec &&
                info.st_mtimespec.tv_nsec==snapshotInfo.st_mtimespec.tv_nsec;
        }
#endif
        return true;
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
    bool observed,settled,reused,cancelled,missing=false;
    long long stampPendingUntil=0;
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
            "CASE WHEN cast(completed_at AS INTEGER)>100000000000000000 THEN cast(completed_at AS INTEGER)/1000000000 "
            "WHEN cast(completed_at AS INTEGER)>100000000000000 THEN cast(completed_at AS INTEGER)/1000000 "
            "WHEN cast(completed_at AS INTEGER)>100000000000 THEN cast(completed_at AS INTEGER)/1000 "
            "ELSE cast(completed_at AS INTEGER) END AS finished,"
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
        if(rc!=done || !history.stable() || !state.stable())return false;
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
            // Some clients use a negative index for "no user step".
            if(rows.number(4)<0)step.clear();
            if(step.empty() && input)step="t"+std::to_string(input);
            if(id.empty() || id.size()+step.size()>139)continue;

            auto prev=source.seen.find(id);
            const GravityTurn* old=prev==source.seen.end()?nullptr:&prev->second;
            bool cancelled=rows.number(3)!=0 || status=="CASCADE_RUN_STATUS_CANCELLED" ||
                status=="CASCADE_RUN_STATUS_CANCELED" || status=="CASCADE_RUN_STATUS_FAILED";
            // While the producer rewrites the summary both turn markers can
            // briefly be NULL. Do not lose a long run or re-arm history.
            // Never emit without a turn marker, even on a reported idle.
            // A step-only and a time-only write have no common key yet.
            // Wait for a comparable update instead of settling the wrong turn.
            if(step.empty() || (old && old->observed &&
                     ((old->step.front()=='t' && !input) || (step.front()=='t' && !old->input)))){
                if(old){
                    auto held=*old;
                    if(cancelled){held.observed=false;held.settled=true;held.cancelled=true;}
                    if(source.lastPoll<now-90)held.observed=false;
                    snapshot[id]=held;
                }
                continue;
            }
            // A temporary null step must not re-announce the same user
            // input when its index is written later.
            bool same=old && (old->step==step || (input && input==old->input &&
                       (old->step.front()=='t' || step.front()=='t')));
            bool running=status=="CASCADE_RUN_STATUS_RUNNING" || rows.number(2)!=0;
            // A placeholder idle step (often zero) can precede its first
            // timestamp. Require a live run, never a mere metadata backfill.
            // Step and timestamp can land in either order. A step which
            // initially kept its predecessor's stamp may receive one late
            // correction. Keep a live run armed through that write, and
            // never revive a cancelled turn on just an idle metadata edit.
            const bool advanced=same && input>old->input;
            const bool correction=advanced && (old->observed ||
                (!running && (old->cancelled || old->stampPendingUntil>=now)));
            const bool reused=advanced && !correction && (old->input ||
                (old->settled && !old->cancelled && running && input/1000>=source.start));
            if(reused)same=false;
            if(same && input<old->input)input=old->input;
            // Preserve the more precise index when two steps share a timestamp.
            if(same && step.front()=='t')step=old->step;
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
                          settled || finished || (idle && until<now),reused || (same && old->reused),
                          cancelled || (same && old->cancelled)};
            if(old && !same && !reused && input && input==old->input && step.front()!='t')
                snapshot[id].stampPendingUntil=now+5;
            else if(same && !advanced)snapshot[id].stampPendingUntil=old->stampPendingUntil;
            if(correction && old->settled && !old->cancelled && step.front()!='t')
                aliases.push_back(id+":t"+std::to_string(input)+"#indexed");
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
                    if(!gravityEmitted.count(indexed) && gravityEmitted.count(timeKey)){
                        // The time-only source already delivered this step.
                        // A third store can still mirror the indexed ID.
                        aliases.push_back(key);
                        continue;
                    }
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
        if(rc!=done || !db.stable())return false;
        if(!source.start)source.start=now;
        // A delete/insert rewrite can straddle a poll. Retain only armed
        // rows for a single missing snapshot, never the entire history.
        if(source.lastPoll>=now-90)for(const auto& [id,turn]:source.seen){
            if(turn.observed && !turn.missing && !snapshot.count(id)){
                snapshot[id]=turn;
                snapshot[id].missing=true;
            }
        }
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
