#pragma once
#include "ui_surface.hpp"
namespace antivals::ui {
inline void roundedPath(Gdiplus::GraphicsPath& p,Rect r,int radius){
    const int d=radius*2;
    p.AddArc(r.x,r.y,d,d,180,90);p.AddArc(r.x+r.w-d,r.y,d,d,270,90);
    p.AddArc(r.x+r.w-d,r.y+r.h-d,d,d,0,90);p.AddArc(r.x,r.y+r.h-d,d,d,90,90);p.CloseFigure();
}
inline void chromeFace(Gdiplus::Graphics& g,Rect r,const UiMotion& m,bool selected=false,bool enabled=true,int radius=7){
    using namespace Gdiplus;
    const int id=actionIndex(r);
    const float h=enabled&&id>=0?m.hover[id]:0.f,p=enabled&&id>=0?m.press[id]:0.f;
    const bool active=enabled&&(selected||(id>=0&&m.open==id));
    auto byte=[](float x){return BYTE(std::clamp(x,0.f,255.f));};
    GraphicsPath path;roundedPath(path,r,radius);
    const Color top(255,byte(53+19*h-15*p+(active?19:0)),byte(49+12*h-13*p+(active?8:0)),byte(62+24*h-15*p+(active?28:0)));
    const Color bottom(255,byte(28+7*h+8*p+(active?15:0)),byte(25+5*h+6*p+(active?8:0)),byte(35+10*h+9*p+(active?22:0)));
    LinearGradientBrush face(PointF(float(r.x),float(r.y)),PointF(float(r.x),float(r.y+r.h)),top,bottom);
    g.FillPath(&face,&path);
    Pen edge(Color(255,byte(79+52*h+(active?46:0)),byte(71+40*h+(active?30:0)),byte(93+64*h+(active?60:0))),1.f);g.DrawPath(&edge,&path);
    Pen shine(Color(byte(35+22*h-24*p),237,226,255),1.f);
    g.DrawLine(&shine,float(r.x+radius),float(r.y+1),float(r.x+r.w-radius),float(r.y+1));
}
inline void paintWorkflowButtons(Gdiplus::Graphics& g,const UiMotion& m,int slot,bool canUndo,bool canRedo){
    using namespace Gdiplus;
    Font font(L"Segoe UI Semibold",12,FontStyleRegular,UnitPixel);
    StringFormat fmt;fmt.SetAlignment(StringAlignmentCenter);fmt.SetLineAlignment(StringAlignmentCenter);
    auto button=[&](Rect r,const wchar_t* text,bool selected,bool enabled){
        SolidBrush fg(enabled?Color(255,240,234,249):Color(255,119,112,130));
        chromeFace(g,r,m,selected,enabled,6);
        g.DrawString(text,-1,&font,RectF(float(r.x),float(r.y),float(r.w),float(r.h)),&fmt,&fg);
    };
    button(undoButton,L"\u21B6",false,canUndo);button(redoButton,L"\u21B7",false,canRedo);
    button(aButton,L"A",slot==0,true);button(copyButton,slot==0?L"\u2192":L"\u2190",false,true);
    button(bButton,L"B",slot==1,true);button(openPresetButton,L"Open",false,true);button(savePresetButton,L"Save",false,true);
}
inline void controlChevron(Gdiplus::Graphics& g,Rect r,const UiMotion& m,bool side=false){
    using namespace Gdiplus;
    const int id=actionIndex(r);if(id<0)return;
    const float t=m.opening[id],hover=m.hover[id];
    const float angle=(side?-1.570796327f:0.f)+t*(side?1.570796327f:3.141592654f);
    const float cs=std::cos(angle),sn=std::sin(angle);
    const float x=float(r.x+r.w-15),y=float(r.y+r.h*.5);
    PointF points[3];
    const float px[3]={-4.5f,0.f,4.5f},py[3]={-2.f,2.5f,-2.f};
    for(int i=0;i<3;++i)points[i]={x+cs*px[i]-sn*py[i],y+sn*px[i]+cs*py[i]};
    Pen p(Color(255,BYTE(188+42*hover),BYTE(178+38*hover),BYTE(210+35*hover)),1.45f);
    p.SetStartCap(LineCapRound);p.SetEndCap(LineCapRound);p.SetLineJoin(LineJoinRound);g.DrawLines(&p,points,3);
}
inline void actionOverlay(Gdiplus::Graphics& g,Rect r,const UiMotion& m,int radius=7){
    using namespace Gdiplus;const int id=actionIndex(r);if(id<0)return;
    const float hover=m.hover[id],press=m.press[id];const bool open=m.open==id;
    if(hover<=0&&press<=0&&!open)return;
    GraphicsPath p;roundedPath(p,r,radius);
    SolidBrush tint(Color(BYTE(16*hover+15*press+(open?18:0)),BYTE(press>hover?0:185),BYTE(press>hover?0:159),BYTE(press>hover?0:242)));g.FillPath(&tint,&p);
    Pen edge(Color(BYTE(std::min(255.f,130*hover+90*press+(open?190:0))),183,159,238),1.f);g.DrawPath(&edge,&p);
}
}
