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
// The picker only processes events sent to its own focused window.
bool recordBinding(HWND owner,bool direct,Binding &binding);
}
