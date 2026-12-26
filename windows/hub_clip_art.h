#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <gdiplus.h>
#include <algorithm>
#include <optional>

namespace HubClipArt {
namespace detail {
// Loaded on the hub's UI thread. Keep only the decoded, premultiplied
// bitmap. The PNG decoder and its backing stream die after the first draw.
struct Picture {
    bool attempted=false;
    std::optional<Gdiplus::Bitmap> bitmap;

    bool decode(IStream *source) {
        using namespace Gdiplus;
        Bitmap png(source,FALSE);
        if(png.GetLastStatus()!=Ok || png.GetWidth()!=128 || png.GetHeight()!=128)return false;
        bitmap.emplace(128,128,PixelFormat32bppPARGB);
        if(bitmap->GetLastStatus()!=Ok)return false;
        Graphics g(&*bitmap);
        g.SetCompositingMode(CompositingModeSourceCopy);
        return g.DrawImage(&png,0,0,128,128)==Ok;
    }

    bool load(int id) {
        if(attempted)return bitmap.has_value();
        attempted=true;
        HMODULE module=GetModuleHandleW(nullptr);
        HRSRC resource=FindResourceW(module,MAKEINTRESOURCEW(id),MAKEINTRESOURCEW(10)); // RT_RCDATA
        if(!resource)return false;
        DWORD size=SizeofResource(module,resource);
        const void *bytes=LockResource(LoadResource(module,resource));
        if(!bytes || !size)return false;
        IStream *stream=nullptr;
        if(FAILED(CreateStreamOnHGlobal(nullptr,TRUE,&stream)))return false;
        ULONG written=0;
        bool ok=SUCCEEDED(stream->Write(bytes,size,&written)) && written==size &&
                SUCCEEDED(stream->Seek(LARGE_INTEGER{},STREAM_SEEK_SET,nullptr)) && decode(stream);
        stream->Release();
        if(!ok)bitmap.reset();
        return ok;
    }
};
inline Picture images[3];
} // namespace detail

// A standalone test or development executable may omit the .rc file.
// Return false so its caller can use the existing vector fallback.
inline bool draw(Gdiplus::Graphics &g,int index,Gdiplus::RectF box,float intensity) {
    using namespace Gdiplus;
    if(index<0 || index>=3 || box.IsEmptyArea())return false;
    auto &picture=detail::images[index];
    if(!picture.load(301+index))return false;
    const float t=std::clamp(intensity,0.f,1.f);
    ImageAttributes attrs;
    attrs.SetWrapMode(WrapModeTileFlipXY);
    if(t<1) {
        // RGB -> luminance plus retained chroma. Alpha is never dimmed.
        const float luminance[]={.2126f,.7152f,.0722f};
        const float saturation=.1f+.9f*t,brightness=.64f+.36f*t;
        ColorMatrix matrix={};
        for(int i=0;i<3;i++)for(int j=0;j<3;j++)
            matrix.m[i][j]=brightness*((1-saturation)*luminance[i]+(i==j?saturation:0));
        matrix.m[3][3]=matrix.m[4][4]=1;
        if(attrs.SetColorMatrix(&matrix)!=Ok)return false;
    }
    auto state=g.Save();
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    auto status=g.DrawImage(&*picture.bitmap,box,0.f,0.f,128.f,128.f,UnitPixel,&attrs);
    g.Restore(state);
    return status==Ok;
}

// Call before GdiplusShutdown, including in the offscreen renderer.
inline void shutdown() {
    for(auto &image:detail::images) {
        image.bitmap.reset();
        image.attempted=false;
    }
}
} // namespace HubClipArt
