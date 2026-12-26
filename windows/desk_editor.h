#pragma once
// Included by settings.cpp. The editor previews a drag locally and commits a
// single snapped layout on release. It never moves a real monitor or sends HID.
#include "../shared/desk.h"

namespace OrbitDesk {
enum Control { Two, Three, Reset, Mapping, Done, Group, Channel=Group+3 };
struct Editor {
    static constexpr int width=532,height=492;
    float scale=1,zoom=1,ox=0,oy=0;
    bool dark=false,waiting=false,mapped=false;
    int count=2,self=0,column=0,hover=-1,pressed=-1,focus=-1;
    uint64_t revision=0;
    MIDeskRect box[3]{};
    PointF origin{},offset{};
    const WCHAR* warning=nullptr;
    RectF panel()const{return {20,62,492,168};}
    bool dragging()const{return pressed>=Group && pressed<Group+count;}
    unsigned tint(int slot)const{
        static const unsigned colors[2][3]={{0x126bbb,0x097463,0x734abc},{0x90ccff,0x76e4c5,0xcab2ff}};
        return colors[dark][slot];
    }
    static RectF channel(int slot,int kind,int value) {
        return {231.f+144*(kind-1)+44*(value-1),309.f+43*slot,44,32};
    }
    static int channelId(int slot,int kind,int value){return Channel+slot*6+(kind-1)*3+value-1;}
    void load(){
        revision=mi_desk_revision();
        self=mi_desk_self();waiting=self<0;
        count=mi_desk_count()==3?3:2;mapped=mi_desk_layout()!=0;
        if(hover>=Channel+6*count)hover=-1;
        if(focus>=Channel+6*count || (focus>=Group+count && focus<Channel))focus=-1;
        int left=INT_MAX,top=INT_MAX,right=INT_MIN,bottom=INT_MIN;
        for(int i=0;i<count;++i){
            auto &r=box[i];
            r=mi_desk_bounds(i);
            if(r.w<1 || r.h<1)r={i*1920,0,1920,1080};
            left=std::min(left,r.x);top=std::min(top,r.y);
            right=std::max(right,r.x+r.w);bottom=std::max(bottom,r.y+r.h);
        }
        auto area=panel();
        zoom=std::min((area.Width-52)/(right-left),(area.Height-48)/(bottom-top));
        ox=area.X+(area.Width-zoom*(right+left))/2;
        oy=area.Y+(area.Height-zoom*(bottom+top))/2;
    }
    RectF region(int id)const{
        switch(id){
            case Two:case Three:return {400.f+56*id,16,56,32};
            case Reset:return {423,237,89,34};
            case Mapping:return {20,237,176,34};
            case Done:return {427,444,85,34};
        }
        if(id>=Group && id<Channel){
            auto b=box[id-Group];
            return {ox+zoom*b.x,oy+zoom*b.y,zoom*b.w,zoom*b.h};
        }
        int k=id-Channel;
        return channel(k/6,k%6/3+1,k%3+1);
    }
    int hit(PointF p)const{
        for(int id=0;id<Channel+6*count;++id){
            if(waiting && id!=Done)continue;
            if(id>=Group+count && id<Channel)continue;
            if(region(id).Contains(p))return id;
        }
        return -1;
    }
    PointF point(LPARAM pos)const{return {GET_X_LPARAM(pos)/scale,GET_Y_LPARAM(pos)/scale};}
    bool active(int id)const{return id==hover || id==pressed || id==focus;}
    void perform(int id){
        if(waiting || id<0 || id>=Channel+6*count)return;
        bool ok=true;
        if(id==Two || id==Three)ok=mi_desk_set_count(id+2);
        if(id==Mapping)ok=mi_desk_set_layout(!mapped);
        if(id==Reset)ok=mi_desk_reset_layout();
        if(id>=Channel){
            int k=id-Channel;
            ok=mi_desk_set_channel(k/6,k%6/3+1,k%3+1);
        }
        warning=ok ? nullptr : id==Two ? L"第三台电脑已加入，无法改为两台" : L"设置未保存，请检查同步状态";
        load();
    }
    void move(int slot,int x,int y){
        bool ok=!waiting && mi_desk_move(slot,x,y);
        warning=ok ? nullptr : L"暂时无法摆放屏幕，请检查同步状态";
        load();
    }
    void finish(PointF p){
        int id=pressed;
        bool drag=dragging();
        pressed=-1;offset={};
        if(drag){
            float dx=p.X-origin.X,dy=p.Y-origin.Y;
            if(dx*dx+dy*dy<9)return;
            // Ignore a stale drop if the topology changed while dragging.
            for(int i=0;i<count;++i){
                auto a=box[i],b=mi_desk_bounds(i);
                if(count!=mi_desk_count() || self!=mi_desk_self() ||
                   a.x!=b.x || a.y!=b.y || a.w!=b.w || a.h!=b.h){
                    warning=L"屏幕位置已更新，请重新拖动";load();return;
                }
            }
            int slot=id-Group;
            move(slot,box[slot].x+int(roundf(dx/zoom)),box[slot].y+int(roundf(dy/zoom)));
        }else if(id>=0 && id==hit(p))perform(id);
    }
    void paint(Graphics &g)const{
        using Glass::rgb;
        Color text=rgb(dark?0xf6f9fc:0x1c2c3b),muted=rgb(dark?0xb8c7d3:0x536578);
        Color accent=rgb(dark?0x8ec6ff:0x075eaa),surface=rgb(dark?0x17191e:0xe9edf4);
        Color hoverFill=rgb(dark?0xffffff:0x5186bc,24);
        g.Clear(rgb(dark?0x22252b:0xf7f8fa));
        g.ScaleTransform(scale,scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        FontFamily ff(L"Microsoft YaHei UI");
        Font title(&ff,16,FontStyleBold,UnitPixel),body(&ff,13,FontStyleRegular,UnitPixel);
        Font note(&ff,12,FontStyleRegular,UnitPixel),badge(&ff,13,FontStyleBold,UnitPixel);
        auto label=[&](const WCHAR *s,Font &f,RectF r,Color c,StringAlignment align=StringAlignmentCenter){
            Text2(g,s,&f,r,c,align);
        };
        auto key=[&](int id,const WCHAR *caption,bool selected){
            auto r=region(id);
            r.Inflate(-2,-2);
            if(selected)Glass::flat(g,r,6,rgb(dark?0x364961:0xffffff));
            if(active(id))Glass::flat(g,r,6,hoverFill);
            label(caption,selected?badge:body,r,selected?accent:muted);
        };
        label(L"设备与屏幕",title,{20,7,240,26},text,StringAlignmentNear);
        label(L"拖动屏幕调整相对位置，同一台电脑的屏幕一起移动",note,{20,31,370,22},muted,StringAlignmentNear);
        Glass::flat(g,{400,16,112,32},8,surface);
        key(Two,L"2 台",count==2);key(Three,L"3 台",count==3);
        auto area=panel();
        Glass::flat(g,area,11,surface);
        auto drawGroup=[&](int slot,bool lifted){
            auto group=region(Group+slot);
            auto color=tint(slot);
            bool over=active(Group+slot);
            if(lifted)group.Offset(offset.X,offset.Y);
            int screens=mi_desk_screen_count(slot);
            for(int j=0;j<std::max(1,screens);++j){
                auto s=screens?mi_desk_screen(slot,j):MIDeskRect{0,0,box[slot].w,box[slot].h};
                RectF r(group.X+s.x*zoom,group.Y+s.y*zoom,s.w*zoom,s.h*zoom);
                if(r.Width<2 || r.Height<2)continue;
                float gap=std::min(2.5f,std::min(r.Width,r.Height)/6);
                r.Inflate(-gap,-gap);
                Glass::flat(g,r,std::min(7.f,std::min(r.Width,r.Height)/5),
                    rgb(color,lifted?93:over?65:38),rgb(color,over?235:165));
                if(r.Width>=20 && r.Height>=16){
                    WCHAR tag[8]={WCHAR('A'+slot),0};
                    if(screens>1 && r.Width>31)swprintf(tag+1,7,L"%d",j+1);
                    label(tag,badge,r,rgb(color));
                }
            }
        };
        auto saved=g.Save();g.SetClip(area);
        if(!waiting){
            for(int i=0;i<count;++i)if(pressed!=Group+i)drawGroup(i,false);
            if(dragging())drawGroup(pressed-Group,true);
        }else label(L"等待创建配置的电脑上线，载入屏幕与通道",body,area,muted);
        g.Restore(saved);
        if(active(Mapping))Glass::flat(g,region(Mapping),7,hoverFill);
        Glass::flat(g,{25,245,34,18},9,rgb(mapped?0x2784dc:dark?0x5e7080:0x98a7b7));
        Glass::flat(g,{mapped?43.f:27.f,247,14,14},7,rgb(0xffffff));
        label(L"按屏幕排列切换",body,{67,237,128,34},text,StringAlignmentNear);
        label(L"仅影响已开启的触边方式",note,{198,237,212,34},muted);
        if(active(Reset))Glass::flat(g,region(Reset),7,hoverFill);
        label(L"重置排列",body,region(Reset),accent);
        label(L"电脑",note,{24,279,164,23},muted,StringAlignmentNear);
        label(L"鼠标通道",note,{231,279,132,23},column==1?accent:muted);
        label(L"键盘通道",note,{375,279,132,23},column==2?accent:muted);
        for(int i=0;i<count;++i){
            float y=309.f+i*43;
            auto color=tint(i);
            WCHAR tag[]={WCHAR('A'+i),0};
            Glass::flat(g,{24,y+3,26,26},7,rgb(color,36));
            label(tag,badge,{24,y+3,26,26},rgb(color));
            WCHAR name[256]={};
            MultiByteToWideChar(CP_UTF8,0,mi_desk_name(i),-1,name,256);
            label(name,body,{59,y,121,32},text,StringAlignmentNear);
            bool online=mi_desk_online(i)!=0;
            label(waiting?L"—":i==self?L"本机":online?L"在线":L"离线",note,{182,y,40,32},online?rgb(tint(1)):muted);
            for(int kind=1;kind<=2;++kind){
                auto r=channel(i,kind,1);r.Width=132;
                Glass::flat(g,r,8,surface);
                int current=waiting?0:mi_desk_channel(i,kind);
                for(int v=1;v<=3;++v){
                    WCHAR digit[]={WCHAR('0'+v),0};
                    key(channelId(i,kind,v),digit,v==current);
                }
            }
        }
        if(count==2)label(L"第三台电脑可以通过同一暂存组加入",note,{24,395,482,32},muted,StringAlignmentNear);
        const WCHAR *tip=warning ? warning : waiting ? L"同步后可在任意一台电脑上修改设置" :
            focus>=Group && focus<Channel ? L"使用方向键移动这台电脑" : L"选择已占用的通道会交换编号，修改立即保存";
        label(tip,note,{22,444,392,34},warning?accent:muted,StringAlignmentNear);
        Glass::flat(g,region(Done),8,rgb(active(Done)?0x085dae:0x1269ba));
        label(L"完成",body,region(Done),rgb(0xffffff));
        if(focus>=0){
            auto r=region(focus);r.Inflate(1,1);
            Glass::flat(g,r,8,rgb(0,0),accent);
        }
    }
};
static LRESULT CALLBACK deskProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_NCCREATE)SetWindowLongPtrW(h,GWLP_USERDATA,
        reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto *e=reinterpret_cast<Editor*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(!e)return DefWindowProcW(h,m,w,l);
    auto redraw=[&](){InvalidateRect(h,nullptr,FALSE);};
    switch(m){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);
        RECT rc;GetClientRect(h,&rc);
        Bitmap frame(rc.right,rc.bottom,PixelFormat32bppPARGB);
        {Graphics g(&frame);e->paint(g);}
        {Graphics g(dc);g.DrawImage(&frame,0,0);}
        EndPaint(h,&ps);
        return 0;
    }
    case WM_TIMER:
        if(e->pressed<0 && e->revision!=mi_desk_revision()){e->load();redraw();}
        return 0;
    case WM_MOUSEMOVE:{
        auto p=e->point(l);
        int target=e->hit(p);
        if(e->dragging()){
            e->offset={p.X-e->origin.X,p.Y-e->origin.Y};
            redraw();
        }else if(e->hover!=target){
            e->hover=target;
            TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,h,0};
            TrackMouseEvent(&t);
            redraw();
        }
        int cursor=e->dragging() || (target>=Group && target<Channel)?32646:target>=0?32649:32512;
        SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(cursor)));
        return 0;
    }
    case WM_MOUSELEAVE:e->hover=-1;redraw();return 0;
    case WM_LBUTTONDOWN:
        e->focus=-1;e->origin=e->point(l);e->pressed=e->hit(e->origin);
        if(e->pressed>=0)SetCapture(h);
        redraw();return 0;
    case WM_LBUTTONUP:{
        bool done=e->pressed==Done && e->hit(e->point(l))==Done;
        e->finish(e->point(l));
        if(GetCapture()==h)ReleaseCapture();
        if(done)DestroyWindow(h);else redraw();
        return 0;
    }
    case WM_CAPTURECHANGED:e->pressed=-1;e->offset={};redraw();return 0;
    case WM_KEYDOWN:
        if(w==VK_ESCAPE){
            if(GetCapture()==h)ReleaseCapture();else DestroyWindow(h);
            return 0;
        }
        if(e->pressed>=0)return 0;
        if(w==VK_TAB){
            int n=Channel+e->count*6,step=GetKeyState(VK_SHIFT)<0?-1:1;
            if(e->focus<0 && step<0)e->focus=0;
            do e->focus=(e->focus+step+n)%n;
            while((e->waiting && e->focus!=Done) || (e->focus>=Group+e->count && e->focus<Channel));
        }else if(w==VK_SPACE || w==VK_RETURN){
            if(e->focus==Done || e->focus<0){DestroyWindow(h);return 0;}
            if(!(l&(1LL<<30)))e->perform(e->focus);
        }else if(e->focus>=Group && e->focus<Group+e->count && w>=VK_LEFT && w<=VK_DOWN){
            int slot=e->focus-Group;
            auto b=e->box[slot];
            e->move(slot,b.x+b.w*((w==VK_RIGHT)-(w==VK_LEFT)),b.y+b.h*((w==VK_DOWN)-(w==VK_UP)));
        }
        redraw();return 0;
    case WM_CLOSE:DestroyWindow(h);return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
} // namespace OrbitDesk

void SettingsDesk(HWND owner,int kind){
    if(!IsWindow(owner) || !IsWindowEnabled(owner))return;
    OrbitDesk::Editor e;
    e.dark=g_set.th.dark;e.scale=g_set.scale;e.column=kind;
    e.load();
    WNDCLASSW wc={};
    wc.lpfnWndProc=OrbitDesk::deskProc;wc.hInstance=GetModuleHandleW(nullptr);
    wc.style=CS_DROPSHADOW;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    wc.lpszClassName=L"OrbitHubDeskEditor";
    RegisterClassW(&wc);
    RECT panel;
    if(!GetWindowRect(owner,&panel))return;
    MONITORINFO mi={};mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi))return;
    auto rc=mi.rcWork;
    e.scale=std::min({e.scale,float(rc.right-rc.left)/e.width,float(rc.bottom-rc.top)/e.height});
    int width=int(e.width*e.scale+.5f),height=int(e.height*e.scale+.5f);
    int x=std::max<LONG>(rc.left,std::min<LONG>((panel.left+panel.right-width)/2,rc.right-width));
    int y=std::max<LONG>(rc.top,std::min<LONG>((panel.top+panel.bottom-height)/2,rc.bottom-height));
    HWND dialog=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"设备与屏幕",
        WS_POPUP,x,y,width,height,owner,nullptr,wc.hInstance,&e);
    if(!dialog)return;
    if(HMODULE dw=LoadLibraryW(L"dwmapi.dll")){
        auto set=(PFN_DwmSet2)GetProcAddress(dw,"DwmSetWindowAttribute");
        DWORD corner=2;
        if(set)set(dialog,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
        FreeLibrary(dw);
    }
    EnableWindow(owner,FALSE);
    SetTimer(dialog,1,300,nullptr);
    ShowWindow(dialog,SW_SHOW);SetForegroundWindow(dialog);SetFocus(dialog);
    MSG msg;
    while(IsWindow(dialog)){
        int result=GetMessageW(&msg,nullptr,0,0);
        if(result<=0){if(!result)PostQuitMessage(int(msg.wParam));break;}
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    if(IsWindow(dialog))DestroyWindow(dialog);
    if(IsWindow(owner)){EnableWindow(owner,TRUE);SetActiveWindow(owner);}
}
