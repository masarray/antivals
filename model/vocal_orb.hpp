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
inline constexpr int ribbonCount=25,ribbonSegments=160;
inline float orbMean(const OrbLevels& a,bool output)noexcept{
    float sum=0;for(unsigned i=0;i<orbBins;++i)sum+=a[i+(output?orbBins:0)];return sum/orbBins;
}
inline float orbEnvelope(const OrbLevels& a,bool output,float t)noexcept{
    const float base=t*orbBins;const int i=int(std::floor(base));
    const float f=base-i,w=f*f*(3-2*f);const unsigned k=unsigned((i%int(orbBins)+int(orbBins))%int(orbBins)),off=output?orbBins:0;
    return a[off+k]+w*(a[off+(k+1)%orbBins]-a[off+k]);
}
// The SVG twisted ribbon is the rest shape. Preserve its ordered curves and closure.
inline OrbPoint deformRibbon(OrbPoint p,const OrbLevels& a,int ring,int segment,float correction,float wet)noexcept{
    const float mix=float(ring)/(ribbonCount-1),t=float(segment%ribbonSegments)/ribbonSegments;
    const float meanIn=orbMean(a,false),meanOut=orbMean(a,true);
    const float level=meanIn+(meanOut-meanIn)*mix;
    const float u=orbEnvelope(a,false,t+mix*.12f)-meanIn;
    const float v=orbEnvelope(a,true,t+mix*.12f)-meanOut;
    const float detail=u+(v-u)*mix;
    const float bend=std::clamp(correction/100.f,-1.f,1.f)*std::clamp(wet,0.f,1.f)*mix*level;
    const float wave=std::sin(2*std::numbers::pi_v<float>*t);
    return {p.x+(p.x-522.f)*(.04f*level+.045f*detail)+6.f*bend*wave,
            p.y+(p.y-296.f)*(.065f*level)+16.f*detail+9.f*bend*wave};
}
struct EnergyHistory {
    static constexpr unsigned columns=202;
    std::array<std::array<std::uint8_t,columns>,2> rows{};
    unsigned head{},nonzero{};
    bool operator==(const EnergyHistory&)const noexcept=default;
    void push(unsigned in,unsigned out)noexcept{
        const std::array<unsigned,2> values{std::min(in,15u),std::min(out,15u)};
        if(!nonzero&&!values[0]&&!values[1])return;
        for(unsigned r=0;r<2;++r){nonzero-=rows[r][head]!=0;rows[r][head]=static_cast<std::uint8_t>(values[r]);nonzero+=rows[r][head]!=0;}
        head=(head+1)%columns;
        if(!nonzero)head=0;
    }
    void append(const OrbLevels& levels)noexcept{
        for(unsigned i=0;i<orbBins;++i)push(unsigned(std::lround(std::clamp(levels[i],0.f,1.f)*15)),unsigned(std::lround(std::clamp(levels[i+orbBins],0.f,1.f)*15)));
    }
    void gap(unsigned packets)noexcept{
        if(packets>=columns/orbBins+1){*this={};return;}
        for(unsigned i=0;i<packets*orbBins;++i)push(0,0);
    }
    unsigned at(unsigned row,unsigned column)const noexcept{return rows[row][(head+column)%columns];}
};
}
