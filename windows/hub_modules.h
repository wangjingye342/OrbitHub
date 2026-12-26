#pragma once
#include <windows.h>
#include <iterator>
#include "glass.h"
#include "../shared/hub_layout.h"

// The strip and its editor share titles, ordering IDs and scalable glyphs.
namespace HubModules {
enum Module { ShelfModule=MI_HUB_SHELF, DisplayModule=MI_HUB_DISPLAY, ClipboardModule=MI_HUB_CLIPBOARD,
              DevicesModule=MI_HUB_DEVICE, StorageModule=MI_HUB_CAPACITY };
inline constexpr const WCHAR *moduleNames[]={L"添加模块",L"暂存区",L"显示器",L"剪贴板",L"设备",L"暂存容量"};
constexpr int moduleCount=int(std::size(moduleNames))-1;
static_assert(moduleCount==MI_HUB_LAST,"Add a label for every module");

inline void sectionIcon(Gdiplus::Graphics &g,int kind,float x,float y,Gdiplus::Color c,
                        Gdiplus::Color base=Glass::rgb(0x141519)) {
    using namespace Gdiplus;
    using Glass::outline;
    using Glass::flat;
    auto save=g.Save();g.TranslateTransform(x,y);
    Pen line(c,1.35f);line.SetLineJoin(LineJoinRound);line.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    GraphicsPath p;
    if(kind==ShelfModule) {
        // Rounded inbox with an open, recessed lip at small sizes.
        p.AddBezier(.5f,7.7f,1.1f,6.f,2.3f,3.f,2.8f,2.1f);
        p.AddBezier(2.8f,2.1f,3.2f,1.4f,3.8f,1.4f,4.3f,1.4f);
        p.AddLine(4.3f,1.4f,11.7f,1.4f);
        p.AddBezier(11.7f,1.4f,12.3f,1.4f,12.8f,1.4f,13.2f,2.1f);
        p.AddLine(13.2f,2.1f,15.5f,7.7f);
        p.AddArc(12.f,10.5f,3.5f,3.5f,0,90);
        p.AddArc(.5f,10.5f,3.5f,3.5f,90,90);
        p.CloseFigure();g.DrawPath(&line,&p);
        PointF tray[]={{.5f,7.7f},{4.7f,7.7f},{5.9f,9.8f},{10.1f,9.8f},{11.3f,7.7f},{15.5f,7.7f}};
        g.DrawLines(&line,tray,6);
    } else if(kind==DisplayModule) {
        outline(p,RectF(.5f,1,15,10),2);g.DrawPath(&line,&p);
        g.DrawLine(&line,8,11,8,14);g.DrawLine(&line,4,14,12,14);
    } else if(kind==DevicesModule) {
        outline(p,RectF(0,1,12,9),1.6f);g.DrawPath(&line,&p);
        g.DrawLine(&line,5,10,5,14);g.DrawLine(&line,2,14,8,14);
        flat(g,RectF(9,5,6,10),1.5f,base,c);
        g.DrawLine(&line,11,13,13,13);
    } else if(kind==StorageModule) {
        g.DrawEllipse(&line,1,1,14,5);
        g.DrawLine(&line,1,4,1,12);g.DrawLine(&line,15,4,15,12);
        g.DrawArc(&line,1,5,14,5,0,180);g.DrawArc(&line,1,10,14,5,0,180);
    } else {
        outline(p,RectF(2,2,12,13),2);g.DrawPath(&line,&p);
        flat(g,RectF(5,0,6,4),1.5f,base,c);
        g.DrawLine(&line,5,8,11,8);g.DrawLine(&line,5,11,9,11);
    }
    g.Restore(save);
}
} // namespace HubModules
