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
        const float k=1-std::exp(-std::clamp(dt,0.f,.1f)/(target[i]>current[i]?.075f:.220f));
        const float next=std::abs(target[i]-current[i])<.003f?target[i]:current[i]+k*(target[i]-current[i]);
        changed|=next!=current[i];current[i]=next;
    }return changed;
}
struct OrbPoint {float x{},y{};};
inline constexpr int ribbonCount=37,ribbonSegments=160;
inline constexpr unsigned fullResolutionTrailCount=9,coarseRibbonSegments=ribbonSegments/2;
// Maximum geometry submitted to DrawLines: less than the former 25×160 path.
inline constexpr unsigned drawnTrailCount=(ribbonCount+1)/2,fullDrawnTrailCount=(fullResolutionTrailCount+1)/2;
inline constexpr unsigned trailSegmentBudget=fullDrawnTrailCount*ribbonSegments+(drawnTrailCount-fullDrawnTrailCount)*coarseRibbonSegments;
// Four recent filaments get one cached broad halo pass. The front ring
// keeps its three existing light layers; total work stays below old 25x160.
inline constexpr unsigned ribbonHaloBudget=(fullDrawnTrailCount-1)*ribbonSegments;
inline constexpr unsigned ribbonPaintBudget=trailSegmentBudget+ribbonHaloBudget+3*ribbonSegments;
static_assert(ribbonSegments%2==0&&ribbonPaintBudget<=25*ribbonSegments);
inline float orbMean(const OrbLevels& a,bool output)noexcept{
    float sum=0;for(unsigned i=0;i<orbBins;++i)sum+=a[i+(output?orbBins:0)];return sum/orbBins;
}
inline float orbEnvelope(const OrbLevels& a,bool output,float t)noexcept{
    const float base=t*orbBins;const int i=int(std::floor(base));
    const float f=base-i,w=f*f*(3-2*f);const unsigned k=unsigned((i%int(orbBins)+int(orbBins))%int(orbBins)),off=output?orbBins:0;
    return a[off+k]+w*(a[off+(k+1)%orbBins]-a[off+k]);
}
// One circular polar wave; each trail is a time-delayed pose of this
// same shape. Idle has a subtle breathing motion, not a fake audio signal.
struct RibbonPose {
    OrbLevels levels{};
    float phase{},activity{},cents{},wet{};
    bool operator==(const RibbonPose&)const noexcept=default;
};
inline constexpr unsigned trailCount=unsigned(ribbonCount);
inline constexpr float trailStep=1.f/60.f;
inline constexpr float ringX=540.f,ringY=292.f,ringRadius=110.f,ringAspect=1.55f;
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
            phase=std::fmod(phase+trailStep*(.48f+2.12f*level),2.f*std::numbers::pi_v<float>);
            RibbonPose p{levels,phase,level,std::clamp(cents,-100.f,100.f),std::clamp(wet,0.f,1.f)};
            head=(head+1)%trailCount;poses[head]=p;
        }
    }
    bool sameVisible(const RibbonMotion& b)const noexcept{return head==b.head&&poses==b.poses;}
};
struct RingGeometry {
    float phase{},activity{},meanIn{},meanOut{},bend{};
    const OrbLevels& levels;
    explicit RingGeometry(const RibbonPose& p)noexcept:phase(p.phase),activity(p.activity),
        meanIn(orbMean(p.levels,false)),meanOut(orbMean(p.levels,true)),
        bend(std::clamp(p.cents*.01f*p.wet*p.activity,-1.f,1.f)),levels(p.levels){}
    OrbPoint point(int segment)const noexcept{
        const float t=float(segment%ribbonSegments)/ribbonSegments;
        const float theta=2.f*std::numbers::pi_v<float>*t;
        const float l=activity,p=phase;
        const float detail=.6f*(orbEnvelope(levels,false,t)-meanIn)+.4f*(orbEnvelope(levels,true,t)-meanOut);
        // Integer angular modes guarantee periodic closure. A restrained
        // idle wobble becomes broad, fluid lobes with measured energy.
        const float delta=(3.8f+10.f*l)*std::sin(2.f*theta-p)
            +(1.8f+10.1f*l)*std::sin(3.f*theta+2.f*p+.8f)
            +(.6f+5.75f*l)*std::sin(5.f*theta-2.f*p+1.1f)
            +6.f*l*detail+5.f*bend*std::sin(2.f*theta+p);
        const float r=ringRadius+4.f*l+2.2f*(1.f-l)*std::sin(p)+34.f*std::tanh(delta/34.f);
        return {ringX+ringAspect*r*std::cos(theta),ringY+r*std::sin(theta)};
    }
};
// Quiet: sparse, luminous traces close to the ring. Strong vocal: all
// history poses become visible. Continuous weights avoid popping.
inline float ringOpacity(const RibbonPose& pose,unsigned age)noexcept{
    const float l=std::clamp(pose.activity,0.f,1.f);
    if(!age)return .88f+.12f*l;
    // Draw alternating historical poses for open, readable filaments, not
    // a dense opaque band. Idle keeps every second visible filament.
    if(age%2!=0)return 0.f;
    const float fade=1.f-float(age)/float(trailCount);
    const float idle=age%4==0?.48f*fade:0.f;
    // More time-delayed filaments, with softer distant energy rather than
    // stacking an equally bright ring at every age.
    return idle*(1.f-l)+(.085f+.61f*fade)*l;
}
// A small optical inset separates temporal traces even when idle motion is
// restrained. These are visual afterimages, not invented audio energy.
inline float ringTrailScale(const RibbonPose& pose,unsigned age)noexcept{
    return 1.f-float(age)*(.68f+.04f*(1.f-std::clamp(pose.activity,0.f,1.f)))/ringRadius;
}
inline unsigned ringInkClass(unsigned age)noexcept{return age==0?2u:age<fullResolutionTrailCount?1u:0u;}
inline float ringStroke(unsigned age)noexcept{return age==0?3.6f:age<fullResolutionTrailCount?1.9f:1.5f;}
inline float ringHaloStroke(unsigned age)noexcept{return age==0?15.f:4.6f;}
inline float ringHaloOpacity(const RibbonPose& pose,unsigned age)noexcept{
    if(!age)return .27f+.15f*std::clamp(pose.activity,0.f,1.f);
    return age<fullResolutionTrailCount&&age%2==0?ringOpacity(pose,age)*.42f:0.f;
}
// Visual timer policy only; idle 30 Hz, audio-reactive 60 Hz, hidden 10 Hz.
// A little hysteresis prevents toggling if the RMS envelope is near zero.
inline constexpr unsigned idlePaintMs=33,activePaintMs=16,hiddenPaintMs=100;
inline unsigned ribbonPaintInterval(unsigned previous,const OrbLevels& level,const OrbLevels& target,bool voiced,bool visible)noexcept{
    if(!visible)return hiddenPaintMs;
    const float signal=std::max({orbMean(level,false),orbMean(level,true),orbMean(target,false),orbMean(target,true)});
    return voiced||signal>=(previous==activePaintMs?.012f:.025f)?activePaintMs:idlePaintMs;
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
    // Two observed peak pools per 50-ms telemetry packet instead of six
    // columns; a longer calmer history, with real transient energy retained.
    void appendCalm(const OrbLevels& levels)noexcept{
        for(unsigned bin=0;bin<2;++bin){
            float in=0,out=0;
            for(unsigned k=0;k<3;++k){
                in=std::max(in,levels[bin*3+k]);out=std::max(out,levels[orbBins+bin*3+k]);
            }
            push(unsigned(std::lround(std::clamp(in,0.f,1.f)*15)),
                 unsigned(std::lround(std::clamp(out,0.f,1.f)*15)));
        }
    }
    void gapCalm(unsigned packets)noexcept{
        if(packets>=columns/2+1){*this={};return;}
        for(unsigned i=0;i<packets*2;++i)push(0,0);
    }
    void gap(unsigned packets)noexcept{
        if(packets>=columns/orbBins+1){*this={};return;}
        for(unsigned i=0;i<packets*orbBins;++i)push(0,0);
    }
    unsigned at(unsigned row,unsigned column)const noexcept{return rows[row][(head+column)%columns];}
    // Small spatial interpolation suppresses quantization edges without inventing a signal.
    float smoothAt(unsigned row,unsigned column)const noexcept{
        const float center=float(at(row,column));
        if(center==0.f)return 0.f;
        return (.7f*center+.15f*at(row,column?column-1:column)+.15f*at(row,std::min(column+1,columns-1)))/15.f;
    }
};
}
