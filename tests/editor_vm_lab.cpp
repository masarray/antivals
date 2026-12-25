#include "../model/editor_vm.hpp"
#include "../model/workflow.hpp"
#include "../model/session_groups.hpp"
#include "../core/reference_tone.hpp"
#include <cstdlib>
#include <iostream>
using namespace antivals;using namespace antivals::ui;
void check(bool b){if(!b)std::exit(1);}
int main(){
    for(auto& p:parameterSchema)for(double v:{p.min,p.initial,p.max})check(std::abs(denormalize(p.id,normalize(p.id,v))-v)<1e-10);
    for(int note=-1;note<=127;++note)for(int cents=-400;cents<=400;cents+=10)for(unsigned seq:{0u,1u,63u}){
        const auto t=unpackTelemetry(packTelemetry({note,cents,seq}));check(t.note==note&&t.commandCents==cents&&t.sequence==seq);}
    check(scaleMask(0,false)==0xab5&&scaleMask(4,true)==0xad5);
    check(hitKey(146,600)==1&&hitKey(146,665)==-1&&hitKey(84,665)==0);
    check(feedbackAt(139,295,true).kind==FeedbackKind::Dial);
    check(feedbackAt(941,293,true).kind==FeedbackKind::Dial);
    check(feedbackAt(146,600,true).kind==FeedbackKind::BlackKey);
    check(feedbackAt(84,665,true).kind==FeedbackKind::WhiteKey);
    check(feedbackAt(982,624,true).kind==FeedbackKind::None);
    check(feedbackAt(900,100,true).kind==FeedbackKind::Button);
    // 75% native host: new setup hit areas are 27 pixels tall, not 21.
    check(key.h==36&&source.h==40&&stabilizer.h==36&&popupRowH==32);
    for(auto r:{source,preset,key,scale,reference,advanced,undoButton,redoButton,aButton,copyButton,bButton,openPresetButton,savePresetButton,resetMask}){
        check(feedbackAt(r.x+1,r.y+1,true).kind==FeedbackKind::Button);
        check(feedbackAt(r.x+r.w-1,r.y+r.h-1,true).kind==FeedbackKind::Button);
    }
    check(feedbackAt(50,voice.y+2,true).kind==FeedbackKind::None);
    check(feedbackAt(mode.x+2,mode.y+2,true).kind==FeedbackKind::None);
    check(dialAt(139,295)==ParameterId::Speed&&dialAt(27,181)==static_cast<ParameterId>(0)&&dialAt(941,293)==ParameterId::Amount&&dialAt(941,420)==static_cast<ParameterId>(0));
    for(int c:{-400,0,400})for(int wet:{0,50,100}){
        auto f=unpackLive(packLive({{64,-24,63},c,wet,65535}));check(f.pitch.note==64&&f.pitch.commandCents==-24&&f.renderedCents==c&&f.wet==wet&&f.serial==65535);
    }
    OrbCapture cap;cap.reset(48000);OrbLevels aOrb{},bOrb{};
    for(int i=0;i<2400;++i)cap.push(.001f,-.001f,.1f,-.1f,true);
    check(decodeOrb(cap.packet(12),12,aOrb)&&!decodeOrb(cap.packet(12),13,bOrb));
    check(orbMean(aOrb,false)==0&&orbMean(aOrb,true)>.5f);
    cap.reset(48000);
    for(int i=0;i<2400;++i){float x=.02f+.5f*float(i/400)/5;cap.push(x,-x,x*.5f,-x*.5f,true);}
    check(decodeOrb(cap.packet(13),13,bOrb)&&bOrb[0]<bOrb[5]&&orbMean(bOrb,false)>orbMean(bOrb,true));
    check(smoothOrb(aOrb,bOrb,.016f)&&aOrb[0]<bOrb[0]);
    const OrbLevels idle{};
    RibbonMotion motion;
    for(int i=0;i<60;++i)motion.advance(idle,0,0,trailStep);
    const auto quiet=motion.at(0);check(quiet.activity==0&&quiet.phase!=0);
    motion.advance(idle,0,0,trailStep);check(motion.at(1)==quiet&&motion.at(0)!=quiet);
    float idleRange=0,activeRange=0;
    const auto range=[](const RibbonPose& p){
        const RingGeometry g(p);float lo=1000,hi=0;
        const auto first=g.point(0),last=g.point(ribbonSegments);check(first.x==last.x&&first.y==last.y);
        for(int i=0;i<=ribbonSegments;++i){const auto v=g.point(i);const float r=std::hypot((v.x-ringX)/ringAspect,v.y-ringY);
            check(std::isfinite(r)&&r>=75&&r<=149);lo=std::min(lo,r);hi=std::max(hi,r);}
        return hi-lo;
    };
    idleRange=range(motion.at(0));check(idleRange>6&&idleRange<15);
    const auto initialIdle=RingGeometry(motion.at(0)).point(0);
    for(int i=0;i<120;++i)motion.advance(idle,0,0,trailStep);
    const auto laterIdle=RingGeometry(motion.at(0)).point(0);
    check(std::hypot(laterIdle.x-initialIdle.x,laterIdle.y-initialIdle.y)>1.f);
    check(motion.at(0).activity==0);
    check(ribbonPaintInterval(idlePaintMs,idle,idle,false,true)==idlePaintMs);
    check(ribbonPaintInterval(idlePaintMs,idle,bOrb,false,true)==activePaintMs);
    check(ribbonPaintInterval(activePaintMs,idle,idle,false,true)==idlePaintMs);
    check(ribbonPaintInterval(activePaintMs,bOrb,bOrb,true,false)==hiddenPaintMs);
    check(ribbonPaintInterval(hiddenPaintMs,idle,idle,true,true)==activePaintMs);
    // Measure full oval bounds, rather than one cardinal ray that moves
    // inside the fluid contour. Maintain the approved landscape silhouette.
    { RibbonMotion breathing=motion;
      for(int step=0;step<800;++step){
          breathing.advance(idle,0,0,trailStep);if(step%60)continue;
          const RingGeometry g(breathing.at(0));float x0=1e4f,x1=-1e4f,y0=1e4f,y1=-1e4f;
          for(int i=0;i<ribbonSegments;++i){const auto p=g.point(i);x0=std::min(x0,p.x);x1=std::max(x1,p.x);y0=std::min(y0,p.y);y1=std::max(y1,p.y);}
          const float aspect=(x1-x0)/(y1-y0);check(aspect>1.44f&&aspect<1.68f);
      }
    }
    motion.advance(bOrb,-80,.9f,trailStep);const auto first=motion.at(0);
    motion.advance(bOrb,-80,.9f,trailStep);check(motion.at(1)==first&&motion.at(0)!=first);
    for(int i=0;i<120;++i){motion.advance(bOrb,-80,.9f,trailStep);activeRange=std::max(activeRange,range(motion.at(0)));}
    check(activeRange>idleRange*2.5);
    unsigned activeTrails=0;
    for(unsigned age=0;age<trailCount;++age){check(motion.at(age).activity>0);activeTrails+=ringOpacity(motion.at(age),age)>=.018f;}
    check(activeTrails>=17&&activeTrails<=drawnTrailCount);
    for(unsigned i=0;i<trailCount+2;++i)motion.advance(idle,0,0,trailStep);
    for(unsigned i=0;i<trailCount;++i)check(motion.at(i).activity==0);
    check(ringOpacity(motion.at(0),0)>.5f&&ringOpacity(motion.at(4),4)>.1f);
    unsigned idleTrails=0;
    for(unsigned age=0;age<trailCount;++age)idleTrails+=ringOpacity(motion.at(age),age)>=.018f;
    check(idleTrails>=8&&idleTrails<activeTrails&&ribbonPaintBudget<25*ribbonSegments);
    check(ringTrailScale(motion.at(0),0)==1.f&&ringTrailScale(motion.at(trailCount-1),trailCount-1)<.85f&&ringTrailScale(motion.at(trailCount-1),trailCount-1)>.75f);
    check(ringStroke(0)>ringStroke(2)&&ringStroke(2)>=1.8f&&ringStroke(18)>=1.5f);
    check(ringHaloOpacity(motion.at(0),0)>.25f&&ringHaloOpacity(motion.at(4),4)>0&&ringHaloOpacity(motion.at(12),12)==0);
    std::cout<<"Orb filaments idle="<<idleTrails<<", active="<<activeTrails<<", max submitted segments="<<ribbonPaintBudget<<'\\n';
    std::cout<<"Circular trail: idle radial span="<<idleRange<<", active radial span="<<activeRange<<" px; delayed pose identity and closure PASS\n";
    EnergyHistory history;
    history.append(bOrb);
    check(history.nonzero>0&&history.at(0,EnergyHistory::columns-1)==unsigned(std::lround(bOrb[5]*15)));
    check(history.at(1,EnergyHistory::columns-1)==unsigned(std::lround(bOrb[11]*15)));
    check(history.smoothAt(0,EnergyHistory::columns-1)>0&&history.smoothAt(0,0)==0);
    check(majorRootForMask(scaleMask(4,true))==7&&majorRootForMask(4095)==-1);
    { EditorState e;KeyPanelTracker tracker;check(tracker.observe(e)==KeyPanel{4095,KeyPanelMode::Manual});
      e.config.set(ParameterId::ManualMask,scaleMask(0,false));
      check(tracker.observe(e)==KeyPanel{scaleMask(0,false),KeyPanelMode::Manual});
      e.config.set(ParameterId::Source,2);
      check(tracker.observe(e).mode==KeyPanelMode::Unavailable);
      e.music={0,1,false,false,true};check(tracker.observe(e).mode==KeyPanelMode::ChooseMusic);
      e.music.routed=true;check(tracker.observe(e).mode==KeyPanelMode::Listening);
      e.music.mask=scaleMask(7,false);check(tracker.observe(e).mode==KeyPanelMode::Listening);
      e.fresh=true;check(tracker.observe(e).mode==KeyPanelMode::Listening);
      e.music.following=true;const auto detectedKey=tracker.observe(e);
      check(detectedKey==KeyPanel{scaleMask(7,false),KeyPanelMode::Music});
      e.music.following=false;check(tracker.observe(e)==detectedKey); // no vocal-breath flicker
      e.music.mask=scaleMask(2,false);check(tracker.observe(e).mode==KeyPanelMode::Listening);
      e.music.following=true;check(tracker.observe(e)==KeyPanel{scaleMask(2,false),KeyPanelMode::Music});
      e.music.mask=0;check(tracker.observe(e).mode==KeyPanelMode::Listening);
      e.config.set(ParameterId::Source,3);check(tracker.observe(e).mode==KeyPanelMode::Midi);
      e.config.set(ParameterId::Source,0);check(tracker.observe(e).mask==scaleMask(0,false));
    }
    history.gap(1);check(history.at(0,EnergyHistory::columns-1)==0&&history.nonzero>0);
    for(unsigned i=0;i<EnergyHistory::columns;++i)history.push(0,0);
    check(history.nonzero==0&&history.head==0);
    auto empty=history;history.append(idle);check(history==empty);
    for(int ms:{0,1,3,20,25,45,100,200,-1}){
        const auto p=packLive({{64,-24,63},-21,90,65535,ms});
        check((p>>63)==0&&unpackLive(p).effectiveSpeedMs==ms);
    }
    const MusicFrame music{0xab5,65535,true,true,true};check(unpackMusic(packMusic(music))==music);
    ReferenceTone tone;tone.prepare(48000);check(tone.start(69,440));
    check(tone.push()==0);float peak=0;int crossings=0;float prev=0;
    for(int i=1;i<9600;++i){const float x=tone.push();peak=std::max(peak,std::abs(x));if(prev<=0&&x>0)++crossings;prev=x;}
    check(peak<=.02501f&&peak>.024f&&crossings>=87&&crossings<=89&&prev==0&&tone.push()==0);
    Config before,after,third,loaded;
    check(after.set(ParameterId::Speed,12)&&third.set(ParameterId::Amount,27));
    Workflow work;work.observe(before);work.commit(before,after);
    check(work.canUndo()&&work.undo(after,loaded)&&equalConfig(loaded,before));
    check(work.canRedo()&&work.redo(before,loaded)&&equalConfig(loaded,after));
    check(equalConfig(work.select(1,after),before));work.commit(before,third);
    check(equalConfig(work.select(0,third),after));work.copyToOther(after);
    check(equalConfig(work.select(1,after),after));
    const auto persisted=work.save(after);Workflow reloaded;check(reloaded.restore(persisted));
    check(reloaded.active()==work.active()&&equalConfig(reloaded.select(1-reloaded.active(),after),after));
    auto invalid=persisted;invalid.active=2;check(!reloaded.restore(invalid));
    work.commit(after,third);work.observe(before);check(!work.canUndo()&&!work.canRedo());
    for(int i=0;i<80;++i){Config next=before;next.set(ParameterId::Speed,i);work.commit(before,next);before=next;}
    int undos=0;while(work.undo(before,loaded)){before=loaded;++undos;}check(undos==32);
    check(third.set(ParameterId::HardLead,2));
    const auto encoded=encodePreset(third);check(decodePreset(encoded,loaded)&&equalConfig(loaded,third));
    const auto saved=loaded;check(!decodePreset(encoded+"bad",loaded)&&equalConfig(loaded,saved));
    check(!decodePreset("AntiValsPreset 1\n1 nan\n",loaded));
    std::string legacy="AntiValsPreset 1\n";for(std::size_t i=0;i<legacyParameterCount;++i)legacy+=std::to_string(i+1)+" "+std::to_string(parameterSchema[i].initial)+"\n";
    check(decodePreset(legacy,loaded)&&loaded.get(ParameterId::HardLead)==0);
    double number{};check(parseNumber("-65.5",ParameterId::Sustain,number)&&number==-65.5);
    check(!parseNumber("12ms",ParameterId::Speed,number)&&!parseNumber("201",ParameterId::Speed,number));
    SessionGroups sessionA,sessionB;Config member,leader;
    leader.set(ParameterId::Speed,3);leader.set(ParameterId::ManualMask,0xab5);leader.set(ParameterId::Bypass,1);leader.set(ParameterId::Source,2);
    member.set(ParameterId::Source,3);std::uint64_t seen=0;
    check(sessionA.publish(1,leader)==1&&sessionA.publish(1,leader)==1);
    check(sessionA.receive(1,seen,member)&&seen==1&&member.get(ParameterId::Speed)==3&&member.get(ParameterId::ManualMask)==0xab5);
    check(member.get(ParameterId::Bypass)==0&&member.get(ParameterId::Source)==3);
    check(!sessionA.receive(1,seen,member)&&!sessionB.receive(1,seen,member));
    leader.set(ParameterId::Speed,42);check(sessionA.publish(1,leader)==2&&sessionA.receive(1,seen,member)&&member.get(ParameterId::Speed)==42);
    seen=0;check(!sessionA.receive(2,seen,member)&&sessionA.publish(0,leader)==0);
    check(sessionA.publish(2,leader)==1&&sessionA.receive(2,seen,member));
    Config stale,edit=stale;edit.set(ParameterId::Amount,55);
    check(sessionA.publishEdit(1,stale,edit)==3);
    seen=0;check(sessionA.receive(1,seen,member)&&member.get(ParameterId::Speed)==42&&member.get(ParameterId::Amount)==55);
    edit=stale;edit.set(ParameterId::Bypass,1);check(sessionA.publishEdit(1,stale,edit)==3);
    std::cout<<"session group scope, revisions, local bypass/routing PASS\n";
    Config defaults;check(std::wstring_view(presetName(defaults))==L"Natural Vocal");
    EditorState a,b;check(same(a,b));b.serial=123;check(same(a,b));b.energyHistory.append(bOrb);check(!same(a,b));b.energyHistory={};check(same(a,b));b.config.set(ParameterId::Amount,90);check(!same(a,b));
    std::cout<<"VM normalization, telemetry, geometry and scale masks PASS\n";
}
