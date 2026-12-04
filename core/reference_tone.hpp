#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>
namespace antivals {
// Explicit, bounded reference-note preview. Audio-thread owned; never part of
// the pitch detector or persisted automation. A short quiet tone with ramps.
class ReferenceTone {
public:
    void prepare(double rate)noexcept{rate_=rate;cancel();}
    void cancel()noexcept{remaining_=total_=ramp_=0;phase_=increment_=0;}
    bool start(unsigned note,double reference)noexcept{
        if(remaining_||!std::isfinite(rate_)||rate_<8000||rate_>192000||note>127||!std::isfinite(reference)||reference<400||reference>480)return false;
        const double hz=reference*std::exp2((double(note)-69)/12);
        if(hz>=rate_*.25)return false;
        total_=remaining_=static_cast<unsigned>(rate_*.20);ramp_=std::max(1u,static_cast<unsigned>(rate_*.012));
        // Ignore retriggers until the 200ms preview ends; no mid-tone discontinuity.
        increment_=2*std::numbers::pi*hz/rate_;return true;
    }
    float push()noexcept{
        if(!remaining_)return 0;
        const auto elapsed=total_-remaining_;
        const double gain=std::min({1.,double(elapsed)/ramp_,double(remaining_-1)/ramp_});
        const double envelope=gain*gain*(3-2*gain);
        const float x=float(.025*envelope*std::sin(phase_));
        phase_+=increment_;if(phase_>=2*std::numbers::pi)phase_-=2*std::numbers::pi;--remaining_;return x;
    }
private:
    double rate_{},phase_{},increment_{};
    unsigned remaining_{},total_{},ramp_{};
};
}
