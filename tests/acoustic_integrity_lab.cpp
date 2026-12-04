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
    static_assert(sizeof(EngineCore)<=226416+16*1024,"Live8 core state budget");
    // Synthetic source-filter vowel: fixed spectral peaks, variable F0.
    // Harmonic sampling limits formant resolution to one output harmonic.
    double maxFormantError=0,maxLocalDip=0,maxEnvelopeRelativeError=0;std::uint64_t refinements=0,marks=0,envelopeGrains=0,reuses=0;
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
            // Quadratic interpolation in log harmonic amplitude gives an
            // exploratory continuous spectral-envelope peak estimate.
            const double lo=amplitude(y,rate,rate/2,rate/4,found-shifted);
            const double hi=amplitude(y,rate,rate/2,rate/4,found+shifted);
            const double a=std::log(std::max(lo,1e-12)),b=std::log(std::max(best,1e-12)),c=std::log(std::max(hi,1e-12));
            const double den=a-2*b+c;
            const double offset=den< -1e-9?std::clamp(.5*(a-c)/den,-.5,.5):0;
            const double estimated=found+offset*shifted;
            maxEnvelopeRelativeError=std::max(maxEnvelopeRelativeError,std::abs(estimated-target)/target);
            std::cout<<"envelope_rate="<<rate<<" f0="<<f0<<" ratio="<<ratio<<" target_hz="<<target<<" estimate_hz="<<estimated<<'\n';
        }
        for(int i=rate/2;i+rate/50<rate;i+=rate/50){
            double a=0,b=0;
            for(int j=i;j<i+rate/50;++j){a+=double(x[j-r.latency()])*x[j-r.latency()];b+=double(y[j])*y[j];}
            maxLocalDip=std::max(maxLocalDip,10*std::log10(a/std::max(b,1e-30)));
        }
        check(r.faults()==0&&r.mix()>.95,"vowel coverage/bounds");
        refinements+=r.phaseRefinements();marks+=r.anchoredMarks();envelopeGrains+=r.envelopeGrains();reuses+=r.envelopeReuses();
    }
    std::cout<<"vowel_cases=12 max_spectral_peak_error_hz="<<maxFormantError<<" max_local_dip_db="<<maxLocalDip<<" phase_refinements="<<refinements<<" anchored_marks="<<marks<<" envelope_grains="<<envelopeGrains<<" model_reuses="<<reuses<<" max_envelope_relative_error="<<maxEnvelopeRelativeError<<'\n';
    check(maxLocalDip<3,"steady vowel local level");
    check(marks>0&&envelopeGrains>0&&reuses>envelopeGrains/2,"measured marks, envelope activation and bounded reuse");
    check(maxEnvelopeRelativeError<=.05,"explicit 5 percent spectral envelope fixture target");
    // The 5% goal remains an explicit qualification metric, not hidden by
    // coarse harmonic-bin resolution or relaxed regression admission.
    // Measured waveform phase recurrence on a known periodic reference,
    // not an EGG-validated glottal closure claim.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer r;check(r.prepare(rate,8,true),"mark prepare");
        const double period=rate/220.;double previous=-1,maxIntervalError=0;unsigned intervals=0;
        auto seen=r.anchoredMarks();
        for(int i=0;i<rate;++i){
            const float x=float(.5*std::sin(2*std::numbers::pi*220*i/rate));
            r.push(x,220,.94,true);
            if(r.anchoredMarks()!=seen){
                const double m=r.lastMeasuredMark();
                if(previous>=0&&i>rate/5){maxIntervalError=std::max(maxIntervalError,std::abs((m-previous)/period-1));++intervals;}
                previous=m;seen=r.anchoredMarks();
            }
        }
        check(intervals>150&&maxIntervalError<.03,"measured mark recurrence");
        std::cout<<"mark_rate="<<rate<<" intervals="<<intervals<<" max_period_relative_error="<<maxIntervalError<<'\n';
    }
    // The actual envelope path must preserve proportional linked channels,
    // not merely a sparse tone which never enters the spectral model.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer l,r;check(l.prepare(rate,8,true)&&r.prepare(rate,8,true),"dense stereo prepare");
        std::array<double,48> w{};double sum=0;
        for(unsigned k=1;k<w.size();++k){const double f=k*180.;w[k]=.5*std::exp(-.5*std::pow((f-700)/140,2))+.35*std::exp(-.5*std::pow((f-1900)/210,2));sum+=w[k];}
        double maxDelta=0;
        for(int i=0;i<rate;++i){
            double v=0;const double p=2*std::numbers::pi*180*i/rate;
            for(unsigned k=1;k<w.size();++k)v+=w[k]*std::sin(k*p);
            const float x=float(.7*v/sum),y=l.pushLinked(x,x,180,1.12,true),z=r.pushLinked(-2*x,x,180,1.12,true);
            maxDelta=std::max(maxDelta,std::abs(double(z)+2*y));
        }
        check(l.envelopeGrains()>0&&l.envelopeGrains()==r.envelopeGrains()&&maxDelta<1e-6&&l.faults()==0&&r.faults()==0,"active dense linked stereo");
        std::cout<<"dense_stereo_rate="<<rate<<" envelope_grains="<<l.envelopeGrains()<<" delta="<<maxDelta<<'\n';
    }
    // Actual shared scheduler: proportional stereo must match its mono
    // reference and share models; a silent or nonperiodic side must not
    // acquire energy from the other channel.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer shared,mono,independent;
        check(shared.prepare(rate,8,true)&&mono.prepare(rate,8,true)&&independent.prepare(rate,8,true),"shared prepare");
        double maxDelta=0,monoDelta=0,silentPeak=0;std::uint32_t rng=1234567;
        for(int i=0;i<rate*2;++i){
            const double p=2*std::numbers::pi*180*i/rate;
            double v=0;
            for(int k=1;k<=32;++k){const double f=k*180.;v+=(.5*std::exp(-.5*std::pow((f-700)/140,2))+.35*std::exp(-.5*std::pow((f-1900)/210,2)))*std::sin(k*p);}
            const float x=float(.16*v);
            const auto y=shared.pushStereo(x,-.8f*x,x,180,1.12,true);
            const auto m=mono.pushLinked(x,x,180,1.12,true);
            maxDelta=std::max(maxDelta,std::abs(double(y.second)+.8*y.first));monoDelta=std::max(monoDelta,std::abs(double(y.first)-m));
            rng=1664525u*rng+1013904223u;
            const float side=i<rate?0.f:float((double(rng)/4294967296.-.5)*.16);
            const auto z=independent.pushStereo(x,side,x,180,1.12,true);
            if(i<rate)silentPeak=std::max(silentPeak,std::abs(double(z.second)));
            check(std::isfinite(z.first)&&std::isfinite(z.second),"nonproportional finite");
        }
        check(shared.sharedModels()>0&&shared.dualModels()==0&&maxDelta<2e-6&&monoDelta<1e-6&&silentPeak==0&&
              shared.faults()==0&&independent.faults()==0,"shared schedule and no crosstalk");
        std::cout<<"shared_stereo_rate="<<rate<<" shared_models="<<shared.sharedModels()<<" dual_models="<<shared.dualModels()<<" mono_delta="<<monoDelta<<" stereo_delta="<<maxDelta<<" silent_peak="<<silentPeak<<'\n';
    }
    // Non-proportional periodic channels: the common scheduler must not
    // force a single spectral table onto both channels. Swap invariance
    // with an identical guide exercises actual independent table analysis.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer a,b;
        check(a.prepare(rate,8,true)&&b.prepare(rate,8,true),"dual spectral prepare");
        double delta=0,energy=0,difference=0;
        for(int i=0;i<rate;++i){
            const double p=2*std::numbers::pi*180*i/rate;double x=0,z=0;
            for(int k=1;k<=32;++k){
                const double f=k*180.,w=.5*std::exp(-.5*std::pow((f-700)/140,2))+.35*std::exp(-.5*std::pow((f-1900)/210,2));
                x+=w*std::sin(k*p);
                z+=w*(1+.18*std::cos(k*.7))*std::sin(k*p+.15);
            }
            const float l=float(.16*x),r=float(.16*z),guide=(l+r)*.5f;
            const auto y=a.pushStereo(l,r,guide,180,1.12,true),q=b.pushStereo(r,l,guide,180,1.12,true);
            delta=std::max({delta,std::abs(double(y.first)-q.second),std::abs(double(y.second)-q.first)});
            if(i>rate/2){energy+=double(y.second)*y.second;difference+=std::pow(double(y.first)-y.second,2);}
        }
        check(a.dualModels()>0&&a.sharedModels()==0&&a.dualModels()==b.dualModels()&&delta<2e-6&&energy>1e-5&&difference>1e-5&&
              a.faults()==0&&b.faults()==0,"independent spectral stereo swap");
        std::cout<<"dual_stereo_rate="<<rate<<" dual_models="<<a.dualModels()<<" swap_delta="<<delta<<" stereo_difference_energy="<<difference<<'\n';
    }
    // Hard-panned vocals must retain the same spectral model and remain
    // silent on the opposite lane irrespective of left/right ordering.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer a,b;
        check(a.prepare(rate,8,true)&&b.prepare(rate,8,true),"panned prepare");
        double delta=0,silent=0;
        for(int i=0;i<rate;++i){
            const double p=2*std::numbers::pi*180*i/rate;double v=0;
            for(int k=1;k<=32;++k){
                const double f=k*180.,w=.5*std::exp(-.5*std::pow((f-700)/140,2))+.35*std::exp(-.5*std::pow((f-1900)/210,2));
                v+=w*std::sin(k*p);
            }
            const float x=float(.16*v);
            const auto y=a.pushStereo(x,0,x,180,1.12,true),z=b.pushStereo(0,x,x,180,1.12,true);
            delta=std::max(delta,std::abs(double(y.first)-z.second));
            silent=std::max({silent,std::abs(double(y.second)),std::abs(double(z.first))});
        }
        check(a.envelopeGrains()>0&&a.envelopeGrains()==b.envelopeGrains()&&delta<1e-6&&silent==0&&
              a.faults()==0&&b.faults()==0,"hard-pan symmetry");
        std::cout<<"hard_pan_rate="<<rate<<" grains="<<a.envelopeGrains()<<" swap_delta="<<delta<<" silent_peak="<<silent<<'\n';
    }
    // Layout reconfiguration must not replay a previous right history.
    {
        RealtimeRenderer r;check(r.prepare(48000,8,true),"layout prepare");
        for(int i=0;i<10000;++i)r.pushStereo(.25f,-.25f,.25f,220,.94,true,true);
        for(int i=0;i<10000;++i)r.push(.125f,220,.94,true,true);
        for(unsigned i=0;i<r.latency()+10;++i){
            const auto y=r.pushStereo(.5f,.375f,.5f,220,.94,true,true);
            check(y.second==(i<r.latency()?0.f:.375f),"layout right history isolation");
        }
        check(r.faults()==0,"layout faults");
    }
    // A correction below 3 cents must not engage wet resynthesis or
    // alter a transient waveform. Exact dry transparency is intentional.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer r;check(r.prepare(rate,8,true),"near-unity prepare");
        std::vector<float> x(rate);
        for(int i=0;i<rate;++i){
            x[i]=float(.5*std::sin(2*std::numbers::pi*220*i/rate)*(1+.5*std::sin(2*std::numbers::pi*17*i/rate)));
            const float y=r.push(x[i],220,.998367,true);
            check(y==(i>=int(r.latency())?x[i-r.latency()]:0),"near-unity exact aligned dry");
        }
        check(r.bridgedSeams()==0&&r.mix()==0,"near-unity no seams");
    }
    // Near-unity correction must never hold a fractional wet state.
    // Enter only above ~6c, leave below ~3c, keep state in between.
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer r;check(r.prepare(rate,8,true),"hysteresis prepare");
        int fractional=0;double maxDip=0;std::vector<float> x(rate),y(rate);
        for(int i=0;i<rate;++i){
            const double t=double(i)/rate;
            double ratio=t<.20?1.0026:t<.40?1.006:t<.70?1.0026:1.001;
            x[i]=float(.5*std::sin(2*std::numbers::pi*220*t));
            y[i]=r.push(x[i],220,ratio,true);
            if(t>.47&&t<.67){fractional+=r.mix()>.01&&r.mix()<.99;}
            if(t>.10&&t<.18)check(r.mix()==0,"hysteretic dry state");
            if(t>.80)check(r.mix()==0,"hysteretic release");
        }
        for(int i=rate/2;i+rate/50<rate*2/3;i+=rate/50){
            double a=0,b=0;
            for(int j=i;j<i+rate/50;++j){a+=double(x[j-r.latency()])*x[j-r.latency()];b+=double(y[j])*y[j];}
            maxDip=std::max(maxDip,10*std::log10(a/std::max(b,1e-30)));
        }
        // Measure the emitted F0, rather than relying only on mix/ratio
        // telemetry, within the held ~4.5c hysteresis region.
        double first=-1,last=-1;unsigned crossings=0;
        for(int j=int(rate*.48);j<int(rate*.66);++j)if(y[j-1]<=0&&y[j]>0){
            const double p=j-1-double(y[j-1])/(double(y[j])-y[j-1]);
            if(first<0)first=p;last=p;++crossings;
        }
        check(crossings>20&&last>first,"near-unity pitch evidence");
        const double hz=(crossings-1)*double(rate)/(last-first);
        const double cents=1200*std::log2(hz/(220*1.0026));
        check(fractional==0&&maxDip<3&&std::abs(cents)<=3&&r.faults()==0,"near-unity pitch and no sustained partial wet cancellation");
        std::cout<<"near_unity_rate="<<rate<<" sustained_fractional_samples="<<fractional<<" max_dip_db="<<maxDip<<" measured_hz="<<hz<<" pitch_error_cents="<<cents<<'\n';
    }
    // A one-sample analysis interruption forces a generation boundary
    // before the ordinary wet ramp can reach zero. Exercise the actual
    // causal emergency bridge, rather than a test which never reaches it.
    unsigned totalForcedSeams=0;
    for(int rate:{44100,48000,96000}){
        RealtimeRenderer r,loud;check(r.prepare(rate,8,true)&&loud.prepare(rate,8,true),"causal seam prepare");
        float last=0;unsigned seams=0;double maxGain=0,maxPeak=0;
        for(int i=0;i<rate*2;++i){
            const double p=2*std::numbers::pi*220*i/rate;
            const float x=float(.5*std::sin(p)+.15*std::sin(2*p)+.08*std::sin(3*p));
            const bool v=i%(rate/7)!=0;const auto before=r.bridgedSeams();
            const float y=r.push(x,220,.94,v),z=loud.push(4*x,220,.94,v);
            if(r.bridgedSeams()!=before){++seams;check(y==last,"causal seam entry continuity");}
            maxGain=std::max(maxGain,std::abs(double(z)-4*y));maxPeak=std::max(maxPeak,std::abs(double(z)));last=y;
            check(std::isfinite(y)&&std::isfinite(z),"causal seam finite");
        }
        check(r.plannedReleases()>0&&maxGain<1e-6&&maxPeak<=2.920001&&r.faults()==0&&loud.faults()==0,"planned causal release");
        totalForcedSeams+=seams;
        std::cout<<"forced_causal_rate="<<rate<<" seams="<<seams<<" planned_releases="<<r.plannedReleases()<<" gain_delta="<<maxGain<<" peak="<<maxPeak<<'\n';
    }
    std::cout<<"total_forced_causal_seams="<<totalForcedSeams<<'\n';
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
