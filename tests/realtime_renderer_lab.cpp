#include "engine_core.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>
#include <random>
#include <vector>
using namespace antivals;
void check(bool b,const char* s){if(!b){std::cerr<<"FAIL: "<<s<<'\n';std::exit(1);}}
double rms(std::span<const float> a){double x=0;for(float f:a)x+=double(f)*f;return std::sqrt(x/a.size());}
double pitch(std::span<const float> a,int rate,double expected){
    const int lo=int(rate/expected*.85),hi=int(rate/expected*1.15);
    double best=-2;int lag=0;
    for(int l=lo;l<=hi;++l){double x=0,y=0,z=0;for(std::size_t i=0;i+static_cast<unsigned>(l)<a.size();++i){double p=a[i],q=a[i+l];x+=p*q;y+=p*p;z+=q*q;}double v=x/std::sqrt(y*z);if(v>best){best=v;lag=l;}}
    return double(rate)/lag;
}
int main(){
    RealtimeRenderer r,loud;double maxError=0,maxRms=0,maxGain=0;int cases=0;
    for(int rate:{44100,48000,96000})for(double hz:{70.,80.,220.,440.,1000.})for(double ratio:{.84,1.,1.19}){
        check(r.prepare(rate)&&loud.prepare(rate),"prepare");
        std::vector<float> x(rate/3),y(x.size()),z(x.size());
        for(std::size_t i=0;i<x.size();++i){double p=2*std::numbers::pi*hz*i/rate;x[i]=static_cast<float>(.5*std::sin(p)+.15*std::sin(2*p)+.08*std::sin(3*p));y[i]=r.push(x[i],hz,ratio,true);z[i]=loud.push(4*x[i],hz,ratio,true);}
        for(std::size_t i=0;i<x.size();++i){check(std::isfinite(y[i])&&std::isfinite(z[i]),"finite");
            if(ratio==1)check(y[i]==(i>=r.latency()?x[i-r.latency()]:0),"unity exact delay");
            maxGain=std::max(maxGain,std::abs(double(z[i])-4*double(y[i])));}
        auto mid=std::span<const float>(y).subspan(rate/6,rate/10);
        double error=std::abs(1200*std::log2(pitch(mid,rate,hz*ratio)/(hz*ratio)));
        double db=std::abs(20*std::log10(rms(mid)/rms(std::span<const float>(x).subspan(rate/6,rate/10))));
        maxError=std::max(maxError,error);maxRms=std::max(maxRms,db);
        if(r.faults()||loud.faults())std::cerr<<"rate="<<rate<<" hz="<<hz<<" ratio="<<ratio<<" faults="<<r.faults()<<" loud_faults="<<loud.faults()<<'\n';
        check(r.faults()==0&&loud.faults()==0,"history bounds");++cases;
    }
    std::cout<<"renderer_cases="<<cases<<" max_pitch_cents_integer_lag="<<maxError<<" max_rms_delta_db="<<maxRms<<" gain_delta="<<maxGain<<'\n';
    check(maxError<40,"experimental pitch");check(maxRms<3,"experimental RMS");check(maxGain<1e-6,"gain linear");
    // A smooth input with deliberately interrupted analysis/voicing generations.
    // At every actual forced wet-loss seam the first output equals last emitted
    // sample; peak and gain invariance are retained even at +12 dB relative gain.
    unsigned seamCount=0;double maxEntryDelta=0,maxSeamGain=0,maxSeamPeak=0;
    for(int rate:{44100,48000,96000}){
        check(r.prepare(rate)&&loud.prepare(rate),"seam prepare");
        float last=0;const int period=rate/7;const double hz=220;
        for(int i=0;i<rate*2;++i){
            float x=static_cast<float>(.8*std::sin(2*std::numbers::pi*hz*i/rate));
            bool v=i%period<period*3/4;const double ratio=(i/period)%2?.84:1.19;
            const auto before=r.bridgedSeams();float y=r.push(x,hz,ratio,v),z=loud.push(4*x,hz,ratio,v);
            check(std::isfinite(y)&&std::isfinite(z),"finite seams");
            if(r.bridgedSeams()!=before){++seamCount;maxEntryDelta=std::max(maxEntryDelta,std::abs(double(y)-last));}
            maxSeamGain=std::max(maxSeamGain,std::abs(double(z)-4*double(y)));
            maxSeamPeak=std::max(maxSeamPeak,std::abs(double(z)));last=y;
        }
        check(r.faults()==0&&loud.faults()==0,"seam history");
    }
    std::cout<<"bridged_seams="<<seamCount<<" entry_delta="<<maxEntryDelta<<" gain_delta="<<maxSeamGain<<" peak="<<maxSeamPeak<<'\n';
    check(seamCount>0&&maxEntryDelta==0,"loss seam continuity");
    check(maxSeamPeak<=3.200001&&maxSeamGain<1e-6,"seam convex peak and gain");
    // Non-shipping lower-delay comparison: measure coverage, pitch and faults,
    // never change the shipping 32 ms path on the basis of a synthetic PASS.
    for(double ms:{8.,10.,16.,24.,32.})for(double hz:{70.,110.,220.,440.}){
        check(r.prepare(48000,ms),"latency candidate prepare");
        std::vector<float> pcm(24000);unsigned wet=0;
        for(int i=0;i<int(pcm.size());++i){
            const float x=float(.5*std::sin(2*std::numbers::pi*hz*i/48000));
            pcm[i]=r.push(x,hz,.94,true);
            check(std::isfinite(pcm[i]),"latency candidate finite");
            if(i>=12000&&r.mix()>.95)++wet;
        }
        const auto output=std::span<const float>(pcm).subspan(12000,12000);
        const auto measured=pitch(output,48000,hz*.94);
        std::cout<<"delay_candidate_ms="<<ms<<" hz="<<hz<<" wet_pct="<<100.*wet/12000<<" cents_error="<<1200*std::log2(measured/(hz*.94))<<" faults="<<r.faults()<<'\n';
    }
    // Full range and both shift directions, fixed 24ms candidate. 8ms is
    // measured separately; it is not automatically exposed as Live mode.
    for(double ms:{8.,24.})for(int rate:{44100,48000,96000})for(double hz:{70.,80.,110.,220.,440.,1000.})for(double ratio:{.84,.94,1.19}){
        check(r.prepare(rate,ms,true)&&loud.prepare(rate,ms,true),"causal prepare");
        std::vector<float> pcm(rate/2),dry(pcm.size());unsigned wet=0;double gain=0;
        for(int i=0;i<int(pcm.size());++i){
            const auto p=2*std::numbers::pi*hz*i/rate;
            const float x=float(.5*std::sin(p)+.15*std::sin(2*p)+.08*std::sin(3*p));dry[i]=x;
            pcm[i]=r.push(x,hz,ratio,true);const float y=loud.push(4*x,hz,ratio,true);
            check(std::isfinite(pcm[i])&&std::isfinite(y),"causal finite");
            gain=std::max(gain,std::abs(double(y)-4*pcm[i]));
            if(i>=rate/4&&r.mix()>.95)++wet;
        }
        const auto output=std::span<const float>(pcm).subspan(rate/4,rate/10);
        const auto measured=pitch(output,rate,hz*ratio);
        const auto cents=std::abs(1200*std::log2(measured/(hz*ratio)));
        const auto coverage=100.*wet/(pcm.size()-rate/4);
        const auto db=std::abs(20*std::log10(rms(output)/rms(std::span<const float>(dry).subspan(rate/4,rate/10))));
        std::cout<<"causal_ms="<<ms<<" rate="<<rate<<" hz="<<hz<<" ratio="<<ratio<<" wet_pct="<<coverage<<" cents="<<cents<<" rms_db="<<db<<" faults="<<r.faults()<<" historical="<<r.historicalGrains()<<'\n';
        check(gain<1e-6&&r.faults()==0&&loud.faults()==0,"causal gain and read bounds");
        check(coverage>99&&cents<40&&db<3,"8/24ms causal admission");
    }
    // Independent waveform measurement on a synthetic FM vocal. Count
    // positive zero crossings in matched periods; fit 6Hz modulation after
    // exact declared latency alignment. Report acoustic evidence separately
    // from the previous note-intent-only vibrato test.
    for(double ms:{8.,24.,32.}){
        EngineCore natural;check(natural.prepare(48000,ms,ms<32),"vibrato prepare");
        natural.set(ParameterId::ManualMask,1<<9);natural.set(ParameterId::Speed,45);
        natural.set(ParameterId::Amount,100);natural.set(ParameterId::Sustain,-60);
        std::vector<float> in(48000*3),out(in.size());double phase=0;
        for(int i=0;i<int(in.size());++i){
            const auto time=i/48000.;
            phase+=2*std::numbers::pi*220*std::exp2((30+35*std::sin(2*std::numbers::pi*6*time))/1200)/48000;
            in[i]=float(.5*std::sin(phase)+.12*std::sin(2*phase));out[i]=natural.push(in[i]);
            check(std::isfinite(out[i]),"vibrato finite");
        }
        const auto measure=[](std::span<const float> pcm){
            double previous=-1,mean=0,s=0,c=0;unsigned count=0;
            for(unsigned i=1;i<pcm.size();++i)if(pcm[i-1]<=0&&pcm[i]>0){
                const double crossing=i-1-pcm[i-1]/double(pcm[i]-pcm[i-1]);
                if(previous>=0&&crossing-previous>120&&crossing-previous<350){
                    const double time=(previous+crossing)*.5/48000;
                    const double cents=1200*std::log2(48000/(crossing-previous)/220);
                    mean+=cents;s+=cents*std::sin(2*std::numbers::pi*6*time);c+=cents*std::cos(2*std::numbers::pi*6*time);++count;
                }previous=crossing;
            }
            return std::pair{count?mean/count:1e9,count?2*std::hypot(s,c)/count:0};
        };
        const auto x=measure(std::span<const float>(in).subspan(48000,48000));
        const auto y=measure(std::span<const float>(out).subspan(48000+natural.latency(),48000));
        std::cout<<"acoustic_vibrato_delay_ms="<<ms<<" input_center_cents="<<x.first<<" output_center_cents="<<y.first<<" input_mod_cents="<<x.second<<" output_mod_cents="<<y.second<<" retention="<<y.second/std::max(x.second,1e-9)<<" faults="<<natural.latest().rendererFaults<<'\n';
        check(natural.latest().rendererFaults==0&&x.second>25&&x.second<45&&std::isfinite(y.first)&&y.first<1e8,"acoustic vibrato measurement");
        if(ms==8)check(std::abs(y.first)<=10&&y.second/x.second>=.8&&y.second/x.second<=1.2,"Live8 acoustic center and vibrato retention");
    }
    EngineCore e,f;check(e.prepare(48000)&&f.prepare(48000),"engine prepare");
    check(e.set(ParameterId::Speed,0)&&e.set(ParameterId::Amount,100)&&e.set(ParameterId::ManualMask,1<<9),"hard preset");
    std::vector<float> stereo(48000);
    double maxLinkedError=0;
    for(int i=0;i<48000;++i){float x=float(.5*std::sin(2*std::numbers::pi*233*i/48000));const auto y=e.pushStereo(x,-x);stereo[i]=y.first;maxLinkedError=std::max(maxLinkedError,std::abs(double(y.first)+y.second));}
    const double hardHz=pitch(std::span<const float>(stereo).subspan(24000,12000),48000,220);
    std::cout<<"stereo_hard_hz="<<hardHz<<" linked_delta="<<maxLinkedError<<'\n';
    check(std::abs(hardHz-220)<5&&maxLinkedError<1e-6&&e.latest().rendererFaults==0,"linked stereo hard correction");
    for(const auto& p:parameterSchema)check(e.set(p.id,p.initial),"restore default parameter");
    check(e.prepare(48000),"restore default engine");
    std::vector<float> x(48000),a,b;
    for(std::size_t i=0;i<x.size();++i)x[i]=static_cast<float>(.7*std::sin(2*std::numbers::pi*225*i/48000));
    a=b=x;e.process(a.data(),a.size());for(std::size_t i=0;i<b.size();){const auto n=std::min<std::size_t>(1+(i*13)%509,b.size()-i);f.process(b.data()+i,n);i+=n;}
    check(a==b,"partition identity");check(e.latest().voiced&&e.latest().wetMix>.9,"integrated correction active");
    const double corrected=pitch(std::span<const float>(a).subspan(24000,12000),48000,220);
    check(std::abs(corrected-220)<std::abs(225-220),"moves toward target");
    e.reset();check(e.set(ParameterId::Bypass,1),"bypass");
    for(std::size_t i=0;i<x.size();++i)check(e.push(x[i])==(i>=e.latency()?x[i-e.latency()]:0),"engine dry exact");
    e.reset();check(e.set(ParameterId::Bypass,0),"active");check(e.set(ParameterId::Amount,0),"zero amount");
    for(std::size_t i=0;i<x.size();++i)check(e.push(x[i])==(i>=e.latency()?x[i-e.latency()]:0),"amount zero exact");
    // The real 8ms renderer must remain exact delayed dry in FollowMusic
    // without a valid guide, even when the saved manual mask conflicts.
    for(int rate:{44100,48000,96000}){
        EngineCore guide;check(guide.prepare(rate),"follow prepare");
        check(guide.set(ParameterId::Source,2)&&guide.set(ParameterId::ManualMask,1u<<0)&&
            guide.set(ParameterId::Amount,100),"follow conflict setup");
        std::vector<float> in(rate/2);
        for(int i=0;i<int(in.size());++i){
            in[i]=float(.35*std::sin(2*std::numbers::pi*233*i/rate));
            check(guide.push(in[i])==(i>=int(guide.latency())?in[i-guide.latency()]:0.f),
                "unqualified FollowMusic exact dry, never wrong manual pull");
            check(guide.latest().source==EffectiveSource::Dry&&guide.latest().wetMix==0,"unqualified FollowMusic telemetry");
        }
        check(guide.latency()==unsigned(std::ceil(rate*.008)),"FollowMusic retains latency");
        const auto start=guide.latest().sample;
        guide.setMusic({4,start,1u<<9,.95},4);
        for(int i=0;i<rate/3;++i)guide.push(float(.35*std::sin(2*std::numbers::pi*233*i/rate)));
        check(guide.latest().source==EffectiveSource::Music&&guide.latest().wetMix>.9,"qualified FollowMusic resumes correction");
        guide.setMusic({},0);
        for(int i=0;i<rate/10;++i)guide.push(float(.35*std::sin(2*std::numbers::pi*233*i/rate)));
        check(guide.latest().source==EffectiveSource::Dry&&guide.latest().wetMix==0&&guide.latest().rendererFaults==0,
            "lost guide returns to uncorrected audio");
    }
    r.prepare(48000);for(int i=0;i<10000;++i){float in=i==5000?std::numeric_limits<float>::infinity():.5f;check(std::isfinite(r.push(in,0,1,false)),"invalid recovery");}
    check(r.faults()==1,"invalid sample counted");
    std::cout<<"engine_bytes="<<sizeof(e)<<" renderer_bytes="<<sizeof(r)<<" latency_samples="<<e.latency()<<" integrated_hz="<<corrected<<'\n';
}
