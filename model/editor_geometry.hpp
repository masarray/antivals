#pragma once
#include <array>
namespace antivals::ui {
// Figma 1:2, canonical 1080x710 logical coordinates. No framework dependency.
struct Rect {int x,y,w,h;constexpr bool operator==(const Rect&)const noexcept=default;constexpr bool contains(double px,double py)const noexcept{return px>=x&&py>=y&&px<x+w&&py<y+h;}};
inline constexpr int width=1080,height=710;
inline constexpr int headerY=10,headerH=40,setupY=83,setupH=36,popupRowH=32;
inline constexpr Rect source{260,headerY,100,headerH},preset{373,headerY,230,headerH},bypass{978,headerY,83,headerH};
inline constexpr Rect hostPower{982,13,34,34},hostClose{1021,13,34,34};
inline constexpr Rect undoButton{611,headerY,35,headerH},redoButton{649,headerY,35,headerH},aButton{692,headerY,30,headerH},copyButton{724,headerY,32,headerH},bButton{758,headerY,30,headerH},openPresetButton{798,headerY,72,headerH},savePresetButton{874,headerY,72,headerH};
inline constexpr Rect voice{22,setupY,207,setupH},key{243,setupY,107,setupH},scale{364,setupY,148,setupH},mode{526,setupY,186,setupH},reference{726,setupY,139,setupH},advanced{879,setupY,179,setupH};
static_assert(source.h>=36 && preset.h>=36 && key.h>=36 && scale.h>=36 && reference.h>=36 && advanced.h>=36);
static_assert(advanced.y+advanced.h<127 && headerY+headerH<setupY && hostPower.x+hostPower.w<hostClose.x);
static_assert(headerY+headerH+4+8+18*popupRowH<height, "all factory/user-preset rows fit compact panel");
inline constexpr Rect speed{27,181,224,224},amount{834,186,214,214},pitch{272,143,500,306};
inline constexpr std::array<int,7> whiteNotes{0,2,4,5,7,9,11};
inline constexpr std::array<int,5> blackNotes{1,3,6,8,10},blackBoundaries{1,2,4,5,6};
constexpr Rect whiteKey(int i)noexcept{return {23+124*i,570,122,112};}
constexpr Rect blackKey(int i)noexcept{return {23+124*blackBoundaries[i]-35,570,70,68};}
constexpr int hitKey(double x,double y)noexcept{
    for(int i=0;i<5;++i)if(blackKey(i).contains(x,y))return blackNotes[i];
    for(int i=0;i<7;++i)if(whiteKey(i).contains(x,y))return whiteNotes[i];
    return -1;
}
}
