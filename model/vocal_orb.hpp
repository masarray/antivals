#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
namespace antivals::ui {
// Six chronological RMS bins per stream. Audio thread owns accumulators;
// published payload fits one atomic word with the pitch packet serial.
inline constexpr unsigned orbBins=6;
using OrbLevels=std::array<float,orbBins*2>;
inline unsigned energyCode(double meanSquare) noexcept {
    if(!(meanSquare>1e-12))return 0;
    return unsigned(std::clamp(std::lround((10*std::log10(meanSquare)+60)*15/60),0l,15l));
}
class OrbCapture {
public:
    void reset(double rate)noexcept{
        binSamples_=std::max(1u,unsigned(rate/120));count_=head_=0;in_=out_=0;input_={};output_={};
    }
    void push(float l,float r,float yl,float yr,bool stereo)noexcept{
        const auto power=[](float x){return std::isfinite(x)?double(x)*x:0.;};
        in_+=stereo?(power(l)+power(r))*.5:power(l);
        out_+=stereo?(power(yl)+power(yr))*.5:power(yl);
        if(++count_==binSamples_){
            input_[head_]=energyCode(in_/count_);output_[head_]=energyCode(out_/count_);
            head_=(head_+1)%orbBins;count_=0;in_=out_=0;
        }
    }
    std::uint64_t packet(unsigned serial)const noexcept{
        std::uint64_t v=std::uint64_t(serial&65535u)<<48;
        for(unsigned i=0;i<orbBins;++i){
            const auto k=(head_+i)%orbBins;
            v|=std::uint64_t(input_[k])<<(4*i);
            v|=std::uint64_t(output_[k])<<(4*(i+orbBins));
        }return v;
    }
private:
    unsigned binSamples_{400},count_{},head_{};
    double in_{},out_{};
    std::array<unsigned,orbBins> input_{},output_{};
};
inline bool decodeOrb(std::uint64_t packet,unsigned serial,OrbLevels& target)noexcept{
    if(unsigned(packet>>48)!=(serial&65535u))return false;
    for(unsigned i=0;i<target.size();++i)target[i]=float((packet>>(4*i))&15u)/15.f;
    return true;
}
inline bool smoothOrb(OrbLevels& current,const OrbLevels& target,float dt)noexcept{
    bool changed=false;
    for(unsigned i=0;i<current.size();++i){
        const float k=1-std::exp(-std::clamp(dt,0.f,.1f)/(target[i]>current[i]?.035f:.115f));
        const float next=std::abs(target[i]-current[i])<.003f?target[i]:current[i]+k*(target[i]-current[i]);
        changed|=next!=current[i];current[i]=next;
    }return changed;
}
struct OrbPoint {float x{},y{};};
inline constexpr int orbRings=16,orbSegments=128;
inline float orbMean(const OrbLevels& a,bool output)noexcept{
    float sum=0;for(unsigned i=0;i<orbBins;++i)sum+=a[i+(output?orbBins:0)];return sum/orbBins;
}
// Circular interpolation of recent RMS. This is an expressive envelope,
// not an FFT or an oscilloscope. No phase/time-driven fake animation.
inline float orbEnvelope(const OrbLevels& a,bool output,float t)noexcept{
    const float base=t*orbBins;const int i=int(std::floor(base));
    const float f=base-i,w=f*f*(3-2*f);const unsigned k=unsigned((i%int(orbBins)+int(orbBins))%int(orbBins)),off=output?orbBins:0;
    return a[off+k]+w*(a[off+(k+1)%orbBins]-a[off+k]);
}
inline OrbPoint orbPoint(const OrbLevels& a,int ring,int segment,float correction,float wet)noexcept{
    const bool output=ring>=orbRings/2;const int j=ring%(orbRings/2);
    const float t=float(segment%orbSegments)/orbSegments,theta=2*std::numbers::pi_v<float>*t;
    const float level=orbMean(a,output),env=orbEnvelope(a,output,t+j*.046f);
    const float shape=orbEnvelope(a,output,t+j*.079f+.31f)-level;
    const float bend=output?std::clamp(correction/100.f,-1.f,1.f)*std::clamp(wet,0.f,1.f):0.f;
    const float radius=std::clamp(84.f+4.2f*j+(output?-4.f:5.f)+18.f*level
        +23.f*(env-level)+11.f*shape*std::sin(3*theta+j*.38f)
        +9.f*bend*std::sin(2*theta+j*.21f),62.f,143.f);
    return {522.f+radius*1.35f*std::cos(theta),292.f+radius*std::sin(theta)};
}
}
