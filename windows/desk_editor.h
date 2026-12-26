#pragma once
// Included by settings.cpp. The editor previews a drag locally and commits a
// single snapped layout on release. It never moves a real monitor or sends HID.
#include "../shared/desk.h"

namespace OrbitDesk {
enum Control { MapPage, KeysPage, Two, Three, Reset, Group, Mapping=Group+3, Channel, Done=Channel+18 };
struct Editor {
    static constexpr int width=536,height=358;
    float scale=1,zoom=1,ox=0,oy=0;
    bool dark=false,waiting=false,mapped=false,keys=false,sharing=false;
    int count=2,self=0,hover=-1,pressed=-1,focus=-1;
    uint64_t revision=0;
    MIDeskRect box[3]{},screens[3][16]{};
    int screenCount[3]{},channels[3][2]{};
    bool online[3]{},joined[3]{};
    WCHAR names[3][112]{};
    PointF origin{},offset{};
    const WCHAR* warning=nullptr;
    static RectF panel(){return {20,61,496,229};}
    bool dragging()const{return pressed>=Group && pressed<Group+count;}
    static unsigned tint(int slot,bool night){
        static const unsigned colors[2][3]={{0x126bbb,0x097463,0x734abc},{0x90ccff,0x76e4c5,0xcab2ff}};
        return colors[night][slot];
    }
    const WCHAR* state(int i)const{
        if(i==self)return L"本机";
        if(!sharing)return L"对端";
        return !joined[i]?L"待加入":online[i]?L"在线":L"离线";
    }
    const WCHAR* mapName(int i)const{
        if(i==self || (!joined[i] && !sharing && count==2))return state(i);
        if(!joined[i] && sharing)return i==0 ? L"电脑 A" : i==1 ? L"电脑 B" : L"电脑 C";
        return names[i];
    }
    static int channelId(int slot,int kind,int value){return Channel+slot*6+(kind-1)*3+value-1;}
    static RectF channel(int slot,int kind,int value) {
        return {239.f+139*(kind-1)+42*(value-1),116.f+48*slot,42,32};
    }
    bool visible(int id)const{
        if(id==Done)return true;
        if(waiting || id<0)return false;
        if(id<=Three)return true;
        if(keys)return id>=Channel && id<Channel+6*count;
        return id==Reset || id==Mapping || (id>=Group && id<Group+count);
    }
    // Pan and fit the proposed *whole* desk, including any neighbours
    // displaced by a drag. The pointer-to-desktop transform stays frozen.
    void fit(const MIDeskRect* bounds,float& z,float& x,float& y)const{
        int l=INT_MAX,t=INT_MAX,r=INT_MIN,b=INT_MIN;
        for(int i=0;i<count;i++){
            auto a=bounds[i];
            l=std::min(l,a.x);t=std::min(t,a.y);
            r=std::max(r,a.x+a.w);b=std::max(b,a.y+a.h);
        }
        auto area=panel();
        z=std::min((area.Width-44)/(r-l),(area.Height-69)/(b-t));
        x=area.X+(area.Width-z*(r+l))/2;
        y=area.Y+(area.Height+19-z*(b+t))/2;
    }
    void load(){
        revision=mi_desk_revision();
        self=mi_desk_self();waiting=self<0;
        int role=mi_desk_role();
        sharing=role==MI_DESK_HOST || role==MI_DESK_FOLLOW;
        count=mi_desk_count()==3?3:2;mapped=mi_desk_layout()!=0;
        if(!visible(hover))hover=-1;
        if(!visible(focus))focus=-1;
        for(int i=0;i<count;i++){
            box[i]=mi_desk_bounds(i);
            if(box[i].w<1 || box[i].h<1)box[i]={i*1920,0,1920,1080};
            online[i]=mi_desk_online(i)!=0;
            joined[i]=mi_desk_member(i)!=0;
            screenCount[i]=std::clamp(mi_desk_screen_count(i),0,16);
            if(!screenCount[i])screens[i][0]={0,0,box[i].w,box[i].h};
            for(int j=0;j<screenCount[i];++j)screens[i][j]=mi_desk_screen(i,j);
            if(!MultiByteToWideChar(CP_UTF8,0,mi_desk_name(i),-1,names[i],112) || !names[i][0])
                swprintf(names[i],112,L"电脑 %lc",WCHAR('A'+i));
            for(int k=0;k<2;k++)channels[i][k]=mi_desk_channel(i,k+1);
        }
        fit(box,zoom,ox,oy);
    }
    RectF region(int id)const{
        switch(id){
            case MapPage:return {16,10,80,40};
            case KeysPage:return {104,10,80,40};
            case Two:case Three:return {410.f+52*(id-Two),15,52,30};
            case Reset:return {438,64,70,32};
            case Mapping:return {20,301,179,42};
            case Done:return {436,304,80,34};
        }
        if(id>=Group && id<Group+count){
            auto b=box[id-Group];
            return {ox+zoom*b.x,oy+zoom*b.y,zoom*b.w,zoom*b.h};
        }
        int k=id-Channel;
        if(k<0 || k>=6*count)return {};
        return channel(k/6,k%6/3+1,k%3+1);
    }
    RectF monitor(RectF group,float z,int slot,int j)const{
        auto s=screens[slot][j];
        return {group.X+s.x*z,group.Y+s.y*z,s.w*z,s.h*z};
    }
    int hit(PointF p)const{
        for(int id=0;id<=Done;++id){
            if(!visible(id))continue;
            auto r=region(id);
            if(!r.Contains(p))continue;
            if(id<Group || id>=Mapping)return id;
            int slot=id-Group;
            for(int j=0;j<std::max(1,screenCount[slot]);++j)
                if(monitor(r,zoom,slot,j).Contains(p))return id;
        }
        return -1;
    }
    PointF point(LPARAM pos)const{return {GET_X_LPARAM(pos)/scale,GET_Y_LPARAM(pos)/scale};}
    bool active(int id)const{return id==hover || id==pressed || id==focus;}
    void advanceFocus(int step){
        if(focus<0)focus=step>0?Done:0;
        do focus=(focus+step+Done+1)%(Done+1);while(!visible(focus));
    }
    void perform(int id){
        if(!visible(id) || id==Done)return;
        warning=nullptr;
        if(id==MapPage || id==KeysPage){
            keys=id==KeysPage;
            if(focus>=0)focus=id;
            hover=-1;
            return;
        }
        bool ok=true;
        if(id==Two || id==Three)ok=mi_desk_set_count(id-Two+2);
        if(id==Mapping)ok=mi_desk_set_layout(!mapped);
        if(id==Reset)ok=mi_desk_reset_layout();
        if(id>=Channel){
            int k=id-Channel;
            ok=mi_desk_set_channel(k/6,k%6/3+1,k%3+1);
        }
        if(!ok)warning=id==Two ? L"第三台电脑已加入，无法改为两台" : L"设置未保存，请检查同步状态";
        load();
    }
    void move(int slot,int x,int y){
        bool ok=!waiting && mi_desk_move(slot,x,y);
        warning=ok ? nullptr : L"暂时无法摆放屏幕，请检查同步状态";
        load();
    }
    MIDeskRect destination(int i,float dx,float dy)const{
        auto b=box[i];
        b.x+=int(roundf(dx/zoom));b.y+=int(roundf(dy/zoom));
        return b;
    }
    bool sameLayout()const{
        if(count!=mi_desk_count() || self!=mi_desk_self())return false;
        auto same=[](MIDeskRect a,MIDeskRect b){return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h;};
        for(int i=0;i<count;++i){
            if(!same(box[i],mi_desk_bounds(i)) || screenCount[i]!=mi_desk_screen_count(i)
                    || joined[i]!=(mi_desk_member(i)!=0))return false;
            for(int j=0;j<screenCount[i];j++)if(!same(screens[i][j],mi_desk_screen(i,j)))return false;
        }
        return true;
    }
    bool preview(MIDeskRect *out)const{
        if(!dragging() || offset.X*offset.X+offset.Y*offset.Y<9)return false;
        int slot=pressed-Group;
        auto dest=destination(slot,offset.X,offset.Y);
        return mi_desk_preview_layout(slot,dest.x,dest.y,out,3)==count;
    }
    void finish(PointF p){
        int id=pressed;
        bool drag=dragging();
        pressed=-1;offset={};
        if(drag){
            float dx=p.X-origin.X,dy=p.Y-origin.Y;
            if(dx*dx+dy*dy<9)return;
            if(!sameLayout()){
                warning=L"屏幕位置已更新，请重新拖动";load();return;
            }
            auto b=destination(id-Group,dx,dy);
            move(id-Group,b.x,b.y);
            hover=-1;
        }else if(id>=0 && id==hit(p))perform(id);
    }
    void paint(Graphics &g)const{
        using Glass::rgb;
        Color text=rgb(dark?0xf3f5f8:0x1c2230),muted=rgb(dark?0xaeb5c0:0x546076);
        Color accent=rgb(dark?0x8ec6ff:0x0758b2),surface=rgb(dark?0x181a20:0xebeef3);
        Color hoverFill=rgb(dark?0xffffff:0x193257,dark?16:13);
        g.Clear(rgb(dark?0x22252b:0xf7f8fa));
        g.ScaleTransform(scale,scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        FontFamily ff(L"Microsoft YaHei UI");
        Font title(&ff,15,FontStyleBold,UnitPixel),tab(&ff,15,FontStyleRegular,UnitPixel),body(&ff,14,FontStyleRegular,UnitPixel);
        Font note(&ff,12,FontStyleRegular,UnitPixel),badge(&ff,13,FontStyleBold,UnitPixel);
        auto label=[&](const WCHAR *s,Font &f,RectF r,Color c,StringAlignment align=StringAlignmentCenter){
            Text2(g,s,&f,r,c,align);
        };
        auto key=[&](int id,const WCHAR* caption,bool selected){
            auto r=region(id);
            if(selected || active(id)){
                auto pill=r;pill.Inflate(-2,-2);
                Glass::flat(g,pill,6,selected?rgb(dark?0x384456:0xffffff):hoverFill);
            }
            label(caption,selected?badge:body,r,selected?accent:muted);
        };
        auto area=panel();
        if(!waiting){
            for(int t:{MapPage,KeysPage}){
                auto r=region(t);
                bool current=(t==KeysPage)==keys;
                label(t==MapPage?L"屏幕排列":L"键鼠通道",current?title:tab,r,current||active(t)?text:muted);
                if(current)Glass::flat(g,{r.X+30,48,20,2},1,accent);
            }
            Glass::flat(g,{410,15,104,30},8,surface);
            key(Two,L"2 台",count==2);key(Three,L"3 台",count==3);
        }else label(L"设备与屏幕",title,{20,9,200,40},text,StringAlignmentNear);
        Glass::flat(g,area,12,surface);
        if(waiting){
            label(L"正在等待共享配置",title,{area.X,area.Y+78,area.Width,32},text);
            label(L"请在第一台电脑的「设备与同步」中创建配置。",note,{area.X,area.Y+110,area.Width,26},muted);
        }else if(!keys){
            MIDeskRect proposed[3]{};
            bool dropping=preview(proposed);
            const auto* bounds=dropping?proposed:box;
            float z=zoom,x=ox,y=oy;
            if(dropping)fit(bounds,z,x,y);
            const WCHAR *guide=dropping?L"松开保存位置，Esc 取消":
                focus>=Group && focus<Mapping?L"按方向键移动这台电脑":L"拖动电脑调整相对位置";
            WCHAR info[160]{};
            if(!dragging() && hover>=Group && hover<Group+count){
                int i=hover-Group;
                swprintf(info,160,L"%lc  ·  %ls  ·  %ls",WCHAR('A'+i),names[i],state(i));
                guide=sharing && !joined[i] ? L"在另一台电脑的「设备与同步」中选择「加入并同步」" : info;
            }
            label(guide,note,{34,64,398,32},muted,StringAlignmentNear);
            if(active(Reset))Glass::flat(g,region(Reset),7,hoverFill);
            label(L"重置",note,region(Reset),accent);
            auto saved=g.Save();
            g.SetClip(area);
            for(int i=0;i<count;i++){
                bool selected=pressed==Group+i || (!dragging() && active(Group+i));
                bool away=sharing && joined[i] && !online[i] && i!=self;
                auto color=tint(i,dark);
                auto b=bounds[i];
                RectF group(x+b.x*z,y+b.y*z,b.w*z,b.h*z);
                for(int j=0;j<std::max(1,screenCount[i]);j++){
                    auto r=monitor(group,z,i,j);
                    if(r.Width<2 || r.Height<2)continue;
                    float gap=std::min(2.5f,std::min(r.Width,r.Height)/6);
                    r.Inflate(-gap,-gap);
                    auto radius=std::min(9.f,std::min(r.Width,r.Height)/5);
                    Glass::flat(g,r,radius,rgb(color,selected?63:away?15:35),rgb(color,selected?245:away?82:153));
                    if(r.Width<17 || r.Height<14)continue;
                    WCHAR tag[12]={WCHAR(L'A'+i),0};
                    if(screenCount[i]>1 && r.Width>=25)swprintf(tag+1,11,L"%d",j+1);
                    if(r.Width>=74 && r.Height>=48){
                        auto center=r.Y+r.Height/2;
                        auto name=mapName(i);
                        WCHAR detail[32]={};
                        if(sharing && !joined[i] && i!=self)wcscpy(detail,L"待加入");
                        else swprintf(detail,32,away?L"%ls · 离线":L"%ls",tag);
                        auto clip=g.Save();
                        g.SetClip(r,CombineModeIntersect);
                        label(name,r.Width<109?note:badge,{r.X+2,center-20,r.Width-4,22},away?muted:rgb(color));
                        label(detail,note,{r.X+2,center+1,r.Width-4,18},away?muted:rgb(color,dark?220:255));
                        g.Restore(clip);
                    }else label(tag,badge,r,away?muted:rgb(color));
                }
            }
            g.Restore(saved);
            if(active(Mapping))Glass::flat(g,region(Mapping),8,hoverFill);
            drawSwitch(g,RECT{23,311,59,332},mapped,mapped?1.f:0.f,TRUE);
            label(L"按屏幕排列切换",body,{68,301,128,42},text,StringAlignmentNear);
        }else{
            label(L"电脑",note,{36,71,168,32},muted,StringAlignmentNear);
            label(L"鼠标通道",note,{239,71,126,32},muted);
            label(L"键盘通道",note,{378,71,126,32},muted);
            for(int i=0;i<count;++i){
                auto r=channel(i,1,1);
                float y=r.Y;
                auto color=tint(i,dark);
                WCHAR tag[]={WCHAR('A'+i),0};
                Glass::flat(g,{36,y+3,26,26},7,rgb(color,36));
                label(tag,badge,{36,y+3,26,26},rgb(color));
                label(names[i],body,{71,y-4,158,21},text,StringAlignmentNear);
                label(state(i),note,{71,y+16,158,19},muted,StringAlignmentNear);
                for(int kind=1;kind<=2;++kind){
                    auto track=channel(i,kind,1);track.Width=126;
                    Glass::flat(g,track,8,rgb(dark?0x262930:0xdce1ea));
                    for(int v=1;v<=3;++v){
                        WCHAR digit[]={WCHAR('0'+v),0};
                        key(channelId(i,kind,v),digit,v==channels[i][kind-1]);
                    }
                }
            }
            label(L"选择已占用的通道时，两台电脑会互换编号。",note,{36,250,465,30},muted,StringAlignmentNear);
        }
        if(warning)label(warning,note,{198,300,233,44},rgb(dark?0xffc486:0x9e4500));
        Glass::flat(g,region(Done),9,rgb(active(Done)?0x075bad:0x126cc3));
        label(L"完成",body,region(Done),rgb(0xffffff));
        if(visible(focus)){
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
        int cursor=e->dragging() || (target>=Group && target<Mapping)?32646:target>=0?32649:32512;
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
        e->hover=-1;
        if(w==VK_TAB){
            if(GetKeyState(VK_CONTROL)<0 && !e->waiting){
                e->focus=e->keys?MapPage:KeysPage;
                e->perform(e->focus);
            }else e->advanceFocus(GetKeyState(VK_SHIFT)<0?-1:1);
        }else if(!e->keys && !e->waiting && w>='A' && w<'A'+e->count){
            e->focus=Group+int(w-'A');
        }else if(w==VK_SPACE || w==VK_RETURN){
            if(e->focus==Done || e->focus<0){DestroyWindow(h);return 0;}
            if(!(l&(1LL<<30)))e->perform(e->focus);
        }else if(e->focus>=Group && e->focus<Group+e->count && w>=VK_LEFT && w<=VK_DOWN){
            int slot=e->focus-Group;
            auto b=e->box[slot];
            int step=GetKeyState(VK_SHIFT)<0?64:std::max(b.w,b.h);
            e->move(slot,b.x+step*((w==VK_RIGHT)-(w==VK_LEFT)),b.y+step*((w==VK_DOWN)-(w==VK_UP)));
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
    e.dark=g_set.th.dark;e.scale=g_set.scale;e.keys=kind==MI_DESK_MOUSE || kind==MI_DESK_KEYBOARD;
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
