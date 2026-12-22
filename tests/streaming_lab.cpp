#include "streaming_pitch.hpp"
#include "musical_context.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <vector>
using namespace antivals;
void check(bool condition,const char* message){if(!condition){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
double cents(double a,double b){return 1200*std::log2(a/b);}
std::vector<float> tone(int rate,double hz,double db,int timbre,double seconds=.15){
    std::vector<float> x(static_cast<std::size_t>(rate*seconds));const double g=std::pow(10,db/20);
    for(std::size_t i=0;i<x.size();++i){const double p=2*std::numbers::pi*hz*i/rate+.31;x[i]=static_cast<float>(g*(timbre?.65*std::sin(p)+.22*std::sin(2*p)+.12*std::sin(3*p):std::sin(p)));}return x;
}
int main(){
    StreamingPitch lab;check(!lab.prepare(32000)&&!lab.ready(),"unsupported rate");
    double maxY=0,maxN=0,maxGain=0;int frames=0,cases=0;
    for(int rate:{44100,48000,96000})for(double hz:{70.,80.,110.,220.,440.,660.,900.,1000.})for(int timbre:{0,1}){
        Candidates ref{};
        for(double db:{0.,-48.,-24.,-6.,6.,12.}){
            check(lab.prepare(rate),"prepare");auto x=tone(rate,hz,db,timbre);
            lab.process(x,[&](const PitchObservation& o){if(o.endSample<static_cast<unsigned>(rate*.10))return;
                if(!o.candidates.yin.voiced||!o.candidates.nsdf.voiced){std::cerr<<rate<<' '<<hz<<' '<<db<<' '<<timbre<<' '<<o.candidates.yin.hz<<' '<<o.candidates.nsdf.hz<<'\n';check(false,"clean voiced");}
                maxY=std::max(maxY,std::abs(cents(o.candidates.yin.hz,hz)));maxN=std::max(maxN,std::abs(cents(o.candidates.nsdf.hz,hz)));++frames;});
            const auto e=lab.latest().candidates;if(db==0)ref=e;
            maxGain=std::max({maxGain,std::abs(cents(e.yin.hz,ref.yin.hz)),std::abs(cents(e.nsdf.hz,ref.nsdf.hz))});++cases;
        }
    }
    std::cout<<"clean_cases="<<cases<<" steady_frames="<<frames<<" max_yin_cents="<<maxY<<" max_nsdf_cents="<<maxN<<" max_gain_delta="<<maxGain<<'\n';
    check(maxY<5&&maxN<5,"steady accuracy");check(maxGain<.01,"gain invariance");
    check(lab.prepare(48000),"prepare");auto x=tone(48000,225,0,1,.5);std::vector<PitchObservation> a,b;
    lab.process(x,[&](auto o){a.push_back(o);});lab.reset();
    for(std::size_t i=0;i<x.size();){const auto n=std::min<std::size_t>(1+(i*13)%509,x.size()-i);lab.process(std::span<const float>(x).subspan(i,n),[&](auto o){b.push_back(o);});i+=n;}
    check(a.size()==b.size()&&!a.empty(),"partition count");
    for(std::size_t i=0;i<a.size();++i)check(a[i].endSample==b[i].endSample&&a[i].candidates.yin.hz==b[i].candidates.yin.hz&&a[i].candidates.nsdf.hz==b[i].candidates.nsdf.hz,"partition exact");
    lab.reset();std::vector<float> z(48000,0);lab.process(z,[&](auto o){check(!o.candidates.yin.voiced&&!o.candidates.nsdf.voiced,"silence");});
    lab.reset();std::fill(z.begin(),z.end(),2.0f);lab.process(z,[&](auto o){if(o.endSample>4800)check(!o.candidates.yin.voiced&&!o.candidates.nsdf.voiced,"DC");});
    lab.reset();std::mt19937 rng(42);std::uniform_real_distribution<float> u(-1,1);for(auto& v:z)v=u(rng);int voiced=0,noiseFrames=0;
    lab.process(z,[&](auto o){++noiseFrames;if(o.candidates.yin.voiced||o.candidates.nsdf.voiced)++voiced;});check(voiced==0,"noise false voiced");
    lab.reset();x=tone(48000,220,12,1,.4);x[4800]=std::numeric_limits<float>::infinity();int faults=0,recovered=0;
    lab.process(x,[&](auto o){if(o.inputFault){++faults;check(!o.candidates.yin.voiced&&!o.candidates.nsdf.voiced,"fault invalidates");}if(o.endSample>10000&&o.candidates.yin.voiced)++recovered;});check(faults&&recovered,"fault recovery");
    lab.reset();x=tone(48000,220,12,1,.6);for(std::size_t i=x.size()/2;i<x.size();++i)x[i]*=.001f;
    lab.process(x,[&](auto o){if(o.endSample>24000)check(o.candidates.yin.voiced&&std::abs(cents(o.candidates.yin.hz,220))<5,"gain-step recovery");});
    Config cfg;check(cfg.get(ParameterId::Speed)==45,"canonical default");check(!cfg.set(ParameterId::Amount,101)&&!cfg.set(ParameterId::Source,1.5)&&!cfg.set(ParameterId::Reference,NAN),"schema reject");
    check(std::abs(hzToMidi(440)-69)<1e-10&&std::abs(midiToHz(69)-440)<1e-10,"pitch math");
    check(!nearestScale(60,0).valid&&nearestScale(60.5,4095).note==60&&nearestScale(60.9,4095).note==61,"scale math");
    MidiTargets midi;check(midi.noteOn(0,64,100)&&midi.noteOn(1,64,100)&&midi.noteOn(0,64,100),"midi on");
    check(midi.noteOff(0,64)&&midi.held(0,64),"retrigger count");check(midi.sustain(0,true)&&midi.noteOn(0,64,0)&&midi.held(0,64),"sustain release");
    check(midi.sustain(0,false)&&!midi.held(0,64)&&midi.mask()==(1<<4),"shared note");
    check(midi.noteOff(1,64)&&midi.mask()==0,"last release");check(!midi.noteOn(16,128,200)&&!midi.held(99,999),"invalid MIDI");
    check(cfg.set(ParameterId::Source,3)&&midi.noteOn(0,72,90),"MIDI mode");MusicObservation guide{7,1000,1<<7,.9};
    check(chooseTarget(cfg,60.2,midi,guide,7,1050,100).target.note==60,"MIDI pitch class");
    check(cfg.set(ParameterId::ExactMidi,1)&&chooseTarget(cfg,60.2,midi,guide,7,1050,100).target.note==72,"MIDI exact");
    midi.reset();check(chooseTarget(cfg,60.2,midi,guide,7,1050,100).source==EffectiveSource::Manual,"MIDI empty fallback");
    check(cfg.set(ParameterId::Source,2)&&chooseTarget(cfg,66,midi,guide,7,1050,100).source==EffectiveSource::Music,"follow music");
    check(chooseTarget(cfg,66,midi,guide,8,1050,100).source==EffectiveSource::Dry&&chooseTarget(cfg,66,midi,guide,7,1200,100).source==EffectiveSource::Dry,"epoch and TTL abstain");
    check(cfg.set(ParameterId::Source,1)&&chooseTarget(cfg,66,midi,guide,7,1050,100).source==EffectiveSource::Manual,"Listen advisory");
    check(cfg.set(ParameterId::Bypass,1)&&chooseTarget(cfg,66,midi,guide,7,1050,100).source==EffectiveSource::Dry,"bypass authority");
    for(int i=0;i<255;++i){check(midi.noteOn(0,60,100),"count capacity");}
    check(!midi.noteOn(0,60,100)&&midi.mask()==0,"overflow reset");
    // Benchmark same prepared core on actual 64-sample chunks. CI/container only; no host or hardware claim.
    check(lab.prepare(48000),"bench prepare");x=tone(48000,220,-6,1,4);std::vector<double> us;us.reserve(x.size()/64);
    for(std::size_t i=0;i+64<=x.size();i+=64){auto begin=std::chrono::steady_clock::now();lab.process(std::span<const float>(x).subspan(i,64),[](auto const&){});auto end=std::chrono::steady_clock::now();us.push_back(std::chrono::duration<double,std::micro>(end-begin).count());}
    std::sort(us.begin(),us.end());std::cout<<"partition_observations="<<a.size()<<" noise_frames="<<noiseFrames<<" false_voiced="<<voiced<<" fault_frames="<<faults<<" recovered="<<recovered<<" core_bytes="<<sizeof(lab)<<" evidence_samples_48k="<<lab.evidenceSamples()<<" callback_p50_us="<<us[us.size()/2]<<" callback_p999_us="<<us[static_cast<std::size_t>(.999*(us.size()-1))]<<" callback_max_us="<<us.back()<<'\n';
}
