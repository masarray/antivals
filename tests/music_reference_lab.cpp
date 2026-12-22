#include "music_reference.hpp"
#include "music_fixture.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
#include <limits>
using namespace antivals;
void check(bool b,const char* msg){if(!b){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
int main(){
    MusicReference ref;
    std::array<double,12> chroma{};
    for(unsigned n=0;n<12;++n)if(diatonicMask(0)&(1u<<n))chroma[n]=1;
    auto e=scoreDiatonic(chroma);check(e.mask==diatonicMask(0)&&e.classes==7,"diatonic scoring");
    chroma={};chroma[0]=1;check(scoreDiatonic(chroma).mask==0,"single note abstains");
    unsigned qualified=0;double worstAcquisition=0;
    for(int rate:{44100,48000,96000})for(int root=0;root<(rate==48000?12:1);++root){
        check(ref.prepare(rate),"prepare");const auto epoch=ref.epoch();double acquisition=0;
        for(int i=0;i<rate*6;++i){
            float x=test::backingSample(rate,root,i);
            if(ref.push(x,-x,true,i+1)&&ref.latest().mask){
                check(ref.latest().mask==diatonicMask(root),"wrong high-confidence diatonic mask");
                if(acquisition==0)acquisition=double(i+1)/rate;
            }
        }
        check(ref.latest().mask==diatonicMask(root)&&ref.latest().epoch==epoch&&ref.latest().confidence>=.8&&acquisition>0,"lock progression");
        worstAcquisition=std::max(worstAcquisition,acquisition);++qualified;
        std::cout<<"music rate="<<rate<<" root="<<root<<" mask="<<ref.latest().mask<<" acquired_s="<<acquisition<<'\n';
        for(int i=0;i<rate;++i)ref.push(0,0,true,rate*6+i+1);
        check(ref.latest().mask==0,"silence abstention");
        ref.reset();check(ref.latest().mask==0&&ref.epoch()!=epoch,"source epoch invalidation");
    }
    check(ref.prepare(48000),"mono prepare");
    for(int i=0;i<48000*6;++i)ref.push(test::backingSample(48000,0,i),0,false,i+1);
    const auto accepted=ref.latest();check(accepted.mask==diatonicMask(0),"mono guide");
    Config c;c.set(ParameterId::ManualMask,1<<9);c.set(ParameterId::Source,2);MidiTargets midi;
    check(chooseTarget(c,64.2,midi,accepted,ref.epoch(),accepted.endSample,48000).source==EffectiveSource::Music,"Follow authority");
    c.set(ParameterId::Source,1);check(chooseTarget(c,64.2,midi,accepted,ref.epoch(),accepted.endSample,48000).source==EffectiveSource::Manual,"Listen advisory only");
    c.set(ParameterId::Source,2);check(chooseTarget(c,64.2,midi,accepted,ref.epoch()+1,accepted.endSample,48000).source==EffectiveSource::Dry,"wrong source epoch abstains");
    check(chooseTarget(c,64.2,midi,accepted,ref.epoch(),accepted.endSample+48001,48000).source==EffectiveSource::Dry,"stale guide abstains");
    check(!chooseTarget(c,64.2,midi,{},0,accepted.endSample,48000).target.valid,"missing route abstains");
    auto weak=accepted;weak.confidence=.79;
    check(!chooseTarget(c,64.2,midi,weak,ref.epoch(),accepted.endSample,48000).target.valid,"uncertain guide abstains");
    check(!chooseTarget(c,64.2,midi,accepted,ref.epoch(),accepted.endSample-1,48000).target.valid,"future guide abstains");
    ref.push(std::numeric_limits<float>::quiet_NaN(),0,false,48000*6+1);check(ref.latest().mask==0,"invalid reference clears");
    std::mt19937 rng(42);std::uniform_real_distribution<float> noise(-.5f,.5f);
    ref.reset();for(int i=0;i<48000*6;++i){const float x=noise(rng);ref.push(x,-x,true,i+1);check(ref.latest().mask==0,"noise abstains");}
    ref.reset();for(int i=0;i<48000*6;++i){float x=float(.5*std::sin(2*std::numbers::pi*440*i/48000.));ref.push(x,0,false,i+1);check(ref.latest().mask==0,"isolated tone abstains");}
    for(double tuning:{400.,432.,460.,480.}){
        check(ref.prepare(48000),"retune prepare");
        for(int i=0;i<48000*6;++i)ref.push(test::backingSample(48000,0,i,tuning),0,false,i+1,tuning);
        check(ref.latest().mask==diatonicMask(0),"concert reference tuning");
        const auto before=ref.epoch();
        ref.push(0,0,false,48000*6+1,440.);
        check(ref.latest().mask==0&&ref.epoch()!=before,"tuning invalidates old mask");
    }
    std::cout<<"music_cases="<<qualified<<" max_acquisition_s="<<worstAcquisition<<" stereo anti-phase/mono/abstention/epoch PASS; bytes="<<sizeof(ref)<<'\n';
}
