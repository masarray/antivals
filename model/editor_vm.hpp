#pragma once
#include "parameters.hpp"
#include "editor_geometry.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
namespace antivals::ui {
inline constexpr std::uint32_t telemetryId=0x41560001u,telemetryMax=0xffffffu;
struct Telemetry {int note{-1},commandCents{};unsigned sequence{};};
inline double packTelemetry(Telemetry t) noexcept {
    const unsigned note=unsigned(std::clamp(t.note,-1,127)+1),cents=unsigned(std::clamp(t.commandCents,-400,400)+400);
    return double((t.sequence&63u)<<18 | cents<<8 | note)/telemetryMax;
}
inline Telemetry unpackTelemetry(double v)noexcept{
    if(!std::isfinite(v)||v<0||v>1)return {};
    const auto bits=static_cast<unsigned>(std::llround(v*telemetryMax));
    const int note=int(bits&255u)-1,cents=int((bits>>8)&1023u)-400;
    return note<=127&&cents<=400?Telemetry{note,cents,bits>>18}:Telemetry{};
}
struct EditorState {Config config{};Telemetry telemetry{};bool fresh{};};
inline constexpr std::array<int,7> major{0,2,4,5,7,9,11},minor{0,2,3,5,7,8,10};
constexpr int scaleMask(int root,bool naturalMinor)noexcept{
    if(root<0||root>11)return 4095;
    int mask=0;for(int n:naturalMinor?minor:major)mask|=1<<((root+n)%12);
    return mask;
}
inline double normalize(ParameterId id,double value)noexcept{
    const auto& p=parameterSchema[static_cast<unsigned>(id)-1];return std::clamp((value-p.min)/(p.max-p.min),0.,1.);
}
inline double denormalize(ParameterId id,double n)noexcept{
    const auto& p=parameterSchema[static_cast<unsigned>(id)-1];const auto v=p.min+std::clamp(n,0.,1.)*(p.max-p.min);
    return p.discrete?std::round(v):v;
}
inline constexpr Rect stabilizer{22,504,284,30},resetMask{1018,540,45,24};
inline ParameterId dialAt(double x,double y)noexcept{
    for(auto pair:{std::pair{speed,ParameterId::Speed},std::pair{amount,ParameterId::Amount},std::pair{sustain,ParameterId::Sustain}}){
        const auto r=pair.first;const auto dx=x-r.x-r.w*.5,dy=y-r.y-r.h*.5;
        if(dx*dx+dy*dy<=r.w*r.w*.25)return pair.second;
    }return static_cast<ParameterId>(0);
}
inline bool same(const EditorState& a,const EditorState& b)noexcept{
    if(a.fresh!=b.fresh||a.telemetry.note!=b.telemetry.note||a.telemetry.commandCents!=b.telemetry.commandCents)return false;
    for(auto& p:parameterSchema)if(a.config.get(p.id)!=b.config.get(p.id))return false;
    return true;
}
}
