#include "engine_core.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>
#include <random>
using namespace antivals;
static void check(bool b,const char* msg){if(!b){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
static PitchEstimate p(double hz,double q=.99){return {hz,q,true};}
static Candidates both(double hz){return {p(hz),p(hz)};}
int main(){
    TemporalPitch tracker;PitchHypotheses none;
    check(tracker.update(both(220),none).hz==220,"initial lock");
    PitchHypotheses h;h.add(p(440));h.add(p(220,.94));h.add(p(110));
    auto e=tracker.update({p(440),p(220)},h);
    check(e.voiced&&std::abs(e.hz-220)<1e-8,"measured candidate resolves octave disagreement");
    check(!tracker.update(both(440),h).voiced,"isolated agreement octave spike abstains");
    check(tracker.update(both(220),h).voiced,"octave spike recovery");
    for(int i=0;i<3;++i)check(!tracker.update(both(440),h).voiced,"octave confirmation");
    check(tracker.update(both(440),h).voiced,"real octave leap admitted");
    for(int i=0;i<8;++i)check(!tracker.update({},none).voiced,"no fabricated F0 in gap");
    check(!tracker.update({p(440),p(220)},h).voiced,"expired trajectory cannot force octave");
    check(tracker.update(both(220),none).voiced,"reacquisition");
    check(!tracker.update(both(220),h,true).voiced,"fault reset");
    check(!tracker.update({p(440),p(220)},h).voiced,"fault clears continuity");
    check(tracker.update(both(220),h).voiced,"new consensus");
    for(int i=0;i<8;++i)check(tracker.update({p(440),p(220)},h).voiced,"bounded alternate support");
    check(!tracker.update({p(440),p(220)},h).voiced,"persistent conflict expires");
    check(!tracker.update({p(440),p(220)},h).voiced,"no indefinite subharmonic lock");
    Config c;c.set(ParameterId::Amount,100);c.set(ParameterId::Speed,45);c.set(ParameterId::Sustain,0);
    NoteIntent n;n.prepare(48000);MidiTargets midi;std::uint64_t frame=0;
    auto step=[&](double m){return n.update(p(midiToHz(m)),++frame*240,c,midi);};
    for(int i=0;i<100;++i)step(69.2);
    const double initial=step(69.2).correctionCents;
    int protectedFrames=0;double maxOldPull=0;
    for(int i=1;i<=40;++i){
        auto o=step(69.2+2.8*i/40);
        if(o.gesture==PitchGesture::Transition){
            ++protectedFrames;
            maxOldPull=std::max(maxOldPull,std::abs(o.correctionCents-initial));
        }
    }
    for(int i=0;i<20;++i)step(72.15);
    auto landed=step(72.15);
    std::cout<<"glide_transition_frames="<<protectedFrames<<" max_command_deviation_cents="<<maxOldPull<<" landing_note="<<landed.target.target.note<<'\n';
    check(protectedFrames>5&&maxOldPull<85&&landed.target.target.note==72,"glide protected and lands");
    n.reset();frame=0;for(int i=0;i<100;++i)step(69.2);
    unsigned intermediate=0;double maxSlideCommand=0;
    for(int i=1;i<=70;++i){
        auto o=step(69.2+7.*i/70);
        intermediate+=o.target.target.note!=69;
        maxSlideCommand=std::max(maxSlideCommand,std::abs(o.correctionCents));
    }
    int settle=-1;
    for(int i=1;i<=15;++i)if(step(76.2).target.target.note==76&&settle<0)settle=i;
    std::cout<<"long_glide_intermediate_targets="<<intermediate<<" max_correction_cents="<<maxSlideCommand<<" landing_ms="<<settle*5<<'\n';
    check(intermediate==0&&maxSlideCommand<60&&settle>0&&settle<=8,"long glide no intermediate capture");
    n.reset();frame=0;for(int i=0;i<100;++i)step(69);
    int periodic=0;
    for(int i=1;i<=600;++i){
        auto o=step(69+.85*std::sin(2*std::numbers::pi*5*i*.005));
        periodic+=o.gesture==PitchGesture::Vibrato;
        check(o.target.target.note==69,"wide periodic gesture keeps target");
    }
    check(periodic>300,"explicit vibrato evidence");
    std::cout<<"periodic_frames="<<periodic<<'\n';
    n.reset();frame=0;for(int i=0;i<100;++i)step(69);
    int noteFrames=0;for(int i=0;i<10;++i)noteFrames+=step(70).target.target.note==70;
    check(noteFrames>0,"50ms intentional step not swallowed");
    for(int i=0;i<10;++i)step(69);
    check(step(69).target.target.note==69,"rapid return");
    // Actual streaming candidates from PCM, including gain and harmonic
    // changes, followed by a true octave change and an unvoiced tail.
    for(int rate:{44100,48000,96000}){
        EngineCore engine;check(engine.prepare(rate),"prepare");
        double phase=0;unsigned first=0,second=0,quiet=0;std::uint64_t fault=0;
        for(int i=0;i<rate*2;++i){
            const double t=double(i)/rate;
            const double hz=t<.7?220:440;
            phase+=2*std::numbers::pi*hz/rate;
            const float x=t<1.4?float(.3*std::sin(phase)+.15*std::sin(2*phase)):0;
            const float y=engine.push(x);const auto& o=engine.latest();
            check(std::isfinite(y),"finite PCM");
            if(t>.3&&t<.65&&o.voiced&&std::abs(1200*std::log2(o.inputHz/220))<50)++first;
            if(t>.95&&t<1.35&&o.voiced&&std::abs(1200*std::log2(o.inputHz/440))<50)++second;
            if(t>1.6&&o.voiced)++quiet;
            fault=o.rendererFaults;
        }
        std::cout<<"pcm_rate="<<rate<<" first_correct="<<first<<" second_correct="<<second<<" quiet_voiced="<<quiet<<" faults="<<fault<<'\n';
        check(first>rate*.33&&second>rate*.38&&quiet==0&&fault==0,"streaming tracker/intent/PCM integration");
    }
    StreamingPitch detector;check(detector.prepare(48000),"candidate detector");
    for(int i=0;i<24000;++i)detector.push(float(.5*std::sin(2*std::numbers::pi*220*i/48000)));
    const auto& obs=detector.latest();
    check(obs.hypotheses.count>=2&&obs.hypotheses.count<=6,"actual measured lag alternatives");
    check(std::abs(obs.hypotheses.values[0].hz-220)<2,"fundamental candidate");
    std::cout<<"hypotheses="<<obs.hypotheses.count<<" engine_bytes="<<sizeof(EngineCore)<<'\n';
    static_assert(sizeof(EngineCore)<=226488+16*1024);
}
