// Native file associations only. No sample files, Explorer windows,
// clipboard contents, monitor controls or application preferences.
#include "../windows/hub_icons.h"
#include <cassert>
#include <cstdio>

// Measure the visible body on a transparent surface, not the source canvas.
static Gdiplus::Rect body(Gdiplus::Bitmap &image,int x,int y,int side) {
    int l=side,t=side,r=0,b=0;
    for(int j=0;j<side;j++)for(int i=0;i<side;i++) {
        Gdiplus::Color c;
        assert(image.GetPixel(x+i,y+j,&c)==Gdiplus::Ok);
        if(c.GetA()<128)continue;
        l=std::min(l,i); t=std::min(t,j);
        r=std::max(r,i+1); b=std::max(b,j+1);
    }
    assert(l<r && t<b);
    return {l,t,r-l,b-t};
}

static void opticalFit() {
    using namespace Gdiplus;
    using namespace HubIcons::detail;
    // Identical square silhouettes, first full-bleed and then off-center on
    // a faint shadow. A portrait tests that the fit retains aspect ratio.
    const Rect shapes[]={{0,0,side,side},{3,14,24,24},{20,1,18,24}};
    Bitmap preview(144,48,PixelFormat32bppPARGB);
    {
        Graphics g(&preview);
        g.Clear(Color(0,0,0,0));
        for(int i=0;i<3;i++) {
            auto raster=std::make_shared<Raster>();
            for(int y=0;y<side;y++)for(int x=0;x<side;x++)
                raster->pixels[y*side+x]=shapes[i].Contains(x,y)?0xffdc2010u:0x10000000u;
            raster->measure();
            auto ext=L".fixture"+std::to_wstring(i);
            {
                auto cache=owner();
                std::lock_guard<std::mutex> lock(cache->mutex);
                cache->entries.push_front({ext,raster,true});
            }
            assert(HubIcons::draw(g,L"sample"+ext,RectF(48.f*i+8,8,32,32)));
        }
    }
    for(int i=0;i<3;i++) {
        const auto box=body(preview,48*i,0,48);
        assert(abs(box.X*2+box.Width-48)<=2 && abs(box.Y*2+box.Height-48)<=2);
        assert(abs(box.Height-(i==2?27:26))<=1 && abs(box.Width-(i==2?20:26))<=1);
        for(int y=0;y<48;y++)for(int x=0;x<48;x++) {
            if(x>=8 && x<40 && y>=8 && y<40)continue;
            Color c;
            assert(preview.GetPixel(48*i+x,y,&c)==Ok && !c.GetA());
        }
    }
}

int main() {
    using namespace Gdiplus;
    using HubIcons::detail::extension;
    assert(extension(L"C:\\Folder.xyz\\Résumé.PdF")==L".pdf");
    assert(extension(L"图片.PnG")==L".png");
    assert(extension(L"C:\\Drop.pdf\\README").empty());
    assert(extension(L"无扩展名").empty() && extension(L".hidden").empty());
    assert(extension(L"bad.pdf:stream").empty() && extension(L"bad.*").empty());
    assert(extension(L"bad.abcdefghijklmnopqrstuvwxy").empty());

    GdiplusStartupInput input;
    ULONG_PTR token=0;
    assert(GdiplusStartup(&token,&input,nullptr)==Ok);
    {
        const wchar_t *files[]={L"示例.pdf",L"Photo.PNG",L"Notes.txt",L"文稿.docx",
                                L"工作表.xlsx",L"Archive.zip",L"Movie.mp4",L"Source.cpp"};
        auto start=GetTickCount64();
        for(auto name:files)HubIcons::prefetch(name);
        auto elapsed=GetTickCount64()-start;
        for(auto name:files) {
            while(!HubIcons::ready(name) && GetTickCount64()-start<10000)Sleep(10);
            assert(HubIcons::ready(name));
        }
        assert(HubIcons::ready(L"Another.PDF"));
        {
            auto cache=HubIcons::detail::owner();
            std::lock_guard<std::mutex> lock(cache->mutex);
            assert(cache->entries.size()==std::size(files));
        }
        opticalFit();
        Bitmap preview(544,236,PixelFormat32bppPARGB);
        {
            Graphics g(&preview);
            g.Clear(Color(0,0,0,0));
            auto mode=g.GetInterpolationMode();
            auto offset=g.GetPixelOffsetMode();
            assert(!HubIcons::draw(g,L"file",RectF(0,0,40,40)));
            assert(!HubIcons::draw(g,L"other.txt",RectF(0,0,0,0)));
            SolidBrush dark(Color(255,38,40,44)),light(Color(255,243,244,245));
            g.FillRectangle(&dark,0,0,544,106);
            g.FillRectangle(&light,0,106,544,62);
            for(int i=0;i<int(std::size(files));++i) {
                const float x=34.f+68.f*i;
                for(const auto &rect:{RectF(x-11,10,22,22),RectF(x-23,48,46,46),
                                      RectF(x-20,117,40,40),RectF(x-24,178,48,48)})
                    assert(HubIcons::draw(g,files[i],rect));
            }
            assert(mode==g.GetInterpolationMode() && offset==g.GetPixelOffsetMode());
        }
        for(int i=0;i<int(std::size(files));++i) {
            const auto box=body(preview,10+68*i,178,48);
            const int span=std::max(box.Width,box.Height);
            assert(span>=35 && span<=43);
        }
        unsigned clear=0,opaque=0,edge=0;
        for(int y=178;y<226;++y)for(int x=10;x<58;++x) {
            Color c;
            assert(preview.GetPixel(x,y,&c)==Ok);
            if(c.GetA()==0)++clear;
            else if(c.GetA()==255)++opaque;
            else ++edge;
        }
        assert(clear && opaque);
        CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        assert(preview.Save(L"hub-icons.png",&png,nullptr)==Ok);
        std::printf("Native icon lookups queued in %llu ms, finished in %llu ms. Alpha clear=%u solid=%u edge=%u.\n",
                    elapsed,GetTickCount64()-start,clear,opaque,edge);
    }
    HubIcons::shutdown();
    assert(!HubIcons::detail::owner());
    GdiplusShutdown(token);
}
