#include "engine_core.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
#include <vector>
using namespace antivals;
static void check(bool b,const char* s){if(!b){std::cerr<<"FAIL: "<<s<<'\n';std::exit(1);}}
static double amplitude(const std::vector<float>& x,int rate,int start,int count,double hz){
    double a=0,b=0;
    for(int i=0;i<count;++i){
        const double p=2*std::numbers::pi*hz*i/rate,w=.5-.5*std::cos(2*std::numbers::pi*i/count);
        a+=w*x[start+i]*std::cos(p);b+=w*x[start+i]*std::sin(p);
    }
    return 4*std::hypot(a,b)/count;
}
int main(){
    // Synthetic source-filter vowel: fixed spectral peaks, variable F0.
    // Harmonic sampling limits formant resolution to one output harmonic.
    double maxFormantError=0,maxLocalDip=0;std::uint64_t refinements=0;
    for(int rate:{44100,48000,96000})for(double f0:{110.,180.})for(double ratio:{.94,1.12}){
        RealtimeRenderer r;check(r.prepare(rate,8,true),"Live8 prepare");
        std::vector<float> x(rate),y(rate);double phase=0;
        const auto env=[](double f){return .5*std::exp(-.5*std::pow((f-700)/140,2))+.35*std::exp(-.5*std::pow((f-1900)/210,2));};
        std::array<double,48> weights{};double sum=0;
        for(unsigned h=1;h<weights.size();++h){weights[h]=env(h*f0);sum+=weights[h];}
        for(int i=0;i<rate;++i){
            phase+=2*std::numbers::pi*f0/rate;double s=0;
            for(unsigned h=1;h<weights.size();++h)s+=weights[h]*std::sin(h*phase);
            x[i]=float(.8*s/sum);y[i]=r.push(x[i],f0,ratio,true);
            check(std::isfinite(y[i]),"finite vowel");
        }
        const double shifted=f0*ratio;
        for(double target:{700.,1900.}){
            double best=0,found=0;
            for(int h=1;h<48;++h)if(std::abs(h*shifted-target)<400){
                double a=amplitude(y,rate,rate/2,rate/4,h*shifted);
                if(a>best){best=a;found=h*shifted;}
            }
            check(best>1e-5,"spectral band exists");
            const double error=std::abs(found-target);
            maxFormantError=std::max(maxFormantError,error);
            check(error<=shifted*1.5,"spectral peak remains within 1.5 output harmonics");
        }
        for(int i=rate/2;i+rate/50<rate;i+=rate/50){
            double a=0,b=0;
            for(int j=i;j<i+rate/50;++j){a+=double(x[j-r.latency()])*x[j-r.latency()];b+=double(y[j])*y[j];}
            maxLocalDip=std::max(maxLocalDip,10*std::log10(a/std::max(b,1e-30)));
        }
        check(r.faults()==0&&r.mix()>.95,"vowel coverage/bounds");
        refinements+=r.phaseRefinements();
    }
    std::cout<<"vowel_cases=12 max_spectral_peak_error_hz="<<maxFormantError<<" max_local_dip_db="<<maxLocalDip<<" phase_refinements="<<refinements<<'\n';
    // Dynamic ratio, voicing loss and linked stereo guide: identical source
    // schedule for both channels, no gain-dependent selection or added delay.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer l,r;check(l.prepare(rate,8,true)&&r.prepare(rate,8,true),"linked prepare");
        double phase=0,maxDelta=0,maxPeak=0;float last=0;unsigned seams=0;
        for(int i=0;i<rate*2;++i){
            const double t=double(i)/rate,hz=180*std::exp2(.6*std::sin(2*std::numbers::pi*3*t)/12);
            phase+=2*std::numbers::pi*hz/rate;
            const float x=float(.5*std::sin(phase)+.18*std::sin(2*phase)+.07*std::sin(3*phase));
            const bool voiced=i%(rate/5)<rate/6;const double ratio=1+.10*std::sin(2*std::numbers::pi*2*t);
            const auto before=l.bridgedSeams();
            const float a=l.pushLinked(x,x,hz,ratio,voiced),b=r.pushLinked(-2*x,x,hz,ratio,voiced);
            if(l.bridgedSeams()!=before){++seams;check(a==last,"emergency bridge entry continuous");}
            maxDelta=std::max(maxDelta,std::abs(double(b)+2*a));maxPeak=std::max(maxPeak,std::abs(double(a)));last=a;
            check(std::isfinite(a)&&std::isfinite(b),"dynamic finite");
        }
        check(maxDelta<1e-6&&maxPeak<=.750001&&l.faults()==0&&r.faults()==0,"linked signal integrity");
        check(l.latency()==static_cast<unsigned>(std::ceil(rate*.008)),"fixed PDC");
        std::cout<<"dynamic_rate="<<rate<<" seams="<<seams<<" refinements="<<l.phaseRefinements()<<" stereo_delta="<<maxDelta<<" peak="<<maxPeak<<'\n';
    }
}
