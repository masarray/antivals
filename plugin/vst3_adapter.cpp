#include <bit>
#include "engine_core.hpp"
#include "native_editor.hpp"
#include "instance_link.hpp"
#include "base/source/timer.h"
#include "../model/editor_vm.hpp"
#include <cstring>
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/base/ustring.h"
#include "base/source/fstreamer.h"
#include <array>
#include "../core/reference_tone.hpp"
#include "../core/music_reference.hpp"
#include <atomic>
#include <cmath>

namespace antivals::host {
using namespace Steinberg;
using namespace Steinberg::Vst;
static const FUID processorId(0x79BE28AD,0x96D34CF2,0xB1098F21,0x63D3DBA1);
static const FUID controllerId(0xA0C279E3,0x10664DCA,0xB1909946,0x4E03383B);
constexpr auto parameterCount=parameterSchema.size();
constexpr int32 oldStateMagic=0x41564C31,stateMagic=0x41564C32; // AVL2: appended HardLead, original IDs/ranges retained
static_assert(std::atomic<double>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
const ParameterSpec* spec(ParamID id)noexcept{
    return id>=1&&id<=parameterCount?&parameterSchema[id-1]:nullptr;
}
double normalized(const ParameterSpec& p,double plain)noexcept{return (plain-p.min)/(p.max-p.min);}
double plain(const ParameterSpec& p,double value)noexcept{
    double v=p.min+std::clamp(value,0.0,1.0)*(p.max-p.min);
    return p.discrete?std::round(v):v;
}
bool readConfig(IBStream* stream,Config& result){
    if(!stream)return false;
    IBStreamer io(stream,kLittleEndian);int32 magic=0;
    if(!io.readInt32(magic)||(magic!=stateMagic&&magic!=oldStateMagic))return false;
    Config temporary;const auto count=magic==oldStateMagic?legacyParameterCount:parameterSchema.size();
    for(std::size_t i=0;i<count;++i){const auto& p=parameterSchema[i];double v=0;if(!io.readDouble(v)||!temporary.set(p.id,v))return false;}
    result=temporary;return true;
}
bool writeConfig(IBStream* stream,const Config& config){
    if(!stream)return false;
    IBStreamer io(stream,kLittleEndian);if(!io.writeInt32(stateMagic))return false;
    for(auto& p:parameterSchema)if(!io.writeDouble(config.get(p.id)))return false;
    return true;
}
// One writer per snapshot (host state restore or audio publication). Atomic
// payloads prevent data races. Audio reads once; no spin or waiting.
class ConfigSnapshot {
public:
    ConfigSnapshot()noexcept{for(std::size_t i=0;i<parameterCount;++i)values_[i].store(parameterSchema[i].initial);}
    void write(const Config& c)noexcept{
        sequence_.fetch_add(1);
        for(std::size_t i=0;i<parameterCount;++i)values_[i].store(c.get(parameterSchema[i].id));
        sequence_.fetch_add(1);
    }
    bool read(Config& c,std::uint64_t& rev)const noexcept{
        const auto before=sequence_.load();if(before&1)return false;
        Config tmp;
        for(std::size_t i=0;i<parameterCount;++i)if(!tmp.set(parameterSchema[i].id,values_[i].load()))return false;
        if(before!=sequence_.load())return false;
        c=tmp;rev=before;return true;
    }
    std::uint64_t revision()const noexcept{return sequence_.load();}
private:
    std::atomic<std::uint64_t> sequence_{0};
    std::array<std::atomic<double>,parameterCount> values_{};
};
class Processor final:public AudioEffect {
public:
    Processor(){setControllerClass(controllerId);}
    static FUnknown* create(void*){return static_cast<IAudioProcessor*>(new Processor);}
    tresult PLUGIN_API initialize(FUnknown* context)override{
        const auto r=AudioEffect::initialize(context);if(r!=kResultOk)return r;
        addAudioInput(STR16("Vocal In"),SpeakerArr::kStereo);
        addAudioInput(STR16("Music Reference"),SpeakerArr::kStereo,kAux,0);
        addAudioOutput(STR16("Vocal Out"),SpeakerArr::kStereo);
        addEventInput(STR16("MIDI Targets"),16);
        return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in,int32 ni,SpeakerArrangement* out,int32 no)override{
        if(!in||!out||(ni!=1&&ni!=2)||no!=1||in[0]!=out[0]||(in[0]!=SpeakerArr::kMono&&in[0]!=SpeakerArr::kStereo))return kResultFalse;
        if(ni==2&&in[1]!=SpeakerArr::kEmpty&&in[1]!=SpeakerArr::kMono&&in[1]!=SpeakerArr::kStereo)return kResultFalse;
        const auto result=AudioEffect::setBusArrangements(in,ni,out,no);
        if(result==kResultTrue){channels_=in[0]==SpeakerArr::kStereo?2:1;if(ni==2)auxChannels_=in[1]==SpeakerArr::kStereo?2:in[1]==SpeakerArr::kMono?1:0;}
        return result;
    }
    tresult PLUGIN_API activateBus(MediaType type,BusDirection dir,int32 index,TBool active)override{
        const auto result=AudioEffect::activateBus(type,dir,index,active);
        if(result==kResultOk&&type==kAudio&&dir==kInput&&index==1){
            auxActive_.store(active!=0,std::memory_order_release);auxRevision_.fetch_add(1,std::memory_order_release);
        }
        return result;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size)override{return size==kSample32?kResultTrue:kResultFalse;}
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup)override{
        if(setup.symbolicSampleSize!=kSample32||!engine_.prepare(setup.sampleRate,liveAuditionDelayMs,true))return kResultFalse;
        tone_.prepare(setup.sampleRate);if(!music_.prepare(setup.sampleRate))return kResultFalse;return AudioEffect::setupProcessing(setup);
    }
    tresult PLUGIN_API setActive(TBool active)override{
        if(active){transportSeen_=wasPlaying_=false;resetMusic();tone_.cancel();audition_.store(0,std::memory_order_release);engine_.reset();telemetrySamples_=0;orb_.reset(processSetup.sampleRate);orbPacket_.store(0,std::memory_order_release);live_.store(0,std::memory_order_release);}
        return AudioEffect::setActive(active);
    }
    tresult PLUGIN_API setProcessing(TBool active)override{
        if(active){transportSeen_=wasPlaying_=false;resetMusic();tone_.cancel();audition_.store(0,std::memory_order_release);engine_.reset();telemetrySamples_=0;orb_.reset(processSetup.sampleRate);orbPacket_.store(0,std::memory_order_release);live_.store(0,std::memory_order_release);}
        // We implement this lifecycle transition; the SDK default is kNotImplemented.
        return kResultOk;
    }
    uint32 PLUGIN_API getLatencySamples()override{return engine_.latency();}
    uint32 PLUGIN_API getTailSamples()override{return engine_.latency();}
    tresult PLUGIN_API setState(IBStream* stream)override{
        Config c;if(!readConfig(stream,c))return kResultFalse;
        pending_.write(c);return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream* stream)override{
        Config c;std::uint64_t rev=0;
        // Non-RT host state serialization: bounded retry, never read audio-owned Config.
        for(int i=0;i<8;++i){
            if(pending_.read(c,rev)&&rev!=consumed_.load())return writeConfig(stream,c)?kResultOk:kResultFalse;
            if(applied_.read(c,rev))return writeConfig(stream,c)?kResultOk:kResultFalse;
        }
        return kResultFalse;
    }
    tresult PLUGIN_API process(ProcessData& data)override{
        if(data.numSamples<0||data.symbolicSampleSize!=kSample32)return kResultFalse;
        // Project timeline is used only to invalidate musical context. The
        // vocal PCM clock and latency remain continuous across transport edits.
        if(data.processContext){
            const auto& ctx=*data.processContext;
            const bool playing=(ctx.state&ProcessContext::kPlaying)!=0;
            if(transportSeen_&&((wasPlaying_&&!playing)||(playing&&wasPlaying_&&ctx.projectTimeSamples!=expectedProjectSample_))){
                resetMusic();engine_.midi().reset();
            }
            transportSeen_=true;wasPlaying_=playing;
            expectedProjectSample_=ctx.projectTimeSamples+data.numSamples;
        }else transportSeen_=false;
        bool changed=false;Config restored;std::uint64_t rev=0;bool restoredState=false;
        if(pending_.revision()!=consumed_.load()&&pending_.read(restored,rev)){
            for(auto& p:parameterSchema)engine_.set(p.id,restored.get(p.id));
            changed=restoredState=true;
        }
        // Compact host queues, retain every valid point at its delivered sample offset.
        // Continuous values are point/hold for audition; interpolation remains open.
        struct Cursor {IParamValueQueue* queue{};int32 index{},offset{};ParamValue value{};const ParameterSpec* spec{};bool valid{};};
        std::array<Cursor,parameterCount> cursors{};std::size_t count=0;
        auto advance=[&](Cursor& c){
            c.valid=false;
            if(c.index<c.queue->getPointCount()){
                c.valid=c.queue->getPoint(c.index++,c.offset,c.value)==kResultOk;
                c.offset=std::clamp(c.offset,int32(0),data.numSamples);
            }
        };
        if(auto* changes=data.inputParameterChanges){
            for(int32 i=0;i<changes->getParameterCount();++i){
                auto* q=changes->getParameterData(i);if(!q)continue;
                const auto* p=spec(q->getParameterId());if(!p||count==cursors.size())continue;
                auto& c=cursors[count++];c.queue=q;c.spec=p;advance(c);
            }
        }
        int32 eventIndex=0;Event ev{};bool eventValid=false;
        auto nextEvent=[&]{
            eventValid=data.inputEvents&&eventIndex<data.inputEvents->getEventCount()&&
                data.inputEvents->getEvent(eventIndex++,ev)==kResultOk;
        };
        nextEvent();
        auto apply=[&](int32 position){
            for(std::size_t i=0;i<count;++i){
                auto& c=cursors[i];
                while(c.valid&&c.offset<=position){
                    if(std::isfinite(c.value))changed|=engine_.set(c.spec->id,plain(*c.spec,c.value));
                    advance(c);
                }
            }
            while(eventValid&&ev.sampleOffset<=position){
                if(ev.busIndex==0&&ev.type==Event::kNoteOnEvent){
                    const auto& n=ev.noteOn;
                    if(std::isfinite(n.velocity))engine_.midi().noteOn(n.channel,n.pitch,static_cast<unsigned>(std::round(std::clamp(n.velocity,0.f,1.f)*127)));
                }else if(ev.busIndex==0&&ev.type==Event::kNoteOffEvent){
                    const auto& n=ev.noteOff;engine_.midi().noteOff(n.channel,n.pitch);
                }
                nextEvent();
            }
        };
        const unsigned audition=audition_.exchange(0,std::memory_order_acq_rel);
        if(data.processMode==kOffline)tone_.cancel();
        else if(audition)tone_.start(audition-1,engine_.config().get(ParameterId::Reference));
        if(data.numSamples>0&&(data.numInputs==1||data.numInputs==2)&&data.numOutputs==1&&data.inputs&&data.outputs&&
           data.inputs[0].numChannels==channels_&&data.outputs[0].numChannels==channels_&&
           data.inputs[0].channelBuffers32&&data.outputs[0].channelBuffers32){
            auto& ib=data.inputs[0];auto& ob=data.outputs[0];
            if(!ob.channelBuffers32[0]||(channels_==2&&!ob.channelBuffers32[1]))return kResultFalse;
            const float* l=ib.channelBuffers32[0];const float* r=channels_==2?ib.channelBuffers32[1]:nullptr;
            const bool sl=!l||(ib.silenceFlags&1),sr=!r||(ib.silenceFlags&2);
            const auto revision=auxRevision_.load(std::memory_order_acquire);
            if(revision!=seenAuxRevision_){seenAuxRevision_=revision;resetMusic();}
            const bool routed=auxActive_.load(std::memory_order_acquire)&&auxChannels_>0&&data.numInputs==2
                &&data.inputs[1].numChannels==auxChannels_&&data.inputs[1].channelBuffers32
                &&data.inputs[1].channelBuffers32[0]&&(auxChannels_==1||data.inputs[1].channelBuffers32[1]);
            const float* ml=routed&&!(data.inputs[1].silenceFlags&1)?data.inputs[1].channelBuffers32[0]:nullptr;
            const float* mr=routed&&auxChannels_==2&&!(data.inputs[1].silenceFlags&2)?data.inputs[1].channelBuffers32[1]:nullptr;
            if(!routed&&musicRunning_)resetMusic();musicRouted_=routed;
            bool zl=true,zr=true;
            for(int32 i=0;i<data.numSamples;++i){
                if(count||eventValid)apply(i);
                if(routed){
                    const auto source=static_cast<SourceMode>(static_cast<int>(engine_.config().get(ParameterId::Source)));
                    const bool requested=source==SourceMode::Listen||source==SourceMode::FollowMusic;
                    const double reference=engine_.config().get(ParameterId::Reference);
                    const bool supported=true;
                    const bool enabled=requested&&supported;
                    if(enabled!=musicRunning_){resetMusic();musicRunning_=enabled;}
                    musicRouted_=true;musicSupported_=supported;
                    if(enabled&&music_.push(ml?ml[i]:0.f,mr?mr[i]:0.f,auxChannels_==2,engine_.latest().sample+1,reference)){
                        engine_.setMusic(music_.latest(),music_.epoch());
                    }
                }
                const float x=sl?0.f:l[i],y=sr?0.f:r[i];
                if(engine_.config().get(ParameterId::Bypass)!=0)tone_.cancel();const float tone=tone_.push();
                if(channels_==2){
                    const auto v=engine_.pushStereo(x,y);
                    ob.channelBuffers32[0][i]=v.first+tone;ob.channelBuffers32[1][i]=v.second+tone;
                    zl&=ob.channelBuffers32[0][i]==0;zr&=ob.channelBuffers32[1][i]==0;orb_.push(x,y,v.first,v.second,true);
                }else{
                    const float v=engine_.push(x);ob.channelBuffers32[0][i]=v+tone;zl&=ob.channelBuffers32[0][i]==0;orb_.push(x,0,v,0,false);
                }
            }
            ob.silenceFlags=(zl?1u:0u)|(channels_==2&&zr?2u:0u);
        }else if(data.numSamples>0&&(data.numInputs!=0||data.numOutputs!=0))return kResultFalse;
        apply(data.numSamples);
        // Audio owner publishes a single bounded atomic observation. Host queue
        // remains a compatibility fallback; messages are ONLY sent on UI request.
        telemetrySamples_+=static_cast<unsigned>(data.numSamples);
        if(data.numSamples>0&&telemetrySamples_>=static_cast<unsigned>(processSetup.sampleRate/20)){
            telemetrySamples_=0;const auto& o=engine_.latest();int note=-1;
            if(o.voiced&&std::isfinite(o.inputHz)&&o.inputHz>0){
                const double m=69+12*std::log2(o.inputHz/engine_.config().get(ParameterId::Reference));
                if(std::isfinite(m)&&m>=0&&m<=127)note=int(std::lround(m));
            }
            ui::Telemetry t{note,int(std::lround(o.commandCents)),++telemetrySequence_};
            const auto rendered=int(std::lround(1200*std::log2(std::max(.01,o.renderRatio))));
            orbPacket_.store(orb_.packet(telemetrySequence_),std::memory_order_release);
            musicPacket_.store(ui::packMusic({music_.latest().mask,telemetrySequence_,musicRouted_,o.source==EffectiveSource::Music,musicSupported_}),std::memory_order_release);
            live_.store(ui::packLive({t,rendered,int(std::lround(100*o.wetMix)),telemetrySequence_,o.voiced?int(std::lround(o.effectiveSpeedMs)):-1}),std::memory_order_release);
            if(data.outputParameterChanges){
                int32 index=0,point=0;auto* queue=data.outputParameterChanges->addParameterData(ui::telemetryId,index);
                if(queue)queue->addPoint(data.numSamples-1,ui::packTelemetry(t),point);
            }
        }
        if(changed)applied_.write(engine_.config());
        if(restoredState)consumed_.store(rev);
        return kResultOk;
    }
    tresult PLUGIN_API notify(IMessage* msg)override{
        if(msg&&msg->getMessageID()&&std::strcmp(msg->getMessageID(),"AntiVals.Audition")==0){
            int64 note{};if(msg->getAttributes()->getInt("note",note)!=kResultOk||note<0||note>127)return kResultFalse;
            audition_.store(static_cast<unsigned>(note)+1,std::memory_order_release);return kResultOk;
        }
        if(msg&&msg->getMessageID()&&std::strcmp(msg->getMessageID(),"AntiVals.Poll")==0){
            auto response=owned(allocateMessage());if(!response)return kResultFalse;
            response->setMessageID("AntiVals.Live");
            if(response->getAttributes()->setInt("frame",static_cast<int64>(live_.load(std::memory_order_acquire)))!=kResultOk)return kResultFalse;
            if(response->getAttributes()->setInt("orb",std::bit_cast<int64>(orbPacket_.load(std::memory_order_acquire)))!=kResultOk)return kResultFalse;
            if(response->getAttributes()->setInt("music",static_cast<int64>(musicPacket_.load(std::memory_order_acquire)))!=kResultOk)return kResultFalse;
            return sendMessage(response);
        }
        return AudioEffect::notify(msg);
    }
private:
    void resetMusic()noexcept{music_.reset();engine_.setMusic({},0);musicRunning_=musicRouted_=false;musicPacket_.store(0,std::memory_order_release);}
    int32 channels_{2},auxChannels_{2};
    std::atomic<bool> auxActive_{false};std::atomic<unsigned> auxRevision_{0};unsigned seenAuxRevision_{};
    bool transportSeen_{},wasPlaying_{};int64 expectedProjectSample_{};
    MusicReference music_{};bool musicRunning_{},musicRouted_{},musicSupported_{true};
    std::atomic<std::uint64_t> live_{0},orbPacket_{0},musicPacket_{0};
    ui::OrbCapture orb_{};
    ReferenceTone tone_{};std::atomic<unsigned> audition_{0};
    unsigned telemetrySamples_{},telemetrySequence_{};
    EngineCore engine_{};
    ConfigSnapshot pending_{},applied_{};
    std::atomic<std::uint64_t> consumed_{0};
};
class Controller final:public EditController,private ITimerCallback {
public:
    static FUnknown* create(void*){return static_cast<IEditController*>(new Controller);}
    ~Controller()override{leaveLink();}
    tresult PLUGIN_API terminate()override{leaveLink();return EditController::terminate();}
    tresult PLUGIN_API initialize(FUnknown* context)override{
        const auto r=EditController::initialize(context);if(r!=kResultOk)return r;
        for(const auto& p:parameterSchema){
            const auto id=static_cast<ParamID>(p.id);
            if(p.id==ParameterId::Source){
                auto* list=new StringListParameter(STR16("Pitch Target Source"),id);
                list->appendString(STR16("Manual"));list->appendString(STR16("Listen"));
                list->appendString(STR16("Follow Music"));list->appendString(STR16("MIDI Targets"));
                parameters.addParameter(list);continue;
            }
            if(p.id==ParameterId::Stabilizer){
                auto* list=new StringListParameter(STR16("Note Stabilizer"),id);
                list->appendString(STR16("Off"));list->appendString(STR16("Short"));list->appendString(STR16("Mid"));list->appendString(STR16("Long"));
                list->setNormalized(normalized(p,p.initial));parameters.addParameter(list);continue;
            }
            String128 title{},unit{};UString(title,128).fromAscii(p.label.data());UString(unit,128).fromAscii(p.unit.data());
            const int32 flags=ParameterInfo::kCanAutomate|(p.id==ParameterId::Bypass?ParameterInfo::kIsBypass:0);
            auto* value=new RangeParameter(title,id,unit,p.min,p.max,p.initial,p.discrete?static_cast<int32>(p.max-p.min):0,flags);
            parameters.addParameter(value);
        }
        parameters.addParameter(STR16("Pitch Observation"),nullptr,0,0,ParameterInfo::kIsReadOnly|ParameterInfo::kIsHidden,ui::telemetryId);
        return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream* stream)override{
        if(!stream)return kResultFalse;
        Config current;
        for(const auto& p:parameterSchema)if(!current.set(p.id,plain(p,getParamNormalized(static_cast<ParamID>(p.id)))))return kResultFalse;
        const auto s=workflow_.save(current);
        IBStreamer io(stream,kLittleEndian);
        if(!io.writeInt32(0x41565731)||!io.writeInt32(static_cast<int32>(s.active)))return kResultFalse;
        for(const auto& slot:s.slots)for(const auto& p:parameterSchema)if(!io.writeDouble(slot.get(p.id)))return kResultFalse;
        return kResultOk;
    }
    tresult PLUGIN_API setState(IBStream* stream)override{
        if(!stream)return kResultFalse;
        IBStreamer io(stream,kLittleEndian);int32 magic{},active{};
        if(!io.readInt32(magic)||magic!=0x41565731||!io.readInt32(active)||active<0||active>1)return kResultFalse;
        ui::Workflow::Saved saved;saved.active=static_cast<unsigned>(active);
        for(auto& slot:saved.slots)for(const auto& p:parameterSchema){double v{};if(!io.readDouble(v)||!slot.set(p.id,v))return kResultFalse;}
        // Component state is authoritative. Controller restore does not send
        // host edits or override processor parameters.
        leaveLink();return workflow_.restore(saved)?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API setComponentState(IBStream* stream)override{
        Config c;if(!readConfig(stream,c))return kResultFalse;
        leaveLink();
        for(auto& p:parameterSchema)setParamNormalized(static_cast<ParamID>(p.id),normalized(p,c.get(p.id)));
        return kResultOk;
    }
    tresult PLUGIN_API notify(IMessage* msg)override{
        if(msg&&msg->getMessageID()&&std::strcmp(msg->getMessageID(),"AntiVals.Live")==0){
            int64 frame=0;if(msg->getAttributes()->getInt("frame",frame)!=kResultOk||frame<0)return kResultFalse;
            int64 orb=0;if(msg->getAttributes()->getInt("orb",orb)==kResultOk)orbPacket_.store(std::bit_cast<std::uint64_t>(orb),std::memory_order_release);
            int64 music=0;if(msg->getAttributes()->getInt("music",music)==kResultOk&&music>=0)musicPacket_.store(static_cast<std::uint64_t>(music),std::memory_order_release);
            live_.store(static_cast<std::uint64_t>(frame),std::memory_order_release);
            if(frame)setParamNormalized(ui::telemetryId,ui::packTelemetry(ui::unpackLive(static_cast<std::uint64_t>(frame)).pitch));
            return kResultOk;
        }
        return EditController::notify(msg);
    }
    bool audition(unsigned note){
        auto msg=owned(allocateMessage());if(!msg||note>127)return false;
        msg->setMessageID("AntiVals.Audition");
        if(msg->getAttributes()->setInt("note",note)!=kResultOk)return false;
        return sendMessage(msg)==kResultOk;
    }
    bool linked()const noexcept{return link_.linked();}
    std::wstring linkCode(bool create){
        try{
            if(create&&!link_.linked()){
                if(!link_.create(currentConfig()))return {};
                if(!startLinkTimer()){leaveLink();return {};}
            }
            return link_.code();
        }catch(...){return {};}
    }
    bool joinLink(const std::wstring& code){
        if(!getComponentHandler())return false;
        try{
            if(!link_.join(code))return false;
            if(!startLinkTimer()){leaveLink();return false;}
            onTimer(linkTimer_.get());return true;
        }catch(...){leaveLink();return false;}
    }
    void leaveLink()noexcept{
        if(linkTimer_){linkTimer_->stop();linkTimer_=nullptr;}
        link_.leave();linkDrag_=false;
    }
    void publishLink(const Config& before){
        if(link_.linked()&&!receiving_)try{link_.publish(before,currentConfig());}catch(...){}
    }
    void linkDrag(bool active)noexcept{linkDrag_=active;}
    ui::Workflow& workflow()noexcept{return workflow_;}
    NativeTelemetry poll(){if(getPeer())sendMessageID("AntiVals.Poll");return {live_.load(std::memory_order_acquire),orbPacket_.load(std::memory_order_acquire),musicPacket_.load(std::memory_order_acquire)};}
    IPlugView* PLUGIN_API createView(FIDString name)override{
        return name&&std::strcmp(name,ViewType::kEditor)==0?createNativeEditor(this):nullptr;
    }
private:
    Config currentConfig(){
        Config c;for(const auto& p:parameterSchema)c.set(p.id,plain(p,getParamNormalized(static_cast<ParamID>(p.id))));return c;
    }
    bool startLinkTimer(){
        if(linkTimer_)return true;
        linkTimer_=owned(Timer::create(this,100));return bool(linkTimer_);
    }
    void onTimer(Timer*)override{
        if(linkDrag_||receiving_||!link_.linked()||!getComponentHandler())return;
        IPtr<Controller> lifetime(this);
        Config next=currentConfig();
        try{if(!link_.receive(next))return;}catch(...){return;}
        receiving_=true;
        FUnknownPtr<IComponentHandler2> group(getComponentHandler());
        const bool grouped=group&&group->startGroupEdit()==kResultOk;
        for(const auto& p:parameterSchema){
            const auto tag=static_cast<ParamID>(p.id);const auto value=normalized(p,next.get(p.id));
            if(std::abs(getParamNormalized(tag)-value)<1e-12)continue;
            beginEdit(tag);setParamNormalized(tag,value);performEdit(tag,value);endEdit(tag);
        }
        if(grouped)group->finishGroupEdit();
        workflow_.observe(currentConfig());
        receiving_=false;
    }
    InstanceLink link_;IPtr<Timer> linkTimer_;bool linkDrag_{},receiving_{};
    ui::Workflow workflow_{};
    std::atomic<std::uint64_t> live_{0},orbPacket_{0},musicPacket_{0};
};
bool nativeLinked(EditController* c){return static_cast<Controller*>(c)->linked();}
std::wstring nativeLinkCode(EditController* c,bool create){return static_cast<Controller*>(c)->linkCode(create);}
bool nativeJoinLink(EditController* c,const std::wstring& code){return static_cast<Controller*>(c)->joinLink(code);}
void nativeLeaveLink(EditController* c){static_cast<Controller*>(c)->leaveLink();}
void nativePublishLink(EditController* c,const Config& before){static_cast<Controller*>(c)->publishLink(before);}
void nativeLinkDrag(EditController* c,bool active){static_cast<Controller*>(c)->linkDrag(active);}
bool nativeAudition(EditController* c,unsigned note){return static_cast<Controller*>(c)->audition(note);}
ui::Workflow& nativeWorkflow(EditController* c){return static_cast<Controller*>(c)->workflow();}
NativeTelemetry requestNativeTelemetry(EditController* c){return static_cast<Controller*>(c)->poll();}
}
using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace antivals::host;
BEGIN_FACTORY_DEF("ArSonMiX","https://github.com/masarray/antivals","")
DEF_CLASS2(INLINE_UID_FROM_FUID(processorId),PClassInfo::kManyInstances,kVstAudioEffectClass,
           "AntiVals Audition",Vst::kDistributable,"Fx|Pitch Shift","0.1.0",kVstVersionString,Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(controllerId),PClassInfo::kManyInstances,kVstComponentControllerClass,
           "AntiVals Audition Controller",0,"","0.1.0",kVstVersionString,Controller::create)
END_FACTORY
