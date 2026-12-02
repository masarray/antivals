#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <vector>
namespace antivals {
// M3a OFFLINE oracle laboratory, NOT an audio callback implementation.
// Fractional source epochs in samples, one desired frequency ratio per epoch.
// Caller supplies ground truth; no claim about estimated epochs or live latency.
struct OracleEpoch {double sample{},ratio{1};};
struct OracleResult {std::vector<float> pcm;std::size_t uncovered{},invalidSamples{};bool valid{};};
inline OracleResult oraclePsola(std::span<const float> input,std::span<const OracleEpoch> epochs) {
    OracleResult r;
    if(input.empty()||epochs.size()<3||epochs.size()>input.size())return r;
    bool unity=true;
    for(std::size_t i=0;i<epochs.size();++i){
        const auto e=epochs[i];
        if(!std::isfinite(e.sample)||e.sample<0||e.sample>double(input.size()-1)||
           !std::isfinite(e.ratio)||e.ratio<.8||e.ratio>1.25||
           (i&&(e.sample-epochs[i-1].sample<8||e.sample-epochs[i-1].sample>4096)))return r;
        unity=unity&&e.ratio==1;
    }
    r.pcm.assign(input.begin(),input.end());r.valid=true;
    for(auto& x:r.pcm)if(!std::isfinite(x)||std::abs(x)>1e6f){x=0;++r.invalidSamples;}
    if(unity)return r; // exact identity including finite +12dBFS float input
    const auto dry=r.pcm;
    std::vector<double> sum(input.size()),weight(input.size());
    auto interp=[&](double p){
        const auto i=static_cast<std::size_t>(p);
        if(i+1>=dry.size())return double(dry.back());
        return double(dry[i])+(double(dry[i+1])-dry[i])*(p-double(i));
    };
    std::size_t j=1;
    double target=epochs[1].sample;
    const double last=epochs[epochs.size()-2].sample;
    // Each grain is centered at a synthesis epoch; source is nearest time-aligned
    // interior epoch. Left/right support follows adjacent source epochs.
    // At least 6.4 samples per step, hence bounded by input size.
    while(target<=last){
        while(j+2<epochs.size()&&std::abs(epochs[j+1].sample-target)<std::abs(epochs[j].sample-target))++j;
        const auto e=epochs[j];const double left=e.sample-epochs[j-1].sample,right=epochs[j+1].sample-e.sample;
        const auto lo=static_cast<std::size_t>(std::max(0.0,std::ceil(target-left)));
        const auto hi=static_cast<std::size_t>(std::min(double(input.size()-1),std::floor(target+right)));
        for(std::size_t n=lo;n<=hi;++n){
            const double off=double(n)-target;
            const double w=.5+.5*std::cos(std::numbers::pi*off/(off<0?left:right));
            const double pos=e.sample+off;
            if(pos>=0&&pos<=double(input.size()-1)){sum[n]+=w*interp(pos);weight[n]+=w;}
        }
        target+=(left+right)*.5/e.ratio;
    }
    const double first=epochs[1].sample,fadeIn=epochs[2].sample-first;
    const double fadeOut=last-epochs[epochs.size()-3].sample;
    for(std::size_t i=0;i<input.size();++i){
        const double pos=double(i);
        const double mix=std::clamp(std::min((pos-first)/fadeIn,(last-pos)/fadeOut),0.0,1.0);
        if(mix==0)continue;
        if(weight[i]<=1e-9){++r.uncovered;continue;} // dry fallback, never zero-fill
        r.pcm[i]=static_cast<float>(double(dry[i])+(sum[i]/weight[i]-double(dry[i]))*mix);
    }
    return r;
}
}
