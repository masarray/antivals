#pragma once
#include <array>
namespace antivals::ui {
// Figma 1:2, canonical 1080x710 logical coordinates. No framework dependency.
struct Rect {int x,y,w,h;constexpr bool operator==(const Rect&)const noexcept=default;constexpr bool contains(double px,double py)const noexcept{return px>=x&&py>=y&&px<x+w&&py<y+h;}};
inline constexpr int width=1080,height=710;
inline constexpr Rect source{260,14,90,33},preset{363,14,240,33},bypass{978,14,83,33};
inline constexpr Rect hostPower{986,15,30,30},hostClose{1023,15,30,30};
inline constexpr Rect undoButton{611,14,35,33},redoButton{649,14,35,33},aButton{692,14,30,33},copyButton{724,14,32,33},bButton{758,14,30,33},openPresetButton{798,14,72,33},savePresetButton{874,14,72,33};
inline constexpr Rect voice{22,88,207,28},key{243,88,107,28},scale{364,88,148,28},mode{526,88,186,28},reference{726,88,139,28},advanced{879,88,179,28};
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
