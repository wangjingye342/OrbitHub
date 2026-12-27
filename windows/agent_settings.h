#pragma once
#include "settings.h"
#include "agent_voice.h"

enum { SID_VOICE=450, SID_VOICE_TOAST, SID_VOICE_AUTO, SID_VOICE_CONTENT,
       SID_VOICE_ATTENTION, SID_VOICE_TEST, SID_VOICE_GUIDE, SID_VOICE_END };

static int buildVoiceRows(SetRow* rows,DWORD flags,const WCHAR* source,const WCHAR* metadata,const WCHAR* status) {
    const BOOL enabled=(flags&OH_VOICE_ON)!=0;
    const WCHAR* notice=enabled && (flags&OH_VOICE_TOAST)?source:L"只识别智能体发来的新通知";
    const WCHAR* automatic=enabled && (flags&OH_VOICE_AUTO)?metadata:
        L"补充检测 Codex 和 Antigravity 的任务状态与对话名";
    struct VoiceOption {int kind,id;DWORD flag;const WCHAR *name,*value;};
    const struct VoiceOption items[]={
        {SR_GROUP,0,0,L"智能体语音播报",L"仅本机"},
        {SR_SWITCH,SID_VOICE,OH_VOICE_ON,L"语音播报",L"使用本机语音，不朗读回复正文"},
        {SR_SWITCH,SID_VOICE_TOAST,OH_VOICE_TOAST,L"检测系统通知",notice},
        {SR_SWITCH,SID_VOICE_AUTO,OH_VOICE_AUTO,L"自动识别本机任务",automatic},
        {SR_ROW,SID_VOICE_CONTENT,0,L"播报内容",(flags&OH_VOICE_TITLES)?L"智能体和对话名":L"仅智能体"},
        {SR_SWITCH,SID_VOICE_ATTENTION,OH_VOICE_ATTENTION,L"等待确认时提醒",NULL},
        {SR_ROW,SID_VOICE_TEST,0,L"试听",status},
        {SR_ROW,SID_VOICE_GUIDE,0,L"接入智能体",L"通知与完成回调"}
    };
    for(int i=0;i<(int)_countof(items);i++){
        SetRow *r=&rows[i];
        ZeroMemory(r,sizeof(*r));
        r->tab=STAB_GENERAL;r->kind=items[i].kind;r->id=items[i].id;
        r->enabled=r->id!=0 && (enabled || (r->id!=SID_VOICE_TOAST &&
            r->id!=SID_VOICE_AUTO && r->id!=SID_VOICE_ATTENTION));
        r->on=(items[i].flag&flags)!=0;
        wcsncpy(r->label,items[i].name,63);
        if(items[i].value)wcsncpy(r->value,items[i].value,71);
    }
    return _countof(items);
}
