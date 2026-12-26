#pragma once
#include "hub.h"
#include "glass.h"
#include "../shared/hub_layout.h"
#include <algorithm>
#include <cwchar>

// Logical-point artwork only. Hit testing and routing always use the original
// index and VCP code, never a deduced connector or its display number.
namespace hubkey {
using namespace Gdiplus;
enum Connector { Other=0, VGA=1, DVI=3, DP=0x0f, HDMI=0x11, USBC=0x100 };

namespace detail {
struct Description { int kind=Other,number=0; };
inline bool alpha(wchar_t ch) {
    return (ch>=L'A'&&ch<=L'Z')||(ch>=L'a'&&ch<=L'z');
}
inline bool digit(wchar_t ch) { return ch>=L'0'&&ch<=L'9'; }
inline bool separator(wchar_t ch) {
    return ch==L' '||ch==L'-'||ch==L'_'||ch==L'\t'||ch==L'‑'||ch==L'–';
}
inline Description describe(const wchar_t *s) {
    if(!s)return {};
    // Accept user labels like "Mac · USB-C 2" and short names like "HDMI1".
    // Do not match DP inside a word or read an HDMI version as its index.
    static constexpr struct {const wchar_t *name;int kind;} names[]={
        {L"DISPLAYPORT",DP},{L"DP",DP},{L"HDMI",HDMI},
        {L"USBC",USBC},{L"TYPEC",USBC},{L"VGA",VGA},{L"DVI",DVI}
    };
    for(const wchar_t *p=s;*p;++p) {
        if(!alpha(*p)||(p>s&&alpha(p[-1])))continue;
        for(const auto &token:names){
            const wchar_t *q=p,*name=token.name;
            while(*name&&*q) {
                if(separator(*q)){++q;continue;}
                wchar_t ch=*q;
                if(ch>=L'a'&&ch<=L'z')ch-=L'a'-L'A';
                if(ch!=*name)break;
                ++q;++name;
            }
            if(*name||alpha(*q))continue;
            while(separator(*q)||*q==L'#'||*q==L'(')++q;
            int number=0;
            while(digit(*q)&&number<10)number=10*number+int(*q++-L'0');
            if(number>9||(*q==L'.'&&digit(q[1])))number=0;
            return {token.kind,number};
        }
    }
    return {};
}
inline Description identify(int code,const wchar_t *label,const wchar_t *shortName,
                            const wchar_t *key) {
    Description desc=describe(label);
    if(!desc.number){
        Description alt=describe(shortName);
        if(!desc.kind||desc.kind==alt.kind)desc=alt;
    }
    if(desc.kind)return desc;
    switch(code){
        case 1:case 2:return {VGA};
        case 3:case 4:return {DVI};
        // Titan's 0x0f override also applies when both labels are renamed.
        case 0x0f:if(key&&!_wcsicmp(key,L"LHC907D"))return {USBC};[[fallthrough]];
        case 0x10:return {DP};
        case 0x11:case 0x12:return {HDMI};
        case USBC:return {USBC};
        default:return {};
    }
}
inline int count(const HubSnapshot &m){
    return std::clamp(m.count,0,int(sizeof(m.ports)/sizeof(*m.ports)));
}
inline Description identify(const HubSnapshot &m,int index){
    if(index<0||index>=count(m))return {};
    const PopupItem &p=m.ports[index];
    return identify(int(p.code),p.label,p.shortName,m.key);
}
} // namespace detail

inline int family(int code,const wchar_t *label=nullptr,const wchar_t *shortName=nullptr,
                  const wchar_t *monitorKey=nullptr){
    return detail::identify(code,label,shortName,monitorKey).kind;
}
inline int family(const HubSnapshot &m,int index){return detail::identify(m,index).kind;}

// Reserve unique explicit numbers across ALL pages before assigning the
// remaining positions. A single HDMI2, for example, needs no badge.
inline int badge(const HubSnapshot &m,int index){
    const int n=detail::count(m);
    if(index<0||index>=n)return 0;
    const int kind=family(m,index);
    int peers=0,slot=0,numbers[sizeof(m.ports)/sizeof(*m.ports)]={},freq[10]={};
    for(int i=0;i<n;i++){
        auto d=detail::identify(m,i);
        if(d.kind!=kind)continue;
        if(i==index)slot=peers;
        numbers[peers++]=d.number;
        ++freq[d.number];
    }
    if(peers<2)return 0;
    int next=1;
    for(int i=0;i<=slot;i++){
        if(numbers[i]&&freq[numbers[i]]==1)continue;
        while(next<=9&&freq[next]==1)++next;
        numbers[i]=next++;
    }
    return numbers[slot];
}

namespace detail {
inline void rounded(Pen &p){
    p.SetLineJoin(LineJoinRound);
    p.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
}
inline void numeral(Graphics &g,int number,Color ink,Color face){
    if(number<1||number>9)return;
    // Only VII and VIII need a little extra width. Keep the enclosing
    // knockout within even a 32.25-point key, including its right edge.
    const float half=number==8?6.25f:number==7?5.55f:4.7f;
    Glass::flat(g,RectF(-half-.85f,-5.55f,2*half+1.7f,11.1f),5.55f,face);
    const Color fill(BYTE(ink.GetA()*.72f+.5f),ink.GetR(),ink.GetG(),ink.GetB());
    Glass::flat(g,RectF(-half,-4.7f,2*half,9.4f),4.7f,fill);
    // Short, rounded Roman strokes avoid font hinting at small sizes.
    constexpr const char *names[]={"","I","II","III","IV","V","VI","VII","VIII","IX"};
    // With a fractional key pitch the 1 px stems in II and III can land
    // halfway between pixels and disappear together. Hint only the text.
    PointF basis[]={{0,0},{1,0}};
    g.TransformPoints(CoordinateSpaceDevice,CoordinateSpaceWorld,basis,2);
    const float scale=basis[1].X-basis[0].X;
    const bool hint=scale>=.85f&&scale<=1.22f;
    const float pitch=hint?2.f/scale:2.08f,wide=3.f,h=number<=3?1.94f:1.8f;
    Pen pen(face,number<=2?1.35f:1.12f);rounded(pen);
    float width=-pitch;
    for(auto s=names[number];*s;++s)width+=pitch+(*s=='I'?0.f:wide);
    float x=-width*.5f;
    if(hint&&number!=5){
        const float first=basis[0].X+scale*(number>=6&&number<=8?x+wide+pitch:x);
        x+=(std::round(first)-first)/scale;
    }
    for(auto s=names[number];*s;++s){
        if(*s=='I')g.DrawLine(&pen,x,-h,x,h);
        else if(*s=='V'){
            PointF v[]={{x,-h},{x+wide*.5f,h},{x+wide,-h}};
            g.DrawLines(&pen,v,3);
        }else{
            g.DrawLine(&pen,x,-h,x+wide,h);
            g.DrawLine(&pen,x+wide,-h,x,h);
        }
        x+=pitch+(*s=='I'?0.f:wide);
    }
}
} // namespace detail

inline PointF glyphCenter(const RectF &box) {
    return {box.X+box.Width*.5f,box.Y+box.Height*.5f};
}

inline void port(Graphics &g,RectF box,int vcpCode,int badge,Color ink,Color face) {
    auto state=g.Save();
    // Always center the connector itself. The badge is an overlay, excluded
    // from optical bounds and from the active/hover state geometry.
    const auto center=glyphCenter(box);
    g.TranslateTransform(center.X,center.Y);
    Pen p(ink,1.72f);detail::rounded(p);
    GraphicsPath shell;
    switch(family(vcpCode)){
        case DP:
            shell.AddArc(-9.8f,-5.85f,3.f,3.f,180.f,90.f);
            shell.AddLine(4.95f,-5.85f,9.8f,-1.f);
            shell.AddArc(6.8f,2.85f,3.f,3.f,0.f,90.f);
            shell.AddArc(-9.8f,2.85f,3.f,3.f,90.f,90.f);
            shell.CloseFigure();
            g.DrawLine(&p,-5.35f,.8f,5.35f,.8f);
            break;
        case HDMI:
            shell.AddArc(-10.f,-5.3f,2.2f,2.2f,180.f,90.f);
            shell.AddArc(7.8f,-5.3f,2.2f,2.2f,270.f,90.f);
            shell.AddLine(10.f,1.1f,5.8f,5.3f);
            shell.AddLine(-5.8f,5.3f,-10.f,1.1f);
            shell.CloseFigure();
            g.DrawLine(&p,-5.25f,-.45f,5.25f,-.45f);
            break;
        case USBC:
            Glass::outline(shell,RectF(-10.f,-5.3f,20,10.6f),5.3f);
            g.DrawLine(&p,-4.75f,0.f,4.75f,0.f);
            break;
        case VGA:{
            PointF outline[]={{-10,-5.8f},{10,-5.8f},{7.3f,5.8f},{-7.3f,5.8f}};
            shell.AddPolygon(outline,4);
            SolidBrush dot(ink);
            for(int row=-1;row<=1;row+=2)for(int i=-1;i<=1;i++)
                g.FillEllipse(&dot,4.f*i-.96f,1.85f*row-.96f,1.92f,1.92f);
            break;
        }
        case DVI:
            Glass::outline(shell,RectF(-10,-5.8f,20,11.6f),2.1f);
            g.DrawLine(&p,-6.4f,0.f,-3.2f,0.f);
            for(int i=0;i<=2;i++)g.DrawLine(&p,3.f*i,-1.7f,3.f*i,1.7f);
            break;
        default:
            Glass::outline(shell,RectF(-9.5f,-7,19,12),2.1f);
            g.DrawLine(&p,0.f,5.f,0.f,8.f);
            g.DrawLine(&p,-3.5f,8.f,3.5f,8.f);
            break;
    }
    g.DrawPath(&p,&shell);
    if(badge){
        g.TranslateTransform(9.f,-8.15f);
        detail::numeral(g,badge,ink,face);
    }
    g.Restore(state);
}

inline void clip(Graphics &g,RectF box,int index,float on,Color ink,Color face) {
    auto state=g.Save();
    const auto center=glyphCenter(box);
    g.TranslateTransform(center.X,center.Y);
    g.ScaleTransform(float(MI_HUB_CLIP_SCALE),float(MI_HUB_CLIP_SCALE));
    Pen p(ink,1.72f);detail::rounded(p);
    if(index==0){
        GraphicsPath photo;
        Glass::outline(photo,RectF(-9.6f,-8.2f,19.2f,16.4f),3.1f);
        g.DrawPath(&p,&photo);
        SolidBrush sun(ink);
        g.FillEllipse(&sun,-5.7f,-4.5f,3.4f,3.4f);
        PointF peaks[]={{-9.f,5.9f},{-3.9f,.9f},{-.6f,4.1f},{4.3f,-1.3f},{9.4f,4.f}};
        g.DrawLines(&p,peaks,5);
    }else if(index==1){
        // Draw Aa as paths rather than relying on a particular installed font.
        PointF cap[]={{-10.35f,6.65f},{-5.4f,-6.65f},{-4.85f,-6.65f},{.1f,6.65f}};
        g.DrawLines(&p,cap,4);g.DrawLine(&p,-8.6f,2.f,-1.6f,2.f);
        GraphicsPath lower;
        lower.AddBezier(3.4f,-1.3f,3.9f,-2.8f,5.6f,-3.4f,7.f,-3.2f);
        lower.AddBezier(7.f,-3.2f,8.9f,-3.1f,10.f,-2.1f,10.f,-.2f);
        lower.AddLine(10.f,-.2f,10.f,6.7f);
        lower.StartFigure();
        lower.AddLine(10.f,.9f,6.1f,1.4f);
        lower.AddBezier(6.1f,1.4f,3.8f,1.7f,3.1f,2.8f,3.1f,4.2f);
        lower.AddBezier(3.1f,4.2f,3.1f,6.f,4.8f,7.f,6.5f,6.8f);
        lower.AddBezier(6.5f,6.8f,8.1f,6.7f,9.5f,5.4f,10.f,4.2f);
        g.DrawPath(&p,&lower);
    }else{
        GraphicsPath folder;
        folder.AddArc(-9.9f,-7.6f,5.6f,5.6f,180.f,90.f);
        folder.AddLine(-7.1f,-7.6f,-3.6f,-7.6f);
        folder.AddBezier(-3.6f,-7.6f,-1.7f,-7.6f,-1.7f,-6.6f,-.1f,-5.2f);
        folder.AddArc(4.3f,-5.2f,5.6f,5.6f,270.f,90.f);
        folder.AddArc(4.3f,2.2f,5.6f,5.6f,0.f,90.f);
        folder.AddArc(-9.9f,2.2f,5.6f,5.6f,90.f,90.f);
        folder.CloseFigure();g.DrawPath(&p,&folder);
        g.DrawLine(&p,-9.7f,-2.f,9.7f,-2.f);
    }
    const float off=std::clamp(1.f-on,0.f,1.f);
    if(off>0.f){
        // Fade the round caps as the strike retracts so the last frame
        // doesn't leave a dot or punch a hole in the underlying glyph.
        const float span=9.6f*off,opacity=std::min(1.f,off*5.f);
        face=Color(BYTE(face.GetA()*opacity),face.GetR(),face.GetG(),face.GetB());
        p.SetColor(Color(BYTE(ink.GetA()*opacity),ink.GetR(),ink.GetG(),ink.GetB()));
        Pen gap(face,4.4f);detail::rounded(gap);
        g.DrawLine(&gap,-span,span,span,-span);
        g.DrawLine(&p,-span,span,span,-span);
    }
    g.Restore(state);
}
} // namespace hubkey
