#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
namespace antivals {
// Internal provisional schema; host-facing ABI not frozen until adapter review.
enum class ParameterId : std::uint32_t {Speed=1,Amount,Sustain,Stabilizer,Reference,Source,ManualMask,Bypass,ExactMidi,HardLead};
enum class SourceMode : std::uint8_t {Manual,Listen,FollowMusic,MidiTargets};
struct ParameterSpec {ParameterId id;std::string_view label,unit;double min,max,initial;bool discrete;};
inline constexpr std::array parameterSchema{
    ParameterSpec{ParameterId::Speed,"Speed","ms",0,200,45,false},
    ParameterSpec{ParameterId::Amount,"Amount","%",0,100,85,false},
    ParameterSpec{ParameterId::Sustain,"Sustain","%",-100,100,40,false},
    ParameterSpec{ParameterId::Stabilizer,"Note Stabilizer","",0,3,1,true},
    ParameterSpec{ParameterId::Reference,"Reference","Hz",400,480,440,false},
    ParameterSpec{ParameterId::Source,"Pitch Target Source","",0,3,0,true},
    ParameterSpec{ParameterId::ManualMask,"Scale Mask","",0,4095,4095,true},
    ParameterSpec{ParameterId::Bypass,"Bypass","",0,1,0,true},
    ParameterSpec{ParameterId::ExactMidi,"Exact MIDI Note","",0,1,0,true},
    ParameterSpec{ParameterId::HardLead,"Hard Lead","ms",0,3,0,false}};
inline constexpr std::size_t legacyParameterCount=9;
class Config {
    std::array<double,parameterSchema.size()> values{};
public:
    constexpr Config() noexcept {for(std::size_t i=0;i<values.size();++i)values[i]=parameterSchema[i].initial;}
    [[nodiscard]] double get(ParameterId id)const noexcept {const auto n=static_cast<std::uint32_t>(id);return n>=1&&n<=values.size()?values[n-1]:0;}
    bool set(ParameterId id,double v) noexcept {
        const auto n=static_cast<std::uint32_t>(id);if(n<1||n>values.size()||!std::isfinite(v))return false;
        const auto& p=parameterSchema[n-1];if(v<p.min||v>p.max||(p.discrete&&std::trunc(v)!=v))return false;
        values[n-1]=v;return true;
    }
};
} // namespace antivals
