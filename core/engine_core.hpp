#pragma once
#include "streaming_pitch.hpp"
#include "note_intent.hpp"
#include "realtime_renderer.hpp"
namespace antivals {
struct RuntimeObservation {
    std::uint64_t sample{};
    double inputHz{},commandCents{},renderRatio{1},wetMix{};
    int targetNote{-1};EffectiveSource source{EffectiveSource::Dry};
    bool voiced{};std::uint64_t rendererFaults{};
};
// Single-owner integrated lab. Host/UI must enqueue changes outside this type.
class EngineCore {
public:
    bool prepare(double rate)noexcept{
        ready_=pitch_.prepare(rate)&&intent_.prepare(rate)&&renderer_.prepare(rate);
        rate_=ready_?rate:0;reset();return ready_;
    }
    void reset()noexcept{
        pitch_.reset();intent_.reset();renderer_.reset();midi_.reset();guide_={};epoch_=0;clock_=0;estimate_={};command_={};telemetry_={};
    }
    bool set(ParameterId id,double value)noexcept{return config_.set(id,value);}
    [[nodiscard]] const Config& config()const noexcept{return config_;}
    MidiTargets& midi()noexcept{return midi_;}
    void setMusic(MusicObservation guide,std::uint64_t epoch)noexcept{guide_=guide;epoch_=epoch;}
    [[nodiscard]] unsigned latency()const noexcept{return ready_?renderer_.latency():0;}
    [[nodiscard]] const RuntimeObservation& latest()const noexcept{return telemetry_;}
    float push(float input)noexcept{
        if(!ready_)return std::isfinite(input)&&std::abs(input)<=1e6f?input:0;
        ++clock_;
        if(pitch_.push(input)){
            estimate_=agreedPitch(pitch_.latest().candidates);
            command_=intent_.update(estimate_,clock_,config_,midi_,guide_,epoch_,static_cast<std::uint64_t>(rate_));
        }
        const bool dry=config_.get(ParameterId::Bypass)!=0||config_.get(ParameterId::Amount)==0||(config_.get(ParameterId::ManualMask)==0&&static_cast<int>(config_.get(ParameterId::Source))==0);
        const auto y=renderer_.push(input,estimate_.hz,command_.ratio,estimate_.voiced&&command_.target.target.valid,dry);
        telemetry_={clock_,estimate_.hz,command_.correctionCents,renderer_.ratio(),renderer_.mix(),command_.target.target.valid?command_.target.target.note:-1,command_.target.source,estimate_.voiced,renderer_.faults()};
        return y;
    }
    void process(float* data,std::size_t count)noexcept{for(std::size_t i=0;i<count;++i)data[i]=push(data[i]);}
private:
    Config config_{};StreamingPitch pitch_{};NoteIntent intent_{};MidiTargets midi_{};RealtimeRenderer renderer_{};
    MusicObservation guide_{};std::uint64_t epoch_{},clock_{};double rate_{};bool ready_{};
    PitchEstimate estimate_{};CorrectionIntent command_{};RuntimeObservation telemetry_{};
};
}
