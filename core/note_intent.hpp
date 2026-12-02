#pragma once
#include "musical_context.hpp"
#include "pitch_types.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace antivals {
// Experimental conservative fusion. Periodicity is not calibrated probability.
// Do not tune against the held-out corpus or call this a selected detector.
inline PitchEstimate agreedPitch(const Candidates& c) noexcept {
    const auto valid=[](const PitchEstimate& e){return e.voiced&&std::isfinite(e.hz)&&e.hz>=69.7&&e.hz<=1003&&std::isfinite(e.periodicity)&&e.periodicity>=.8&&e.periodicity<=1;};
    if(!valid(c.yin)||!valid(c.nsdf))return {};
    if(std::abs(1200*std::log2(c.yin.hz/c.nsdf.hz))>35)return {};
    return {std::sqrt(c.yin.hz*c.nsdf.hz),std::min(c.yin.periodicity,c.nsdf.periodicity),true};
}
enum class ExpressionMode {Natural,Hard}; // lab mode, not frozen host ABI
struct CorrectionIntent {
    double pitch{},center{},modulationCents{},correctionCents{},ratio{1};
    TargetDecision target{};
    bool voiced{};
};
// Audio-owned frame-rate model. No synthesis or sample interpolation here.
// Natural uses estimated center, Hard uses instantaneous pitch.
class NoteIntent {
public:
    bool prepare(double sampleRate) noexcept {
        rate_=std::isfinite(sampleRate)&&sampleRate>=8000&&sampleRate<=192000?sampleRate:0;
        reset();return rate_>0;
    }
    void reset() noexcept {last_=0;seen_=false;active_=false;center_=pendingPitch_=command_=age_=pendingAge_=0;pending_=false;}
    CorrectionIntent update(PitchEstimate pitch,std::uint64_t endSample,const Config& cfg,
                            const MidiTargets& midi,const MusicObservation& guide={},
                            std::uint64_t epoch=0,std::uint64_t ttl=0,
                            ExpressionMode mode=ExpressionMode::Natural) noexcept {
        if(rate_==0||(seen_&&endSample<=last_))return {};
        const double dt=seen_?double(endSample-last_)/rate_:.005;
        last_=endSample;seen_=true;
        if(dt>.05){active_=pending_=false;age_=command_=0;}
        const double m=hzToMidi(pitch.hz,cfg.get(ParameterId::Reference));
        const bool valid=pitch.voiced&&std::isfinite(m)&&m>=0&&m<=127&&std::isfinite(pitch.periodicity)&&pitch.periodicity>=.8&&pitch.periodicity<=1;
        if(!valid){active_=pending_=false;age_=command_=0;return {};}
        if(!active_){center_=m;active_=true;age_=0;pending_=false;}
        else {
            age_+=dt;
            if(std::abs(m-center_)>.8){
                if(!pending_||std::abs(m-pendingPitch_)>.45){pending_=true;pendingPitch_=m;pendingAge_=dt;}
                else pendingAge_+=dt;
                const double dwell[]={0,.010,.025,.050};
                if(pendingAge_>=dwell[static_cast<unsigned>(cfg.get(ParameterId::Stabilizer))]){
                    center_=m;age_=0;pending_=false;
                }
            } else {
                pending_=false;center_+=(m-center_)*(-std::expm1(-dt/.120));
            }
        }
        const auto target=chooseTarget(cfg,mode==ExpressionMode::Hard?m:center_,midi,guide,epoch,endSample,ttl);
        if(!target.target.valid){command_=0;return {m,center_,100*(m-center_),0,1,target,true};}
        const double sustain=mode==ExpressionMode::Natural?cfg.get(ParameterId::Sustain)/100:0;
        const double relax=1-sustain*std::clamp((age_-.10)/.25,0.0,1.0);
        const double desired=std::clamp(100*(target.target.note-(mode==ExpressionMode::Hard?m:center_))*
              cfg.get(ParameterId::Amount)/100*relax,-400.0,400.0);
        const double speed=cfg.get(ParameterId::Speed)/1000;
        command_+=(desired-command_)*(speed==0?1:-std::expm1(-dt/speed));
        return {m,center_,100*(m-center_),command_,std::exp2(command_/1200),target,true};
    }
private:
    double rate_{},center_{},pendingPitch_{},command_{},age_{},pendingAge_{};
    std::uint64_t last_{};bool seen_{},active_{},pending_{};
};
}
