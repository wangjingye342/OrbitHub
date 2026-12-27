// Render the actual draft at 1x/1.5x/2x. No HWND, real settings or input.
#define _WIN32_WINNT 0x0A00
#define NOMINMAX
#include "../windows/hub_editor.h"
#include <cassert>
#include <cstdio>

using namespace HubEditor;
void UiGetTheme(UiTheme *theme){theme->dark=TRUE;}

static void capture(const Draft &draft,const wchar_t *file,float scale) {
    Bitmap image(int(W*scale),int(H*scale),PixelFormat32bppPARGB);
    { Graphics g(&image);draft.paint(g,scale); }
    CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    assert(image.Save(file,&png,nullptr)==Ok);
}
static void check(Draft &draft) {
    int last=0;
    for(auto control:draft.controls) {
        RectF r=control.bounds;
        assert(r.X>=0 && r.GetRight()<=W && r.Y>=0 && r.GetBottom()<=H);
        assert(draft.hit(PointF(r.X+r.Width/2,r.Y+r.Height/2))==control.id);
        assert(draft.hit(PointF(r.X+1,r.Y+1))==control.id);
        draft.focus=last;
        draft.tab(false);
        assert(draft.focus==control.id);
        last=draft.focus;
    }
    draft.tab(false);
    assert(draft.focus==draft.controls.front().id);
    draft.tab(true);
    assert(draft.focus==Accept);
    draft.focus=None;
}
int main() {
    GdiplusStartupInput input;ULONG_PTR token=0;
    assert(GdiplusStartup(&token,&input,nullptr)==Ok);
    Draft draft(MI_HUB_DEFAULT_ORDER,2,true);
    check(draft);
    draft.edit(EnableBase+MI_HUB_VOICE);
    assert(draft.order==MI_HUB_LEGACY_ORDER);
    draft.edit(EnableBase+MI_HUB_VOICE);
    assert(draft.order==MI_HUB_DEFAULT_ORDER);
    capture(draft,L"hub-editor.png",1.5f);
    draft.edit(SizeBase+3);
    draft.edit(EnableBase+MI_HUB_DEVICE);
    draft.edit(EnableBase+MI_HUB_CAPACITY);
    assert(draft.order==0x546321 && draft.shelf==3);
    draft.edit(DownBase+MI_HUB_SHELF);
    assert(draft.order==0x546312);
    draft.edit(UpBase+MI_HUB_SHELF);
    assert(draft.order==0x546321);
    check(draft);
    capture(draft,L"hub-editor-full.png",2);
    for(int i=1;i<=MI_HUB_LAST;++i)draft.edit(EnableBase+i);
    assert(draft.order==0);
    check(draft);
    draft.dark=false;
    capture(draft,L"hub-editor-empty.png",1);
    draft.edit(Defaults);
    assert(draft.order==MI_HUB_DEFAULT_ORDER && draft.shelf==2 && !draft.accepted);
    GdiplusShutdown(token);
    puts("Module editor draft, size controls, reorder, hide all, reset, keyboard and hit tests passed.");
}
