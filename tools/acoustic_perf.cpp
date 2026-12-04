#include "engine_core.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <numbers>
#include <vector>
namespace {bool tracking=false;std::size_t allocations=0;}
void* operator new(std::size_t n){if(tracking)++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
void operator delete[](void* p,std::size_t)noexcept{std::free(p);}
template<class E> std::uint64_t envelopeCount(const E& e){
    if constexpr(requires{e.envelopeGrains();})return e.envelopeGrains();
    else return 0;
}
template<class E> constexpr bool hasEnvelope(){return requires(const E& e){e.envelopeGrains();};}
int main(){
    using namespace antivals;using Clock=std::chrono::steady_clock;
    constexpr int rate=48000,block=64,frames=rate*2;
    std::vector<float> input(frames);double phase=0;
    // Deliberately activate the spectral model: dense harmonic vowel,
    // moderate pitch and spectral variation, target A3 from near 206Hz.
    for(int i=0;i<frames;++i){
        const double t=double(i)/rate;
        const double hz=206*std::exp2(.10*std::sin(2*std::numbers::pi*5*t)/12);
        phase+=2*std::numbers::pi*hz/rate;
        double x=.25*std::sin(phase);
        for(int k=2;k<=30;++k){
            const double f=k*hz;
            const double w=.18*std::exp(-.5*std::pow((f-700-50*std::sin(2*std::numbers::pi*t))/170,2))+
                           .13*std::exp(-.5*std::pow((f-1900)/260,2));
            x+=w*std::sin(k*phase);
        }
        input[i]=float(.45*x);
    }
    std::cout<<"rate,instances,block_mode,blocks,mean_deadline_pct,p999_deadline_pct,max_deadline_pct,ordinary_cpp_allocations,envelope_grains,stereo\n";
    for(int count:{1,16})for(bool stereo:{false,true}){
        auto engines=std::make_unique<EngineCore[]>(count);
        for(int k=0;k<count;++k){
            if(!engines[k].prepare(rate)||!engines[k].set(ParameterId::ManualMask,1<<9)||
               !engines[k].set(ParameterId::Amount,100))return 1;
        }
        std::vector<double> timings;timings.reserve(frames/block);
        std::vector<float> output(std::size_t(count)*block*2);
        double sum=0;allocations=0;
        for(int pos=0;pos<frames;pos+=block){
            tracking=true;const auto start=Clock::now();
            for(int k=0;k<count;++k)for(int i=0;i<block;++i){
                const auto x=input[pos+i];auto* dst=output.data()+std::size_t(k)*block*2+2*i;
                if(stereo){const auto y=engines[k].pushStereo(x,-.8f*x);dst[0]=y.first;dst[1]=y.second;}
                else {dst[0]=engines[k].push(x);dst[1]=0;}
            }
            const auto stop=Clock::now();tracking=false;
            const double pct=100*std::chrono::duration<double>(stop-start).count()*rate/block;
            timings.push_back(pct);sum+=pct;
            for(auto v:output)if(!std::isfinite(v))return 2;
        }
        std::uint64_t envelopes=0;
        for(int k=0;k<count;++k){envelopes+=envelopeCount(engines[k]);if(engines[k].latest().rendererFaults)return 3;}
        if(allocations||(hasEnvelope<EngineCore>()&&envelopes==0))return 4;
        std::sort(timings.begin(),timings.end());
        const auto q=std::size_t(std::ceil(.999*timings.size()))-1;
        std::cout<<rate<<','<<count<<','<<block<<','<<timings.size()<<','<<sum/timings.size()<<','<<timings[q]<<','<<timings.back()<<','<<allocations<<','<<envelopes<<','<<stereo<<'\n';
    }
}
