#pragma once
#include "parameters.hpp"
#include "editor_geometry.hpp"
#include "vocal_orb.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
namespace antivals::ui {
inline constexpr std::uint32_t telemetryId=0x41560001u,telemetryMax=0xffffffu;
struct Telemetry {int note{-1},commandCents{};unsigned sequence{};};
inline double packTelemetry(Telemetry t) noexcept {
    const unsigned note=unsigned(std::clamp(t.note,-1,127)+1),cents=unsigned(std::clamp(t.commandCents,-400,400)+400);
    return double((t.sequence&63u)<<18 | cents<<8 | note)/telemetryMax;
}
inline Telemetry unpackTelemetry(double v)noexcept{
    if(!std::isfinite(v)||v<0||v>1)return {};
    const auto bits=static_cast<unsigned>(std::llround(v*telemetryMax));
    const int note=int(bits&255u)-1,cents=int((bits>>8)&1023u)-400;
    return note<=127&&cents<=400?Telemetry{note,cents,bits>>18}:Telemetry{};
}
// Extended transport is internal to processor/controller messages, not a host automation parameter.
// 6 unused payload bits; sign bit remains clear for VST3 int64 transport.
// 1 ms precision near hard tuning, 5 ms elsewhere; -1 means unavailable.
inline unsigned encodeEffectiveSpeed(int ms)noexcept{
    return ms<0?63u:ms<=20?unsigned(ms):unsigned(std::clamp((ms+2)/5+16,21,56));
}
inline int decodeEffectiveSpeed(unsigned code)noexcept{return code<=20?int(code):code<=56?(int(code)-16)*5:-1;}
struct LiveFrame {Telemetry pitch{};int renderedCents{},wet{};unsigned serial{};int effectiveSpeedMs{-1};};
inline std::uint64_t packLive(LiveFrame f) noexcept{
    const auto p=std::uint64_t(std::llround(packTelemetry(f.pitch)*telemetryMax));
    return p|(std::uint64_t(std::clamp(f.renderedCents,-400,400)+400)<<24)|(std::uint64_t(std::clamp(f.wet,0,100))<<34)|(std::uint64_t(f.serial&65535u)<<41)|(std::uint64_t(encodeEffectiveSpeed(f.effectiveSpeedMs))<<57);
}
inline LiveFrame unpackLive(std::uint64_t v)noexcept{
    return {unpackTelemetry(double(v&telemetryMax)/telemetryMax),int((v>>24)&1023)-400,int((v>>34)&127),unsigned((v>>41)&65535),decodeEffectiveSpeed(unsigned((v>>57)&63))};
}
struct MusicFrame {
    unsigned mask{},serial{};bool routed{},following{},supported{};
    bool operator==(const MusicFrame&)const noexcept=default;
};
inline std::uint64_t packMusic(MusicFrame m)noexcept{
    return (m.mask&4095u)|(std::uint64_t(m.routed)<<12)|(std::uint64_t(m.following)<<13)|(std::uint64_t(m.supported)<<14)|(std::uint64_t(m.serial&65535u)<<16);
}
inline MusicFrame unpackMusic(std::uint64_t v)noexcept{return {unsigned(v&4095u),unsigned((v>>16)&65535u),bool(v&4096u),bool(v&8192u),bool(v&16384u)};}
// Visual-only note latch: raw target and correction telemetry stay unchanged.
struct DisplayNoteLatch {
    int shown{-1},candidate{-1};unsigned confirmations{};
    std::uint64_t since{};
    void reset()noexcept{*this={};}
    void observe(int note,std::uint64_t now)noexcept{
        if(note<0||note>127)note=-1;
        if(note==shown){candidate=shown;confirmations=0;return;}
        if(shown<0&&note>=0){shown=note;candidate=note;confirmations=0;return;}
        if(note!=candidate){candidate=note;since=now;confirmations=1;return;}
        if(confirmations<2)++confirmations;
        if(confirmations>=2&&now-since>=std::uint64_t(note<0?120:45)){
            shown=note;confirmations=0;
        }
    }
};
struct EditorState {MusicFrame music{};Config config{};Telemetry telemetry{};bool fresh{};int renderedCents{},wet{},effectiveSpeedMs{-1};unsigned serial{};bool detailed{};bool displayTracked{};int displayNote{-1};bool hostCaption{};int captionPower{-1};std::array<int,80> history{};unsigned historyCount{},historyHead{};OrbLevels orb{};bool orbAvailable{};EnergyHistory energyHistory{};float ribbonCents{},ribbonWet{};RibbonMotion ribbonMotion{};};
struct VocalPreset {const wchar_t* name;double speed,amount,sustain;int stabilizer;};
inline constexpr std::array<VocalPreset,5> vocalPresets{{{L"Natural Vocal",45,85,40,1},{L"Hard Tune",0,100,0,0},{L"Gentle Vocal",95,55,65,2},{L"Tight Vocal",12,100,0,1},{L"Expressive Vocal",18,85,-65,1}}};
inline const wchar_t* presetName(const Config& c)noexcept{
    if(c.get(ParameterId::Speed)==0&&c.get(ParameterId::HardLead)>0)return L"Custom Vocal";
    for(const auto& p:vocalPresets)if(c.get(ParameterId::Speed)==p.speed&&c.get(ParameterId::Amount)==p.amount&&c.get(ParameterId::Sustain)==p.sustain&&c.get(ParameterId::Stabilizer)==p.stabilizer)return p.name;
    return L"Custom Vocal";
}
inline constexpr Rect historyRect{363,495,613,39};
inline constexpr std::array<int,7> major{0,2,4,5,7,9,11},minor{0,2,3,5,7,8,10};
constexpr int scaleMask(int root,bool naturalMinor)noexcept{
    if(root<0||root>11)return 4095;
    int mask=0;for(int n:naturalMinor?minor:major)mask|=1<<((root+n)%12);
    return mask;
}
// A note mask cannot distinguish relative major/minor. Display both rather than inventing a key.
inline int majorRootForMask(int mask)noexcept{for(int root=0;root<12;++root)if(scaleMask(root,false)==mask)return root;return -1;}
// Display only accepted guide evidence; never infer one relative key from a
// pitch-class mask. Manual keyboard configuration remains separately editable.
enum class KeyPanelMode {Manual,Listen,Music,Listening,ChooseMusic,Unavailable,Midi};
struct KeyPanel {
    int mask{};KeyPanelMode mode{KeyPanelMode::Manual};
    bool operator==(const KeyPanel&)const noexcept=default;
};
struct KeyPanelTracker {
    int acceptedMusicMask{};
    KeyPanel observe(const EditorState& s)noexcept{
    const auto src=static_cast<SourceMode>(int(s.config.get(ParameterId::Source)));
    const int manual=int(s.config.get(ParameterId::ManualMask));
    if(src==SourceMode::FollowMusic){
        if(!s.music.supported){acceptedMusicMask=0;return {0,KeyPanelMode::Unavailable};}
        if(!s.music.routed){acceptedMusicMask=0;return {0,KeyPanelMode::ChooseMusic};}
        const int observed=int(s.music.mask&4095u);
        if(!s.fresh||!observed){acceptedMusicMask=0;return {0,KeyPanelMode::Listening};}
        if(s.music.following)acceptedMusicMask=observed;
        else if(acceptedMusicMask!=observed)acceptedMusicMask=0;
        // Keep the last verified key through a breath, but never promote a
        // merely retained unqualified mask after startup/change/loss.
        if(!acceptedMusicMask)return {0,KeyPanelMode::Listening};
        return {acceptedMusicMask,KeyPanelMode::Music};
    }
    acceptedMusicMask=0;
    if(src==SourceMode::MidiTargets)return {0,KeyPanelMode::Midi};
    return {manual,src==SourceMode::Listen?KeyPanelMode::Listen:KeyPanelMode::Manual};
    }
};
inline double normalize(ParameterId id,double value)noexcept{
    const auto& p=parameterSchema[static_cast<unsigned>(id)-1];return std::clamp((value-p.min)/(p.max-p.min),0.,1.);
}
inline double denormalize(ParameterId id,double n)noexcept{
    const auto& p=parameterSchema[static_cast<unsigned>(id)-1];const auto v=p.min+std::clamp(n,0.,1.)*(p.max-p.min);
    return p.discrete?std::round(v):v;
}
inline constexpr Rect stabilizer{22,501,284,36},resetMask{1005,538,58,32};
inline ParameterId dialAt(double x,double y)noexcept{
    for(auto pair:{std::pair{speed,ParameterId::Speed},std::pair{amount,ParameterId::Amount}}){
        const auto r=pair.first;const auto dx=x-r.x-r.w*.5,dy=y-r.y-r.h*.5;
        if(dx*dx+dy*dy<=r.w*r.w*.25)return pair.second;
    }return static_cast<ParameterId>(0);
}
enum class FeedbackKind {None,Button,Dial,WhiteKey,BlackKey};
struct FeedbackTarget {
    Rect bounds{};FeedbackKind kind{FeedbackKind::None};
    bool operator==(const FeedbackTarget&)const noexcept=default;
};
inline FeedbackTarget feedbackAt(double x,double y,bool hostCaption)noexcept{
    const auto dial=dialAt(x,y);
    if(dial==ParameterId::Speed)return {speed,FeedbackKind::Dial};
    if(dial==ParameterId::Amount)return {amount,FeedbackKind::Dial};
    for(auto r:{source,preset,key,scale,reference,advanced,undoButton,redoButton,aButton,copyButton,bButton,openPresetButton,savePresetButton,resetMask})
        if(r.contains(x,y))return {r,FeedbackKind::Button};
    if(!hostCaption&&bypass.contains(x,y))return {bypass,FeedbackKind::Button};
    if(stabilizer.contains(x,y))return {{24+70*std::clamp(int((x-24)/70),0,3),stabilizer.y,70,stabilizer.h},FeedbackKind::Button};
    for(int i=0;i<5;++i)if(blackKey(i).contains(x,y))return {blackKey(i),FeedbackKind::BlackKey};
    for(int i=0;i<7;++i)if(whiteKey(i).contains(x,y))return {whiteKey(i),FeedbackKind::WhiteKey};
    // LCD, read-only voice/mode and informational key readout are not buttons.
    return {};
}
inline int shownNote(const EditorState& s)noexcept{
    const int n=s.displayTracked?s.displayNote:s.telemetry.note;
    return s.fresh&&n>=0&&n<=127?n:-1;
}
inline bool same(const EditorState& a,const EditorState& b)noexcept{
    if(a.displayTracked!=b.displayTracked||a.displayNote!=b.displayNote||a.hostCaption!=b.hostCaption||a.captionPower!=b.captionPower)return false;
    if(a.music.mask!=b.music.mask||a.music.routed!=b.music.routed||a.music.following!=b.music.following||a.music.supported!=b.music.supported||a.orb!=b.orb||a.orbAvailable!=b.orbAvailable||a.detailed!=b.detailed||a.energyHistory!=b.energyHistory||!a.ribbonMotion.sameVisible(b.ribbonMotion)||a.ribbonCents!=b.ribbonCents||a.ribbonWet!=b.ribbonWet||a.effectiveSpeedMs!=b.effectiveSpeedMs||a.renderedCents!=b.renderedCents||a.wet!=b.wet||a.fresh!=b.fresh||a.telemetry.note!=b.telemetry.note||a.telemetry.commandCents!=b.telemetry.commandCents)return false;
    for(auto& p:parameterSchema)if(a.config.get(p.id)!=b.config.get(p.id))return false;
    return true;
}
}
