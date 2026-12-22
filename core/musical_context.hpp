#pragma once
#include "../model/parameters.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
namespace antivals {
struct NoteTarget {int note{};bool valid{};};
inline double hzToMidi(double hz,double reference=440) noexcept {
    return std::isfinite(hz)&&hz>0&&std::isfinite(reference)&&reference>0?69+12*std::log2(hz/reference):std::numeric_limits<double>::quiet_NaN();
}
inline double midiToHz(double note,double reference=440) noexcept {
    return std::isfinite(note)&&note>=0&&note<=127&&std::isfinite(reference)&&reference>0?reference*std::exp2((note-69)/12):0;
}
inline NoteTarget nearestScale(double pitch,std::uint16_t mask) noexcept {
    if(!std::isfinite(pitch)||pitch<0||pitch>127||mask>4095||mask==0)return {};
    int best=-1;double dist=1e9;const int base=static_cast<int>(std::floor(pitch));
    // At least one allowed pitch class repeats every 12 notes. Ties go lower.
    for(int i=base-12;i<=base+12;++i)if(i>=0&&i<=127&&(mask&(1u<<(i%12)))){
        const double d=std::abs(pitch-i);if(d<dist){dist=d;best=i;}
    }
    return {best,best>=0};
}
class MidiTargets {
public:
    bool noteOn(unsigned channel,unsigned note,unsigned velocity) noexcept {
        if(channel>=16||note>=128||velocity>127)return false;
        if(!velocity)return noteOff(channel,note);
        auto& n=counts_[channel][note];if(n==255){resetChannel(channel);return false;}
        const bool was=held(channel,note);
        ++n;latched_[channel][note]=false;if(!was)activate(note);return true;
    }
    bool noteOff(unsigned channel,unsigned note) noexcept {
        if(channel>=16||note>=128)return false;
        auto& n=counts_[channel][note];if(n){--n;if(!n){latched_[channel][note]=sustain_[channel];if(!latched_[channel][note])deactivate(note);}}
        return true;
    }
    bool sustain(unsigned channel,bool down) noexcept {
        if(channel>=16)return false;
        sustain_[channel]=down;if(!down)for(unsigned n=0;n<128;++n)if(latched_[channel][n]){latched_[channel][n]=false;if(!counts_[channel][n])deactivate(n);}return true;
    }
    void resetChannel(unsigned channel) noexcept {
        if(channel<16){for(unsigned n=0;n<128;++n)if(held(channel,n))deactivate(n);counts_[channel].fill(0);latched_[channel].fill(false);sustain_[channel]=false;}
    }
    void reset() noexcept {for(unsigned c=0;c<16;++c)resetChannel(c);}
    [[nodiscard]] bool held(unsigned channel,unsigned note)const noexcept {return channel<16&&note<128&&(counts_[channel][note]!=0||latched_[channel][note]);}
    [[nodiscard]] std::uint16_t mask()const noexcept {
        std::uint16_t m=0;for(unsigned i=0;i<12;++i)if(pitchClassCounts_[i])m|=static_cast<std::uint16_t>(1u<<i);return m;
    }
    [[nodiscard]] NoteTarget nearestExact(double pitch)const noexcept {
        if(!std::isfinite(pitch)||pitch<0||pitch>127)return {};
        int best=-1;double dist=1e9;
        for(unsigned n=0;n<128;++n)if(activeChannels_[n]){const double d=std::abs(pitch-n);if(d<dist){dist=d;best=static_cast<int>(n);}}
        return {best,best>=0};
    }
private:
    void activate(unsigned n) noexcept {++activeChannels_[n];++pitchClassCounts_[n%12];}
    void deactivate(unsigned n) noexcept {--activeChannels_[n];--pitchClassCounts_[n%12];}
    std::array<std::uint8_t,128> activeChannels_{};
    std::array<std::uint16_t,12> pitchClassCounts_{};
    std::array<std::array<std::uint8_t,128>,16> counts_{};
    std::array<std::array<bool,128>,16> latched_{};
    std::array<bool,16> sustain_{};
};
struct MusicObservation {std::uint64_t epoch{},endSample{};std::uint16_t mask{};double confidence{};};
enum class EffectiveSource {Dry,Manual,Music,Midi};
struct TargetDecision {NoteTarget target{};EffectiveSource source{EffectiveSource::Dry};};
// Musical authority only; not yet temporal note intent or correction renderer.
inline TargetDecision chooseTarget(const Config& config,double pitch,const MidiTargets& midi,
    const MusicObservation& guide,std::uint64_t expectedEpoch,std::uint64_t now,std::uint64_t maxAge) noexcept {
    if(config.get(ParameterId::Bypass)!=0||config.get(ParameterId::Amount)==0)return {};
    const auto mode=static_cast<SourceMode>(static_cast<int>(config.get(ParameterId::Source)));
    const auto manual=static_cast<std::uint16_t>(config.get(ParameterId::ManualMask));
    if(mode==SourceMode::MidiTargets){
        auto n=config.get(ParameterId::ExactMidi)!=0?midi.nearestExact(pitch):nearestScale(pitch,midi.mask());
        if(n.valid)return {n,EffectiveSource::Midi};
    }
    if(mode==SourceMode::FollowMusic){
        if(expectedEpoch!=0 && guide.epoch==expectedEpoch &&
           guide.endSample<=now && now-guide.endSample<=maxAge && std::isfinite(guide.confidence)&&
           guide.confidence>=.8&&guide.confidence<=1){
            auto n=nearestScale(pitch,guide.mask);if(n.valid)return {n,EffectiveSource::Music};
        }
        // In FollowMusic, an absent or ambiguous guide has no corrective
        // authority. Do not pull the singer to a possibly unrelated saved
        // manual scale. Let the delayed dry path preserve their performance.
        return {};
    }
    auto n=nearestScale(pitch,manual);return {n,n.valid?EffectiveSource::Manual:EffectiveSource::Dry};
}
} // namespace antivals
