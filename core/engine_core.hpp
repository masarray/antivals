#pragma once
#include "streaming_pitch.hpp"
#include "temporal_pitch.hpp"
#include "../model/audition_profile.hpp"
#include "note_intent.hpp"
#include "realtime_renderer.hpp"
#include <utility>
namespace antivals {
struct RuntimeObservation {
    std::uint64_t sample{};
    double inputHz{},commandCents{},renderRatio{1},wetMix{};
    int targetNote{-1};EffectiveSource source{EffectiveSource::Dry};
    bool voiced{};std::uint64_t rendererFaults{};double effectiveSpeedMs{};PitchGesture gesture{PitchGesture::Unvoiced};
};
// Single-owner integrated lab. Host/UI must enqueue changes outside this type.
class EngineCore {
public:
    bool prepare(double rate,double delayMs=liveAuditionDelayMs,bool causalHistory=true)noexcept{
        ready_=pitch_.prepare(rate)&&intent_.prepare(rate)&&renderer_.prepare(rate,delayMs,causalHistory);
        rate_=ready_?rate:0;reset();return ready_;
    }
    void reset()noexcept{
        pitch_.reset();tracker_.reset();intent_.reset();renderer_.reset();leftEnergy_=rightEnergy_=midEnergy_=0;guideRight_=false;midi_.reset();guide_={};epoch_=0;clock_=0;estimate_={};command_={};telemetry_={};
    }
    bool set(ParameterId id,double value)noexcept{return config_.set(id,value);}
    [[nodiscard]] const Config& config()const noexcept{return config_;}
    MidiTargets& midi()noexcept{return midi_;}
    void setMusic(MusicObservation guide,std::uint64_t epoch)noexcept{guide_=guide;epoch_=epoch;}
    [[nodiscard]] unsigned latency()const noexcept{return ready_?renderer_.latency():0;}
    [[nodiscard]] const RuntimeObservation& latest()const noexcept{return telemetry_;}
    [[nodiscard]] std::uint64_t bridgedSeams()const noexcept{return renderer_.bridgedSeams();}
    [[nodiscard]] std::uint64_t phaseRefinements()const noexcept{return renderer_.phaseRefinements();}
    [[nodiscard]] std::uint64_t anchoredMarks()const noexcept{return renderer_.anchoredMarks();}
    [[nodiscard]] std::uint64_t plannedReleases()const noexcept{return renderer_.plannedReleases();}
    [[nodiscard]] std::uint64_t envelopeGrains()const noexcept{return renderer_.envelopeGrains();}
    [[nodiscard]] std::uint64_t envelopeReuses()const noexcept{return renderer_.envelopeReuses();}
    [[nodiscard]] std::uint64_t sharedModels()const noexcept{return renderer_.sharedModels();}
    [[nodiscard]] std::uint64_t dualModels()const noexcept{return renderer_.dualModels();}
    [[nodiscard]] unsigned lastSeamReason()const noexcept{return renderer_.lastSeamReason();}
    [[nodiscard]] std::uint64_t tailReleases()const noexcept{return renderer_.tailReleases();}
    [[nodiscard]] const std::array<std::uint64_t,3>& seamReasons()const noexcept{return renderer_.seamReasons();}
    float push(float input)noexcept{return render(input,0,input,false).first;}
    std::pair<float,float> pushStereo(float left,float right)noexcept{
        // Linked pitch intent. Mid guide unless destructive cancellation; energy
        // hysteresis selects a single channel in the anti-phase case.
        left=clean(left);right=clean(right);const float mid=(left+right)*.5f;
        constexpr double alpha=.001;
        leftEnergy_+=alpha*(double(left)*left-leftEnergy_);rightEnergy_+=alpha*(double(right)*right-rightEnergy_);midEnergy_+=alpha*(double(mid)*mid-midEnergy_);
        if(rightEnergy_>leftEnergy_*1.5)guideRight_=true;else if(leftEnergy_>rightEnergy_*1.5)guideRight_=false;
        const float guide=midEnergy_<.12*std::max(leftEnergy_,rightEnergy_)?(guideRight_?right:left):mid;
        return render(left,right,guide,true);
    }
private:
    static float clean(float x)noexcept{return std::isfinite(x)&&std::abs(x)<=1e6f?x:0;}
    std::pair<float,float> render(float input,float right,float guide,bool stereo)noexcept{
        if(!ready_)return {clean(input),clean(right)};
        ++clock_;
        if(pitch_.push(guide)){
            const auto& o=pitch_.latest();
            estimate_=tracker_.update(o.candidates,o.hypotheses,o.inputFault);
            command_=intent_.update(estimate_,clock_,config_,midi_,guide_,epoch_,static_cast<std::uint64_t>(rate_),config_.get(ParameterId::Speed)==0?ExpressionMode::Hard:ExpressionMode::Natural);
        }
        const bool dry=config_.get(ParameterId::Bypass)!=0||config_.get(ParameterId::Amount)==0||(config_.get(ParameterId::ManualMask)==0&&static_cast<int>(config_.get(ParameterId::Source))==0);
        // Acoustic evidence and correction authority are independent.
        // A missing guide must not restart the measured epoch clock.
        const bool voiced=estimate_.voiced;
        const bool targetAvailable=command_.target.target.valid;
        const auto result=stereo?renderer_.pushStereo(input,right,guide,estimate_.hz,command_.ratio,voiced,dry,targetAvailable):
            std::pair<float,float>{renderer_.pushLinked(input,guide,estimate_.hz,command_.ratio,voiced,dry,targetAvailable),0};
        telemetry_={clock_,estimate_.hz,command_.correctionCents,renderer_.ratio(),renderer_.mix(),command_.target.target.valid?command_.target.target.note:-1,command_.target.source,estimate_.voiced,renderer_.faults(),command_.effectiveSpeedMs,command_.gesture};
        return result;
    }
public:
    void process(float* data,std::size_t count)noexcept{for(std::size_t i=0;i<count;++i)data[i]=push(data[i]);}
private:
    Config config_{};StreamingPitch pitch_{};TemporalPitch tracker_{};NoteIntent intent_{};MidiTargets midi_{};RealtimeRenderer renderer_{};
    double leftEnergy_{},rightEnergy_{},midEnergy_{};bool guideRight_{};
    MusicObservation guide_{};std::uint64_t epoch_{},clock_{};double rate_{};bool ready_{};
    PitchEstimate estimate_{};CorrectionIntent command_{};RuntimeObservation telemetry_{};
};
}
