#pragma once
#include <windows.h>
#include <string>

namespace OrbitHandoff {
constexpr UINT tiltLeft=256,tiltRight=257;
inline UINT modifier(UINT key) {
    switch(key) {
        case VK_CONTROL:case VK_LCONTROL:case VK_RCONTROL:return MOD_CONTROL;
        case VK_SHIFT:case VK_LSHIFT:case VK_RSHIFT:return MOD_SHIFT;
        case VK_MENU:case VK_LMENU:case VK_RMENU:return MOD_ALT;
        case VK_LWIN:case VK_RWIN:return MOD_WIN;
    }
    return 0;
}
inline bool down(UINT key) {return key && key<256 && (GetAsyncKeyState(key)&0x8000);}
inline UINT modifiers() {
    return (down(VK_CONTROL)?MOD_CONTROL:0)|(down(VK_SHIFT)?MOD_SHIFT:0)|
           (down(VK_MENU)?MOD_ALT:0)|((down(VK_LWIN)||down(VK_RWIN))?MOD_WIN:0);
}
inline bool mainButton() {return down(VK_LBUTTON)||down(VK_RBUTTON);}
inline bool otherButton(UINT except=0) {
    for(UINT key:{VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2})if(key!=except && down(key))return true;
    return false;
}

struct Binding {
    UINT key=0,mods=0;
    bool mouse() const {return (key>=VK_MBUTTON && key<=VK_XBUTTON2) || tilt();}
    bool tilt() const {return key==tiltLeft || key==tiltRight;}
    bool valid(bool direct) const {
        if(mods>15 || key==VK_ESCAPE || key==VK_F12 || modifier(key))return false;
        if(!key)return !direct && mods!=0;
        if(mouse())return direct || !tilt();
        if(key<VK_BACK || key>=255 || key==VK_PACKET || key==VK_PROCESSKEY)return false;
        // Keep ordinary typing available. Standalone function & media keys
        // also cover many shortcuts emitted by programmable mouse buttons.
        return !direct || (mods&(MOD_CONTROL|MOD_ALT|MOD_WIN)) ||
            (key>=VK_F1 && key<=VK_F24) || (key>=VK_BROWSER_BACK && key<=VK_LAUNCH_APP2);
    }
    bool held() const {
        return (key || mods) && modifiers()==mods && (!key || down(key)) &&
               !mainButton() && !otherButton(key);
    }
    UINT packed() const {return key|(mods<<9);}
    static Binding unpack(UINT v) {return {v&511,(v>>9)&15};}
    std::wstring label() const {
        std::wstring name;
        auto add=[&](const WCHAR *s){if(!name.empty())name+=L" + ";name+=s;};
        if(mods&MOD_CONTROL)add(L"Ctrl");
        if(mods&MOD_ALT)add(L"Alt");
        if(mods&MOD_SHIFT)add(L"Shift");
        if(mods&MOD_WIN)add(L"Win");
        switch(key){
            case 0:break;
            case VK_MBUTTON:add(L"鼠标中键");break;
            case VK_XBUTTON1:add(L"鼠标侧键 1");break;
            case VK_XBUTTON2:add(L"鼠标侧键 2");break;
            case tiltLeft:add(L"滚轮左拨");break;
            case tiltRight:add(L"滚轮右拨");break;
            case VK_BROWSER_BACK:add(L"浏览器后退");break;
            case VK_BROWSER_FORWARD:add(L"浏览器前进");break;
            case VK_MEDIA_PLAY_PAUSE:add(L"播放 / 暂停");break;
            case VK_MEDIA_PREV_TRACK:add(L"上一曲");break;
            case VK_MEDIA_NEXT_TRACK:add(L"下一曲");break;
            default:{
                WCHAR label[48]={};
                if(key>=VK_F1 && key<=VK_F24)swprintf(label,48,L"F%u",key-VK_F1+1);
                else if((key>='0' && key<='9') || (key>='A' && key<='Z')) label[0]=WCHAR(key);
                else {
                    UINT code=MapVirtualKeyW(key,MAPVK_VK_TO_VSC_EX);
                    if(!code || !GetKeyNameTextW(((code&255)<<16)|((code&0xff00)?1<<24:0),label,48))
                        swprintf(label,48,L"VK %02X",key);
                }
                add(label);break;
            }
        }
        return name;
    }
};
inline Binding defaultKey(bool direct) {
    return direct?Binding{'K',MOD_CONTROL|MOD_ALT}:Binding{0,MOD_CONTROL};
}

// Use physical USB keyboard usages on the wire, never platform VKs or
// localized key names. Leave nonportable media keys and wheel tilt local.
inline int usage(UINT key) {
    if(key>='A' && key<='Z')return 4+key-'A';
    if(key>='1' && key<='9')return 30+key-'1';
    if(key>=VK_F1 && key<=VK_F12)return 58+key-VK_F1;
    if(key>=VK_F13 && key<=VK_F24)return 104+key-VK_F13;
    if(key>=VK_NUMPAD1 && key<=VK_NUMPAD9)return 89+key-VK_NUMPAD1;
    if(key>=VK_MBUTTON && key<=VK_XBUTTON2)return 0x1002+key-VK_MBUTTON;
    switch(key){
        case 0:return 0;case '0':return 39;case VK_RETURN:return 40;
        case VK_BACK:return 42;case VK_TAB:return 43;case VK_SPACE:return 44;
        case VK_OEM_MINUS:return 45;case VK_OEM_PLUS:return 46;
        case VK_OEM_4:return 47;case VK_OEM_6:return 48;case VK_OEM_5:return 49;
        case VK_OEM_1:return 51;case VK_OEM_7:return 52;case VK_OEM_3:return 53;
        case VK_OEM_COMMA:return 54;case VK_OEM_PERIOD:return 55;case VK_OEM_2:return 56;
        case VK_INSERT:return 73;case VK_HOME:return 74;case VK_PRIOR:return 75;
        case VK_DELETE:return 76;case VK_END:return 77;case VK_NEXT:return 78;
        case VK_RIGHT:return 79;case VK_LEFT:return 80;case VK_DOWN:return 81;case VK_UP:return 82;
        case VK_DIVIDE:return 84;case VK_MULTIPLY:return 85;case VK_SUBTRACT:return 86;
        case VK_ADD:return 87;case VK_NUMPAD0:return 98;case VK_DECIMAL:return 99;
        default:return -1;
    }
}
inline int sharedMods(UINT mods){
    return (mods&MOD_CONTROL?1:0)|(mods&MOD_ALT?2:0)|(mods&MOD_SHIFT?4:0)|(mods&MOD_WIN?8:0);
}
inline bool sharedBinding(int code,int mods,bool direct,Binding& result) {
    if(code<0 || mods<0 || mods>15)return false;
    UINT key=0;
    while(key<255 && usage(key)!=code)++key;
    Binding value{key,UINT((mods&1?MOD_CONTROL:0)|(mods&2?MOD_ALT:0)|
                          (mods&4?MOD_SHIFT:0)|(mods&8?MOD_WIN:0))};
    if(key>=255 || !value.valid(direct))return false;
    result=value;
    return true;
}
// The picker only processes events sent to its own focused window.
bool recordBinding(HWND owner,bool direct,Binding &binding);
}
