#pragma once
#include <array>
#include <cmath>
#include <numbers>
#include "../core/musical_context.hpp"
namespace antivals::test {
inline constexpr std::array<std::array<int,3>,8> progression{{{0,4,7},{5,9,0},{7,11,2},{2,5,9},{4,7,11},{9,0,4},{11,2,5},{0,4,7}}};
inline float backingSample(int rate,int root,int i,double reference=440)noexcept{
    const int period=static_cast<int>(std::lround(rate*.30));
    const int block=(i/period)%int(progression.size()),position=i%period;
    double sample=0;
    for(int note:progression[block])sample+=.15*std::sin(2*std::numbers::pi*midiToHz(60+root+note,reference)*position/rate);
    return float(sample);
}
}
