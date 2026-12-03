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
    r.prepare(48000);for(int i=0;i<10000;++i){float in=i==5000?std::numeric_limits<float>::infinity():.5f;check(std::isfinite(r.push(in,0,1,false)),"invalid recovery");}
    check(r.faults()==1,"invalid sample counted");
    std::cout<<"engine_bytes="<<sizeof(e)<<" renderer_bytes="<<sizeof(r)<<" latency_samples="<<e.latency()<<" integrated_hz="<<corrected<<'\n';
}
