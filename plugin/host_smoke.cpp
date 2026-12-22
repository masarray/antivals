#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <chrono>
#include <algorithm>
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/gui/iplugview.h"
#include "base/source/fobject.h"
#include "public.sdk/source/common/memorystream.h"
#include "../model/editor_vm.hpp"
#include "../tests/music_fixture.hpp"
#include <array>
#include <bit>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace antivals;
namespace {
void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
std::uint64_t privateBytes(){
 PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);
 check(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=FALSE,"process memory metrics");
 return static_cast<std::uint64_t>(m.PrivateUsage);
}
class OrbRelay final:public FObject,public IConnectionPoint {
public:
 IConnectionPoint* peer{};std::uint64_t orb{},music{};unsigned frames{};
 tresult PLUGIN_API connect(IConnectionPoint* p)override{peer=p;return kResultOk;}
 tresult PLUGIN_API disconnect(IConnectionPoint*)override{peer=nullptr;return kResultOk;}
 tresult PLUGIN_API notify(IMessage* msg)override{
  if(msg&&msg->getMessageID()&&std::strcmp(msg->getMessageID(),"AntiVals.Live")==0){
   int64 v{};if(msg->getAttributes()->getInt("orb",v)==kResultOk){orb=std::bit_cast<std::uint64_t>(v);++frames;}
   if(msg->getAttributes()->getInt("music",v)==kResultOk)music=static_cast<std::uint64_t>(v);
  }
  return peer?peer->notify(msg):kResultFalse;
 }
 OBJ_METHODS(OrbRelay,FObject)
 DEFINE_INTERFACES
 DEF_INTERFACE(IConnectionPoint)
 END_DEFINE_INTERFACES(FObject)
 REFCOUNT_METHODS(FObject)
};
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
 FUnknownPtr<IConnectionPoint> processorPeer(component.get()),controllerPeer(controller.get());
 check(processorPeer&&controllerPeer,"connection point");
 auto relay=owned(new OrbRelay);relay->connect(controllerPeer);
 check(processorPeer->connect(relay.get())==kResultOk&&controllerPeer->connect(processorPeer)==kResultOk,"connect peers");
 FUnknownPtr<IAudioProcessor> audio(component.get());check(bool(audio),"processor interface");
 SpeakerArrangement in=SpeakerArr::kMono,out=SpeakerArr::kMono;
 check(audio->setBusArrangements(&in,1,&out,1)==kResultTrue,"mono arrangement");
 in=out=SpeakerArr::kStereo;check(audio->setBusArrangements(&in,1,&out,1)==kResultTrue,"ArSonMix stereo arrangement");
 SpeakerArrangement disabledAux[]{SpeakerArr::kStereo,SpeakerArr::kEmpty};
 check(audio->setBusArrangements(disabledAux,2,&out,1)==kResultTrue,"JUCE disabled auxiliary layout");
 check(component->activateBus(kAudio,kInput,1,false)==kResultOk,"aux disabled");
 ProcessSetup setup{kRealtime,kSample32,256,48000};
 check(audio->setupProcessing(setup)==kResultOk,"setup");
 check(component->activateBus(kAudio,kInput,0,true)==kResultOk,"input activate");
 check(component->activateBus(kAudio,kOutput,0,true)==kResultOk,"output activate");
 check(component->setActive(true)==kResultOk,"active");
 check(audio->setProcessing(true)==kResultOk,"processing");
 check(audio->getLatencySamples()==384,"latency");
 std::array<float,256> input{},output{},rightIn{},rightOut{};
 float* ip[]{input.data(),rightIn.data()};float* op[]{output.data(),rightOut.data()};
 AudioBusBuffers ib{},ob{};ib.numChannels=ob.numChannels=2;ib.channelBuffers32=ip;ob.channelBuffers32=op;
 ParameterChanges changes(1);
 ProcessData data{};data.processMode=kRealtime;data.symbolicSampleSize=kSample32;data.numSamples=256;data.numInputs=data.numOutputs=1;data.inputs=&ib;data.outputs=&ob;data.outputParameterChanges=&changes;
 // Test reported latency against actual impulse, including the fractional
 // 44.1k sample rounding. No host buffer/PDC compensation in this harness.
 for(double rate:{44100.,48000.,96000.}){
   check(audio->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"PDC stop");
   ProcessSetup pdcSetup{kRealtime,kSample32,256,rate};
   check(audio->setupProcessing(pdcSetup)==kResultOk&&component->setActive(true)==kResultOk&&audio->setProcessing(true)==kResultOk,"PDC prepare");
   const auto latency=static_cast<unsigned>(std::ceil(.008*rate));
   check(audio->getLatencySamples()==latency,"reported latency");
   ParameterChanges bypass(1);int32 q{},index{};
   auto* queue=bypass.addParameterData(static_cast<ParamID>(ParameterId::Amount),q);
   check(queue&&queue->addPoint(0,0,index)==kResultOk,"dry PDC amount");
   data.inputParameterChanges=&bypass;data.outputParameterChanges=nullptr;
   for(unsigned block=0;block<5;++block){
     input.fill(0);rightIn.fill(0);if(!block){input[0]=.5f;rightIn[0]=-.5f;}
     check(audio->process(data)==kResultOk,"PDC impulse");
     data.inputParameterChanges=nullptr;
     for(unsigned i=0;i<256;++i){const float expected=block*256+i==latency?.5f:0;
        check(output[i]==expected&&rightOut[i]==-expected,"exact declared PDC impulse");}
   }
   std::cout<<"PDC rate="<<rate<<" samples="<<latency<<" exact impulse PASS\n";
 }
 check(audio->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"restore rate stop");
 check(audio->setupProcessing(setup)==kResultOk&&component->setActive(true)==kResultOk&&audio->setProcessing(true)==kResultOk,"restore rate prepare");
 ParameterChanges defaultAmount(1);int32 aq{},ap{};
 auto* amount=defaultAmount.addParameterData(static_cast<ParamID>(ParameterId::Amount),aq);
 check(amount&&amount->addPoint(0,.85,ap)==kResultOk,"restore amount");
 data.inputParameterChanges=&defaultAmount;data.outputParameterChanges=&changes;
 unsigned packets=0;ui::Telemetry last{};
 for(int block=0;block<188;++block){
  for(int i=0;i<256;++i)input[i]=float(.5*std::sin(2*std::numbers::pi*225*(block*256+i)/48000.));
  for(int i=0;i<256;++i)rightIn[i]=-input[i];
  changes.clearQueue();check(audio->process(data)==kResultOk,"process");data.inputParameterChanges=nullptr;
  for(int i=0;i<256;++i)check(std::isfinite(output[i])&&std::isfinite(rightOut[i])&&std::abs(output[i]+rightOut[i])<1e-6,"finite linked anti-phase output");
  for(int32 q=0;q<changes.getParameterCount();++q){
   auto* queue=changes.getParameterData(q);if(queue->getParameterId()!=ui::telemetryId)continue;
   for(int32 j=0;j<queue->getPointCount();++j){int32 offset{};ParamValue value{};check(queue->getPoint(j,offset,value)==kResultOk,"telemetry point");last=ui::unpackTelemetry(value);controller->setParamNormalized(ui::telemetryId,value);++packets;}
  }
 }
 check(packets>=18&&packets<=22&&last.note>=0,"coalesced voiced telemetry");
 auto handler=owned(new Handler);check(controller->setComponentHandler(handler.get())==kResultOk,"handler");
 HWND parent=CreateWindowExW(0,L"STATIC",L"AntiVals host smoke",WS_OVERLAPPEDWINDOW,0,0,1120,760,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
 check(parent!=nullptr,"parent HWND");
 const auto closedBytes=privateBytes();std::uint64_t openBytes=0,afterWarmBytes=0;
 DWORD gdi0=0,user0=0; double hardHz=0,maxStereoDelta=0;
 for(int cycle=0;cycle<21;++cycle){
  auto view=owned(controller->createView(ViewType::kEditor));check(bool(view),"create view");
  check(view->attached(parent,kPlatformTypeHWND)==kResultTrue,"native attach");
  HWND child=GetWindow(parent,GW_CHILD);check(child!=nullptr,"native child HWND");
  RECT rect{};GetClientRect(child,&rect);check(rect.right==ui::width&&rect.bottom==ui::height,"editor dimensions");
  if(cycle==0){
   // Time actual native HWND paint (host harness, no physical compositor/audio device).
   SendMessageW(child,WM_TIMER,1,0);InvalidateRect(child,nullptr,FALSE);SendMessageW(child,WM_PAINT,0,0);
   openBytes=privateBytes();
   std::array<double,120> paintMs{};
   for(auto& ms:paintMs){
    InvalidateRect(child,nullptr,FALSE);
    auto start=std::chrono::steady_clock::now();SendMessageW(child,WM_PAINT,0,0);
    ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
   }
   std::sort(paintMs.begin(),paintMs.end());
   std::cout<<"native paint median_ms="<<paintMs[60]<<" p95_ms="<<paintMs[113]<<" max_ms="<<paintMs.back()<<'\n';
   const auto speed=static_cast<ParamID>(ParameterId::Speed);const auto before=controller->getParamNormalized(speed);
   SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(139,295));
   SendMessageW(child,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(139,255));
   SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(139,255));
   check(controller->getParamNormalized(speed)>before,"dial drag");
   const auto mask=static_cast<ParamID>(ParameterId::ManualMask);const auto maskBefore=int(ui::denormalize(ParameterId::ManualMask,controller->getParamNormalized(mask)));
   SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(84,665));SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(84,665));
   check(int(ui::denormalize(ParameterId::ManualMask,controller->getParamNormalized(mask)))==(maskBefore^1),"keyboard toggle");
   check(handler->begins==2&&handler->ends==2&&handler->edits>=2,"host gestures");
   const auto click=[&](int x,int y){SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(x,y));};
   const auto dragged=controller->getParamNormalized(speed);
   click(628,30);check(int(ui::denormalize(ParameterId::ManualMask,controller->getParamNormalized(mask)))==maskBefore,"undo keyboard edit");
   click(666,30);check(int(ui::denormalize(ParameterId::ManualMask,controller->getParamNormalized(mask)))==(maskBefore^1),"redo keyboard edit");
   click(773,30);check(std::abs(controller->getParamNormalized(speed)-before)<1e-9,"B snapshot original");
   click(706,30);check(std::abs(controller->getParamNormalized(speed)-dragged)<1e-9,"A snapshot independent");
   click(740,30);click(773,30);check(std::abs(controller->getParamNormalized(speed)-dragged)<1e-9,"A to B copy");
   click(706,30);
   // Save A/B, mutate inactive B, restore saved controller state. Restore
   // must not issue host edits; active component values remain authoritative.
   auto saved=owned(new MemoryStream);
   check(controller->getState(saved)==kResultOk,"save controller A/B");
   click(773,30);click(420,30);click(420,88);click(706,30);
   const int gesturesBeforeRestore=handler->edits;
   check(saved->seek(0,IBStream::kIBSeekSet,nullptr)==kResultOk&&controller->setState(saved)==kResultOk,"restore controller A/B");
   check(handler->edits==gesturesBeforeRestore,"restore does not automate");
   SendMessageW(child,WM_TIMER,1,0);click(773,30);
   check(std::abs(controller->getParamNormalized(speed)-dragged)<1e-9,"restored inactive B snapshot");
   click(706,30);
   SendMessageW(child,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(139,295));
   SendMessageW(child,WM_CHAR,L'-',0);SendMessageW(child,WM_CHAR,L'3',0);SendMessageW(child,WM_CHAR,13,0);
   check(controller->getParamNormalized(speed)==0&&controller->getParamNormalized(static_cast<ParamID>(ParameterId::HardLead))==1,"numeric negative speed");
   // Explicit same-process group link, with the receiving editor closed.
   // Drive the real editor actions; timer dispatch must apply host gestures.
   click(940,102);click(940,160); // Advanced / Create link & copy code
   check(OpenClipboard(child)!=FALSE,"group clipboard open");
   auto linkData=GetClipboardData(CF_UNICODETEXT);check(linkData!=nullptr,"group code exists");
   auto* code=static_cast<const wchar_t*>(GlobalLock(linkData));
   check(code&&GlobalSize(linkData)>=39*sizeof(wchar_t)&&code[0]==L'{'&&code[37]==L'}'&&code[38]==0,"group code format");
   GlobalUnlock(linkData);CloseClipboard();
   IPtr<IEditController> second;
   for(const auto& info:factory.classInfos())if(info.category()==kVstComponentControllerClass)second=factory.createInstance<IEditController>(info.ID());
   check(second&&second->initialize(host.get())==kResultOk,"second controller");
   auto handler2=owned(new Handler);check(second->setComponentHandler(handler2.get())==kResultOk,"second handler");
   const auto sourceId=static_cast<ParamID>(ParameterId::Source),bypassId=static_cast<ParamID>(ParameterId::Bypass);
   second->setParamNormalized(sourceId,1.);second->setParamNormalized(bypassId,1.);
   auto parent2=CreateWindowExW(0,L"STATIC",L"Group receiver",WS_OVERLAPPEDWINDOW,0,0,1120,760,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
   check(parent2!=nullptr,"group parent");
   auto receiver=owned(second->createView(ViewType::kEditor));check(receiver&&receiver->attached(parent2,kPlatformTypeHWND)==kResultTrue,"group receiver attach");
   HWND child2=GetWindow(parent2,GW_CHILD);check(child2!=nullptr,"group receiver child");
   const auto click2=[&](int x,int y){SendMessageW(child2,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(child2,WM_LBUTTONUP,0,MAKELPARAM(x,y));};
   click2(940,102);click2(940,184); // Advanced / Join link from clipboard
   check(second->getParamNormalized(speed)==0&&second->getParamNormalized(static_cast<ParamID>(ParameterId::HardLead))==1,"group initial snapshot");
   check(receiver->removed()==kResultTrue,"group close receiver");receiver=nullptr;
   const auto pump=[](){const auto until=GetTickCount64()+350;while(GetTickCount64()<until){MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(5);}};
   const auto setSpeed=[&](wchar_t a,wchar_t b){SendMessageW(child,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(139,295));SendMessageW(child,WM_CHAR,a,0);SendMessageW(child,WM_CHAR,b,0);SendMessageW(child,WM_CHAR,13,0);};
   setSpeed(L'2',L'3');pump();
   check(std::abs(second->getParamNormalized(speed)-ui::normalize(ParameterId::Speed,23))<1e-9,"closed editor group sync");
   check(second->getParamNormalized(sourceId)==1&&second->getParamNormalized(bypassId)==1,"local source and bypass preserved");
   check(handler2->edits>0&&handler2->begins==handler2->ends,"group receiver host gestures");
   receiver=owned(second->createView(ViewType::kEditor));check(receiver&&receiver->attached(parent2,kPlatformTypeHWND)==kResultTrue,"group reopen");
   child2=GetWindow(parent2,GW_CHILD);click2(940,102);click2(940,184); // Leave
   setSpeed(L'3',L'1');pump();
   check(std::abs(second->getParamNormalized(speed)-ui::normalize(ParameterId::Speed,23))<1e-9,"leave stops sync");
   check(receiver->removed()==kResultTrue,"group receiver remove");receiver=nullptr;
   second->setComponentHandler(nullptr);second->terminate();second=nullptr;DestroyWindow(parent2);
   click(940,102);click(940,184); // Leave original group
   std::cout<<"group create/join/closed-editor sync/local isolation/leave PASS\n";
   click(420,30);click(420,88); // Hard Tune, second row of nonmodal popup
   check(controller->getParamNormalized(speed)==0&&controller->getParamNormalized(static_cast<ParamID>(ParameterId::Amount))==1,"functional Hard Tune popup");
   click(410,102);click(405,135); // chromatic mask
   check(controller->getParamNormalized(mask)==1,"functional scale popup");
   for(int i=0;i<7;++i){if(ui::whiteNotes[i]==9)continue;auto r=ui::whiteKey(i);click(r.x+r.w/2,r.y+95);}
   for(int i=0;i<5;++i){auto r=ui::blackKey(i);click(r.x+r.w/2,r.y+25);}
   check(int(ui::denormalize(ParameterId::ManualMask,controller->getParamNormalized(mask)))==(1<<9),"A-only keyboard mask");
   ParameterChanges inputs(int(parameterSchema.size()));
   for(auto& p:parameterSchema){int32 q=0,k=0;const auto id=static_cast<ParamID>(p.id);auto* queue=inputs.addParameterData(id,q);check(queue&&queue->addPoint(0,controller->getParamNormalized(id),k)==kResultOk,"host automation queue");}
   data.inputParameterChanges=&inputs;data.outputParameterChanges=nullptr;
   const double oldPacket=controller->getParamNormalized(ui::telemetryId);
   int crossings=0,observed=0;float previous=0;
   for(int block=0;block<376;++block){
      for(int i=0;i<256;++i){input[i]=float(.5*std::sin(2*std::numbers::pi*233*(block*256+i)/48000.));rightIn[i]=-input[i];}
      check(audio->process(data)==kResultOk,"stereo hard process");data.inputParameterChanges=nullptr;
      for(int i=0;i<256;++i){
          check(std::isfinite(output[i])&&std::isfinite(rightOut[i]),"hard finite");
          maxStereoDelta=std::max(maxStereoDelta,std::abs(double(output[i])+rightOut[i]));
          if(block>=188){if(previous<=0&&output[i]>0)++crossings;++observed;}previous=output[i];
      }
      if(block%10==0)SendMessageW(child,WM_TIMER,1,0);
   }
   hardHz=48000.*crossings/observed;
   check(hardHz>=215&&hardHz<=225,"loaded binary audible correction toward 220 Hz");
   check(maxStereoDelta<1e-6,"linked anti-phase stereo hard correction");
   Sleep(55);SendMessageW(child,WM_TIMER,1,0);
   const auto newPacket=controller->getParamNormalized(ui::telemetryId);
   check(newPacket!=oldPacket&&ui::unpackTelemetry(newPacket).note>=0,"live request response with output queues absent");
   ui::OrbLevels loud{},quiet{};
   check(relay->frames>0&&ui::decodeOrb(relay->orb,unsigned(relay->orb>>48),loud)&&ui::orbMean(loud,false)>.5f,"actual PCM input energy");
   input.fill(0);rightIn.fill(0);
   for(int j=0;j<30;++j)check(audio->process(data)==kResultOk,"silence drain");
   Sleep(55);SendMessageW(child,WM_TIMER,1,0);
   check(ui::decodeOrb(relay->orb,unsigned(relay->orb>>48),quiet)&&ui::orbMean(quiet,false)==0&&ui::orbMean(quiet,true)==0,"actual PCM silence decay");
   std::cout<<"orb input energy="<<ui::orbMean(loud,false)<<" output energy="<<ui::orbMean(loud,true)<<" silence=0\n";
   SendMessageW(child,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(704,665));
   float previewPeak=0;int previewCrossings=0;float previewPrevious=0;
   for(int j=0;j<42;++j){check(audio->process(data)==kResultOk,"audition process");for(float x:output){previewPeak=std::max(previewPeak,std::abs(x));if(previewPrevious<=0&&x>0)++previewCrossings;previewPrevious=x;}}
   check(previewPeak>.024&&previewPeak<.026&&previewCrossings>=87&&previewCrossings<=89&&previewPrevious==0,"audible reference A4 preview");
   std::cout<<"workflow A/B, undo/redo, numeric negative speed, reference tone peak="<<previewPeak<<" crossings="<<previewCrossings<<" PASS\n";
   // Request/response must work without forwarding output parameter queues.
   check(controllerPeer->notify(nullptr)!=kResultOk,"invalid notification rejected");
   check(controllerPeer->connect(processorPeer)!=kResultOk,"duplicate connection rejected");
   check(handler->begins==handler->ends,"all host gestures balanced");

  }
  SendMessageW(child,WM_TIMER,1,0);
  check(view->removed()==kResultTrue,"native remove");
  check(!IsWindow(child)&&!GetWindow(parent,GW_CHILD),"child destroyed");
  view=nullptr;
  if(cycle==0){afterWarmBytes=privateBytes();gdi0=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);user0=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);}
 }
 const auto gdi=int(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS))-int(gdi0);
 const auto user=int(GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS))-int(user0);
 check(gdi<=4&&user<=4,"GUI handle growth after warmup");
 std::cout<<"host_private_bytes_closed="<<closedBytes<<" open="<<openBytes<<" after_warm_close="<<afterWarmBytes<<" after_21_closes="<<privateBytes()<<'\n';
 // Exercise the actual optional reference input on the loaded binary.
 check(audio->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"stop for aux configuration");
 check(component->getBusCount(kAudio,kInput)==2,"reference bus advertised");
 SpeakerArrangement withAux[]{SpeakerArr::kStereo,SpeakerArr::kStereo};
 check(audio->setBusArrangements(withAux,2,&out,1)==kResultTrue,"aux layout");
 check(audio->setupProcessing(setup)==kResultOk&&component->activateBus(kAudio,kInput,1,true)==kResultOk,"aux setup");
 check(component->setActive(true)==kResultOk&&audio->setProcessing(true)==kResultOk,"aux activate");
 std::array<float,256> musicL{},musicR{};float* auxPtrs[]{musicL.data(),musicR.data()};
 AudioBusBuffers buses[2]{ib,{}};buses[1].numChannels=2;buses[1].channelBuffers32=auxPtrs;
 data.inputs=buses;data.numInputs=2;data.outputParameterChanges=nullptr;
 ParameterChanges guideSettings(1);int32 q=0,k=0;
 auto* source=guideSettings.addParameterData(static_cast<ParamID>(ParameterId::Source),q);
 check(source&&source->addPoint(0,ui::normalize(ParameterId::Source,2),k)==kResultOk,"follow setting");
 controller->setParamNormalized(static_cast<ParamID>(ParameterId::Source),ui::normalize(ParameterId::Source,2));
 data.inputParameterChanges=&guideSettings;
 input.fill(0);rightIn.fill(0);int sample=0;
 for(int block=0;block<1125;++block){
   for(int i=0;i<256;++i){musicL[i]=test::backingSample(48000,0,sample++);musicR[i]=-musicL[i];}
   check(audio->process(data)==kResultOk,"aux-only processing");data.inputParameterChanges=nullptr;
   for(int i=0;i<256;++i)check(output[i]==0&&rightOut[i]==0,"music is analysis-only; no leakage");
 }
 auto musicView=owned(controller->createView(ViewType::kEditor));check(musicView&&musicView->attached(parent,kPlatformTypeHWND)==kResultTrue,"reference view");
 HWND musicChild=GetWindow(parent,GW_CHILD);check(musicChild!=nullptr,"reference child");
 SendMessageW(musicChild,WM_TIMER,1,0);
 auto m=ui::unpackMusic(relay->music);check(m.routed&&m.mask==0xab5,"actual routed anti-phase C-major mask");
 int crossings=0,observed=0;float previous=0;
 for(int block=0;block<376;++block){
   for(int i=0;i<256;++i){musicL[i]=test::backingSample(48000,0,sample);musicR[i]=-musicL[i];input[i]=float(.5*std::sin(2*std::numbers::pi*321*sample++/48000.));rightIn[i]=-input[i];}
   check(audio->process(data)==kResultOk,"guided vocal processing");
   for(float v:output){if(block>=188){if(previous<=0&&v>0)++crossings;++observed;}previous=v;}
 }
 Sleep(55);SendMessageW(musicChild,WM_TIMER,1,0);
 m=ui::unpackMusic(relay->music);const double guidedHz=48000.*crossings/observed;
 check(m.following&&m.mask==0xab5&&guidedHz>326&&guidedHz<334,"reference governs actual vocal correction");
 ProcessContext ctx{};ctx.state=ProcessContext::kPlaying;ctx.sampleRate=48000;ctx.projectTimeSamples=sample;data.processContext=&ctx;
 check(audio->process(data)==kResultOk,"transport initial");
 ctx.projectTimeSamples+=480000;
 for(int i=0;i<20;++i){check(audio->process(data)==kResultOk,"seek continuity");ctx.projectTimeSamples+=256;}
 Sleep(55);SendMessageW(musicChild,WM_TIMER,1,0);
 m=ui::unpackMusic(relay->music);check(m.routed&&!m.mask&&!m.following,"transport seek invalidation");
 data.processContext=nullptr;
 data.numInputs=1;
 // A disconnected reference must not impose the saved A-only mask on
 // this E-flat-adjacent performance. Test actual aligned dry stereo PCM
 // after the short release, not just the guide's status indicator.
 for(int block=0;block<20;++block){
   for(int i=0;i<256;++i){input[i]=float(.5*std::sin(2*std::numbers::pi*321*sample++/48000.));rightIn[i]=-input[i];}
   check(audio->process(data)==kResultOk,"reference removed dry");
   if(block>=8)for(int i=0;i<256;++i){
      const float expected=float(.5*std::sin(2*std::numbers::pi*321*(sample-256+i-384)/48000.));
      check(output[i]==expected&&rightOut[i]==-expected,"route loss preserves dry 8ms PCM");
   }
 }
 Sleep(55);SendMessageW(musicChild,WM_TIMER,1,0);
 m=ui::unpackMusic(relay->music);check(!m.routed&&!m.mask&&!m.following,"missing reference suspends correction");
 check(musicView->removed()==kResultTrue,"reference view remove");musicView=nullptr;
 std::cout<<"music reference aux C-major mask=0xab5, guided output Hz="<<guidedHz<<", no leakage, route-loss aligned dry PASS\n";
 DestroyWindow(parent);controller->setComponentHandler(nullptr);
 controllerPeer->disconnect(processorPeer);processorPeer->disconnect(relay.get());relay->disconnect(controllerPeer);
 audio->setProcessing(false);component->setActive(false);controller->terminate();component->terminate();
 std::cout<<"host smoke: 21 editor cycles, gestures="<<handler->edits<<", telemetry packets="<<packets<<", last note="<<last.note<<", hard corrected Hz="<<hardHz<<", stereo delta="<<maxStereoDelta<<", GDI delta="<<gdi<<", USER delta="<<user<<'\n';
}
