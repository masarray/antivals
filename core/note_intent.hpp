#pragma once
#include "musical_context.hpp"
#include "pitch_types.hpp"
#include "pitch_gesture.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace antivals {
enum class ExpressionMode {Natural,Hard}; // lab mode, not frozen host ABI
struct CorrectionIntent {
    double pitch{},center{},modulationCents{},correctionCents{},ratio{1};
    TargetDecision target{};
    bool voiced{};
    double effectiveSpeedMs{};
    PitchGesture gesture{PitchGesture::Unvoiced};
};
// Audio-owned frame-rate model. No synthesis or sample interpolation here.
// Natural uses estimated center, Hard uses instantaneous pitch.
class NoteIntent {
public:
    bool prepare(double sampleRate) noexcept {
        rate_=std::isfinite(sampleRate)&&sampleRate>=8000&&sampleRate<=192000?sampleRate:0;
        reset();return rate_>0;
    }
    void reset() noexcept {last_=0;seen_=false;active_=false;center_=pendingPitch_=command_=age_=pendingAge_=0;pending_=false;priorPitch_=0;priorValid_=false;clearIdentity();gap_=0;reference_=0;gesture_.reset();gestureAge_=0;}
    CorrectionIntent update(PitchEstimate pitch,std::uint64_t endSample,const Config& cfg,
                            const MidiTargets& midi,const MusicObservation& guide={},
                            std::uint64_t epoch=0,std::uint64_t ttl=0,
                            ExpressionMode mode=ExpressionMode::Natural) noexcept {
        if(rate_==0||(seen_&&endSample<=last_))return {};
        const double dt=seen_?double(endSample-last_)/rate_:.005;
        last_=endSample;seen_=true;
        const double reference=cfg.get(ParameterId::Reference);
        if(dt>.05||(reference_!=0&&reference_!=reference)){
            active_=pending_=false;age_=command_=gap_=0;priorValid_=false;clearIdentity();gesture_.reset();gestureAge_=0;
        }
        reference_=reference;
        const bool persistent=mode==ExpressionMode::Natural&&cfg.get(ParameterId::Stabilizer)>0;
        if(!persistent)clearIdentity();
        const double m=hzToMidi(pitch.hz,reference);
        const bool valid=pitch.voiced&&std::isfinite(m)&&m>=0&&m<=127&&std::isfinite(pitch.periodicity)&&pitch.periodicity>=.8&&pitch.periodicity<=1;
        if(!valid){
            priorValid_=false;pending_=false;challenger_=vibratoCandidate_=-1;challengeAge_=vibratoAge_=0;
            gap_+=dt;gesture_.reset();gestureAge_=0;
            // Keep only musical memory for a brief ambiguous observation.
            // Returning unvoiced immediately never invents pitch or wet audio.
            if(!persistent||gap_>.045000001){active_=false;age_=command_=0;clearIdentity();}
            CorrectionIntent dry{};dry.gesture=active_?PitchGesture::Uncertain:PitchGesture::Unvoiced;return dry;
        }
        // A short consonant or ambiguous frame cannot create wet audio,
        // but it need not erase the singer's last note. A newly measured
        // landing farther than 80 cents is a real new candidate, not a
        // reason to drag it toward the prior phrase.
        if(persistent&&gap_>.015000001&&active_&&(heldNote_<0||std::abs(m-heldNote_)>.80)){
            active_=false;age_=command_=0;clearIdentity();
        }
        gap_=0;
        const auto gesture=gesture_.update(m,dt);
        gestureAge_=gesture==PitchGesture::Transition?gestureAge_+dt:0;
        const double previous=priorPitch_;const bool havePrevious=priorValid_;priorPitch_=m;priorValid_=true;
        if(!active_){center_=m;active_=true;age_=0;pending_=false;}
        else {
            age_+=dt;
            if(persistent){
                // A continuous center is not a note identity. Do not reset
                // it at each extremum of a wide vibrato.
                center_+=(m-center_)*(-std::expm1(-dt/.120));
                pending_=false;
            } else if(std::abs(m-center_)>.8){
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
        // A negative displayed Speed is an opt-in bounded predictive hard
        // correction, not a negative time constant or a claim of negative latency.
        const double lead=mode==ExpressionMode::Hard&&cfg.get(ParameterId::Speed)==0?cfg.get(ParameterId::HardLead):0;
        const double prediction=lead>0&&havePrevious&&dt>0&&dt<=.02&&std::abs(m-previous)<.35?
            std::clamp((m-previous)*lead*.001/dt,-.20,.20):0;
        const bool stabilizedHard=lead>0&&cfg.get(ParameterId::Stabilizer)>0;
        auto target=chooseTarget(cfg,mode==ExpressionMode::Hard&&!stabilizedHard?m+prediction:center_,midi,guide,epoch,endSample,ttl);
        // Music authority and a measured vocal phrase are independent.
        // A transiently withdrawn borrowed note is not evidence that a
        // singer changed note. Release the correction (no stale wet
        // authority), but keep phrase identity for bounded reacquisition.
        const bool sameMusicPhrase=persistent&&
            static_cast<SourceMode>(static_cast<int>(cfg.get(ParameterId::Source)))==SourceMode::FollowMusic&&
            cfg.get(ParameterId::Bypass)==0&&cfg.get(ParameterId::Amount)>0&&
            heldSource_==EffectiveSource::Music&&heldNote_>=0&&heldEpoch_==epoch&&epoch!=0&&
            std::abs(m-heldNote_)<=.65&&std::abs(center_-heldNote_)<=.55;
        // A contraction removes borrowed tones; a different scale that
        // adds new tones, a different epoch, or actual new sung tone takes
        // the normal immediate context path.
        const bool guideWithdrawn=sameMusicPhrase&&(!target.target.valid||
            (target.source==EffectiveSource::Music&&!(guide.mask&(1u<<(heldNote_%12)))&&
             (guide.mask&heldMask_)==guide.mask));
        if(guideWithdrawn){
            guideGap_+=dt;
            if(guideGap_<=.180000001){
                challenger_=vibratoCandidate_=-1;challengeAge_=vibratoAge_=0;
                const double speed=std::max(.060,cfg.get(ParameterId::Speed)/1000.);
                command_+=-command_*(-std::expm1(-dt/speed));
                return {m,center_,100*(m-center_),command_,std::exp2(command_/1200),{},true,speed*1000,gesture};
            }
        }else guideGap_=0;
        bool protectTransition=false,identityChanged=false,landingCandidate=false;
        double periodicCenter=0;
        // Two coherent opposing half cycles are measured evidence for a
        // new sung center, not merely the previous gesture label.
        const bool measuredCenter=persistent&&gesture==PitchGesture::Vibrato&&
            gesture_.periodicCenter(periodicCenter)&&std::abs(periodicCenter-center_)<=.65;
        if(persistent&&target.target.valid){
            const auto raw=chooseTarget(cfg,m,midi,guide,epoch,endSample,ttl);
            const bool exact=target.source==EffectiveSource::Midi&&cfg.get(ParameterId::ExactMidi)!=0;
            const auto mask=target.source==EffectiveSource::Music?guide.mask:
                target.source==EffectiveSource::Midi?midi.mask():static_cast<std::uint16_t>(cfg.get(ParameterId::ManualMask));
            const auto contextEpoch=target.source==EffectiveSource::Music?epoch:0;
            // A chord may add/remove unrelated passing tones without
            // invalidating the current melody note. Preserve its gesture
            // through same-source mask updates only while still admissible.
            const bool keepMusicIdentity=target.source==EffectiveSource::Music&&heldSource_==EffectiveSource::Music&&
                heldNote_>=0&&heldEpoch_==contextEpoch&&(mask&(1u<<(heldNote_%12)))!=0;
            // Source/epoch/mode changes, or removal of the held note, reset.
            if(exact){clearIdentity();target=raw;}
            else if(heldNote_<0||heldSource_!=target.source||(!keepMusicIdentity&&heldMask_!=mask)||heldEpoch_!=contextEpoch||
                    heldMode_!=cfg.get(ParameterId::Source)){
                clearIdentity();identityChanged=true;heldNote_=target.target.note;heldSource_=target.source;
                heldMask_=mask;heldEpoch_=contextEpoch;heldMode_=cfg.get(ParameterId::Source);
            } else if(raw.target.valid&&raw.target.note!=heldNote_&&
                      std::abs(m-heldNote_)-std::abs(m-raw.target.note)>.30){
                // Candidate must win beyond the midpoint by 15 cents.
                // Flat landings can commit earlier than drifting excursions.
                if(challenger_!=raw.target.note){
                    challenger_=raw.target.note;challengeAge_=dt;challengeMin_=challengeMax_=m;
                }else{
                    challengeAge_+=dt;challengeMin_=std::min(challengeMin_,m);
                    challengeMax_=std::max(challengeMax_,m);
                }
                const unsigned level=static_cast<unsigned>(cfg.get(ParameterId::Stabilizer));
                const double stableDwell[]={0,.050,.070,.090};
                const double movingDwell[]={0,.110,.135,.160};
                const double leapDwell[]={0,.020,.030,.045};
                const bool leap=std::abs(challenger_-heldNote_)>=3&&std::abs(m-challenger_)<.35;
                const bool settled=gesture!=PitchGesture::Vibrato&&challengeMax_-challengeMin_<=.12&&challengeAge_>=stableDwell[level];
                const bool sustained=gesture!=PitchGesture::Vibrato&&gesture!=PitchGesture::Transition&&
                    challengeAge_>=movingDwell[level]&&
                    std::abs(center_-heldNote_)-std::abs(center_-challenger_)>.30;
                const bool landing=gesture!=PitchGesture::Vibrato&&gesture_.flatTime()>=.025&&
                    challengeAge_>=.025&&std::abs(m-challenger_)<.35;
                // A stationary new tone is stronger evidence than a slowly
                // lagging EMA. Do not pull it back toward the obsolete note
                // while the identity dwell is still completing. Unlike an
                // instantaneous nearest-note switch this requires measured
                // low-velocity agreement and excludes periodic gestures.
                landingCandidate=gesture==PitchGesture::Held&&gesture_.flatTime()>=.010&&
                    challengeAge_>=.015&&challengeMax_-challengeMin_<=.18&&
                    std::abs(m-challenger_)<.25;
                if((leap&&challengeAge_>=leapDwell[level]&&gesture_.flatTime()>=.015&&challengeMax_-challengeMin_<=.35)||settled||sustained||landing){
                    identityChanged=true;heldNote_=challenger_;challenger_=-1;challengeAge_=0;
                    center_=m;age_=0;
                }
            }else{challenger_=-1;challengeAge_=0;}
            // Vibrato is an ornament around a note center, not a license
            // to lock a prior note forever. A sustained center sufficiently
            // far from the old identity may admit a new vibrato note even
            // without a flat landing. Do not recenter on an extremum.
            if(!exact&&!identityChanged&&gesture==PitchGesture::Vibrato&&
               target.target.note!=heldNote_&&std::abs(center_-heldNote_)>.75&&
               std::abs(center_-target.target.note)<.45){
                if(vibratoCandidate_!=target.target.note){
                    vibratoCandidate_=target.target.note;vibratoAge_=dt;
                }else vibratoAge_+=dt;
                if(vibratoAge_>=.120){
                    heldNote_=vibratoCandidate_;identityChanged=true;age_=0;
                    challenger_=-1;challengeAge_=0;
                    vibratoCandidate_=-1;vibratoAge_=0;
                }
            }else {vibratoCandidate_=-1;vibratoAge_=0;}
            if(!exact&&!identityChanged&&measuredCenter&&std::abs(periodicCenter-heldNote_)>.75){
                const auto centered=chooseTarget(cfg,periodicCenter,midi,guide,epoch,endSample,ttl);
                if(centered.target.valid&&centered.target.note!=heldNote_&&
                    std::abs(periodicCenter-centered.target.note)<.45&&
                    std::abs(periodicCenter-heldNote_)-std::abs(periodicCenter-centered.target.note)>.30){
                    // Once the actual new midpoint is coherent, waiting on
                    // another 120ms smoothed-center candidate is redundant.
                    heldNote_=centered.target.note;identityChanged=true;age_=0;center_=periodicCenter;
                    challenger_=vibratoCandidate_=-1;challengeAge_=vibratoAge_=0;
                }
            }
            if(!exact){
                heldMask_=mask;
                target={{heldNote_,true},heldSource_};
                // Do not bend a moving gesture back toward the old note.
                // Keep the prior detune offset, then gently release on a
                // long glide. Explicit target authority bypasses protection.
                protectTransition=!identityChanged&&gesture==PitchGesture::Transition;
            }
        }
        if(!target.target.valid){clearIdentity();command_=0;return {m,center_,100*(m-center_),0,1,target,true,0,gesture};}
        // Sustain changes the retune time, not the steady-state Amount.
        // Positive speeds up held notes; negative slows them. The note-center
        // path retains vibrato in Natural, and fades toward it on held Hard
        // notes only when negative Sustain is explicitly selected.
        const double sustain=cfg.get(ParameterId::Sustain)/100;
        const double held=std::clamp((age_-.10)/.25,0.0,1.0);
        const double weight=held*std::abs(sustain);
        const double base=cfg.get(ParameterId::Speed);
        const double endpoint=sustain>=0?base*.1:std::max(base,200.0);
        const double effective=base+(endpoint-base)*weight;
        const double preservation=mode==ExpressionMode::Natural?1.0:sustain<0?weight:0.0;
        // For confirmed periodic motion, estimate the sung DC note center from
        // consecutive opposing extrema, not an EMA that follows some of the
        // vibrato. Preserve all the singer's oscillation in Natural mode.
        // Leave note selection, landing, explicit target authority and Hard
        // unchanged; the existing retune envelope bridges entry/exit.
        double correctionCenter=center_;
        if(measuredCenter&&std::abs(periodicCenter-target.target.note)<=.75&&
           std::abs(periodicCenter-center_)<=.45)
            correctionCenter=periodicCenter;
        const double referencePitch=(m+prediction)+(correctionCenter-m-prediction)*preservation;
        double desired=std::clamp(100*(target.target.note-referencePitch)*
              cfg.get(ParameterId::Amount)/100,-400.0,400.0);
        // Held note identity and correction authority are distinct. A
        // stale vibrato label can hold an old note during a legato phrase.
        // Do not pull the singer several semitones toward that old note:
        // release only the correction while a closer admissible center is
        // being confirmed. A restrictive scale or exact MIDI remains
        // authoritative when the selected note is genuinely nearest.
        bool staleCenter=false;
        if(persistent&&!(target.source==EffectiveSource::Midi&&cfg.get(ParameterId::ExactMidi)!=0)&&
           std::abs(correctionCenter-target.target.note)>.75){
            const auto nearest=chooseTarget(cfg,correctionCenter,midi,guide,epoch,endSample,ttl);
            staleCenter=nearest.target.valid&&nearest.target.note!=target.target.note&&
                std::abs(correctionCenter-target.target.note)-std::abs(correctionCenter-nearest.target.note)>.30;
        }
        if(staleCenter||(landingCandidate&&!identityChanged))desired=0;
        else if(protectTransition)desired=gestureAge_<=.120?command_:0;
        const double speed=protectTransition||staleCenter||(landingCandidate&&!identityChanged)?std::max(.060,effective/1000):effective/1000;
        command_+=(desired-command_)*(speed==0?1:-std::expm1(-dt/speed));
        return {m,center_,100*(m-center_),command_,std::exp2(command_/1200),target,true,speed*1000,gesture};
    }
private:
    void clearIdentity() noexcept {
        heldNote_=challenger_=vibratoCandidate_=-1;vibratoAge_=0;heldSource_=EffectiveSource::Dry;
        heldMask_=0;heldEpoch_=0;heldMode_=-1;challengeAge_=challengeMin_=challengeMax_=guideGap_=0;
    }
    // All state is per audio owner and bounded; no allocation or lookahead.
    GestureTracker gesture_{};double gestureAge_{};
    int heldNote_{-1},challenger_{-1},vibratoCandidate_{-1};double vibratoAge_{};EffectiveSource heldSource_{EffectiveSource::Dry};
    std::uint16_t heldMask_{};std::uint64_t heldEpoch_{};
    double heldMode_{-1},challengeAge_{},challengeMin_{},challengeMax_{},gap_{},guideGap_{},reference_{};
    double rate_{},center_{},pendingPitch_{},command_{},age_{},pendingAge_{};
    double priorPitch_{};std::uint64_t last_{};bool seen_{},active_{},pending_{},priorValid_{};
};
}
