#include "engine_core.hpp"
#include "native_editor.hpp"
#include "../model/editor_vm.hpp"
#include <cstring>
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/base/ustring.h"
#include "base/source/fstreamer.h"
#include <array>
#include <atomic>
#include <cmath>

namespace antivals::host {
using namespace Steinberg;
using namespace Steinberg::Vst;
static const FUID processorId(0x79BE28AD,0x96D34CF2,0xB1098F21,0x63D3DBA1);
static const FUID controllerId(0xA0C279E3,0x10664DCA,0xB1909946,0x4E03383B);
constexpr auto parameterCount=parameterSchema.size();
constexpr int32 stateMagic=0x41564C31; // AVL1, provisional audition ABI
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
    if(!io.readInt32(magic)||magic!=stateMagic)return false;
    Config temporary;
    for(auto& p:parameterSchema){double v=0;if(!io.readDouble(v)||!temporary.set(p.id,v))return false;}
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
        addAudioInput(STR16("Mono Vocal"),SpeakerArr::kMono);
        addAudioOutput(STR16("Mono Vocal"),SpeakerArr::kMono);
        addEventInput(STR16("MIDI Targets"),16);
        return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in,int32 ni,SpeakerArrangement* out,int32 no)override{
        if(!in||!out||ni!=1||no!=1||in[0]!=SpeakerArr::kMono||out[0]!=SpeakerArr::kMono)return kResultFalse;
        return AudioEffect::setBusArrangements(in,ni,out,no);
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size)override{return size==kSample32?kResultTrue:kResultFalse;}
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup)override{
        if(setup.symbolicSampleSize!=kSample32||!engine_.prepare(setup.sampleRate))return kResultFalse;
        return AudioEffect::setupProcessing(setup);
    }
    tresult PLUGIN_API setActive(TBool active)override{
        if(active){engine_.reset();telemetrySamples_=0;}
        return AudioEffect::setActive(active);
    }
    tresult PLUGIN_API setProcessing(TBool active)override{
        if(active){engine_.reset();telemetrySamples_=0;}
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
        if(data.numSamples>0&&data.numInputs==1&&data.numOutputs==1&&data.inputs&&data.outputs&&
           data.inputs[0].numChannels==1&&data.outputs[0].numChannels==1&&
           data.inputs[0].channelBuffers32&&data.outputs[0].channelBuffers32&&
           data.outputs[0].channelBuffers32[0]){
            const auto* input=data.inputs[0].channelBuffers32[0];
            auto* output=data.outputs[0].channelBuffers32[0];
            const bool silent=!input||(data.inputs[0].silenceFlags&1);
            bool outputSilent=true;
            for(int32 i=0;i<data.numSamples;++i){
                if(count||eventValid)apply(i);
                const float x=silent?0.f:input[i];
                const float y=engine_.push(x);output[i]=y;outputSilent&=y==0;
            }
            data.outputs[0].silenceFlags=outputSilent?1:0;
        }else if(data.numSamples>0&&(data.numInputs!=0||data.numOutputs!=0))return kResultFalse;
        apply(data.numSamples);
        // One host observation every ~50ms. No direct DSP/UI object coupling.
        telemetrySamples_+=static_cast<unsigned>(data.numSamples);
        if(data.numSamples>0&&telemetrySamples_>=static_cast<unsigned>(processSetup.sampleRate/20)){
            telemetrySamples_=0;const auto& o=engine_.latest();int note=-1;
            if(o.voiced&&std::isfinite(o.inputHz)&&o.inputHz>0){
                const double m=69+12*std::log2(o.inputHz/engine_.config().get(ParameterId::Reference));
                if(std::isfinite(m)&&m>=0&&m<=127)note=int(std::lround(m));
            }
            if(data.outputParameterChanges){
                int32 index=0,point=0;auto* queue=data.outputParameterChanges->addParameterData(ui::telemetryId,index);
                if(queue)queue->addPoint(data.numSamples-1,ui::packTelemetry({note,int(std::lround(o.commandCents)),++telemetrySequence_}),point);
            }
        }
        if(changed)applied_.write(engine_.config());
        if(restoredState)consumed_.store(rev);
        return kResultOk;
    }
private:
    unsigned telemetrySamples_{},telemetrySequence_{};
    EngineCore engine_{};
    ConfigSnapshot pending_{},applied_{};
    std::atomic<std::uint64_t> consumed_{0};
};
class Controller final:public EditController {
public:
    static FUnknown* create(void*){return static_cast<IEditController*>(new Controller);}
    tresult PLUGIN_API initialize(FUnknown* context)override{
        const auto r=EditController::initialize(context);if(r!=kResultOk)return r;
        for(const auto& p:parameterSchema){
            const auto id=static_cast<ParamID>(p.id);
            if(p.id==ParameterId::Source){
                auto* list=new StringListParameter(STR16("Pitch Target Source"),id);
                list->appendString(STR16("Manual"));list->appendString(STR16("Listen (manual fallback)"));
                list->appendString(STR16("Music (manual fallback)"));list->appendString(STR16("MIDI Targets"));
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
    tresult PLUGIN_API setComponentState(IBStream* stream)override{
        Config c;if(!readConfig(stream,c))return kResultFalse;
        for(auto& p:parameterSchema)setParamNormalized(static_cast<ParamID>(p.id),normalized(p,c.get(p.id)));
        return kResultOk;
    }
    IPlugView* PLUGIN_API createView(FIDString name)override{
        return name&&std::strcmp(name,ViewType::kEditor)==0?createNativeEditor(this):nullptr;
    }
};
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
