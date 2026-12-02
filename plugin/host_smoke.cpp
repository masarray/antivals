#define NOMINMAX
#include <windows.h>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
#include "base/source/fobject.h"
#include "../model/editor_vm.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace antivals;
namespace {
void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
class Handler final:public FObject,public IComponentHandler {
public:
 int begins{},edits{},ends{};
 tresult PLUGIN_API beginEdit(ParamID)override{++begins;return kResultOk;}
 tresult PLUGIN_API performEdit(ParamID,ParamValue)override{++edits;return kResultOk;}
 tresult PLUGIN_API endEdit(ParamID)override{++ends;return kResultOk;}
 tresult PLUGIN_API restartComponent(int32)override{return kResultOk;}
 OBJ_METHODS(Handler,FObject)
 DEFINE_INTERFACES
 DEF_INTERFACE(IComponentHandler)
 END_DEFINE_INTERFACES(FObject)
 REFCOUNT_METHODS(FObject)
};
}
int main(int argc,char** argv){
 check(argc==2,"bundle path");
 std::string error;auto module=VST3::Hosting::Module::create(argv[1],error);
 if(!module)std::cerr<<error<<'\n';
 check(bool(module),"load binary");
 auto& factory=module->getFactory();
 IPtr<IComponent> component;IPtr<IEditController> controller;
 for(const auto& info:factory.classInfos()){
  if(info.category()==kVstAudioEffectClass)component=factory.createInstance<IComponent>(info.ID());
  if(info.category()==kVstComponentControllerClass)controller=factory.createInstance<IEditController>(info.ID());
 }
 check(component&&controller,"create processor and controller");
 auto host=owned(new HostApplication);
 check(component->initialize(host.get())==kResultOk,"processor initialize");
 check(controller->initialize(host.get())==kResultOk,"controller initialize");
 FUnknownPtr<IAudioProcessor> audio(component.get());check(bool(audio),"processor interface");
 SpeakerArrangement in=SpeakerArr::kMono,out=SpeakerArr::kMono;
 check(audio->setBusArrangements(&in,1,&out,1)==kResultTrue,"mono arrangement");
 ProcessSetup setup{kRealtime,kSample32,256,48000};
 check(audio->setupProcessing(setup)==kResultOk,"setup");
 check(component->activateBus(kAudio,kInput,0,true)==kResultOk,"input activate");
 check(component->activateBus(kAudio,kOutput,0,true)==kResultOk,"output activate");
 check(component->setActive(true)==kResultOk,"active");
 check(audio->setProcessing(true)==kResultOk,"processing");
 check(audio->getLatencySamples()==1536,"latency");
 std::array<float,256> input{},output{};
 float* ip=input.data();float* op=output.data();
 AudioBusBuffers ib{},ob{};ib.numChannels=ob.numChannels=1;ib.channelBuffers32=&ip;ob.channelBuffers32=&op;
 ParameterChanges changes(1);
 ProcessData data{};data.processMode=kRealtime;data.symbolicSampleSize=kSample32;data.numSamples=256;data.numInputs=data.numOutputs=1;data.inputs=&ib;data.outputs=&ob;data.outputParameterChanges=&changes;
 unsigned packets=0;ui::Telemetry last{};
 for(int block=0;block<188;++block){
  for(int i=0;i<256;++i)input[i]=float(.5*std::sin(2*std::numbers::pi*225*(block*256+i)/48000.));
  changes.clearQueue();check(audio->process(data)==kResultOk,"process");
  for(float v:output)check(std::isfinite(v),"finite output");
  for(int32 q=0;q<changes.getParameterCount();++q){
   auto* queue=changes.getParameterData(q);if(queue->getParameterId()!=ui::telemetryId)continue;
   for(int32 j=0;j<queue->getPointCount();++j){int32 offset{};ParamValue value{};check(queue->getPoint(j,offset,value)==kResultOk,"telemetry point");last=ui::unpackTelemetry(value);controller->setParamNormalized(ui::telemetryId,value);++packets;}
  }
 }
 check(packets>=18&&packets<=22&&last.note>=0,"coalesced voiced telemetry");
 auto handler=owned(new Handler);check(controller->setComponentHandler(handler.get())==kResultOk,"handler");
 HWND parent=CreateWindowExW(0,L"STATIC",L"AntiVals host smoke",WS_OVERLAPPEDWINDOW,0,0,1120,760,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
 check(parent!=nullptr,"parent HWND");
 DWORD gdi0=0,user0=0;
 for(int cycle=0;cycle<21;++cycle){
  auto view=owned(controller->createView(ViewType::kEditor));check(bool(view),"create view");
  check(view->attached(parent,kPlatformTypeHWND)==kResultTrue,"native attach");
  HWND child=GetWindow(parent,GW_CHILD);check(child!=nullptr,"native child HWND");
  RECT rect{};GetClientRect(child,&rect);check(rect.right==ui::width&&rect.bottom==ui::height,"editor dimensions");
  if(cycle==0){
   const auto speed=static_cast<ParamID>(ParameterId::Speed);const auto before=controller->getParamNormalized(speed);
   SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(139,295));
   SendMessageW(child,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(139,255));
   SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(139,255));
   check(controller->getParamNormalized(speed)>before,"dial drag");
   const auto mask=static_cast<ParamID>(ParameterId::ManualMask);const auto maskBefore=int(ui::denormalize(ParameterId::ManualMask,controller->getParamNormalized(mask)));
   SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(84,665));SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(84,665));
   check(int(ui::denormalize(ParameterId::ManualMask,controller->getParamNormalized(mask)))==(maskBefore^1),"keyboard toggle");
   check(handler->begins==2&&handler->ends==2&&handler->edits>=2,"host gestures");
  }
  SendMessageW(child,WM_TIMER,1,0);
  check(view->removed()==kResultTrue,"native remove");
  check(!IsWindow(child)&&!GetWindow(parent,GW_CHILD),"child destroyed");
  view=nullptr;
  if(cycle==0){gdi0=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);user0=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);}
 }
 const auto gdi=int(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS))-int(gdi0);
 const auto user=int(GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS))-int(user0);
 check(gdi<=4&&user<=4,"GUI handle growth after warmup");
 DestroyWindow(parent);controller->setComponentHandler(nullptr);
 audio->setProcessing(false);component->setActive(false);controller->terminate();component->terminate();
 std::cout<<"host smoke: 21 editor cycles, gestures="<<handler->edits<<", telemetry packets="<<packets<<", last note="<<last.note<<", GDI delta="<<gdi<<", USER delta="<<user<<'\n';
}
