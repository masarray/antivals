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
// One live elastic closed curve. Every trail is an earlier pose of that
// same curve, not another independent contour evaluated at the present time.
// The master path family supplies the continuous morph basis.
struct RibbonPose {
    OrbLevels levels{};
    float morph{12.f},phase{},activity{},cents{},wet{};
    bool operator==(const RibbonPose&)const noexcept=default;
};
inline constexpr unsigned trailCount=25;
inline constexpr float trailStep=1.f/60.f;
struct RibbonMotion {
    std::array<RibbonPose,trailCount> poses{};
    unsigned head{};
    float phase{},remainder{};
    const RibbonPose& at(unsigned age)const noexcept{return poses[(head+trailCount-age)%trailCount];}
    void advance(const OrbLevels& levels,float cents,float wet,float dt)noexcept{
        remainder+=std::clamp(dt,0.f,.1f);
        while(remainder>=trailStep){
            remainder-=trailStep;
            const float level=std::clamp(std::max(orbMean(levels,false),orbMean(levels,true)),0.f,1.f);
            RibbonPose p;
            if(level>.003f){
                // Stylized flow rate is gated by actual vocal energy. The
                // oscillator is visual motion, not an audio-frequency estimator.
                phase=std::fmod(phase+trailStep*(3.8f+5.2f*level),2.f*std::numbers::pi_v<float>);
                p.levels=levels;p.phase=phase;p.activity=level;
                p.cents=std::clamp(cents,-100.f,100.f);p.wet=std::clamp(wet,0.f,1.f);
                p.morph=12.f+11.9f*level*std::sin(phase);
            }else phase=0.f;
            if(std::all_of(poses.begin(),poses.end(),[&](const auto& q){return q==p;}))continue;
            head=(head+1)%trailCount;poses[head]=p;
        }
    }
    bool sameVisible(const RibbonMotion& b)const noexcept{
        return head==b.head&&poses==b.poses;
    }
};
inline OrbPoint deformRibbon(OrbPoint p,const RibbonPose& pose,int segment)noexcept{
    const float t=float(segment%ribbonSegments)/ribbonSegments;
    const float theta=2.f*std::numbers::pi_v<float>*t;
    const float level=pose.activity,phase=pose.phase;
    const float in=orbEnvelope(pose.levels,false,t+.08f*std::sin(phase))-orbMean(pose.levels,false);
    const float out=orbEnvelope(pose.levels,true,t+.08f*std::sin(phase))-orbMean(pose.levels,true);
    const float blend=.5f+.5f*std::sin(theta+phase);
    const float detail=in+(out-in)*blend;
    const float bend=pose.cents*.01f*pose.wet*level;
    const float x=p.x-522.f,y=p.y-296.f;
    const float angle=.13f*level*std::sin(phase+1.1f);
    const float cs=std::cos(angle),sn=std::sin(angle);
    const float flex=level*std::sin(2.f*theta-phase);
    return {522.f+(x*cs-y*sn)*(1.f+.045f*level+.06f*detail)+8.f*flex,
            296.f+(x*sn+y*cs)*(1.f+.05f*level)+18.f*detail+12.f*flex+11.f*bend*std::sin(theta-phase)};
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
