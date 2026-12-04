#pragma once
#include "pitch_types.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

namespace antivals {
struct PitchObservation {
    Candidates candidates{};
    std::uint64_t endSample{}; // one past last consumed host sample
    std::uint32_t evidenceSamples{}; // causal history length, not audio latency
    bool inputFault{};
    PitchHypotheses hypotheses{};
};

// One audio owner, no allocation. Causal integer decimator and rolling pair sums.
// Two candidate curves share the same difference/norm sums. No renderer here.
class StreamingPitch {
public:
    bool prepare(double hostRate, double low=70, double high=1000) noexcept {
        ready_=false;
        if (!std::isfinite(hostRate)||!std::isfinite(low)||!std::isfinite(high)||
            (hostRate!=44100 && hostRate!=48000 && hostRate!=96000) ||
            low<70 || high>1000 || low>=high) return false;
        decimation_=hostRate==96000?8:4;
        rate_=hostRate/decimation_; low_=low; high_=high;
        // Guard lags on both sides for local extremum and sub-sample interpolation.
        first_=std::max(2,static_cast<int>(std::floor(rate_/high))-1);
        last_=static_cast<int>(std::ceil(rate_/low))+2;
        window_=2*last_;
        hop_=static_cast<int>(std::round(rate_*0.005));
        taps_=decimation_==8?127:95;
        const double cutoff=3500.0/hostRate;
        double sum=0;
        for(int i=0;i<taps_;++i) {
            const double x=i-(taps_-1)*0.5;
            const double sinc=x==0?2*cutoff:std::sin(2*std::numbers::pi*cutoff*x)/(std::numbers::pi*x);
            const double w=0.42-0.5*std::cos(2*std::numbers::pi*i/(taps_-1))+0.08*std::cos(4*std::numbers::pi*i/(taps_-1));
            coeff_[i]=sinc*w;sum+=coeff_[i];
        }
        for(int i=0;i<taps_;++i) coeff_[i]/=sum;
        dcPole_=std::exp(-2*std::numbers::pi*20.0/rate_);
        ready_=last_<lagCapacity && window_+last_<historyCapacity;
        reset();return ready_;
    }
    void reset() noexcept {
        fir_.fill(0);history_.fill(0);diff_.fill(0);norm_.fill(0);
        yin_.fill(1);nsdf_.fill(0);
        inputCount_=analysisCount_=lastFault_=0; firPos_=phase_=0;
        dcInput_=dcOutput_=0; rebaseLag_=1; observation_={};
    }
    [[nodiscard]] bool ready() const noexcept { return ready_; }
    [[nodiscard]] const PitchObservation& latest() const noexcept { return observation_; }
    [[nodiscard]] double analysisRate() const noexcept {return ready_?rate_:0;}
    [[nodiscard]] std::uint32_t evidenceSamples() const noexcept {
        return ready_?static_cast<std::uint32_t>((window_+last_)*decimation_+taps_-1):0;
    }
    // Returns true on a new observation. Input-only analysis; no audio mutation.
    bool push(float sample) noexcept {
        if(!ready_) return false;
        ++inputCount_;
        if(!std::isfinite(sample)||std::abs(sample)>1.0e6f) {sample=0;lastFault_=inputCount_;}
        fir_[firPos_]=sample;firPos_=(firPos_+1)&(firCapacity-1);
        if(++phase_!=decimation_) return false;
        phase_=0;
        double v=0;
        for(int i=0;i<taps_;++i) v+=coeff_[i]*fir_[(firPos_-1-i)&(firCapacity-1)];
        double x=v-dcInput_+dcPole_*dcOutput_;dcInput_=v;dcOutput_=x;
        // Suppress only numerically negligible analysis tails (not audio).
        if(std::abs(x)<1e-24) x=dcOutput_=0;
        const auto t=analysisCount_++;
        const auto pos=static_cast<unsigned>(t)&historyMask;
        history_[pos]=x;
        const double old=at(t-window_);
        for(int lag=1;lag<=last_;++lag) {
            const double b=at(t-lag),ob=at(t-window_-lag);
            const double a=x-b,c=old-ob;
            diff_[lag]+=a*a-c*c;
            norm_[lag]+=x*x+b*b-old*old-ob*ob;
        }
        // Periodically recompute one lag, distributed, to limit cancellation drift.
        if((t&3u)==0) {
            double d=0,n=0;const auto lag=rebaseLag_;
            for(int j=0;j<window_;++j){const double a=at(t-j),b=at(t-j-lag),e=a-b;d+=e*e;n+=a*a+b*b;}
            diff_[lag]=d;norm_[lag]=n;
            if(++rebaseLag_>last_)rebaseLag_=1;
        }
        if(analysisCount_%static_cast<unsigned>(hop_)!=0) return false;
        if(inputCount_<evidenceSamples()) return false;
        const bool fault=lastFault_!=0 && inputCount_-lastFault_<evidenceSamples();
        observation_={};
        observation_.endSample=inputCount_;observation_.evidenceSamples=evidenceSamples();observation_.inputFault=fault;
        if(!fault)observation_.candidates=estimate(observation_.hypotheses);
        return true;
    }
    // Block partition independent; sink is caller-owned and must be RT-safe.
    template<class Sink> void process(std::span<const float> samples,Sink&& sink) noexcept {
        for(float x:samples)if(push(x))sink(observation_);
    }
private:
    static constexpr int lagCapacity=192,historyCapacity=1024,firCapacity=128;
    static constexpr unsigned historyMask=historyCapacity-1;
    double at(std::uint64_t i)const noexcept {return history_[static_cast<unsigned>(i)&historyMask];}
    PitchEstimate refine(const std::array<double,lagCapacity>& curve,int i,bool minimum)const noexcept {
        if(!i)return {};
        const double a=curve[i-1],b=curve[i],c=curve[i+1],den=a-2*b+c;
        const double scale=std::max({std::abs(a),std::abs(b),std::abs(c),1e-30});
        const double offset=std::abs(den)>scale*1e-12?std::clamp(.5*(a-c)/den,-.5,.5):0;
        const double hz=rate_/(i+offset);
        // 5-cent boundary tolerance prevents rejecting exact range endpoints due to interpolation.
        if(hz<low_*0.997116 || hz>high_*1.002893)return {};
        return {hz,std::clamp(minimum?1-yin_[i]:b,0.0,1.0),true};
    }
    Candidates estimate(PitchHypotheses& hypotheses) noexcept {
        double running=0;
        // A silence floor is for pitch validity only; no audio gating.
        if(norm_[1]<1e-18)return {};
        for(int i=1;i<=last_;++i){
            const double d=std::max(0.0,diff_[i]);running+=d;
            yin_[i]=running>1e-24?d*i/running:1;
            nsdf_[i]=norm_[i]>1e-18?std::clamp(1-d/norm_[i],-1.0,1.0):0;
        }
        int yi=0,ni=0;double best=0;
        for(int i=first_;i<last_;++i){
            if(!yi&&yin_[i]<=.15&&yin_[i]<=yin_[i-1]&&yin_[i]<yin_[i+1]){
                if(refine(diff_,i,true).voiced)yi=i;
            }
            if(nsdf_[i]>=nsdf_[i-1]&&nsdf_[i]>nsdf_[i+1]){
                auto p=refine(nsdf_,i,false);
                if(p.voiced){
                    best=std::max(best,nsdf_[i]);
                    // Joint support from the same rolling lag evidence;
                    // neither score is an independent probability.
                    p.periodicity=std::min(p.periodicity,std::clamp(1-yin_[i],0.0,1.0));
                    if(p.periodicity>=.8)hypotheses.add(p);
                }
            }
        }
        for(int i=first_;i<last_;++i)if(nsdf_[i]>=std::max(.8,.9*best)&&nsdf_[i]>=nsdf_[i-1]&&nsdf_[i]>nsdf_[i+1]&&refine(nsdf_,i,false).voiced){ni=i;break;}
        return {refine(diff_,yi,true),refine(nsdf_,ni,false)};
    }
    std::array<double,firCapacity> fir_{},coeff_{};
    std::array<double,historyCapacity> history_{};
    std::array<double,lagCapacity> diff_{},norm_{},yin_{},nsdf_{};
    double rate_{},low_{},high_{},dcPole_{},dcInput_{},dcOutput_{};
    std::uint64_t inputCount_{},analysisCount_{},lastFault_{};
    int firPos_{},phase_{},decimation_{},first_{},last_{},window_{},hop_{},taps_{},rebaseLag_{};
    bool ready_{};PitchObservation observation_{};
};
} // namespace antivals
