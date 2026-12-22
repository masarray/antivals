#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace antivals {
enum class PitchGesture : std::uint8_t {Unvoiced,Attack,Held,Vibrato,Transition,Uncertain};
// Time-domain contour classifier. Causal, constant memory and constant work.
// Half-cycle evidence is exploratory; periodic motion is never manufactured.
class GestureTracker {
public:
    void reset() noexcept {*this=GestureTracker{};}
    PitchGesture update(double pitch,double dt) noexcept {
        if(!valid_){
            valid_=true;last_=turn_=pitch;age_=flat_=run_=half_=0;return PitchGesture::Attack;
        }
        age_+=dt;run_+=dt;periodicFor_=std::max(0.,periodicFor_-dt);
        centerFor_=std::max(0.,centerFor_-dt);
        const double step=pitch-last_;
        const double velocity=step/dt;
        const int sign=velocity>1.5?1:velocity<-1.5?-1:0;
        flat_=std::abs(velocity)<=2.4?flat_+dt:0;
        if(sign!=0&&sign!=direction_){
            if(direction_!=0){
                const double excursion=std::abs(last_-turn_);
                const bool plausible=run_>=.035&&run_<=.22&&excursion>=.10;
                if(plausible){
                    cycles_=(half_>0&&run_>=half_*.55&&run_<=half_*1.8)?std::min(3u,cycles_+1):1;
                    // Separate note-center evidence from gesture labeling. Similar
                    // durations alone can describe a three-note turn, so a
                    // coherent midpoint across opposite extrema is required.
                    const double midpoint=.5*(last_+turn_);
                    const bool coherent=half_>0&&run_>=half_*.55&&run_<=half_*1.8&&
                        std::abs(midpoint-lastHalfCenter_)<=.35;
                    centerCycles_=coherent?std::min(3u,centerCycles_+1):1u;
                    if(!coherent)centerFor_=0;
                    if(centerCycles_>=2){
                        periodicCenter_=centerFor_>0?.5*(periodicCenter_+midpoint):midpoint;
                        centerFor_=.25;
                    }
                    lastHalfCenter_=midpoint;
                    half_=run_;
                    if(cycles_>=2)periodicFor_=.25;
                }else{cycles_=centerCycles_=0;half_=centerFor_=0;}
                if(std::abs(step)<.35)transition_=false;
            }
            direction_=sign;turn_=last_;run_=dt;
        }
        if(std::abs(step)>=.50||(run_>=.020&&std::abs(pitch-turn_)>=.65&&periodicFor_<=0))
            transition_=true;
        if(std::abs(step)>=.50){periodicFor_=centerFor_=0;cycles_=centerCycles_=0;half_=0;}
        if(flat_>=.025)transition_=false;
        if(flat_>=.030){centerFor_=0;centerCycles_=0;}
        last_=pitch;
        if(transition_)return PitchGesture::Transition;
        if(periodicFor_>0&&flat_<.025)return PitchGesture::Vibrato;
        return age_<.025?PitchGesture::Attack:PitchGesture::Held;
    }
    [[nodiscard]] double flatTime()const noexcept{return flat_;}
    [[nodiscard]] bool periodicCenter(double& center)const noexcept {
        if(centerFor_<=0)return false;
        center=periodicCenter_;return true;
    }
private:
    double last_{},turn_{},age_{},run_{},flat_{},half_{},periodicFor_{};
    double periodicCenter_{},lastHalfCenter_{},centerFor_{};
    int direction_{};unsigned cycles_{},centerCycles_{};bool valid_{},transition_{};
};
}
