// Local agent announcements. No sockets, notification dismissal, message
// history or text-to-command expansion. Only plain text reaches SAPI.
#define _WIN32_WINNT 0x0A00
#define NOMINMAX
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
// MinGW maps both WinRT boolean and BYTE to unsigned char. Neither
// IReference specialization is required here, avoid the duplicate.
#ifdef __MINGW32__
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif
#include <windows.data.json.h>
#include <windows.ui.notifications.h>
#include <wrl/client.h>
#include <sapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <vector>
#include <map>
#include <memory>
#include <set>
#include <mutex>
#include <string>
#include "agent_voice.h"
#include "../shared/agent_events.h"

namespace av {
using std::wstring;
using Microsoft::WRL::ComPtr;
namespace toast=ABI::Windows::UI::Notifications;
namespace json=ABI::Windows::Data::Json;
namespace wf=ABI::Windows::Foundation;
using List=wf::Collections::IVectorView<toast::UserNotification*>;
using Operation=wf::IAsyncOperation<List*>;
// mingw-w64 ships Windows.UI.Notifications, but not its Management submodule.
// Only the public notification listener vtable prefix is needed here.
struct Listener : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RequestAccessAsync(IInspectable**)=0;
    virtual HRESULT STDMETHODCALLTYPE GetAccessStatus(int*)=0;
    virtual HRESULT STDMETHODCALLTYPE add_NotificationChanged(IUnknown*,EventRegistrationToken*)=0;
    virtual HRESULT STDMETHODCALLTYPE remove_NotificationChanged(EventRegistrationToken)=0;
    virtual HRESULT STDMETHODCALLTYPE GetNotificationsAsync(toast::NotificationKinds,Operation**)=0;
};
struct ListenerFactory : IInspectable { virtual HRESULT STDMETHODCALLTYPE get_Current(Listener**)=0; };
struct H {
    HSTRING s=nullptr;
    H()=default;
    H(const wstring& value){WindowsCreateString(value.data(),(UINT32)value.size(),&s);}
    ~H(){WindowsDeleteString(s);}
    H(const H&)=delete;
    wstring str()const{UINT32 n=0;auto p=WindowsGetStringRawBuffer(s,&n);return n?wstring(p,n):L"";}
};
wstring wide(const std::string& input){
    if(input.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input.data(),(int)input.size(),nullptr,0);
    wstring s(n,0);
    if(n)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input.data(),(int)input.size(),s.data(),n);
    return s;
}
std::string narrow(const wstring& input){
    if(input.empty())return {};
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,input.data(),(int)input.size(),nullptr,0,nullptr,nullptr);
    std::string s(n,0);
    if(n)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,input.data(),(int)input.size(),s.data(),n,nullptr,nullptr);
    return s;
}
wstring lower(wstring s){
    for(auto& c:s)if(c>=L'A' && c<=L'Z')c+=32;
    return s;
}
wstring trim(wstring s){
    constexpr auto space=L" \r\n\t\u3000";
    auto start=s.find_first_not_of(space);
    if(start==wstring::npos)return {};
    return s.substr(start,s.find_last_not_of(space)-start+1);
}
wstring clean(wstring s){
    if(s.size()>256 || s.find_first_of(L"<>")!=wstring::npos || s.find(L"://")!=wstring::npos)return {};
    for(auto c:s)if(c<32 || (c>=127 && c<=159) || (c>=0x202a && c<=0x202e))return {};
    s=trim(s);
    if(s.size()>48)s.resize(48);
    if(!s.empty() && s.back()>=0xd800 && s.back()<=0xdbff)s.pop_back();
    return s;
}
struct Event {
    wstring agent,kind,title,id;
    bool sample=false;
    bool valid()const{
        return (agent==L"codex" || agent==L"antigravity" || agent==L"gemini" ||
                agent==L"claude" || agent==L"dsh") &&
               (kind==L"complete" || kind==L"failed" || kind==L"attention");
    }
    wstring name()const{
        if(agent==L"codex")return L"Codex";
        if(agent==L"gemini")return L"Gemini";
        if(agent==L"claude")return L"Claude";
        if(agent==L"antigravity")return L"Antigravity";
        return L"DSH";
    }
    wstring phrase(bool titles)const{
        auto label=titles?clean(title):L"";
        return name()+L"，"+(label.empty()?L"":label+L"，")+
               (kind==L"attention"?L"需要你确认":kind==L"failed"?L"任务失败":L"任务已完成");
    }
};
bool oneOf(const wstring& s,std::initializer_list<const wchar_t*> values){
    for(auto value:values)if(s==value)return true;
    return false;
}
wstring appName(wstring id){
    id=lower(id);
    if(oneOf(id,{L"openai.codex_2p2nqsd0c76g0!app",L"electron.app.codex",L"com.openai.codex"}))return L"codex";
    if(oneOf(id,{L"claude_pzs8sxrjxfjjc!claude",L"com.squirrel.claude.claude",L"electron.app.claude",L"anthropic.claude"}))return L"claude";
    if(oneOf(id,{L"electron.app.antigravity",L"google.antigravity",L"antigravity"}))return L"antigravity";
    if(oneOf(id,{L"electron.app.dsh next",L"electron.app.dsh",L"dsh next"}))return L"dsh";
    if(oneOf(id,{L"google.gemini",L"electron.app.gemini",L"gemini",L"com.google.gemini"}))return L"gemini";
    return {};
}
// Only explicit lifecycle markers are events. A message preview, progress,
// a generic app chime or a question mark alone is never a completion.
wstring marker(wstring s){
    s=lower(trim(s));
    while(!s.empty() && wstring(L"！。.! ").find(s.back())!=wstring::npos)s.pop_back();
    if(oneOf(s,{L"任务已完成",L"任务完成",L"已完成任务",L"本轮已完成",L"已完成",L"回复已完成",L"回复完成",L"已回复",L"回答已完成",
                L"任务已结束",L"响应完成",L"对话完成",L"工作已完成",L"已完成回复",L"有新回复",
                L"task complete",L"task completed",L"task finished",L"agent finished",L"turn complete",L"turn completed",L"agent-turn-complete",L"agent turn finished",
                L"response ready",L"response complete",L"response completed",L"your response is ready",L"finished responding",
                L"agent turn complete",L"agent turn completed",L"work completed",L"reply ready",L"new response",L"has finished responding",L"finished working",L"has finished working",
                L"is done working",L"finished the task",L"has completed the task",L"your task is complete",L"your task is done",L"已完成工作",L"已完成本轮任务",L"已完成本次任务"}))return L"complete";
    if(oneOf(s,{L"需要你确认",L"需要确认",L"等待确认",L"等待你的确认",L"需要批准",L"等待批准",L"等待审批",L"请求批准",L"需要你批准",L"等待你的批准",L"等待你批准",L"需要你的授权",
                L"需要授权",L"请求权限",L"需要你的输入",L"需要你的操作",L"需要操作",L"等待输入",L"需要你的批准",
                L"action required",L"input required",L"approval requested",L"approval required",L"permission requested",
                L"permission required",L"notification of approval request",L"needs your approval",L"needs your attention",
                L"needs your input",L"waiting for approval",L"waiting for input",L"requires your approval",L"awaiting approval",
                L"needs approval",L"needs your permission",L"requires your attention",L"需要你的确认",L"等待你确认",L"请确认操作"}))return L"attention";
    if(oneOf(s,{L"任务失败",L"任务执行失败",L"task failed",L"turn failed",L"agent failed"}))return L"failed";
    return {};
}
Event classify(const wstring& app,const std::vector<wstring>& lines){
    Event e;
    if(app.empty() || lines.empty())return e;
    e.agent=app;
    const auto first=trim(lines.front());
    if(app==L"dsh"){
        // DSH NEXT normally puts the prompt and reply in the title/body.
        // Only its fixed lifecycle labels are safe. Use the DSH adapter
        // for named conversations and the ordinary unlabelled messages.
        if(oneOf(lower(first),{L"回合未能完成",L"turn could not finish",L"自动化任务失败",L"automation task failed"}))e.kind=L"failed";
        if(oneOf(lower(first),{L"回合已完成",L"turn completed",L"自动化任务完成",L"automation task completed"}))e.kind=L"complete";
        return e;
    }
    const auto name=lower(e.name());
    auto status=[&](wstring s)->wstring{
        s=lower(trim(s));
        if(s.compare(0,name.size(),name)==0)s.erase(0,name.size());
        auto pos=s.find_first_not_of(L" ：:，,·-—");
        return pos==wstring::npos?L"":marker(s.substr(pos));
    };
    bool titleField=false;
    for(size_t i=0;i<lines.size() && i<3;i++){
        auto raw=trim(lines[i]);
        if(raw.empty() || raw.size()>160)continue;
        e.kind=status(raw);
        if(!e.kind.empty()){titleField=(i==1);break;}
        if(i!=0)continue;
        // A status with an explicitly delimited conversation name.
        for(auto delim:{L" · ",L" — ",L" - ",L" | ",L"：",L": "}){
            auto p=raw.rfind(delim);
            if(p==wstring::npos)continue;
            auto a=trim(raw.substr(0,p)),b=trim(raw.substr(p+wcslen(delim)));
            e.kind=status(b);
            if(!e.kind.empty()){
                auto title=lower(a).find(name+delim)==0?a.substr(name.size()+wcslen(delim)):a;
                e.title=clean(title);
                break;
            }
            e.kind=status(a);
            if(!e.kind.empty()){
                // Text following a colon may be a reply preview or a command.
                if(e.kind==L"complete" && delim[0]==L' ')e.title=clean(b);
                break;
            }
        }
        if(!e.kind.empty())break;
    }
    if(!e.valid())return {};
    // Only a title field or an explicit title label can be spoken, never
    // a response, approval command, path, prompt or arbitrary second line.
    if(titleField && !first.empty() && status(first).empty() &&
       first.size()<=48 && first.find_first_of(L"：:!?！？。") == wstring::npos &&
       !oneOf(lower(first),{L"codex",L"chatgpt",L"claude",L"antigravity",L"gemini",L"claude code"}))
        e.title=clean(first);
    for(size_t i=0;i<lines.size() && i<2;i++){
        const auto& line=lines[i];
        for(auto prefix:{L"对话：",L"会话：",L"对话名：",L"conversation: ",L"thread: ",L"chat: "}){
            if(lower(line).find(prefix)==0)e.title=clean(line.substr(wcslen(prefix)));
        }
    }
    if(oneOf(lower(e.title),{L"codex",L"chatgpt",L"claude",L"antigravity",L"gemini",L"claude code"}) ||
       e.title.find_first_of(L"\\/`$|{}")!=wstring::npos)e.title.clear();
    return e;
}
struct Notifications {
    ComPtr<Listener> service;
    ComPtr<Operation> pending;
    ULONGLONG began=0,unmatchedUntil=0;
    long long after=0;
    std::set<std::pair<long long,UINT32>> seen;
    int access(){
        if(!service){
            const GUID iid={0xff6123cf,0x4386,0x4aa3,{0xb7,0x3d,0xb8,0x04,0xe5,0xb6,0x3b,0x23}};
            ComPtr<ListenerFactory> factory;
            H cls(L"Windows.UI.Notifications.Management.UserNotificationListener");
            if(FAILED(RoGetActivationFactory(cls.s,iid,(void**)factory.GetAddressOf())) ||
               !factory || FAILED(factory->get_Current(&service)) || !service)return -1;
        }
        int mode=0;
        return SUCCEEDED(service->GetAccessStatus(&mode))?mode:-1;
    }
    static long long now(){
        FILETIME ft{};
        GetSystemTimeAsFileTime(&ft);
        return (static_cast<long long>(ft.dwHighDateTime)<<32)|ft.dwLowDateTime;
    }
    static wstring identify(toast::IUserNotification* item){
        ComPtr<ABI::Windows::ApplicationModel::IAppInfo> info;
        H aumid;
        if(FAILED(item->get_AppInfo(&info)) || !info || FAILED(info->get_AppUserModelId(&aumid.s)))return {};
        return appName(aumid.str());
    }
    static Event read(toast::IUserNotification* item,const wstring& app){
        ComPtr<toast::INotification> notification;
        ComPtr<toast::INotificationVisual> visual;
        ComPtr<toast::INotificationBinding> binding;
        ComPtr<wf::Collections::IVectorView<toast::AdaptiveNotificationText*>> texts;
        H key(L"ToastGeneric");
        UINT32 count=0;
        if(FAILED(item->get_Notification(&notification)) || !notification ||
           FAILED(notification->get_Visual(&visual)) || !visual ||
           FAILED(visual->GetBinding(key.s,&binding)) || !binding ||
           FAILED(binding->GetTextElements(&texts)) || !texts || FAILED(texts->get_Size(&count)))return {};
        std::vector<wstring> fields;
        for(UINT32 i=0;i<count && i<(app==L"dsh"?1u:3u);i++){
            ComPtr<toast::IAdaptiveNotificationText> text;H value;
            if(FAILED(texts->GetAt(i,&text)) || !text || FAILED(text->get_Text(&value.s)))return {};
            fields.push_back(WindowsGetStringLen(value.s)>200?L"":value.str());
        }
        return classify(app,fields);
    }
    // WinRT foreground subscriptions are not consistently delivered to
    // a tray process. Poll asynchronously on the speech worker instead.
    int poll(std::vector<Event>& out) {
        if(!after)after=now();
        if(access()!=1){pending.Reset();after=now();return -1;}
        if(pending){
            ComPtr<IAsyncInfo> state;
            if(FAILED(pending.As(&state)) || !state){pending.Reset();return -2;}
            AsyncStatus status{};
            if(FAILED(state->get_Status(&status))){pending.Reset();return -2;}
            if(status==Started && GetTickCount64()-began<5000)return 0;
            ComPtr<List> data;
            if(status==Started)state->Cancel();
            if(status!=Completed || FAILED(pending->GetResults(&data)) || !data){pending.Reset();return -2;}
            pending.Reset();
            UINT32 count=0;
            if(FAILED(data->get_Size(&count)))return -2;
            auto clock=now();
            auto floor=std::max(after,clock-90*10000000LL);
            while(!seen.empty() && (seen.begin()->first<floor || seen.size()>600))seen.erase(seen.begin());
            for(UINT32 i=0;i<count;i++){
                ComPtr<toast::IUserNotification> item;
                wf::DateTime when{};UINT32 id=0;
                if(FAILED(data->GetAt(i,&item)) || !item || FAILED(item->get_CreationTime(&when)) ||
                   when.UniversalTime<=floor || when.UniversalTime>clock+20000000LL ||
                   FAILED(item->get_Id(&id)) || !seen.emplace(when.UniversalTime,id).second)continue;
                auto app=identify(item.Get());
                if(app.empty())continue;
                auto e=read(item.Get(),app);
                if(e.valid()){
                    e.id=L"toast:"+std::to_wstring(id)+L":"+std::to_wstring(when.UniversalTime);
                    out.push_back(std::move(e));
                } else unmatchedUntil=GetTickCount64()+30000;
            }
            return 1;
        }
        began=GetTickCount64();
        if(FAILED(service->GetNotificationsAsync(toast::NotificationKinds_Toast,&pending)) || !pending)return -2;
        return 0;
    }
};

struct Hook {
    ComPtr<json::IJsonObject> obj;
    bool parse(const std::string& input){
        if(input.empty() || input.size()>1024*1024)return false;
        ComPtr<json::IJsonValueStatics> factory;
        ComPtr<json::IJsonValue> value;
        H cls(L"Windows.Data.Json.JsonValue"),str(wide(input));
        return SUCCEEDED(RoGetActivationFactory(cls.s,IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->Parse(str.s,&value)) && value && SUCCEEDED(value->GetObject(&obj)) && obj;
    }
    wstring field(std::initializer_list<const wchar_t*> keys)const{
        for(auto key:keys){
            H prop(key),value;
            if(SUCCEEDED(obj->GetNamedString(prop.s,&value.s)) && WindowsGetStringLen(value.s))return value.str();
        }
        return {};
    }
    bool flag(const wchar_t* name,bool otherwise=false){
        H prop(name);boolean value{};
        return SUCCEEDED(obj->GetNamedBoolean(prop.s,&value))?!!value:otherwise;
    }
    Event read(const wstring& app, const wstring& label){
        Event e;
        auto name=field({L"hook_event_name",L"hookEventName"});
        auto session=field({L"conversationId",L"conversation_id",L"session_id"});
        auto root=field({L"rootConversationId",L"root_conversation_id"});
        if((!root.empty() && root!=session) || !field({L"agent_id",L"subagent_id",L"parent_agent_id",L"agent_transcript_path"}).empty() ||
           flag(L"is_subagent") || flag(L"stop_hook_active") || !flag(L"fullyIdle",true) || !flag(L"fully_idle",true))return {};
        auto reason=lower(field({L"terminationReason",L"termination_reason"}));
        if(oneOf(reason,{L"user_canceled",L"user_cancelled",L"canceled",L"cancelled",L"interrupted"}))return {};
        e.agent=lower(app);
        if(name==L"StopFailure")e.kind=L"failed";
        else if(name==L"PermissionRequest" || (name==L"Notification" &&
                oneOf(field({L"notification_type",L"notificationType"}),{L"permission_prompt",L"ToolPermission"})))e.kind=L"attention";
        else if(name==L"Stop" || name==L"AfterAgent"){
            if(oneOf(reason,{L"error",L"max_invocations",L"max_forced_invocations",L"max_token_budget_exceeded"}))e.kind=L"failed";
            else {
                H error(L"error");ComPtr<json::IJsonValue> val;json::JsonValueType type{};
                if(SUCCEEDED(obj->GetNamedValue(error.s,&val)) && val){
                    if(FAILED(val->get_ValueType(&type)))return {};
                    if(type!=json::JsonValueType_Null){
                        H description;
                        if(e.agent!=L"antigravity" || type!=json::JsonValueType_String ||
                           FAILED(val->GetString(&description.s)) || WindowsGetStringLen(description.s))return {};
                    }
                }
                if(!oneOf(lower(field({L"status"})),{L"",L"success",L"ok",L"completed",L"complete"}) ||
                   flag(L"is_error") || !flag(L"success",true) ||
                   !oneOf(reason,{L"",L"no_tool_call",L"terminal_step_type",L"terminal_custom_hook",L"injected_response"}))return {};
                e.kind=L"complete";
            }
        } else return {};
        e.title=clean(label.empty()?field({L"conversation_title",L"thread_title",L"session_title",
                         L"conversationTitle",L"threadTitle",L"sessionTitle"}):label);
        e.id=e.kind==L"attention"?field({L"tool_use_id",L"toolUseId",L"event_id",L"eventId"}):
                              field({L"turn_id",L"turnId",L"prompt_id",L"event_id",L"eventId"});
        if(e.id.empty() && !session.empty()){
            H index(L"lastUserInputStepIndex"),alt(L"last_user_input_step_index"); double value=0;
            if((SUCCEEDED(obj->GetNamedNumber(index.s,&value)) || SUCCEEDED(obj->GetNamedNumber(alt.s,&value))) &&
               value>=0 && value<2147483647 && value==(int)value)
                e.id=session+L":"+std::to_wstring((int)value);
            else e.id=L"session:"+session+L":"+field({L"timestamp"});
        }
        if(e.id.size()>159)e.id.clear();
        return e;
    }
};

struct Speech {
    ComPtr<ISpVoice> voice;
    bool initialize(){
        if(voice)return true;
        if(FAILED(CoCreateInstance(CLSID_SpVoice,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&voice))) || !voice)return false;
        ComPtr<ISpObjectTokenCategory> voices;
        ComPtr<IEnumSpObjectTokens> tokens;
        ComPtr<ISpObjectToken> cn;
        ULONG taken=0;
        if(SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&voices))) &&
           SUCCEEDED(voices->SetId(SPCAT_VOICES,FALSE)) && SUCCEEDED(voices->EnumTokens(L"Language=804",nullptr,&tokens)) &&
           tokens && SUCCEEDED(tokens->Next(1,&cn,&taken)) && taken && cn)voice->SetVoice(cn.Get());
        return true;
    }
    bool speak(const wstring& phrase){
        return initialize() && SUCCEEDED(voice->Speak(phrase.c_str(),SPF_ASYNC|SPF_IS_NOT_XML,nullptr));
    }
    void stop(){if(voice)voice->Speak(nullptr,SPF_PURGEBEFORESPEAK|SPF_ASYNC,nullptr);}
};

struct Recent {
    struct Entry {wstring agent,kind,title,id; ULONGLONG tick; bool paired=false;};
    std::deque<Entry> events;
    bool accept(const Event& e,ULONGLONG tick){
        if(!e.valid())return false;
        while(!events.empty() && tick-events.front().tick>120000)events.pop_front();
        // A session-only hook or toast can account for just one strong
        // turn ID. Record both aliases so retries cannot announce it twice.
        Entry* partner=nullptr;
        for(auto it=events.rbegin();it!=events.rend();++it){
            auto& old=*it;
            if(e.agent!=old.agent || e.kind!=old.kind)continue;
            auto age=tick-old.tick;
            if(!e.id.empty() && e.id==old.id && (e.id.find(L"session:")!=0 || age<2200))return false;
            if(age<2200 && old.title==e.title && (e.id.empty() || old.id.empty())){
                if(e.id.empty() && old.id.empty())return false;
                // Keep the identified alias even if we already spoke an
                // anonymous callback. A second turn still gets its own notice.
                if(!partner && !old.paired)partner=&old;
                continue;
            }
            if(partner || old.paired)continue;
            if(age<5000 && (e.id.find(L"session:")==0)!=(old.id.find(L"session:")==0)){
                const auto& session=e.id.find(L"session:")==0?e.id:old.id;
                const auto& turn=e.id.find(L"session:")==0?old.id:e.id;
                if(turn.find(session.substr(8,session.find(L':',8)-8)+L":")==0)partner=&old;
            }
            bool fromToast=e.id.find(L"toast:")==0,previousToast=old.id.find(L"toast:")==0;
            if(age<4500 && fromToast!=previousToast && (old.title==e.title || old.title.empty() || e.title.empty()))partner=&old;
        }
        if(partner)partner->paired=true;
        const bool paired=partner!=nullptr;
        events.push_back({e.agent,e.kind,e.title,e.id,tick,paired});
        if(events.size()>128)events.pop_front();
        return !paired;
    }
};
constexpr DWORD baseFlags=OH_VOICE_ATTENTION|OH_VOICE_TITLES|OH_VOICE_TOAST;
constexpr DWORD allowedFlags=baseFlags|OH_VOICE_ON|OH_VOICE_AUTO;
constexpr auto prefPath=L"Software\\MonitorInputSwitcher";
constexpr auto prefKey=L"AgentVoiceFlags";
constexpr ULONG_PTR signature=0x4f485631;
struct Message{WCHAR agent[32],kind[32],title[128],id[160];};
struct QueueItem {Event event;ULONGLONG when;};
std::atomic<DWORD> flags{baseFlags};
std::atomic<bool> closing{false};
std::mutex lock;
std::deque<QueueItem> queue;
HWND owner=nullptr;
HANDLE wake=nullptr,thread=nullptr;
std::atomic<const wchar_t*> state{L"未开启"},source{L"未开启"},metadata{L"正在连接"};
void publish(std::atomic<const wchar_t*>& target,const wchar_t* message){
    if(wcscmp(target.exchange(message),message) && owner && !closing)PostMessageW(owner,OH_VOICE_UPDATE,0,0);
}
bool accept(const Event& e,DWORD current){
    return e.sample || ((current&OH_VOICE_ON) && e.valid() && (e.kind!=L"attention" || (current&OH_VOICE_ATTENTION)));
}
bool enqueue(Event event){
    if(!accept(event,flags) || closing || !thread)return false;
    if(!(flags&OH_VOICE_TITLES))event.title.clear();
    {
        std::lock_guard<std::mutex> guard(lock);
        if(queue.size()>=64)return false;
        queue.push_back({std::move(event),GetTickCount64()});
    }
    SetEvent(wake);return true;
}
void run(){
    Speech speech;
    Recent recent;
    std::unique_ptr<Notifications> notifications;
    std::unique_ptr<void,decltype(&oh_agents_close)> monitor(nullptr,oh_agents_close);
    std::deque<QueueItem> waiting;
    ULONGLONG nextScan=0,nextToast=0,started=0;
    DWORD previous=~DWORD(0);
    bool busy=false;
    while(!closing){
        DWORD current=flags;
        auto now=GetTickCount64();
        bool enabled=(current&OH_VOICE_ON)!=0;
        if(previous!=current){
            if(!enabled || ((previous&OH_VOICE_TITLES) && !(current&OH_VOICE_TITLES))){
                speech.stop();speech.voice.Reset();busy=false;waiting.clear();recent.events.clear();
            }
            if(!enabled || !(current&OH_VOICE_TOAST)){notifications.reset();publish(source,L"未开启");}
            if(!enabled || !(current&OH_VOICE_AUTO)){monitor.reset();publish(metadata,L"正在连接");}
            nextToast=nextScan=0;
            publish(state,enabled?L"等待新任务":L"未开启");
            previous=current;
        }
        std::deque<QueueItem> incoming;
        {
            std::lock_guard<std::mutex> guard(lock);
            incoming.swap(queue);
        }
        if(enabled && (current&OH_VOICE_TOAST) && now>=nextToast){
            if(!notifications)notifications=std::make_unique<Notifications>();
            std::vector<Event> items;
            int rc=notifications->poll(items);
            if(rc<0)publish(source,rc==-1?L"请检查系统权限":L"读取失败，稍后重试");
            else if(rc==1){
                if(!items.empty())notifications->unmatchedUntil=0;
                publish(source,notifications->unmatchedUntil>now?L"收到通知，未识别到任务状态":L"已接入");
            }
            else if(!wcscmp(source.load(),L"未开启"))publish(source,L"正在连接");
            for(auto& e:items)incoming.push_back({std::move(e),now});
            nextToast=now+(rc<0?6000:notifications->pending?100:850);
        }
        if(enabled && (current&OH_VOICE_AUTO) && now>=nextScan){
            if(!monitor){
                WCHAR home[MAX_PATH]{};
                if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PROFILE,nullptr,SHGFP_TYPE_CURRENT,home)))
                    monitor.reset(oh_agents_open(narrow(home).c_str()));
            }
            bool connected=false;
            for(int i=0;monitor && i<12;i++){
                char a[32],k[32],t[512],id[160];
                int result=oh_agents_poll(monitor.get(),!!(current&OH_VOICE_TITLES),a,k,t,id);
                connected=result>=0;
                if(result!=1)break;
                incoming.push_back({{wide(a),wide(k),wide(t),wide(id)},now});
            }
            publish(metadata,connected?L"已接入本机任务":L"未找到兼容应用");
            nextScan=now+1000;
        }
        if(current!=flags || closing)continue;
        for(auto& entry:incoming){
            Event& e=entry.event;
            if(!accept(e,current))continue;
            if(!(current&OH_VOICE_TITLES))e.title.clear();
            if(e.sample || recent.accept(e,now)){
                if(waiting.size()>=64)waiting.pop_front();
                waiting.push_back(std::move(entry));
            }
        }
        if(busy && speech.voice){
            auto result=speech.voice->WaitUntilDone(0);
            if(result==S_OK){
                busy=false;
                publish(state,enabled?L"播报完毕，等待新任务":L"试听结束");
            }else if(FAILED(result) || now-started>60000){
                speech.stop();speech.voice.Reset();busy=false;
                publish(state,L"系统语音中断，已重置");
            }
        }
        while(!busy && !waiting.empty()){
            QueueItem item=std::move(waiting.front());waiting.pop_front();
            if(!accept(item.event,flags) || GetTickCount64()-item.when>60000)continue;
            started=GetTickCount64();
            busy=speech.speak(item.event.phrase((flags&OH_VOICE_TITLES)!=0));
            publish(state,busy?L"正在播报":L"语音不可用，请检查系统语音包");
            if(!busy)speech.voice.Reset();
        }
        DWORD delay=busy?100:INFINITE;
        if(enabled && (current&OH_VOICE_TOAST))delay=std::min(delay,DWORD(nextToast>now?nextToast-now:1));
        if(enabled && (current&OH_VOICE_AUTO))delay=std::min(delay,DWORD(nextScan>now?nextScan-now:1));
        WaitForSingleObject(wake,delay);
    }
    speech.stop();
}
DWORD WINAPI worker(LPVOID){
    HRESULT hr=RoInitialize(RO_INIT_MULTITHREADED);
    if(FAILED(hr)){publish(state,L"系统语音初始化失败");return 1;}
    try{run();}catch(...){publish(state,L"语音服务停止，请重启应用");}
    RoUninitialize();
    return 0;
}
bool dispatch(Event e){
    if(!e.valid() || e.id.size()>159)return false;
    DWORD options=0,size=sizeof(options);
    if(RegGetValueW(HKEY_CURRENT_USER,prefPath,prefKey,RRF_RT_REG_DWORD,nullptr,&options,&size)!=ERROR_SUCCESS ||
       !accept(e,options))return false;
    if(!(options&OH_VOICE_TITLES))e.title.clear();
    HWND hwnd=FindWindowW(L"MonitorInputSwitcherWnd",nullptr);
    if(!hwnd)return false;
    Message payload{};
    wcscpy(payload.agent,e.agent.c_str());wcscpy(payload.kind,e.kind.c_str());
    wcscpy(payload.title,clean(e.title).c_str());wcscpy(payload.id,e.id.c_str());
    COPYDATASTRUCT data{signature,sizeof(payload),&payload};
    DWORD_PTR received=0;
    return SendMessageTimeoutW(hwnd,WM_COPYDATA,0,(LPARAM)&data,SMTO_ABORTIFHUNG|SMTO_BLOCK,900,&received) && received!=0;
}
std::string hookData(){
    HANDLE in=GetStdHandle(STD_INPUT_HANDLE);
    if(!in || in==INVALID_HANDLE_VALUE || GetFileType(in)==FILE_TYPE_CHAR)return {};
    char bytes[4096];DWORD read=0;
    std::string result;
    while(ReadFile(in,bytes,sizeof(bytes),&read,nullptr) && read){
        if(result.size()+read>1024*1024)return {};
        result.append(bytes,read);
    }
    return result;
}
}

extern "C" {
int VoiceCommand(int argc,WCHAR** argv){
    if(!argv || argc<2)return -1;
    if(!_wcsicmp(argv[1],L"--agent-hook")){
        auto bytes=av::hookData();
        if((argc==3 || argc==4) && SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED))){
            {
                av::Hook hook;
                if(hook.parse(bytes))av::dispatch(hook.read(argv[2],argc==4?argv[3]:L""));
            }
            RoUninitialize();
        }
        DWORD written=0;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),"{}\n",3,&written,nullptr);
        return 0;
    }
    if(_wcsicmp(argv[1],L"--agent-event"))return -1;
    if(argc<4 || argc>6)return 64;
    av::Event event{av::lower(argv[2]),av::lower(argv[3]),argc>4?argv[4]:L"",argc>5?argv[5]:L""};
    return !event.valid()?64:av::dispatch(event)?0:1;
}
BOOL VoiceReceive(const COPYDATASTRUCT* data){
    if(!data || data->dwData!=av::signature || data->cbData!=sizeof(av::Message) || !data->lpData)return FALSE;
    av::Message m;
    memcpy(&m,data->lpData,sizeof m);
    if(m.agent[31] || m.kind[31] || m.title[127] || m.id[159])return FALSE;
    return av::enqueue({m.agent,m.kind,av::clean(m.title),m.id});
}
void VoiceStart(HWND hwnd){
    av::owner=hwnd;
    DWORD saved=0,size=sizeof(saved);
    if(RegGetValueW(HKEY_CURRENT_USER,av::prefPath,av::prefKey,RRF_RT_REG_DWORD,nullptr,&saved,&size)==ERROR_SUCCESS)
        av::flags=saved&av::allowedFlags;
    av::closing=false;
    av::wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(av::wake)av::thread=CreateThread(nullptr,0,av::worker,nullptr,0,nullptr);
    if(!av::thread)av::publish(av::state,L"语音服务初始化失败");
}
void VoiceStop(void){
    av::closing=true;
    if(av::wake)SetEvent(av::wake);
    if(av::thread){WaitForSingleObject(av::thread,INFINITE);CloseHandle(av::thread);av::thread=nullptr;}
    if(av::wake){CloseHandle(av::wake);av::wake=nullptr;}
    av::owner=nullptr;
}
DWORD VoiceFlags(void){return av::flags.load();}
void VoiceConfigure(DWORD flags){
    flags&=av::allowedFlags;
    av::flags=flags;
    if(RegSetKeyValueW(HKEY_CURRENT_USER,av::prefPath,av::prefKey,REG_DWORD,&flags,sizeof flags)!=ERROR_SUCCESS)
        MessageBoxW(av::owner,L"本次选择仅在当前运行期间生效。",L"无法保存语音设置",MB_ICONWARNING);
    if(av::wake)SetEvent(av::wake);
}
void VoiceTest(void){av::enqueue({L"codex",L"complete",L"星环工作台",L"",true});}
const WCHAR* VoiceState(void){return av::state.load();}
const WCHAR* VoiceNotifications(void){return av::source.load();}
const WCHAR* VoiceMetadata(void){return av::metadata.load();}
void VoiceGuide(HWND hwnd){
    WCHAR path[MAX_PATH]{};
    GetModuleFileNameW(nullptr,path,MAX_PATH);
    std::wstring message=L"系统通知\n请允许对应应用发送 Windows 通知。只识别明确的完成、失败或确认提示，缺少对话名时只播报来源和状态。只有提示音时可使用下面的方式。\n\n";
    message+=L"补充识别\n可单独开启 Codex 和 Antigravity 的本机任务检测。只查状态和对话名，不查询回复内容。\n\n";
    message+=L"事件命令\nGemini CLI 使用 AfterAgent 和 Notification。Codex 和 Claude Code 使用 Stop 和 PermissionRequest。Antigravity 使用 Stop。将示例中的 gemini 换为 codex、claude 或 antigravity。\n\n\"";
    message+=path;message+=L"\" --agent-hook gemini\n\nDSH NEXT 可接入独立插件。普通聊天通知不含明确状态时会跳过。";
    MessageBoxW(hwnd,message.c_str(),L"接入智能体",MB_OK|MB_ICONINFORMATION);
}
}
