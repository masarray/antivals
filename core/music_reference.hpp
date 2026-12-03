#pragma once
#include "musical_context.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace antivals {
// Independent, bounded chroma candidate. Not a calibrated key classifier.
// Corrective authority is the diatonic pitch-class set, not a claimed tonic.
// Relative major/minor have identical masks; do not invent their distinction.
inline constexpr std::uint16_t diatonicMask(unsigned root)noexcept{
    unsigned mask=0;for(unsigned offset:{0u,2u,4u,5u,7u,9u,11u})mask|=1u<<((root+offset)%12);return static_cast<std::uint16_t>(mask);
}
struct MaskEvidence {
    std::uint16_t mask{};
    double coverage{},margin{};
    unsigned classes{};
};
inline MaskEvidence scoreDiatonic(const std::array<double,12>& chroma)noexcept{
    double total=0;for(double x:chroma){if(!std::isfinite(x)||x<0)return {};total+=x;}
    if(total<=1e-12)return {};
    MaskEvidence e;double second=-1;
    for(double x:chroma)if(x/total>=.04)++e.classes;
    for(unsigned root=0;root<12;++root){
        const auto mask=diatonicMask(root);double score=0;
        for(unsigned i=0;i<12;++i)if(mask&(1u<<i))score+=chroma[i]/total;
        if(score>e.coverage){second=e.coverage;e.coverage=score;e.mask=mask;}
        else second=std::max(second,score);
    }
    e.margin=e.coverage-second;
    if(e.classes<6||e.coverage<.88||e.margin<.035)e.mask=0;
    return e;
}
// Dedicated optional source analyzer. Windowed 36-bin Goertzel, stereo power
// (not a cancelling mid sum), integer decimation with precomputed FIR.
// One audio owner, fixed storage, no heap/locks/worker scheduling. Manual/MIDI
// paths do not call push. Qualification required on musical corpus.
class MusicReference {
    static constexpr unsigned bins=36,historyCapacity=16,tapCapacity=128,tapMask=tapCapacity-1,maxWindow=2400;
public:
    bool prepare(double rate)noexcept{
        ready_=rate==44100||rate==48000||rate==96000;
        if(!ready_)return false;
        decimation_=rate==96000?12:6;rate_=rate/decimation_;
        window_=static_cast<unsigned>(std::round(rate_*.30));
        if(window_>maxWindow||window_<2){ready_=false;return false;}
        taps_=rate==96000?127:95;
        const double cutoff=1800./rate;double total=0;
        for(unsigned i=0;i<taps_;++i){
            const double x=double(i)-double(taps_-1)*.5;
            const double sinc=x==0?2*cutoff:std::sin(2*std::numbers::pi*cutoff*x)/(std::numbers::pi*x);
            const double w=.42-.5*std::cos(2*std::numbers::pi*i/(taps_-1))+.08*std::cos(4*std::numbers::pi*i/(taps_-1));
            firCoeff_[i]=sinc*w;total+=firCoeff_[i];
        }
        for(unsigned i=0;i<taps_;++i)firCoeff_[i]/=total;
        for(unsigned i=0;i<window_;++i)hann_[i]=.5-.5*std::cos(2*std::numbers::pi*i/(window_-1));
        setCoefficients(440);tuningPending_=false;tuningSamples_=0;
        reset();return true;
    }
    void reset()noexcept{
        for(auto& x:fir_)x.fill(0);firPos_=phase_=0;
        clearWindow();history_={};sums_={};valid_={};validFrames_=head_=0;
        pending_=0;dwell_=0;latest_={};faulted_=false;tuningPending_=false;tuningSamples_=0;++epoch_;if(!epoch_)++epoch_;
    }
    [[nodiscard]] const MusicObservation& latest()const noexcept{return latest_;}
    [[nodiscard]] std::uint64_t epoch()const noexcept{return epoch_;}
    // Called only on a routed reference sample. Returns true when a new
    // observation (including abstention) is available on the vocal timeline.
    bool push(float l,float r,bool stereo,std::uint64_t endSample,double reference=440.)noexcept{
        if(!ready_||!std::isfinite(reference)||reference<400||reference>480)return false;
        // Tuning is a user-selected concert reference, not automatic detection.
        // On changes invalidate once, then wait for a stable 100ms reference.
        // Never recalculate resonators for every automation point.
        if(!tuningPending_&&std::abs(reference-tuning_)>.25){
            reset();tuningPending_=true;candidateTuning_=reference;tuningSamples_=0;return true;
        }
        if(tuningPending_){
            if(std::abs(reference-candidateTuning_)>.10){candidateTuning_=reference;tuningSamples_=0;return false;}
            if(++tuningSamples_<static_cast<unsigned>(rate_*decimation_*.10))return false;
            setCoefficients(reference);tuningPending_=false;tuningSamples_=0;
        }
        const auto valid=[](float x){return std::isfinite(x)&&std::abs(x)<=1e6f;};
        if(!valid(l)||!valid(r)){if(!faulted_){reset();faulted_=true;return true;}return false;}faulted_=false;
        fir_[0][firPos_]=l;fir_[1][firPos_]=stereo?r:0.f;firPos_=(firPos_+1)&tapMask;
        if(++phase_<decimation_)return false;phase_=0;
        double x[2]{};
        for(unsigned ch=0;ch<(stereo?2u:1u);++ch)for(unsigned i=0;i<taps_;++i)x[ch]+=firCoeff_[i]*fir_[ch][(firPos_-1-i)&tapMask];
        const double w=hann_[position_];
        for(unsigned ch=0;ch<(stereo?2u:1u);++ch){
            const double v=x[ch]*w;energy_+=v*v;
            for(unsigned k=0;k<bins;++k){
                const double next=v+coeff_[k]*s1_[ch][k]-s2_[ch][k];
                s2_[ch][k]=s1_[ch][k];s1_[ch][k]=next;
            }
        }
        if(++position_<window_)return false;
        finish(endSample);clearWindow();return true;
    }
private:
    void setCoefficients(double reference)noexcept{
        tuning_=reference;
        for(unsigned k=0;k<bins;++k)coeff_[k]=2*std::cos(2*std::numbers::pi*midiToHz(48+k,reference)/rate_);
    }
    void clearWindow()noexcept{s1_={};s2_={};position_=0;energy_=0;}
    void finish(std::uint64_t endSample)noexcept{
        std::array<double,bins> power{};double maximum=0,sum=0;
        for(unsigned k=0;k<bins;++k){
            for(unsigned ch=0;ch<2;++ch){
                const double a=s1_[ch][k],b=s2_[ch][k];
                power[k]+=std::max(0.,a*a+b*b-coeff_[k]*a*b);
            }
            sum+=power[k];maximum=std::max(maximum,power[k]);
        }
        std::array<double,12> chroma{};double mass=0;
        // The spectral concentration test rejects broadband noise. This is a
        // conservative heuristic, not a probability of tonal correctness.
        if(energy_/window_>1e-10&&sum/(energy_*window_)>.08&&maximum>0){
            for(unsigned k=0;k<bins;++k){
                if(power[k]<maximum*.015||(k&&power[k]<power[k-1])||(k+1<bins&&power[k]<power[k+1]))continue;
                const double weight=std::sqrt(power[k]);chroma[k%12]+=weight;mass+=weight;
            }
        }
        const bool tonal=mass>0;
        if(tonal)for(double& v:chroma)v/=mass;
        if(valid_[head_])--validFrames_;
        for(unsigned k=0;k<12;++k){sums_[k]=std::max(0.,sums_[k]-history_[head_][k]+chroma[k]);}
        history_[head_]=chroma;valid_[head_]=tonal;if(tonal)++validFrames_;head_=(head_+1)%historyCapacity;
        const auto e=scoreDiatonic(sums_);
        latest_={epoch_,endSample,0,0};
        if(!tonal||validFrames_<6||!e.mask){pending_=0;dwell_=0;return;}
        if(e.mask!=pending_){pending_=e.mask;dwell_=1;}else dwell_=std::min(3u,dwell_+1);
        if(dwell_<3)return;
        // Policy eligibility score only. Never present as a calibrated percent.
        latest_.mask=e.mask;latest_.confidence=.8+.2*std::clamp(e.margin/.2,0.,1.);
    }
    std::array<double,tapCapacity> firCoeff_{};
    std::array<std::array<float,tapCapacity>,2> fir_{};
    std::array<double,maxWindow> hann_{};
    std::array<double,bins> coeff_{};
    std::array<std::array<double,bins>,2> s1_{},s2_{};
    std::array<std::array<double,12>,historyCapacity> history_{};
    std::array<double,12> sums_{};
    std::array<bool,historyCapacity> valid_{};
    double rate_{},energy_{},tuning_{440},candidateTuning_{440};unsigned tuningSamples_{};bool tuningPending_{};
    unsigned decimation_{},window_{},taps_{},firPos_{},phase_{},position_{},head_{},validFrames_{},dwell_{};
    std::uint64_t epoch_{};
    std::uint16_t pending_{};
    bool ready_{},faulted_{};
    MusicObservation latest_{};
};
}
