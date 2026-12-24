#pragma once
#include "pitch_types.hpp"
#include <cstdint>
namespace antivals {
// Frame-rate causal inference. No allocation, lookahead, generated F0 or
// persistent subharmonic lock: agreeing primary detectors eventually win.
class TemporalPitch {
public:
    void reset() noexcept { *this=TemporalPitch{}; }
    PitchEstimate update(const Candidates& primary,const PitchHypotheses& hypotheses,
                         bool fault=false) noexcept {
        if(fault){reset();return {};}
        const auto agreed=agreedPitch(primary);
        if(agreed.voiced){
            conflictFrames_=0;
            if(locked_){
                const double delta=cents(agreed.hz,last_.hz);
                const double octave=std::round(delta/1200);
                if(octave!=0&&std::abs(delta-1200*octave)<170){
                    // A real octave landing must be admitted, but a single
                    // octave spike must never be rendered as a new F0.
                    if(!pending_.voiced||std::abs(cents(agreed.hz,pending_.hz))>65){
                        pending_=agreed;pendingFrames_=1;
                    }else {pending_=agreed;++pendingFrames_;}
                    if(pendingFrames_<4){
                        // A harmonic consensus transient is not an acoustic
                        // gap when the same observation still measures the
                        // established fundamental. Retain only nearby joint
                        // periodic evidence; never extrapolate into silence.
                        // Preserve the competing octave dwell so real octave
                        // landings still win on the fourth observation.
                        const auto continuation=measuredContinuation(hypotheses);
                        return continuation.voiced?accept(continuation,false):miss(false);
                    }
                }
            }
            return accept(agreed);
        }
        pending_={};pendingFrames_=0;
        if(!locked_)return miss();
        // Never sustain an alternative indefinitely without primary consensus.
        if(++conflictFrames_>8){reset();return {};}
        // A disagreement is recoverable only from measured joint support
        // near the causal trajectory. Never extrapolate pitch into silence.
        const auto best=measuredContinuation(hypotheses);
        return best.voiced?accept(best):miss();
    }
private:
    PitchEstimate measuredContinuation(const PitchHypotheses& hypotheses)const noexcept{
        PitchEstimate best{};double bestScore=-1;
        const double predicted=last_.hz*std::exp2(std::clamp(slope_,-35.,35.)/1200);
        for(std::size_t i=0;i<std::min(hypotheses.count,hypotheses.values.size());++i){
            const auto p=hypotheses.values[i];
            if(!p.voiced||!std::isfinite(p.hz)||p.hz<69.7||p.hz>1003||
               !std::isfinite(p.periodicity)||p.periodicity<.82||p.periodicity>1)continue;
            const double distance=std::abs(cents(p.hz,predicted));
            const bool strong=p.periodicity>=.88;
            if(distance>(strong?60:45)||std::abs(cents(p.hz,last_.hz))>(strong?95:70))continue;
            const double score=p.periodicity-.0025*distance;
            if(score>bestScore){best=p;bestScore=score;}
        }
        return best;
    }
    static double cents(double a,double b) noexcept {return 1200*std::log2(a/b);}
    PitchEstimate accept(PitchEstimate p,bool clearPending=true) noexcept {
        slope_=locked_&&misses_==0?std::clamp(cents(p.hz,last_.hz),-70.,70.):0;
        last_=p;locked_=true;misses_=0;
        if(clearPending){pendingFrames_=0;pending_={};}
        return p;
    }
    PitchEstimate miss(bool clearPending=true) noexcept {
        if(clearPending){pending_={};pendingFrames_=0;}
        // Eight 5ms observations bound musical memory. All missed frames
        // themselves are unvoiced; no fake wet data.
        if(++misses_>=8)reset();
        return {};
    }
    PitchEstimate last_{},pending_{};double slope_{};
    unsigned misses_{},pendingFrames_{},conflictFrames_{};bool locked_{};
};
}
