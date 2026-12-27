// All examples are synthetic. Real speech is rendered to memory, never to
// speakers. The optional live probe verifies WinRT availability, not history.
#include "../windows/agent_voice.cpp"
#include <cassert>
#include <cstdio>
using namespace av;
static void examples(){
    assert(appName(L"OpenAI.Codex_2p2nqsd0c76g0!App")==L"codex");
    assert(appName(L"electron.app.Antigravity")==L"antigravity");
    assert(appName(L"Claude_pzs8sxrjxfjjc!Claude")==L"claude");
    assert(appName(L"com.google.Gemini")==L"gemini");
    assert(appName(L"electron.app.DSH NEXT")==L"dsh");
    assert(appName(L"other.codex.app").empty());
    assert(!classify(L"codex",{L"更新完成",L"普通消息"}).valid());
    assert(!classify(L"dsh",{L"用户提问",L"这是回答"}).valid());
    assert(classify(L"dsh",{L"回合未能完成"}).phrase(true)==L"DSH，任务失败");
    auto e=classify(L"codex",{L"OrbitHub",L"Task complete",L"不要读取这条回复"});
    assert(e.phrase(true)==L"Codex，OrbitHub，任务已完成");
    assert(e.phrase(false)==L"Codex，任务已完成");
    assert(classify(L"claude",{L"Claude needs your approval",L"private command"}).phrase(true)==L"Claude，需要你确认");
    assert(classify(L"codex",{L"Codex",L"Task completed",L"private"}).phrase(true)==L"Codex，任务已完成");
    assert(classify(L"gemini",{L"任务已完成",L"对话：报价"}).phrase(true)==L"Gemini，报价，任务已完成");
    assert(classify(L"antigravity",{L"计划书 · 需要你确认"}).phrase(true)==L"Antigravity，计划书，需要你确认");
    assert(classify(L"codex",{L"Task complete",L"secret text"}).title.empty());
    assert(classify(L"codex",{L"Codex · 备忘录 · 已完成"}).phrase(true)==L"Codex，备忘录，任务已完成");
    assert(classify(L"codex",{L"Codex has finished working"}).phrase(true)==L"Codex，任务已完成");
    assert(classify(L"codex",{L"Task complete: private reply"}).title.empty());
    assert(classify(L"claude",{L"Approval required: command"}).title.empty());
    assert(classify(L"claude",{L"Claude",L"Agent running",L"Task complete: private"}).kind.empty());
    assert(classify(L"claude",{L"/Users/example",L"Task completed"}).title.empty());
    assert(clean(L"https://example.org").empty() && clean(L"<voice>bad</voice>").empty());
    assert(clean(L"abc\npwd").empty());
    Recent seen;e.id=L"turn1";
    assert(seen.accept(e,100) && !seen.accept(e,101));
    e.id=L"turn2";assert(seen.accept(e,300));
    e.id=L"toast:1";assert(!seen.accept(e,400));
    e.id=L"toast:2";e.title=L"第二台";assert(seen.accept(e,405));
    e.kind=L"attention";assert(seen.accept(e,410));
    e.id=L"session:work:1";assert(seen.accept(e,6000));
    e.id=L"work:1";assert(!seen.accept(e,6010));
    e.id=L"work:2";assert(seen.accept(e,6020));
    e.id=L"work:1";assert(!seen.accept(e,16000));
    Recent bursts;
    e.id=L"toast:3";assert(bursts.accept(e,100));
    e.id=L"a";assert(!bursts.accept(e,105));
    e.id=L"b";assert(bursts.accept(e,110));
    e.id=L"a";assert(!bursts.accept(e,6000));
    Recent callbacks;
    e.id.clear();assert(callbacks.accept(e,100) && !callbacks.accept(e,115));
    e.id=L"side";assert(!callbacks.accept(e,120));
    e.id=L"main";assert(callbacks.accept(e,200));
    e.id=L"side";assert(!callbacks.accept(e,8000));
    e.id=L"main";assert(!callbacks.accept(e,8000));
    assert(!accept(e,OH_VOICE_ON) && !accept(e,OH_VOICE_ATTENTION));
    assert(accept(e,OH_VOICE_ON|OH_VOICE_ATTENTION));
    assert(!VoiceReceive(nullptr));
    Hook h;
    assert(!h.parse("not json") && !h.parse(std::string(1024*1024+1,' ')));
    auto from=[](const char* data,const wchar_t* app=L"codex"){
        Hook hook;
        assert(hook.parse(data));
        return hook.read(app,L"");
    };
    auto a=from(R"({"hook_event_name":"Stop","thread_title":"星环","turn_id":"42","last_assistant_message":"never speak this"})");
    assert(a.kind==L"complete" && a.title==L"星环" && a.id==L"42");
    assert(!from(R"({"hook_event_name":"Stop","error":{"message":"denied"}})").valid());
    assert(!from(R"({"hook_event_name":"Stop","stop_hook_active":true})").valid());
    assert(!from(R"({"hook_event_name":"Stop","agent_id":"child"})").valid());
    assert(!from(R"({"hookEventName":"Stop","fullyIdle":false})").valid());
    assert(!from(R"({"hookEventName":"Stop","terminationReason":"USER_CANCELED"})").valid());
    assert(!from(R"({"hookEventName":"Stop","conversationId":"a","rootConversationId":"b"})").valid());
    assert(from(R"({"hookEventName":"Stop","fullyIdle":true,"conversationId":"a","lastUserInputStepIndex":7})").id==L"a:7");
    assert(from(R"({"hookEventName":"Stop","error":"","fullyIdle":true,"terminationReason":"TERMINAL_CUSTOM_HOOK","conversation_id":"g","last_user_input_step_index":3})",L"antigravity").id==L"g:3");
    assert(!from(R"({"hookEventName":"Stop","error":"failed"})",L"antigravity").valid());
    assert(!from(R"({"hookEventName":"Stop","fully_idle":false})",L"antigravity").valid());
    assert(from(R"({"hook_event_name":"StopFailure"})").kind==L"failed");
    assert(from(R"({"hook_event_name":"AfterAgent","prompt_response":"private data"})").title.empty());
    assert(from(R"({"hook_event_name":"PermissionRequest","message":"private"})").kind==L"attention");
    assert(from(R"({"hook_event_name":"Notification","notification_type":"permission_prompt"})").kind==L"attention");
    assert(from(R"({"hook_event_name":"Notification","notification_type":"ToolPermission"})").kind==L"attention");
    assert(!from(R"({"hook_event_name":"Notification","notification_type":"idle_prompt"})").valid());
    assert(from(R"({"hook_event_name":"PermissionRequest","title":"private"})").title.empty());
    assert(from(R"({"hook_event_name":"Notification","notification_type":"permission_prompt","title":"private"})").title.empty());
}
// Exercise the receiving window's validation and privacy gate without
// creating an actual tray app, accessing user settings or playing speech.
static void inbox(){
    Message data{L"codex",L"complete",L"私密标题",L"example"};
    COPYDATASTRUCT copy{signature,sizeof(data),&data};
    assert(!VoiceReceive(&copy));
    wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    thread=GetCurrentThread();
    flags=OH_VOICE_ON;
    assert(VoiceReceive(&copy) && queue.size()==1 && queue.front().event.title.empty());
    assert(WaitForSingleObject(wake,0)==WAIT_OBJECT_0);
    flags=OH_VOICE_ON|OH_VOICE_TITLES;
    assert(VoiceReceive(&copy) && queue.back().event.title==L"私密标题");
    wcscpy(data.kind,L"attention");
    assert(!VoiceReceive(&copy));
    flags=allowedFlags;
    assert(VoiceReceive(&copy));
    data.title[127]=L'x';
    assert(!VoiceReceive(&copy));
    data.title[127]=0;--copy.cbData;
    assert(!VoiceReceive(&copy));
    ++copy.cbData;--copy.dwData;
    assert(!VoiceReceive(&copy));
    flags=baseFlags;queue.clear();
    thread=nullptr;
    CloseHandle(wake);wake=nullptr;
}
static void voiceToMemory(){
    Speech speech;
    assert(speech.initialize());
    ComPtr<IStream> sink;
    assert(SUCCEEDED(CreateStreamOnHGlobal(nullptr,TRUE,&sink)));
    ComPtr<ISpStream> stream;
    assert(SUCCEEDED(CoCreateInstance(CLSID_SpStream,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&stream))));
    // MinGW's SAPI import library does not export SPDFID_WaveFormatEx.
    static const GUID wave={0xc31adbae,0x527f,0x4ff5,{0xa2,0x30,0xf6,0x2b,0xb6,0x1f,0xf7,0x0c}};
    WAVEFORMATEX format{WAVE_FORMAT_PCM,1,22050,44100,2,16,0};
    assert(SUCCEEDED(stream->SetBaseStream(sink.Get(),wave,&format)));
    assert(SUCCEEDED(speech.voice->SetOutput(stream.Get(),FALSE)));
    assert(speech.speak(L"测试助手，星环工作台，任务已完成"));
    assert(speech.voice->WaitUntilDone(15000)==S_OK);
    STATSTG data{};
    assert(SUCCEEDED(sink->Stat(&data,STATFLAG_NONAME)) && data.cbSize.QuadPart>1000);
    printf("Local SAPI rendered %llu bytes to memory.\n",data.cbSize.QuadPart);
}
int main(int argc,char** argv){
    assert(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)));
    examples();
    inbox();
    if(argc>1 && !strcmp(argv[1],"--local")){
        voiceToMemory();
        Notifications source;
        source.after=Notifications::now()+1200000000LL; // never inspect any notification's text
        std::vector<Event> events;
        int status=0;
        for(int i=0;i<60 && !status;i++){status=source.poll(events);Sleep(50);}
        printf("Notification API result %d\n",status);
        assert(status==1 && events.empty());
    }
    RoUninitialize();
    puts("Notification classification, hooks, privacy filters and de-duplication passed.");
}
