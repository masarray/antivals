#include "../model/editor_vm.hpp"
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
    check(dialAt(139,295)==ParameterId::Speed&&dialAt(49,205)==static_cast<ParameterId>(0));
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
    const OrbPoint base{735.f,300.f};
    const OrbLevels idle{};
    const RibbonPose rest{};
    for(int i=0;i<=ribbonSegments;++i){
        const auto p=deformRibbon(base,rest,i);check(p.x==base.x&&p.y==base.y);
    }
    RibbonMotion motion;
    motion.advance(idle,0,0,trailStep);check(motion.sameVisible(RibbonMotion{}));
    motion.advance(bOrb,-80,.9f,trailStep);
    const auto first=motion.at(0);check(first.activity>0&&motion.at(1)==rest);
    motion.advance(bOrb,-80,.9f,trailStep);
    check(motion.at(1)==first&&motion.at(0)!=first);
    for(int i=0;i<60;++i)motion.advance(bOrb,-80,.9f,trailStep);
    for(unsigned age=0;age<trailCount;++age){
        const auto& pose=motion.at(age);
        check(pose.morph>=0&&pose.morph<=24&&pose.activity>0);
        const auto p=deformRibbon(base,pose,0),q=deformRibbon(base,pose,ribbonSegments);
        check(p.x==q.x&&p.y==q.y);
        for(int i=0;i<=ribbonSegments;++i){
            const auto v=deformRibbon(base,pose,i);
            check(std::isfinite(v.x)&&std::isfinite(v.y)&&std::abs(v.x-base.x)<65&&std::abs(v.y-base.y)<65);
        }
    }
    for(unsigned i=0;i<trailCount+2;++i)motion.advance(idle,0,0,trailStep);
    for(unsigned i=0;i<trailCount;++i)check(motion.at(i)==rest);
    const auto settled=motion;motion.advance(idle,0,0,.1f);check(motion.sameVisible(settled));
    std::cout<<"Temporal trail: delayed pose identity, closed loop and idle settle PASS\n";
    EnergyHistory history;
    history.append(bOrb);
    check(history.nonzero>0&&history.at(0,EnergyHistory::columns-1)==unsigned(std::lround(bOrb[5]*15)));
    check(history.at(1,EnergyHistory::columns-1)==unsigned(std::lround(bOrb[11]*15)));
    history.gap(1);check(history.at(0,EnergyHistory::columns-1)==0&&history.nonzero>0);
    for(unsigned i=0;i<EnergyHistory::columns;++i)history.push(0,0);
    check(history.nonzero==0&&history.head==0);
    auto empty=history;history.append(idle);check(history==empty);
    Config defaults;check(std::wstring_view(presetName(defaults))==L"Natural Vocal");
    EditorState a,b;check(same(a,b));b.serial=123;check(same(a,b));b.energyHistory.append(bOrb);check(!same(a,b));b.energyHistory={};check(same(a,b));b.config.set(ParameterId::Amount,90);check(!same(a,b));
    std::cout<<"VM normalization, telemetry, geometry and scale masks PASS\n";
}
