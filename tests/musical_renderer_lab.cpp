#include "note_intent.hpp"
#include "oracle_psola.hpp"
#include "../model/editor_geometry.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>
#include <vector>
using namespace antivals;
void require(bool b,const char* msg){if(!b){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
double rms(std::span<const float> x){double v=0;for(float f:x)v+=double(f)*f;return std::sqrt(v/x.size());}
double estimate(std::span<const float> x,int rate,double expected){
    const int lo=int(rate/expected*.85),hi=int(rate/expected*1.15);
    double best=-2;int lag=0;
    for(int l=lo;l<=hi;++l){double a=0,b=0,c=0;for(std::size_t n=0;n+static_cast<unsigned>(l)<x.size();++n){const double u=x[n],v=x[n+l];a+=u*v;b+=u*u;c+=v*v;}const double q=a/std::sqrt(b*c);if(q>best){best=q;lag=l;}}
    return double(rate)/lag;
}
int main(){
    Config cfg;MidiTargets midi;NoteIntent intent;require(intent.prepare(48000),"prepare");
    require(cfg.set(ParameterId::Speed,0)&&cfg.set(ParameterId::Amount,100)&&cfg.set(ParameterId::Sustain,0),"config");
    double natural=0,hard=0;int count=0;
    // Known F0 with 30c mean detuning and ±35c 6Hz vibrato.
    for(int i=1;i<=800;++i){double p=69.30+.35*std::sin(2*std::numbers::pi*6*i*.005);
        const auto o=intent.update({midiToHz(p),.99,true},i*240,cfg,midi);
        require(o.voiced&&o.target.target.note==69,"stable note target");
        if(i>200){natural+=o.correctionCents;++count;}}
    require(std::abs(natural/count+30)<5,"natural center");
    intent.reset();
    for(int i=1;i<=800;++i){double p=69.30+.35*std::sin(2*std::numbers::pi*6*i*.005);
        const auto o=intent.update({midiToHz(p),.99,true},i*240,cfg,midi,{},0,0,ExpressionMode::Hard);
        // Explicit hard mode uses nearest chromatic note, so constrain the test target mask.
        require(std::isfinite(o.ratio),"hard finite");}
    require(cfg.set(ParameterId::ManualMask,1<<9),"A only");intent.reset();
    for(int i=1;i<=800;++i){double p=69.30+.35*std::sin(2*std::numbers::pi*6*i*.005);
        const auto o=intent.update({midiToHz(p),.99,true},i*240,cfg,midi,{},0,0,ExpressionMode::Hard);
        hard=std::max(hard,std::abs(100*(p-69)+o.correctionCents));}
    require(hard<1e-8,"hard residual");
    require(!intent.update({},801*240,cfg,midi).voiced,"unvoiced intent dry");
    require(cfg.set(ParameterId::Bypass,1),"bypass");require(intent.update({440,.99,true},802*240,cfg,midi).ratio==1,"bypass unity");
    // Sustain must not reverse its direction or change held-note Amount.
    for(double sustain:{-100.,0.,100.}){
        Config c;c.set(ParameterId::Speed,60);c.set(ParameterId::Amount,100);c.set(ParameterId::Sustain,sustain);
        c.set(ParameterId::ManualMask,1<<9);NoteIntent held;held.prepare(48000);
        CorrectionIntent o;
        double minResidual=1e9,maxResidual=-1e9;
        for(int i=1;i<=1000;++i){
            const double p=69.30+.35*std::sin(2*std::numbers::pi*6*i*.005);
            o=held.update({midiToHz(p),.99,true},i*240,c,midi);
            if(i>600){const double residual=100*(p-69)+o.correctionCents;minResidual=std::min(minResidual,residual);maxResidual=std::max(maxResidual,residual);}
        }
        const double expected=sustain<0?200:sustain>0?6:60;
        require(std::abs(o.effectiveSpeedMs-expected)<1e-8,"adaptive sustain speed");
        require((maxResidual-minResidual)/70>.75&&(maxResidual-minResidual)/70<1.25,"natural vibrato retained in intent");
        std::cout<<"sustain="<<sustain<<" effective_ms="<<o.effectiveSpeedMs<<" vibrato_retention="<<(maxResidual-minResidual)/70<<'\n';
    }
    {Config lead;lead.set(ParameterId::Speed,0);lead.set(ParameterId::Amount,100);lead.set(ParameterId::ManualMask,1<<9);lead.set(ParameterId::Sustain,0);lead.set(ParameterId::HardLead,3);
    NoteIntent plain,advanced;plain.prepare(48000);advanced.prepare(48000);Config zero=lead;zero.set(ParameterId::HardLead,0);
    CorrectionIntent x,y;for(int i=1;i<=5;++i){const auto pitch=PitchEstimate{midiToHz(69.1+.02*i),.99,true};
        x=plain.update(pitch,i*240,zero,midi,{},0,0,ExpressionMode::Hard);y=advanced.update(pitch,i*240,lead,midi,{},0,0,ExpressionMode::Hard);}
    require(y.correctionCents<x.correctionCents&&std::abs(y.correctionCents-x.correctionCents)<20&&y.effectiveSpeedMs==0,"bounded negative speed predictor");}
    // Known initial note: a near-boundary mean alone cannot establish the
    // intended note. Seed A first, then exercise wide expressive motion.
    for(const auto fixture:std::array<std::array<double,3>,5>{{{30,35,6},{49,15,5},{45,75,5},{45,45,6},{0,100,6}}}){
        Config c;c.set(ParameterId::Amount,100);c.set(ParameterId::Sustain,0);
        NoteIntent tracker;tracker.prepare(48000);unsigned switches=0;
        for(int i=1;i<=1000;++i){
            const double p=i<=200?69:69+(fixture[0]+fixture[1]*std::sin(2*std::numbers::pi*fixture[2]*(i-200)*.005))/100;
            const auto o=tracker.update({midiToHz(p),.99,true},i*240,c,midi);
            if(!o.target.target.valid||o.target.target.note!=69)++switches;
        }
        std::cout<<"held_bias="<<fixture[0]<<" depth="<<fixture[1]<<" non_A_frames="<<switches<<'\n';
        require(switches==0,"seeded held note identity");
    }
    {
        Config c;c.set(ParameterId::Amount,100);c.set(ParameterId::Sustain,0);
        NoteIntent tracker;tracker.prepare(48000);std::uint64_t frame=0;
        const auto step=[&](double note){return tracker.update({midiToHz(note),.99,true},++frame*240,c,midi);};
        for(int i=0;i<100;++i)require(step(69.49).target.target.note==69,"initial A");
        for(int i=0;i<2;++i)require(!tracker.update({},++frame*240,c,midi).voiced,"uncertain observation remains dry");
        require(step(69.60).target.target.note==69,"short gap retains identity");
        int landing=-1;
        for(int i=1;i<=24;++i)if(step(70).target.target.note==70&&landing<0)landing=i;
        require(landing>0&&landing<=12,"real semitone landing within 60ms of ideal F0");
        landing=-1;
        for(int i=1;i<=12;++i)if(step(74).target.target.note==74&&landing<0)landing=i;
        require(landing>0&&landing<=5,"real large leap within 25ms of ideal F0");
        c.set(ParameterId::ManualMask,1<<9);
        require(step(74).target.target.note%12==9,"scale authority replaces lock");
        c.set(ParameterId::ManualMask,4095);
        c.set(ParameterId::Source,3);c.set(ParameterId::ExactMidi,1);
        MidiTargets score;score.noteOn(0,76,100);
        require(tracker.update({midiToHz(74),.99,true},++frame*240,c,score).target.target.note==76,"exact MIDI authority");
        score.noteOff(0,76);score.noteOn(0,77,100);
        require(tracker.update({midiToHz(74),.99,true},++frame*240,c,score).target.target.note==77,"exact MIDI change");
        c.set(ParameterId::Bypass,1);require(step(74).ratio==1,"bypass authority");
        c.set(ParameterId::Bypass,0);c.set(ParameterId::Source,0);
        for(int i=0;i<5;++i)tracker.update({},++frame*240,c,midi);
        require(step(70).target.target.note==70,"phrase reacquisition");
    }
    require(!agreedPitch({{440,.95,true},{220,.95,true}}).voiced,"octave disagreement");
    require(agreedPitch({{440,.95,true},{441,.95,true}}).voiced,"agreement");
    double maxPitch=0,maxDb=0,maxGain=0;std::size_t cases=0;
    for(int rate:{44100,48000,96000})for(double hz:{80.,220.,440.})for(double ratio:{.84,1.,1.19}){
        const auto n=static_cast<std::size_t>(rate*.35);std::vector<float> x(n),loud(n);
        std::vector<OracleEpoch> epochs;const double period=rate/hz;
        for(double s=period;s<n-period;s+=period)epochs.push_back({s,ratio});
        for(std::size_t i=0;i<n;++i){const double p=2*std::numbers::pi*hz*i/rate;x[i]=static_cast<float>(.5*std::sin(p)+.15*std::sin(2*p)+.08*std::sin(3*p));loud[i]=4*x[i];}
        auto a=oraclePsola(x,epochs),b=oraclePsola(loud,epochs);
        require(a.valid&&b.valid&&a.pcm.size()==n&&a.uncovered==0&&b.uncovered==0,"coverage/duration");
        if(ratio==1)require(a.pcm==x&&b.pcm==loud,"bit identity");
        for(std::size_t i=0;i<n;++i){require(std::isfinite(a.pcm[i])&&std::isfinite(b.pcm[i]),"finite");maxGain=std::max(maxGain,std::abs(double(b.pcm[i])-4*double(a.pcm[i])));}
        auto mid=std::span<const float>(a.pcm).subspan(rate/10,rate/10);
        const double cents=std::abs(1200*std::log2(estimate(mid,rate,hz*ratio)/(hz*ratio)));
        const double db=std::abs(20*std::log10(rms(mid)/rms(std::span<const float>(x).subspan(rate/10,rate/10))));
        maxPitch=std::max(maxPitch,cents);maxDb=std::max(maxDb,db);++cases;
    }
    require(maxPitch<20,"oracle pitch");require(maxDb<1,"oracle RMS");require(maxGain<1e-6,"linear gain");
    std::vector<float> bad(100,1);bad[50]=std::numeric_limits<float>::infinity();
    std::vector<OracleEpoch> ep{{10,1},{20,1},{30,1}};
    auto safe=oraclePsola(bad,ep);require(safe.valid&&safe.invalidSamples==1&&safe.pcm[50]==0,"invalid sample");
    ep[1].sample=9;require(!oraclePsola(bad,ep).valid,"invalid epoch ordering");
    using namespace antivals::ui;
    for(int i=0;i<7;++i)require(whiteKey(i).w==122&&hitKey(whiteKey(i).x+61,670)==whiteNotes[i],"white key");
    for(int i=0;i<5;++i)require(hitKey(blackKey(i).x+35,600)==blackNotes[i],"black priority");
    require(hitKey(0,0)==-1,"outside keys");
    std::cout<<"oracle_cases="<<cases<<" max_pitch_cents_integer_lag="<<maxPitch<<" max_rms_delta_db="<<maxDb<<" max_gain_delta="<<maxGain<<" natural_mean_correction_cents="<<natural/count<<" hard_max_residual_cents="<<hard<<'\n';
}
