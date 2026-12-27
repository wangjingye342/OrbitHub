// Standalone, no registry, desktop enumeration or live display interaction.
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
static std::map<std::wstring,std::vector<BYTE>> prefs;
static bool canSave=true;
static LSTATUS readSetting(HKEY,LPCWSTR,LPCWSTR key,DWORD,LPDWORD,LPVOID out,LPDWORD bytes) {
    auto it=prefs.find(key);
    if(it==prefs.end())return ERROR_FILE_NOT_FOUND;
    if(it->second.size()>*bytes)return ERROR_MORE_DATA;
    *bytes=DWORD(it->second.size());memcpy(out,it->second.data(),*bytes);
    return ERROR_SUCCESS;
}
static LSTATUS saveSetting(HKEY,LPCWSTR,LPCWSTR key,DWORD type,const void *src,DWORD bytes) {
    if(!canSave)return ERROR_ACCESS_DENIED;
    if(type==REG_MULTI_SZ) {
        auto ids=static_cast<const WCHAR *>(src);
        size_t n=bytes/sizeof(WCHAR);
        assert(n>=2&&!ids[n-1]&&!ids[n-2]);
    } else assert(type==REG_DWORD && bytes==sizeof(DWORD));
    auto data=static_cast<const BYTE *>(src);
    prefs[key]={data,data+bytes};return ERROR_SUCCESS;
}
#define RegSetKeyValueW saveSetting
#define RegGetValueW readSetting
#include "../windows/hub_trigger.h"
#undef RegGetValueW
#undef RegSetKeyValueW

using namespace HubTrigger;
static int scans=0;
static vector<Screen> live;
static vector<Screen> scan() {++scans;return live;}
static HMONITOR monitor(int id){return reinterpret_cast<HMONITOR>(uintptr_t(id));}

static void preview(const WCHAR *file,Draft &d,float scale) {
    using namespace Gdiplus;
    Bitmap bitmap(int(ceil(d.width*scale)),int(ceil(d.height()*scale)),PixelFormat32bppPARGB);
    {Graphics g(&bitmap);d.paint(g,scale);}
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    assert(bitmap.Save(file,&png,nullptr)==Ok);
    for(int i=0;i<d.count()+2;i++) {
        auto box=d.box(i);
        assert(d.hit(box.X+5,box.Y+box.Height/2)==(d.enabled(i)?i:-1));
        assert(box.GetBottom()<=d.height() && box.GetRight()<=d.width);
    }
}

int main() {
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;
    assert(Gdiplus::GdiplusStartup(&token,&input,nullptr)==Gdiplus::Ok);
    live={{monitor(1),L"DISPLAY1",L"1 · 泰坦军团",L"2560 × 1080 · 主屏",{L"PATH-A"}},
          {monitor(2),L"DISPLAY2",L"2 · 泰坦军团",L"2560 × 1080",{L"PATH-B"}},
          {monitor(3),L"DISPLAY3",L"3 · DELL U2723QE",L"3840 × 2160",{L"PATH-C"}}};
    Preferences p(scan);p.load();
    assert(p.span()==240 && p.depth()==7 && p.allowed(monitor(1)) && !p.allowed(nullptr));
    assert(!wcscmp(p.screensName(),L"全部屏幕") && scans==0);
    Draft size(false,1,{},{});
    preview(L"trigger-size.png",size,1);
    const int span[]={132,240,360,520},depth[]={3,7,12,18};
    for(int i=0;i<4;i++) {
        size.toggle(i);assert(size.checked(i));assert(p.persist(size));
        Preferences again(scan);again.load();
        assert(again.span()==span[i] && again.depth()==depth[i]);
        assert(!wcscmp(p.sizeName(),again.sizeName()));
    }
    Draft screens(true,3,{},live);
    assert(screens.checked(0) && !screens.checked(1));
    screens.toggle(1);screens.toggle(3);
    assert(!screens.checked(0) && screens.checked(1) && screens.checked(3));
    assert(screens.selected.size()==2 && !screens.checked(2));
    preview(L"trigger-screens.png",screens,1.08f);
    screens.dark=false;
    preview(L"trigger-screens-light.png",screens,1);
    assert(p.persist(screens));
    p.load();assert(p.span()==520 && p.depth()==18);
    for(int i=0;i<10;i++)assert(p.allowed(monitor(1))&&!p.allowed(monitor(2))&&p.allowed(monitor(3)));
    assert(scans==1 && wcsstr(p.screensName(),L"2 块"));
    // Toolbar and device handoff use stable display IDs but independent
    // selections. Either selection may be changed without disturbing the other.
    Preferences devices(scan,true);devices.load();
    assert(devices.allowed(monitor(2)) && devices.allowed(monitor(1)));
    Draft handoff(true,1,{},live);
    handoff.handoff=true;handoff.toggle(2);
    preview(L"trigger-handoff.png",handoff,1);
    assert(devices.persist(handoff));devices.load();
    assert(!devices.allowed(monitor(1)) && devices.allowed(monitor(2)) && !devices.allowed(monitor(3)));
    assert(p.allowed(monitor(1)) && !p.allowed(monitor(2)));
    assert(prefs[screensKey]!=prefs[handoffScreensKey]);
    // The editor uses map order, not the volatile Windows DISPLAY number.
    auto list=live;
    list[0].bounds={0,0,1440,900};list[1].bounds={0,-1080,1920,0};list[2].bounds={1440,0,2880,900};
    DeviceScreens map(list);
    assert(map.count()==3 && map.mask(p.selection())==6 && map.mask(devices.selection())==1);
    assert(map.mask({})==0 && map.mask({L"DISCONNECTED"})==-1);
    assert(!map.apply(p,8) && !map.apply(p,-1));
    assert(map.apply(p,1) && p.selection()==Keys{L"PATH-B"} && map.apply(p,6));
    canSave=false;assert(!map.apply(p,2) && map.mask(p.selection())==6);canSave=true;
    std::swap(list[0].bounds,list[1].bounds);
    DeviceScreens moved(list);assert(moved.context!=map.context && moved.mask(p.selection())==5);
    list.pop_back();DeviceScreens unplugged(list);
    assert(unplugged.mask(p.selection())==-1 && !unplugged.apply(p,1));
    list[1].keys=list[0].keys;assert(DeviceScreens(list).count()==0);
    int before=scans;
    // Same model, different path. A changed handle or ordinal never grants access.
    live[0].keys={L"PATH-B"};live[1].keys={L"PATH-A"};
    live[1].monitor=monitor(4);live.pop_back();
    p.invalidate();
    assert(!p.allowed(monitor(1)) && p.allowed(monitor(4)) && !p.allowed(monitor(2)));
    assert(scans==before+1 && wcsstr(p.screensName(),L"未连接"));
    devices.invalidate();assert(devices.allowed(monitor(1)) && !devices.allowed(monitor(4)));
    Draft offline(true,3,screens.selected,live);
    assert(offline.count()==4 && offline.checked(3));
    preview(L"trigger-offline.png",offline,1);
    offline.toggle(3);
    assert(offline.selected==Keys{L"PATH-A"});
    canSave=false;
    assert(!p.persist(offline));canSave=true;
    live[0].attach(L"path-c",L"DELL U2723QE");
    p.invalidate();
    assert(p.allowed(monitor(1)) && p.allowed(monitor(4))); // cloned desktop contains C
    assert(p.persist(offline));
    assert(!p.allowed(monitor(1)) && p.allowed(monitor(4)));
    offline.toggle(2);
    assert(offline.selected.empty() && !offline.checked(0));
    assert(!offline.enabled(offline.count()+1) && !p.persist(offline) && !p.allowed(monitor(1)));
    live.clear();p.invalidate();
    assert(!p.allowed(monitor(1)) && !wcscmp(p.screensName(),L"已选屏幕未连接"));
    offline.toggle(0);assert(offline.selected.empty() && offline.checked(0));
    assert(p.persist(offline));p.load();
    assert(p.allowed(monitor(9)) && !wcscmp(p.screensName(),L"全部屏幕"));
    Draft virtualOnly(true,1,{},{{monitor(5),L"DISPLAY5",L"5 · 远程屏幕",L"",{}}});
    virtualOnly.toggle(1);assert(virtualOnly.checked(0) && !virtualOnly.enabled(1));
    virtualOnly.move(1);assert(virtualOnly.focus==0);
    virtualOnly.move(1);assert(virtualOnly.focus==virtualOnly.count());
    virtualOnly.move(-1);assert(virtualOnly.focus==0);
    prefs[sizeKey]={255,255,255,255};p.load();
    assert(p.span()==240 && p.depth()==7);
    Gdiplus::GdiplusShutdown(token);
    puts("Trigger presets, multi-screen selection, hotplug, clones, draft, persistence and rendering passed.");
}
