#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
namespace antivals {
// Experimental two-grain pitch-synchronous renderer. Predicted phase epochs,
// not GCI detection. Fixed 32 ms delay is a lab comparator, NOT Live mode.
// One audio owner. No allocation, locking, worker, or unbounded search.
class RealtimeRenderer {
public:
    bool prepare(double rate,double delayMs=32,bool causalHistory=false) noexcept {
        ready_=(rate==44100||rate==48000||rate==96000)&&std::isfinite(delayMs)&&delayMs>=5&&delayMs<=32;
        rate_=ready_?rate:0;delay_=ready_?static_cast<unsigned>(std::ceil(delayMs*.001*rate)):0;
        causalHistory_=causalHistory;reset();return ready_;
    }
    void reset() noexcept {
        samples_.fill(0);control_.fill(0);clock_=0;epochCount_=0;phase_=0;generation_=0;
        lastVoiced_=false;active_=false;mix_=0;actualRatio_=1;left_={};right_={};faults_=0;bridgeCount_=0;historicalGrains_=0;bridgeRemaining_=0;bridgeStart_=lastOutput_=0;hadWet_=false;
    }
    [[nodiscard]] unsigned latency()const noexcept{return delay_;}
    [[nodiscard]] double mix()const noexcept{return mix_;}
    [[nodiscard]] double ratio()const noexcept{return actualRatio_;}
    [[nodiscard]] std::uint64_t faults()const noexcept{return faults_;}
    [[nodiscard]] std::uint64_t bridgedSeams()const noexcept{return bridgeCount_;}
    [[nodiscard]] std::uint64_t historicalGrains()const noexcept{return historicalGrains_;}
    float push(float input,double hz,double ratio,bool voiced,bool forceDry=false) noexcept {
        if(!std::isfinite(input)||std::abs(input)>1e6f){input=0;++faults_;voiced=false;}
        if(!ready_)return input;
        const auto t=clock_++;
        samples_[t&mask]=input;
        voiced=voiced&&std::isfinite(hz)&&hz>=70&&hz<=1000&&std::isfinite(ratio);
        ratio=voiced?std::clamp(ratio,.8,1.25):1;
        // Keep epoch clock advancing at unity; disabled correction is a distinct control state.
        if(voiced){
            const double period=rate_/hz;
            if(!lastVoiced_){++generation_;phase_=0;addEpoch(double(t),period,ratio);}
            else {
                phase_+=1/period;
                if(phase_>=1){phase_-=1;addEpoch(double(t)-phase_*period,period,ratio);}
            }
        }
        lastVoiced_=voiced;
        control_[t&mask]=voiced&&std::abs(ratio-1)>1e-5&&!forceDry?generation_:0;
        if(t<delay_)return 0; // declared fixed delay startup
        const auto n=t-delay_;
        const float dry=samples_[n&mask];
        const auto desired=forceDry?0:control_[n&mask];
        if(bridgeRemaining_)return bridge(dry);
        // No wet data across a newly voiced generation. At seams use a 3ms ramp.
        if(active_&&desired&&desired!=left_.generation)return fallback(dry);
        // Prime enough source history before any two-grain interpolation.
        if(!active_&&desired&&n>=static_cast<std::uint64_t>(std::ceil(rate_/70))){
            active_=makeGrain(double(n),desired,left_,double(n))&&makeGrain(left_.center+left_.period/left_.ratio,desired,right_,double(n));
        }
        if(active_&&double(n)>=right_.center){
            left_=right_;
            Grain next{};
            if(makeGrain(left_.center+left_.period/left_.ratio,left_.generation,next,double(n)))right_=next;
            else active_=false;
        }
        const bool wetAvailable=active_&&right_.center>double(n)&&left_.center<=double(n);
        const double target=wetAvailable&&desired==left_.generation?1:0;
        const double step=1/(.003*rate_);
        mix_+=std::clamp(target-mix_,-step,step);
        if(!wetAvailable)return fallback(dry);
        if(mix_<=0){active_=false;actualRatio_=1;hadWet_=false;lastOutput_=dry;return dry;}
        const double u=(double(n)-left_.center)/(right_.center-left_.center);
        const double w=.5-.5*std::cos(std::numbers::pi*u);
        double a=0,b=0;
        if(!read(left_.source+double(n)-left_.center,t,a)||!read(right_.source+double(n)-right_.center,t,b)){
            ++faults_;return fallback(dry);
        }
        actualRatio_=left_.ratio;
        hadWet_=true;
        lastOutput_=static_cast<float>(double(dry)+mix_*(a+(b-a)*w-double(dry)));
        return lastOutput_;
    }
private:
    // Only when a wet grain is suddenly lost, bridge last emitted sample to
    // aligned dry. Convex interpolation cannot create a new amplitude overshoot.
    // Do not retrigger on ordinary dry; new wet waits until bridge is finished.
    float fallback(float dry)noexcept{
        active_=false;mix_=0;actualRatio_=1;
        if(hadWet_){
            bridgeStart_=lastOutput_;bridgeLength_=std::max(2u,static_cast<unsigned>(std::ceil(.0015*rate_)));
            bridgeRemaining_=bridgeLength_;++bridgeCount_;hadWet_=false;
            return bridge(dry);
        }
        return lastOutput_=dry;
    }
    float bridge(float dry)noexcept{
        const double u=double(bridgeRemaining_-1)/double(bridgeLength_-1);
        const double w=u*u*(3-2*u);
        --bridgeRemaining_;
        return lastOutput_=static_cast<float>(w*bridgeStart_+(1-w)*dry);
    }
    struct Epoch {double source{},period{},ratio{1};std::uint64_t generation{};};
    struct Grain {double center{},source{},period{},ratio{1};std::uint64_t generation{};};
    static constexpr unsigned capacity=8192,mask=capacity-1,epochCapacity=128;
    void addEpoch(double pos,double period,double ratio)noexcept{
        epochs_[epochCount_&(epochCapacity-1)]={pos,period,ratio,generation_};++epochCount_;
    }
    bool makeGrain(double center,std::uint64_t generation,Grain& g,double outputStart) noexcept{
        double best=1e30;const Epoch* chosen=nullptr;
        const auto count=std::min<std::uint64_t>(epochCount_,epochCapacity);
        for(std::uint64_t i=0;i<count;++i){
            const auto& e=epochs_[(epochCount_-1-i)&(epochCapacity-1)];
            if(e.generation!=generation)continue;
            // A grain read must never require future PCM. At short delay use
            // a retained same-generation epoch rather than a future mark.
            if(causalHistory_&&(e.source>center+double(delay_)-2||e.source+outputStart-center<0))continue;
            const double d=std::abs(e.source-center);
            if(d<best){best=d;chosen=&e;}
            else if(chosen&&e.source<center)break;
        }
        if(!chosen||best>chosen->period*(causalHistory_?2.25:.8))return false;
        if(causalHistory_&&best>chosen->period*.8)++historicalGrains_;
        g={center,chosen->source,chosen->period,chosen->ratio,generation};return true;
    }
    bool read(double pos,std::uint64_t now,double& value)const noexcept{
        if(pos<0||pos>=double(now)||double(now)-pos>=capacity-1)return false;
        const auto i=static_cast<std::uint64_t>(pos);const double a=samples_[i&mask],b=samples_[(i+1)&mask];
        value=a+(b-a)*(pos-double(i));return true;
    }
    std::array<float,capacity> samples_{};
    std::array<std::uint64_t,capacity> control_{};
    std::array<Epoch,epochCapacity> epochs_{};
    Grain left_{},right_{};double rate_{},phase_{},mix_{},actualRatio_{1};
    std::uint64_t clock_{},epochCount_{},generation_{},faults_{};
    unsigned delay_{},bridgeLength_{},bridgeRemaining_{};bool ready_{},causalHistory_{},lastVoiced_{},active_{},hadWet_{};
    float bridgeStart_{},lastOutput_{};std::uint64_t bridgeCount_{},historicalGrains_{};
};
}
