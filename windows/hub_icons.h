#pragma once

// Shell type icons only. Neither a received path nor file contents are
// supplied to the shell. Cold lookups run outside the panel's paint loop.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <list>
#include <memory>
#include <mutex>
#include <string>

namespace HubIcons {
namespace detail {

inline std::wstring extension(const std::wstring &path) {
    const auto dot=path.find_last_of(L'.');
    if(dot==std::wstring::npos || !dot || path[dot-1]==L'\\' || path[dot-1]==L'/' ||
       dot+1==path.size() || path.size()-dot>25)return {};
    auto value=path.substr(dot);
    for(size_t i=1;i<value.size();++i) {
        auto &c=value[i];
        if(c>=L'A' && c<=L'Z')c+=L'a'-L'A';
        if(!(c>=L'a' && c<=L'z') && !(c>=L'0' && c<=L'9') &&
           c!=L'_' && c!=L'+' && c!=L'-')return {};
    }
    return value;
}

// Request the extra-large (usually 48px) shell image, also used at 2x.
// A large SHFILEINFO icon is the fallback on a reduced shell installation.
inline HICON association(const std::wstring &ext) {
    const auto name=L"document"+ext;
    SHFILEINFOW info{};
    if(SHGetFileInfoW(name.c_str(),FILE_ATTRIBUTE_NORMAL,&info,sizeof info,
                      SHGFI_SYSICONINDEX|SHGFI_USEFILEATTRIBUTES)) {
        IImageList *images=nullptr;
        if(SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE,IID_PPV_ARGS(&images))) && images) {
            HICON icon=nullptr;
            images->GetIcon(info.iIcon,ILD_TRANSPARENT,&icon);
            images->Release();
            if(icon)return icon;
        }
    }
    return SHGetFileInfoW(name.c_str(),FILE_ATTRIBUTE_NORMAL,&info,sizeof info,
                          SHGFI_ICON|SHGFI_LARGEICON|SHGFI_USEFILEATTRIBUTES)?info.hIcon:nullptr;
}

constexpr int side=48;
using Pixels=std::array<DWORD,side*side>;
using Image=std::shared_ptr<Pixels>;

// Drawing onto black and white recovers premultiplied RGB and alpha for
// both modern icons and legacy AND masks. Bitmap(HICON) can lose alpha,
// leaving a black rectangle when composited onto a dark layered window.
inline Image load(const std::wstring &ext) {
    auto result=std::make_shared<Pixels>();
    HICON icon=association(ext);
    if(!icon)return {};
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=side;
    info.bmiHeader.biHeight=-2*side;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    void *bits=nullptr;
    auto dib=dc?CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0):nullptr;
    auto old=dib?SelectObject(dc,dib):nullptr;
    bool visible=false;
    if(old && old!=HGDI_ERROR && bits) {
        auto black=static_cast<DWORD *>(bits),white=black+result->size();
        std::fill(black,white,0xff000000u);
        std::fill_n(white,result->size(),0xffffffffu);
        if(DrawIconEx(dc,0,0,icon,side,side,0,nullptr,DI_NORMAL) &&
           DrawIconEx(dc,0,side,icon,side,side,0,nullptr,DI_NORMAL) && GdiFlush()) {
            for(size_t i=0;i<result->size();++i) {
                int delta=0;
                for(int shift:{0,8,16})
                    delta+=int((white[i]>>shift)&255)-int((black[i]>>shift)&255);
                auto alpha=DWORD(255-std::clamp((delta+1)/3,0,255));
                DWORD pixel=alpha<<24;
                for(int shift:{0,8,16})
                    pixel|=std::min(alpha,(black[i]>>shift)&255)<<shift;
                (*result)[i]=pixel;
                visible|=alpha!=0;
            }
        }
        SelectObject(dc,old);
    }
    if(dib)DeleteObject(dib);
    if(dc)DeleteDC(dc);
    DestroyIcon(icon);
    return visible?result:Image{};
}

struct Entry {
    std::wstring ext;
    Image image;
    bool finished=false;
};
struct Cache {
    std::mutex mutex;
    std::list<Entry> entries;
    bool working=false;
};
constexpr size_t capacity=48;
inline std::shared_ptr<Cache> &owner() {
    static std::shared_ptr<Cache> cache;
    return cache;
}

// At most one job drains outstanding requests for the current panel.
// Workers hold no GDI+ objects, window handles or references to shelf data.
inline DWORD WINAPI worker(void *raw) {
    std::unique_ptr<std::shared_ptr<Cache>> job(static_cast<std::shared_ptr<Cache> *>(raw));
    auto &cache=**job;
    const HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    try {
        std::unique_lock<std::mutex> lock(cache.mutex);
        for(;;) {
            auto next=std::find_if(cache.entries.begin(),cache.entries.end(),
                                   [](const Entry &entry){return !entry.finished;});
            if(next==cache.entries.end())break;
            const auto key=next->ext;
            lock.unlock();
            Image image;
            if(SUCCEEDED(hr) || hr==RPC_E_CHANGED_MODE)image=load(key);
            lock.lock();
            for(auto &entry:cache.entries)if(entry.ext==key) {
                entry.image=std::move(image);
                entry.finished=true;
                break;
            }
        }
        cache.working=false;
    } catch(...) {
        std::lock_guard<std::mutex> lock(cache.mutex);
        cache.entries.clear();
        cache.working=false;
    }
    if(SUCCEEDED(hr))CoUninitialize();
    return 0;
}

// Called on the panel thread. Entries are most-recently used first. A
// failed lookup is cached too, so the fallback doesn't cause a retry loop.
inline Image request(const std::wstring &path) try {
    auto ext=extension(path);
    if(ext.empty())return {};
    auto &cache=owner();
    if(!cache)cache=std::make_shared<Cache>();
    std::lock_guard<std::mutex> lock(cache->mutex);
    auto &entries=cache->entries;
    for(auto it=entries.begin();it!=entries.end();++it)if(it->ext==ext) {
        entries.splice(entries.begin(),entries,it);
        return it->image;
    }
    if(!cache->working) {
        auto job=std::make_unique<std::shared_ptr<Cache>>(cache);
        if(!QueueUserWorkItem(worker,job.get(),WT_EXECUTEDEFAULT))return {};
        job.release();
        cache->working=true;
    }
    entries.push_front({std::move(ext),{},false});
    if(entries.size()>capacity)entries.pop_back();
    return {};
} catch(...) {return {};}

} // namespace detail

inline void prefetch(const std::wstring &path) {detail::request(path);}
inline bool ready(const std::wstring &path) {return bool(detail::request(path));}

inline bool draw(Gdiplus::Graphics &g,const std::wstring &path,Gdiplus::RectF box) {
    if(box.IsEmptyArea())return false;
    auto pixels=detail::request(path);
    if(!pixels)return false;
    using namespace Gdiplus;
    constexpr int n=detail::side;
    Bitmap image(n,n,n*4,PixelFormat32bppPARGB,reinterpret_cast<BYTE *>(pixels->data()));
    if(image.GetLastStatus()!=Ok)return false;
    const float size=std::min(box.Width,box.Height);
    RectF target(box.X+(box.Width-size)/2,box.Y+(box.Height-size)/2,size,size);
    auto state=g.Save();
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    auto status=g.DrawImage(&image,target,0.f,0.f,float(n),float(n),UnitPixel);
    g.Restore(state);
    return status==Ok;
}

inline void shutdown() {
    auto cache=std::move(detail::owner());
    if(cache) {
        std::lock_guard<std::mutex> lock(cache->mutex);
        cache->entries.clear();
    }
}
} // namespace HubIcons
