#pragma once
#include "editor_geometry.hpp"
#include <algorithm>
#include <array>
#include <cmath>
namespace antivals::ui {
// Only actual actionable controls. Voice and Mode are read-only fields.
inline constexpr std::array<Rect,31> actionRects{
    source,preset,undoButton,redoButton,aButton,copyButton,bButton,openPresetButton,savePresetButton,bypass,key,scale,reference,advanced,
    {24,504,70,30},{94,504,70,30},{164,504,70,30},{234,504,72,30},{1018,540,45,24},
    blackKey(0),blackKey(1),blackKey(2),blackKey(3),blackKey(4),
    whiteKey(0),whiteKey(1),whiteKey(2),whiteKey(3),whiteKey(4),whiteKey(5),whiteKey(6)
};
inline int actionAt(double x,double y) noexcept {
    for(unsigned i=0;i<actionRects.size();++i)if(actionRects[i].contains(x,y))return int(i);
    return -1;
}
inline int actionIndex(Rect r) noexcept {return actionAt(r.x+r.w*.5,r.y+r.h*.5);}
struct UiMotion {
    std::array<float,actionRects.size()> hover{},press{},opening{};
    int open{-1},shownNote{-1},pendingNote{-1},acceptedNote{-1};
    float opacity{},pendingAge{};
    bool operator==(const UiMotion&)const noexcept=default;
    static float approach(float value,float target,float amount) noexcept {
        return value<target?std::min(target,value+amount):std::max(target,value-amount);
    }
    // UI clock only: accept a stable pitch, fade old glyph out before
    // swapping identity. A single invalid telemetry frame does not blink.
    void advance(int note,int over,int down,int menu,float dt) noexcept {
        dt=std::clamp(dt,0.f,.1f);open=menu;
        for(unsigned i=0;i<hover.size();++i){
            hover[i]=approach(hover[i],int(i)==over?1.f:0.f,dt/.12f);
            press[i]=approach(press[i],int(i)==down?1.f:0.f,dt/.075f);
            opening[i]=approach(opening[i],int(i)==menu?1.f:0.f,dt/.12f);
        }
        if(note!=pendingNote){pendingNote=note;pendingAge=0;}
        else pendingAge=std::min(.2f,pendingAge+dt);
        if(pendingAge>=(pendingNote<0?.12f:.065f))acceptedNote=pendingNote;
        if(shownNote!=acceptedNote){
            opacity=approach(opacity,0.f,dt/.065f);
            if(opacity==0)shownNote=acceptedNote;
        }else opacity=approach(opacity,shownNote>=0?1.f:0.f,dt/.10f);
    }
};
}
