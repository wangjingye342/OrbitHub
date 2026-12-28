// Synthetic activity and offscreen rendering only. No clipboard or window.
#include "../windows/cliphud.cpp"
#include <cassert>
#include <cstdio>

static MIClipActivity observer;
static MIClipConfirmPrompt prompt;
static uint64_t answeredToken;
static int approvals,denials;
extern "C" void mi_clip_observe(MIClipActivity fn){observer=fn;}
extern "C" void mi_clip_confirm_handler(MIClipConfirmPrompt fn){prompt=fn;}
extern "C" void mi_clip_confirm(uint64_t id,int allowed){
    answeredToken=id;
    if(allowed)approvals++;else denials++;
}
extern "C" uint64_t mi_clip_last_activity(){return 7;}

static void testMotion() {
    Event sent{1,MI_CLIP_DONE,MI_CLIP_IMAGE,-1,MI_CLIP_SENT,0,0};
    Event busy{2,MI_CLIP_PREPARING,MI_CLIP_IMAGE,-1,0,0,0};
    Event ask{3,MI_CLIP_PREPARING,MI_CLIP_FILES,-1,0,0,0,2,MI_CLIP_AUTO_FILES+1};
    Event measured{4,MI_CLIP_SENDING,MI_CLIP_FILES,37,0,0,0};
    for(const auto &e:{sent,ask,measured}) {
        assert(needsFrames(e,0,1050,true) && needsFrames(e,1000,50,true));
        assert(!needsFrames(e,enterMs,500,true)); // No pumping a stationary surface.
    }
    assert(needsFrames(busy,enterMs,500,true));
    assert(!needsFrames(busy,20,20,false));
    auto still=samplePose(0,0,false);
    assert(still.opacity==1 && still.drop==0);
    for(int hz:{60,120,144,240}) {
        Pose last{};
        // Simulate a tenth-speed replay to check continuity between frames.
        for(double t=0;t<=enterMs;t+=100./hz) {
            auto p=samplePose(t,1000-t,true);
            assert(p.drop>=0 && p.drop<=last.drop && p.opacity>=last.opacity && p.opacity<=1);
            last=p;
        }
        last=samplePose(enterMs,500,true);
        assert(last.drop==0 && last.opacity==1);
        for(double t=0;t<=exitMs;t+=100./hz) {
            auto p=samplePose(900+t,exitMs-t,true);
            assert(p.drop>=last.drop && p.drop<=8 && p.opacity<=last.opacity && p.opacity>=0);
            // Replacing a notification halfway through exit must not snap.
            auto resumed=samplePose(0,1050,true,p);
            assert(fabsf(resumed.opacity-p.opacity)<.00001f && resumed.drop==p.drop);
            last=p;
        }
    }
}

static void testHandoff() {
    const auto original=reinterpret_cast<HMONITOR>(1),other=reinterpret_cast<HMONITOR>(2);
    assert(anchor(original,other,other)==original); // Cursor moved during the radio operation.
    assert(anchor(original,original,other)==other); // Still connected, but shared input switched away.
    assert(anchor(original,nullptr,other)==original);
    assert(anchor(nullptr,original,other)==other);
    WCHAR status[]=L"已发送 · 鼠标 1 · 键盘 2";
    Event sent=handoffEvent(status,FALSE,100);
    status[0]=0;
    assert(sent.handoff() && !sent.token && !sent.asking() && !sent.silent());
    assert(sent.done() && sent.success() && !sent.measured() && sent.due()==100);
    assert(sent.expires()==1150 && !wcscmp(label(sent),L"已发送 · 鼠标 1 · 键盘 2"));
    Event failed=handoffEvent(L"设备未就绪，请手动切换",TRUE,200);
    assert(!failed.success() && !failed.silent() && failed.expires()==2300);
    assert(!messages.accept(sent) && !messages.accept(failed));
    hardware.current=sent;
    assert(hardware.hitButton({275,30})==Button::none);
    Event ask{5,MI_CLIP_PREPARING,MI_CLIP_FILES,-1,0,0,0,1,MI_CLIP_AUTO_FILES+1};
    assert(messages.accept(ask));
    messages.posted=true;
    transfer.current=ask;
    transfer.work={-1920,0,0,1080};
    transfer.appeared=10;
    assert(transfer.clearanceOn(transfer.work)==78);
    assert(transfer.clearanceOn({0,0,1920,1080})==0);
    hardware.current=failed;
    hardware.handle(nullptr,WM_DISPLAYCHANGE,0,0);
    assert(!hardware.current.handoff() && transfer.current.asking());
    assert(messages.latest.token==5 && messages.latest.asking() && !approvals && !denials);
    transfer.current={5,MI_CLIP_SENDING,MI_CLIP_FILES,43,0,0,0};
    hardware.current=sent;
    ClipHud_Reset();
    assert(hardware.current.handoff() && !transfer.current.token && !transfer.appeared);
    assert(!transfer.clearanceOn(transfer.work));
    assert(!approvals && !denials);
    hardware.dismiss();
    messages={};
}

int main(){
    testMotion();
    testHandoff();
    const RECT ultrawide={-2560,-100,0,980};
    const RECT fullHD={0,0,1920,1080};
    assert(metricsFor(ultrawide,96).font==15 && metricsFor(ultrawide,96).height==42);
    assert(metricsFor(fullHD,96).height==38);
    assert(metricsFor({0,0,1920,900},96).height==42);
    assert(metricsFor({0,0,2400,1200},96).height==42);
    assert(metricsFor({0,0,2399,1200},96).height==38);
    assert(metricsFor({0,0,2560,899},96).height==38);
    assert(metricsFor({0,0,3440,1440},96).height==38);
    for(UINT dpi:{0u,97u,120u,144u,192u})assert(metricsFor(ultrawide,dpi).font==13);
    transfer.screenBounds=ultrawide;
    transfer.updateDensity(96);
    assert(transfer.scale==1 && transfer.metrics.minWidth==166);
    transfer.handle(nullptr,WM_DPICHANGED,MAKELONG(120,120),0);
    assert(transfer.scale==1.25f && transfer.metrics.minWidth==150);
    transfer.screenBounds=fullHD;
    transfer.updateDensity(96);
    assert(transfer.scale==1 && transfer.metrics.minWidth==150);
    ClipHud_Init(nullptr,nullptr);
    assert(observer && prompt);
    prompt(5,2,MI_CLIP_AUTO_FILES+1);
    assert(answeredToken==5 && !approvals && denials==1); // No window. Fail closed.
    Event text{1,MI_CLIP_SENDING,MI_CLIP_TEXT,42,0,123,150};
    assert(!text.silent() && text.due()==473 && text.measured());
    Event sent{1,MI_CLIP_DONE,MI_CLIP_TEXT,-1,MI_CLIP_SENT_TEXT,123,472};
    assert(sent.silent());
    sent.updated++;
    assert(!sent.silent() && sent.expires()-sent.updated==1050);
    sent.updated=130;sent.result=MI_CLIP_DECLINED;
    assert(!sent.silent() && !sent.success() && sent.expires()-sent.updated==2100);
    assert(messages.accept(text));
    sent.started=127;
    assert(messages.accept(sent) && messages.latest.started==123);
    assert(!messages.accept(text)); // Late progress after completion.
    Event received{2,MI_CLIP_RECEIVING,MI_CLIP_IMAGE,3,0,150,150};
    assert(messages.accept(received));
    assert(!messages.accept(sent));
    sent.phase=MI_CLIP_HIDE;
    assert(!messages.accept(sent)); // Stale cancellation cannot hide a new transfer.
    received.phase=MI_CLIP_HIDE;
    assert(messages.accept(received) && messages.latest.silent());
    received.phase=MI_CLIP_RECEIVING;
    assert(!messages.accept(received));
    ClipHud_Reset();
    received.token=7;
    assert(!messages.accept(received));
    received.token=8;
    assert(messages.accept(received));
    // A burst of progress must not restart the appearance animation.
    for(int percentage=1;percentage<=100;percentage++) {
        received.percent=percentage;
        received.started=received.updated=150+percentage;
        assert(messages.accept(received));
        assert(messages.latest.started==150 && messages.latest.due()==200);
        assert(messages.latest.percent==percentage && standard.width(messages.latest)==180);
        assert(wide.width(messages.latest)==200);
    }
    transfer.current=messages.latest;
    transfer.appeared=230;
    transfer.handle(nullptr,WM_DISPLAYCHANGE,0,0);
    assert(!transfer.current.token && !transfer.appeared);

    Event preparing{9,MI_CLIP_PREPARING,MI_CLIP_FILES,-1,0,230,230};
    assert(messages.accept(preparing));
    Event ask{9,MI_CLIP_PREPARING,MI_CLIP_FILES,-1,0,234,234,2,MI_CLIP_AUTO_FILES+1u};
    assert(ask.asking() && ask.due()==234 && ask.expires()==30234);
    assert(messages.accept(ask) && !messages.accept(preparing));
    assert(messages.latest.bytes==ask.bytes && messages.latest.count==2);
    Event sending{9,MI_CLIP_SENDING,MI_CLIP_FILES,1,0,240,240};
    assert(messages.accept(sending) && !messages.accept(ask));
    WCHAR summary[48];
    fileSummary(ask,summary);
    assert(!wcscmp(summary,L"2 个文件 · 50.1 MB"));
    Event largest=ask;
    largest.count=32;largest.bytes=MI_CLIP_MAX_BATCH;
    fileSummary(largest,summary);
    assert(!wcscmp(summary,L"32 个文件 · 2048 MB"));
    for(UINT dpi:{96u,120u,144u,192u}) {
        transfer.screenBounds=ultrawide;
        transfer.updateDensity(dpi);
        transfer.current=ask;
        assert(transfer.hitButton({0,0})==Button::none);
        assert(transfer.hitButton({(int)(80*transfer.scale),(int)(32*transfer.scale)})==Button::none);
        for(Button b:{Button::cancel,Button::send}) {
            auto r=transfer.metrics.button(b);
            assert(transfer.hitButton({(int)((margin+r.X+1)*transfer.scale),(int)((margin+r.Y+1)*transfer.scale)})==Button::none);
            POINT p={(LONG)((margin+r.X+r.Width/2)*transfer.scale),(LONG)((margin+r.Y+r.Height/2)*transfer.scale)};
            assert(transfer.hitButton(p)==b);
            transfer.current=sending;
            assert(transfer.hitButton(p)==Button::none);
            transfer.current=ask;
        }
    }
    transfer.updateDensity(96);
    const auto up=[&](Button button) {
        RectF r=transfer.metrics.button(button);
        transfer.handle(nullptr,WM_LBUTTONUP,0,MAKELPARAM((int)(margin+r.X+10),(int)(margin+r.Y+10)));
    };
    transfer.current.updated=GetTickCount64();
    up(Button::send);
    assert(!approvals && transfer.current.asking()); // Never respond to a stray release.
    transfer.pressed=Button::send;
    transfer.handle(nullptr,WM_DISPLAYCHANGE,0,0);
    assert(answeredToken==9 && denials==2 && !approvals && !transfer.current.asking());
    transfer.current=ask;transfer.current.token=10;transfer.current.updated=GetTickCount64();
    up(Button::send);
    assert(!approvals && transfer.current.asking()); // Another batch replaced the old press.
    transfer.pressed=Button::cancel;up(Button::cancel);
    assert(answeredToken==10 && denials==3 && !approvals && !transfer.current.asking());
    transfer.current=ask;transfer.current.token=11;transfer.current.updated=GetTickCount64();
    transfer.pressed=Button::send;up(Button::send);up(Button::send);
    assert(answeredToken==11 && approvals==1 && denials==3 && !transfer.current.asking());
    transfer.current=ask;transfer.current.token=12;transfer.current.updated=GetTickCount64()-30000;
    transfer.pressed=Button::send;up(Button::send);
    assert(answeredToken==12 && approvals==1 && denials==4 && !transfer.current.asking());
    ClipHud_Shutdown();
    assert(!observer && !prompt);

    const RECT area={-1920,-100,0,900};
    POINT center=location(area,SIZE{150,38},0);
    assert(center.x==-1035 && center.y==762);
    const RECT wideWork={-2560,-100,0,940};
    POINT wideCenter=location(wideWork,SIZE{166+24,42+24},12);
    assert(wideCenter.x==-1280-95 && wideCenter.y+12+42==940-104);
    assert(transfer.handle(nullptr,WM_NCHITTEST,0,0)==HTTRANSPARENT);
    assert(transfer.handle(nullptr,WM_MOUSEACTIVATE,0,0)==MA_NOACTIVATE);
    Event samples[]={
        {1,MI_CLIP_PREPARING,MI_CLIP_IMAGE,-1,0,0,0},
        {2,MI_CLIP_SENDING,MI_CLIP_IMAGE,42,0,0,0},
        {3,MI_CLIP_RECEIVING,MI_CLIP_FILES,100,0,0,0},
        {4,MI_CLIP_APPLYING,MI_CLIP_TEXT,-1,0,0,0},
        {5,MI_CLIP_DONE,MI_CLIP_IMAGE,-1,MI_CLIP_RECEIVED,0,0},
        {6,MI_CLIP_DONE,MI_CLIP_IMAGE,-1,MI_CLIP_UNREACHABLE,0,0},
        {7,MI_CLIP_DONE,MI_CLIP_IMAGE,-1,MI_CLIP_SENT,0,0}
    };
    assert(!wcscmp(label(samples[0]),L"正在处理图片"));
    assert(!wcscmp(label(samples[4]),L"图片可粘贴"));
    CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    ULONG_PTR token;
    GdiplusStartupInput input;
    assert(GdiplusStartup(&token,&input,nullptr)==Ok);
    // Reuse the raster on fades and release both GDI handles on hide.
    for(int i=0;i<8;i++) {
        const SIZE size{174+i,62};
        assert(transfer.surface.resize(size) && transfer.surface.dirty);
        HDC dc=transfer.surface.dc; HBITMAP image=transfer.surface.bitmap;
        transfer.surface.dirty=false;
        assert(transfer.surface.resize(size) && transfer.surface.dc==dc && transfer.surface.bitmap==image && !transfer.surface.dirty);
    }
    transfer.hide();
    assert(!transfer.surface.dc && !transfer.surface.bitmap && !transfer.surface.bits);
    // Hand-off results at standard and ultrawide 1x sizes.
    {
        Bitmap canvas(760,280,PixelFormat32bppPARGB);
        {
            Graphics g(&canvas);
            g.Clear(rgb(0xe9edf2));
            Event results[]={
                handoffEvent(L"已发送 · 鼠标 1 · 键盘 2",FALSE,0),
                handoffEvent(L"已发送 · 仅鼠标 1 · 目标端已检测到 K380",FALSE,0),
                handoffEvent(L"已发送 · 仅鼠标 1 · K380 未连接",TRUE,0),
                handoffEvent(L"未切换 · 请在权限检查中开启辅助功能",TRUE,0)
            };
            assert(standard.width(results[0])>=185 && standard.width(results[0])<=203);
            int x=190;
            for(const auto &m:{standard,wide}) {
                int y=35;
                for(auto &e:results) {
                    measureHandoff(e,m);
                    assert(m.width(e)>=m.groupWidth(e)+34 && fmodf(m.width(e),2)==0);
                    g.TranslateTransform(x-m.width(e)/2,y-m.height/2);
                    paint(g,e,-90,m);
                    g.ResetTransform();
                    y+=70;
                }
                assert(m.width(results[1])>m.width(results[0]));
                x+=380;
            }
            assert(g.GetLastStatus()==Ok);
        }
        assert(canvas.Save(L"cliphud-handoff.png",&png,nullptr)==Ok);
    }
    // Offscreen confirmation pills at 1x, including max text width and hover.
    {
        Bitmap canvas(400,152,PixelFormat32bppPARGB);
        {
            Graphics g(&canvas);
            g.Clear(rgb(0xe9edf2));
            ask.bytes=63*1024*1024+512*1024;
            largest.bytes=2047ull*1024*1024+900*1024;
            g.TranslateTransform((400-standard.width(ask))/2,17);
            paint(g,ask,-90,standard);
            g.ResetTransform();
            g.TranslateTransform((400-wide.width(largest))/2,91);
            paint(g,largest,-90,wide,Button::send);
            assert(g.GetLastStatus()==Ok);
        }
        assert(canvas.Save(L"cliphud-confirm.png",&png,nullptr)==Ok);
    }
    for(float dpi:{1.f,1.25f,1.5f,2.f}){
        Bitmap canvas((int)(460*dpi),(int)(210*dpi),PixelFormat32bppPARGB);
        {
            Graphics g(&canvas);
            g.Clear(rgb(0xe9edf2));
            g.ScaleTransform(dpi,dpi);
            for(int i=0;i<6;i++){
                const Event &sample=samples[i];
                assert(standard.width(sample)>=150 && standard.width(sample)<=214);
                GraphicsState state=g.Save();
                g.TranslateTransform((i%2)*230+115-standard.width(sample)/2,(i/2)*70+16.f);
                paint(g,sample,-90,standard);
                g.Restore(state);
            }
            assert(g.GetLastStatus()==Ok);
        }
        if(dpi==2)assert(canvas.Save(L"cliphud.png",&png,nullptr)==Ok);
    }
    // Actual 1x pixels: standard on the left, 1080p ultrawide on the right.
    {
        Bitmap canvas(490,204,PixelFormat32bppPARGB);
        {
            Graphics g(&canvas);
            g.Clear(rgb(0x353638));
            int x=122;
            for(const Metrics &m:{standard,wide}) {
                int y=34;
                for(int i:{6,2,5}) {
                    const auto &e=samples[i];
                    assert(m.width(e)<=214 && m.width(e)-m.groupWidth(e)>=32);
                    GraphicsState state=g.Save();
                    g.TranslateTransform(x-floorf(m.width(e)/2),y-m.height/2);
                    paint(g,e,-90,m);
                    g.Restore(state);
                    y+=68;
                }
                x+=245;
            }
            assert(g.GetLastStatus()==Ok);
        }
        assert(canvas.Save(L"cliphud-1x.png",&png,nullptr)==Ok);
    }
    GdiplusShutdown(token);
    puts("Independent handoff and clipboard pills, motion at 60-240Hz (simulated), idle scheduling, raster reuse, progress, confirmation, DPI and ultrawide checks passed.");
}
