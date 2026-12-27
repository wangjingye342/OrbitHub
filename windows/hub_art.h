#pragma once
#include "glass.h"
#include "../shared/hub_layout.h"
#include <algorithm>

// Paths in logical points. All of these use the window's current DPI and
// transform, including during the reveal and when a module is scrolled.
namespace HubArt {
using namespace Gdiplus;
using Glass::flat;
using Glass::rgb;
using Glass::outline;

enum class Symbol { Add, Previous, Next, Cycle, Warning, Check, Trash, Return, Restore, Gear, Import };
inline void icon(Graphics &g,Symbol symbol,float x,float y,Color c,float scale=1) {
    auto state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(scale,scale);
    Pen p(c,1.5f);
    p.SetLineJoin(LineJoinRound);p.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    switch(symbol) {
        case Symbol::Add:
            g.DrawLine(&p,-6,0,6,0);g.DrawLine(&p,0,-6,0,6);break;
        case Symbol::Previous:
        case Symbol::Next: {
            if(symbol==Symbol::Previous)g.RotateTransform(180);
            PointF v[]={{-2,-4},{2,0},{-2,4}};g.DrawLines(&p,v,3);
            break;
        }
        case Symbol::Cycle: {
            // The two paths show monitor switching, not refresh or disclosure.
            for(int i=0;i<2;i++) {
                PointF arrow[]={{-6,-3.2f},{6,-3.2f},{3,-6.2f}};
                g.DrawLines(&p,arrow,3);
                g.DrawLine(&p,6.f,-3.2f,3.f,-.25f);
                g.RotateTransform(180);
            }
            break;
        }
        case Symbol::Warning: {
            g.DrawEllipse(&p,-6.25f,-6.25f,12.5f,12.5f);
            g.DrawLine(&p,0.f,-3.2f,0.f,.55f);
            SolidBrush ink(c);g.FillEllipse(&ink,-.9f,2.f,1.8f,1.8f);
            break;
        }
        case Symbol::Check: {
            PointF v[]={{-4,0},{-1,3},{4,-3}};p.SetWidth(1.9f);g.DrawLines(&p,v,3);
            break;
        }
        case Symbol::Trash: {
            PointF v[]={{-4.7f,-2},{-4,6},{4,6},{4.7f,-2}};
            g.DrawLines(&p,v,4);g.DrawLine(&p,-6,-4,6,-4);g.DrawLine(&p,-2,-6,2,-6);
            g.DrawLine(&p,-1,0,-1,3);g.DrawLine(&p,1,0,1,3);
            break;
        }
        case Symbol::Restore: {
            GraphicsPath bezel;outline(bezel,RectF(-4,-6,11,9),2);g.DrawPath(&p,&bezel);
            PointF corner[]={{-7,-2},{-7,6},{3,6}};g.DrawLines(&p,corner,3);
            break;
        }
        case Symbol::Return: {
            PointF back[]={{-1,-5},{-6,0},{-1,5}};g.DrawLines(&p,back,3);
            g.DrawLine(&p,-6,0,6,0);break;
        }
        case Symbol::Gear: {
            // Join the eight flat tips with smooth, recessed valleys.
            GraphicsPath gear;
            for(int i=0;i<8;i++) {
                float a=i*.7853981634f;
                const float s=sinf(a),d=cosf(a);
                auto pt=[&](float u,float v){return PointF(u*d-v*s,u*s+v*d);};
                gear.AddLine(pt(-.9f,-7.5f),pt(.9f,-7.5f));
                gear.AddBezier(pt(.9f,-7.5f),pt(1.28f,-7.5f),pt(1.13f,-6.12f),pt(2.2f,-5.31f));
                gear.AddBezier(pt(2.2f,-5.31f),pt(3.54f,-5.13f),pt(4.40f,-6.21f),pt(4.667f,-5.94f));
            }
            gear.CloseFigure();
            p.SetWidth(1.32f);
            g.DrawPath(&p,&gear);
            g.DrawEllipse(&p,-2.65f,-2.65f,5.3f,5.3f);break;
        }
        case Symbol::Import: {
            PointF arrow[]={{-3,-2},{0,1},{3,-2}};
            g.DrawLine(&p,0,-7,0,1);g.DrawLines(&p,arrow,3);
            GraphicsPath tray;
            tray.AddLine(-7,1,-7,4);tray.AddArc(-7,2,4,4,180,-90);tray.AddArc(3,2,4,4,90,-90);
            tray.AddLine(7,4,7,1);g.DrawPath(&p,&tray);break;
        }
    }
    g.Restore(state);
}

inline Color mix(Color a,Color b,float t) {
    auto channel=[&](int x,int y){return BYTE(lroundf(x+(y-x)*t));};
    return Color(255,channel(a.GetR(),b.GetR()),channel(a.GetG(),b.GetG()),channel(a.GetB(),b.GetB()));
}

inline Color opacity(Color color,float a) {
    return Color(BYTE(std::clamp(a,0.f,1.f)*255+.5f),color.GetR(),color.GetG(),color.GetB());
}

// One neutral housing per module. Interaction belongs to the glyphs and
// their indicator lamps; no per-cell fill, including on hover and press.
constexpr float keyRadius=MI_HUB_KEY_RADIUS, lampInset=MI_HUB_LAMP_INSET;
inline Color housing(Graphics &g,RectF box) {
    const auto face=rgb(OrbitPalette::card);
    flat(g,box,keyRadius,face);
    GraphicsPath outlinePath;outline(outlinePath,box,keyRadius);
    Pen rim(rgb(0xffffff,22),.8f);
    g.DrawPath(&rim,&outlinePath);
    return face;
}
inline RectF keyFace(RectF hit,float depth) {
    hit.Inflate(-.72f*depth,-.72f*depth);
    hit.Y+=.65f*depth;
    return hit;
}
inline void monitor(Graphics &g,float x,float y,Color color) {
    Pen p(color,1.45f);
    p.SetLineCap(LineCapRound,LineCapRound,DashCapRound);p.SetLineJoin(LineJoinRound);
    GraphicsPath shape;outline(shape,RectF(x-7.6f,y-6.3f,15.2f,10.4f),1.8f);
    g.DrawPath(&p,&shape);
    g.DrawLine(&p,x,y+4.1f,x,y+6.5f);
    g.DrawLine(&p,x-3.4f,y+6.5f,x+3.4f,y+6.5f);
}
inline void lamp(Graphics &g,RectF r,float on,Color accent,float width=MI_HUB_LAMP_WIDTH) {
    if(on<=0)return;
    const float cx=r.X+r.Width*.5f,cy=r.GetBottom()-lampInset;
    const float half=width*.5f;
    for(int i=2;i>=0;i--) {
        const float radius=1.f+i*1.12f;
        const auto c=i?opacity(accent,(i==2?.062f:.14f)*on):opacity(mix(accent,rgb(0xffffff),.15f),on);
        flat(g,RectF(cx-half-i*.9f,cy-radius,2*half+i*1.8f,2*radius),radius,c);
    }
}
// One centered indicator per socket. A peer's lamp stays continuous and
// changes hue as that input becomes active, including during a crossfade.
inline void inputLamp(Graphics &g,RectF r,float active,bool peer,Color blue,Color green) {
    if(peer)lamp(g,r,1,mix(green,rgb(0xffca86),active));
    else lamp(g,r,active,blue);
}
} // namespace HubArt
