#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <utility>
#include "harmonic_envelope.hpp"
namespace antivals {
// Two-grain pitch-synchronous renderer. Predicted epochs with bounded
// waveform-similarity refinement in causal mode; not measured GCIs.
// Fixed 32 ms legacy comparison is not Live mode.
// One audio owner. No allocation, locking, worker, or unbounded search.
class RealtimeRenderer {
public:
    bool prepare(double rate,double delayMs=32,bool causalHistory=false) noexcept {
        ready_=(rate==44100||rate==48000||rate==96000)&&std::isfinite(delayMs)&&delayMs>=5&&delayMs<=32;
        rate_=ready_?rate:0;delay_=ready_?static_cast<unsigned>(std::ceil(delayMs*.001*rate)):0;
        causalHistory_=causalHistory;envelope_.prepare();ratioAlpha_=ready_?-std::expm1(-1/(.001*rate_)):0;
        releaseSamples_=ready_?std::min(delay_,static_cast<unsigned>(std::ceil(.003*rate_))):0;
        mixStep_=ready_?1/(.003*rate_):0;primeSamples_=ready_?static_cast<unsigned>(std::ceil(rate_/70)):0;
        for(unsigned i=0;i<=windowSize;++i)window_[i]=.5-.5*std::cos(std::numbers::pi*i/windowSize);
        reset();return ready_;
    }
    void reset() noexcept {
        samples_.fill(0);rightSamples_.fill(0);control_.fill(0);reference_.fill(0);clock_=0;epochCount_=0;phase_=0;generation_=0;
        lastVoiced_=false;active_=false;mix_=0;actualRatio_=1;left_={};right_={};faults_=0;bridgeCount_=0;historicalGrains_=0;bridgeRemaining_=0;bridgeStart_=lastOutput_=previousOutput_=0;bridgeSlope_=bridgePeak_=0;hadWet_=false;
        rightLast_=rightPrevious_=rightBridgeStart_=0;rightBridgeSlope_=rightBridgePeak_=0;
        stereoMode_=false;modeStart_=0;sharedModels_=dualModels_=0;
        smoothRatio_=1;generationStart_=0;refinements_=0;anchoredMarks_=plannedReleases_=envelopeGrains_=envelopeReuses_=0;
        seamReasons_.fill(0);lastSeamReason_=0;
        lastMark_=-1;releaseGeneration_=0;releaseDeadline_=0;
        tailRemaining_=tailLength_=0;tailReleases_=0;wetRequested_=false;
    }
    [[nodiscard]] unsigned latency()const noexcept{return delay_;}
    [[nodiscard]] double mix()const noexcept{return mix_;}
    [[nodiscard]] double ratio()const noexcept{return actualRatio_;}
    [[nodiscard]] std::uint64_t faults()const noexcept{return faults_;}
    [[nodiscard]] std::uint64_t bridgedSeams()const noexcept{return bridgeCount_;}
    [[nodiscard]] std::uint64_t historicalGrains()const noexcept{return historicalGrains_;}
    [[nodiscard]] std::uint64_t phaseRefinements()const noexcept{return refinements_;}
    [[nodiscard]] std::uint64_t anchoredMarks()const noexcept{return anchoredMarks_;}
    [[nodiscard]] double lastMeasuredMark()const noexcept{return lastMark_;}
    [[nodiscard]] std::uint64_t plannedReleases()const noexcept{return plannedReleases_;}
    [[nodiscard]] std::uint64_t envelopeGrains()const noexcept{return envelopeGrains_;}
    [[nodiscard]] std::uint64_t envelopeReuses()const noexcept{return envelopeReuses_;}
    [[nodiscard]] std::uint64_t sharedModels()const noexcept{return sharedModels_;}
    [[nodiscard]] std::uint64_t dualModels()const noexcept{return dualModels_;}
    [[nodiscard]] unsigned lastSeamReason()const noexcept{return lastSeamReason_;}
    [[nodiscard]] std::uint64_t tailReleases()const noexcept{return tailReleases_;}
    [[nodiscard]] const std::array<std::uint64_t,3>& seamReasons()const noexcept{return seamReasons_;}
    float push(float input,double hz,double ratio,bool voiced,bool forceDry=false) noexcept {
        return pushLinked(input,input,hz,ratio,voiced,forceDry);
    }
    // Both stereo channels receive exactly the same phase guide. Never use
    // independent per-channel similarity decisions for linked stereo.
    float pushLinked(float input,float guide,double hz,double ratio,bool voiced,bool forceDry=false,bool targetAvailable=true) noexcept {
        return pushFrame<false>(input,0,guide,hz,ratio,voiced,forceDry,targetAvailable).first;
    }
    std::pair<float,float> pushStereo(float input,float right,float guide,double hz,double ratio,bool voiced,bool forceDry=false,bool targetAvailable=true) noexcept {
        return pushFrame<true>(input,right,guide,hz,ratio,voiced,forceDry,targetAvailable);
    }
private:
    template<bool Stereo>
    std::pair<float,float> pushFrame(float input,float other,float guide,double hz,double ratio,bool voiced,bool forceDry,bool targetAvailable) noexcept {
        if(!std::isfinite(input)||std::abs(input)>1e6f){input=0;++faults_;voiced=false;}
        if constexpr(Stereo)if(!std::isfinite(other)||std::abs(other)>1e6f){other=0;++faults_;voiced=false;}
        if(!ready_)return {input,other};
        const auto t=clock_++;
        // Layout transitions preserve PDC but invalidate old model authority.
        if(stereoMode_!=Stereo){stereoMode_=Stereo;modeStart_=t;active_=hadWet_=false;mix_=0;actualRatio_=1;
            lastVoiced_=false;bridgeRemaining_=tailRemaining_=0;releaseGeneration_=0;
            rightLast_=rightPrevious_=0;}
        samples_[t&mask]=input;
        if constexpr(Stereo)rightSamples_[t&mask]=other;
        if(causalHistory_&&(t%referenceStride)==0)
            reference_[(t/referenceStride)&referenceMask]=std::isfinite(guide)&&std::abs(guide)<=1e6f?guide:0;
        voiced=voiced&&std::isfinite(hz)&&hz>=70&&hz<=1000&&std::isfinite(ratio);
        ratio=voiced?std::clamp(ratio,.8,1.25):1;
        // One causal 1ms command smoother, initialized at each voiced onset.
        // Store the command on the output timeline, not the chosen source epoch.
        if(causalHistory_){
            if(!voiced||!lastVoiced_)smoothRatio_=ratio;
            else smoothRatio_+=ratioAlpha_*(ratio-smoothRatio_);
        }else smoothRatio_=ratio;
        // Keep epoch clock advancing at unity; disabled correction is a distinct control state.
        if(voiced){
            const double period=rate_/hz;
            if(!lastVoiced_){++generation_;generationStart_=t;phase_=0;lastMark_=-1;addEpoch(double(t),period,ratio,-1);}
            else {
                phase_+=1/period;
                if(phase_>=1){phase_-=1;const double predicted=double(t)-phase_*period;
                    const double measured=causalHistory_?anchorMark(predicted,period,t):-1;
                    addEpoch(predicted,period,ratio,lastMark_>=0?measured:-1);}
            }
        }
        lastVoiced_=voiced;
        // 47-bit voiced generation + wet-request bit + 16-bit ratio.
        // At 200 generations/s wrap takes >22,000 years. Unity/bypass
        // must not be confused with loss of acoustic generation.
        const double scaled=(smoothRatio_-1)*65536;
        const auto encoded=static_cast<std::uint16_t>(static_cast<int>(scaled+(scaled>=0?.5:-.5))+32768);
        // Near-unity hysteresis acts on correction demand, not PCM level.
        // Never sustain a partial dry/wet blend: different phases can
        // cancel over a long held note even when the pitch shift is tiny.
        // Musical authority can disappear while the same acoustic tone remains.
        // Retain measured epoch history but schedule a dry control sample.
        if(!voiced||forceDry||!targetAvailable)wetRequested_=false;
        else if(!causalHistory_)wetRequested_=std::abs(ratio-1)>1e-5;
        else {
            const double delta=std::abs(smoothRatio_-1);
            if(delta>=.00347)wetRequested_=true;
            else if(delta<=.001735)wetRequested_=false;
        }
        control_[t&mask]=(voiced?(generation_<<17):0)|
            (wetRequested_?(std::uint64_t(1)<<16):0)|encoded;
        if(t<delay_)return {0,0}; // declared fixed delay startup
        const auto n=t-delay_;
        const float dry=samples_[n&mask];
        const float dryR=Stereo&&n>=modeStart_?rightSamples_[n&mask]:0;
        const auto control=control_[n&mask];
        const auto desired=forceDry||!(control&(std::uint64_t(1)<<16))?0:(control>>17);
        const double timelineRatio=1+(double(control_[n&mask]&65535)-32768)/65536;
         // Force-dry authority starts a short ramp only when wet is active.
        // A processor which has never rendered wet remains bit-exact delayed dry.
        if(releaseGeneration_&&(n>releaseDeadline_||desired!=releaseGeneration_)){
            releaseGeneration_=0;releaseDeadline_=0;
        }
        if(bridgeRemaining_)return bridge<Stereo>(dry,dryR);
        if(tailRemaining_)return tail<Stereo>(dry,dryR,n,t,control>>17);
        // No wet data across a newly voiced generation. At seams use a 3ms ramp.
        if(active_&&desired&&desired!=left_.generation){
            if(causalHistory_&&mix_<=1e-9){active_=false;hadWet_=false;actualRatio_=1;}
            else return fallback<Stereo>(dry,dryR,0);
        }
        // Prime enough source history before any two-grain interpolation.
        if(!active_&&desired&&desired!=releaseGeneration_&&n>=modeStart_&&n>=primeSamples_){
            active_=makeGrain<Stereo>(double(n),desired,left_,double(n),t,timelineRatio,nullptr)&&
                makeGrain<Stereo>(left_.center+left_.period/left_.ratio,desired,right_,double(n),t,timelineRatio,&left_);
        }
        if(active_&&double(n)>=right_.center){
            left_=right_;
            Grain next{};
            if(makeGrain<Stereo>(left_.center+left_.period/left_.ratio,left_.generation,next,double(n),t,timelineRatio,&left_))right_=next;
            else {
                active_=false;
                // At a normal grain boundary the previous right grain is
                // still phase-continuous with the last emitted sample.
                // Use its valid causal trajectory for a bounded dry release.
                if(causalHistory_&&hadWet_&&mix_>0&&(control>>17)==left_.generation){
                    tailLength_=std::max(2u,static_cast<unsigned>(std::ceil(.003*rate_)));
                    tailRemaining_=tailLength_;++tailReleases_;
                    return tail<Stereo>(dry,dryR,n,t,control>>17);
                }
            }
        }
        const bool wetAvailable=active_&&right_.center>double(n)&&left_.center<=double(n);
        // The declared audio delay already exposes the next 3ms of control
        // history. Pre-release the outgoing generation before its boundary.
        // No extra audio delay and no future PCM access.
        const auto release=releaseSamples_;
        if(causalHistory_&&wetAvailable&&desired==left_.generation&&release){
            const auto ahead=(control_[(n+release)&mask]>>17);
            if(ahead!=desired&&releaseGeneration_!=desired){
                releaseGeneration_=desired;releaseDeadline_=n+release;++plannedReleases_;
            }
        }
        const bool releasing=causalHistory_&&releaseGeneration_==desired&&n<=releaseDeadline_;
        const double target=wetAvailable&&desired==left_.generation&&!releasing?1:0;
        const double step=mixStep_;
        mix_+=std::clamp(target-mix_,-step,step);
        if(!wetAvailable)return fallback<Stereo>(dry,dryR,1);
        if(mix_<=0){active_=false;actualRatio_=1;hadWet_=false;return emit<Stereo>(dry,dryR);}
        const double u=(double(n)-left_.center)/(right_.center-left_.center);
        // Linear interpolation of a prepared raised-cosine table has
        // maximum absolute interpolation error <= pi^2/(16*N^2).
        const double p=u*windowSize;const auto wi=std::min(windowSize-1,static_cast<unsigned>(p));
        const double w=window_[wi]+(window_[wi+1]-window_[wi])*(p-wi);
        const auto ix=HarmonicEnvelope::index(u);
        double a=0,b=0,ar=0,br=0;
        if(!grainSample<Stereo>(left_,n,t,ix,a,ar)||!grainSample<Stereo>(right_,n,t,ix,b,br)){
            ++faults_;return fallback<Stereo>(dry,dryR,2);
        }
        actualRatio_=left_.ratio;
        hadWet_=true;
        const float y=static_cast<float>(double(dry)+mix_*(a+(b-a)*w-double(dry)));
        const float yr=Stereo?static_cast<float>(double(dryR)+mix_*(ar+(br-ar)*w-double(dryR))):0;
        return emit<Stereo>(y,yr);
    }
private:
    // Emergency seam: bounded continuation of the last emitted trajectory,
    // fading to aligned dry. No stale grain reads or amplitude normalization.
    // Exact first sample and convex peak bound; legacy comparator retains hold.
    // Reasons: generation boundary, unavailable grain, invalid read.
    template<bool Stereo>
    std::pair<float,float> tail(float dry,float dryR,std::uint64_t n,std::uint64_t now,std::uint64_t acousticGeneration) noexcept {
        if(acousticGeneration!=left_.generation){
            tailRemaining_=0;
            return fallback<Stereo>(dry,dryR,0);
        }
        const double offset=double(n)-left_.center;
        double value=0,valueR=0;
        if(left_.envelopeValid){
            const double phase=offset/(left_.period/left_.ratio);
            value=HarmonicEnvelope::sample(left_.table,phase);
            if constexpr(Stereo)valueR=HarmonicEnvelope::sample(left_.tableR,phase);
        }else{
            const double source=left_.source+offset;
            if(source<0||source>=double(now)||double(now)-source>=capacity-1){
                tailRemaining_=0;return fallback<Stereo>(dry,dryR,1);
            }
            const auto i=static_cast<std::uint64_t>(source);
            if((control_[i&mask]>>17)!=left_.generation||
               (control_[(i+1)&mask]>>17)!=left_.generation||!read(source,now,value)||
               (Stereo&&!readRight(source,now,valueR))){
                tailRemaining_=0;return fallback<Stereo>(dry,dryR,1);
            }
        }
        // Linear reduction of the existing wet authority; no new amplitude
        // gain, no repeat beyond the fixed 3ms release budget.
        mix_*=double(tailRemaining_-1)/tailRemaining_;
        --tailRemaining_;
        if(!tailRemaining_){mix_=0;hadWet_=false;actualRatio_=1;}
        return emit<Stereo>(static_cast<float>(double(dry)+mix_*(value-double(dry))),
            Stereo?static_cast<float>(double(dryR)+mix_*(valueR-double(dryR))):0);
    }
    template<bool Stereo>
    std::pair<float,float> fallback(float dry,float dryR,unsigned reason)noexcept{
        active_=false;mix_=0;actualRatio_=1;
        if(hadWet_){
            bridgeStart_=lastOutput_;bridgeSlope_=causalHistory_?double(lastOutput_)-previousOutput_:0;
            bridgePeak_=std::max(std::abs(double(lastOutput_)),std::abs(double(previousOutput_)));
            if constexpr(Stereo){
                rightBridgeStart_=rightLast_;rightBridgeSlope_=causalHistory_?double(rightLast_)-rightPrevious_:0;
                rightBridgePeak_=std::max(std::abs(double(rightLast_)),std::abs(double(rightPrevious_)));
            }
            bridgeLength_=std::max(2u,static_cast<unsigned>(std::ceil(.0015*rate_)));
            bridgeRemaining_=bridgeLength_;++bridgeCount_;++seamReasons_[reason];lastSeamReason_=reason;hadWet_=false;
            return bridge<Stereo>(dry,dryR);
        }
        return emit<Stereo>(dry,dryR);
    }
    template<bool Stereo>
    std::pair<float,float> bridge(float dry,float dryR)noexcept{
        const double u=double(bridgeRemaining_-1)/double(bridgeLength_-1);
        const double w=u*u*(3-2*u);
        const double elapsed=double(bridgeLength_-bridgeRemaining_);
        // Limit extrapolation to 4 samples of slope and the recent output
        // range. Scale-equivariant even for >0dBFS float; no output limiter.
        const double continuation=std::clamp(double(bridgeStart_)+bridgeSlope_*std::min(elapsed,4.)*u,
                                             -bridgePeak_,bridgePeak_);
        --bridgeRemaining_;
        float yr=0;
        if constexpr(Stereo){
            const auto cr=std::clamp(double(rightBridgeStart_)+rightBridgeSlope_*std::min(elapsed,4.)*u,-rightBridgePeak_,rightBridgePeak_);
            yr=static_cast<float>(w*cr+(1-w)*dryR);
        }
        return emit<Stereo>(static_cast<float>(w*continuation+(1-w)*dry),yr);
    }
    template<bool Stereo>
    std::pair<float,float> emit(float sample,float other) noexcept {
        previousOutput_=lastOutput_;lastOutput_=sample;
        if constexpr(Stereo){rightPrevious_=rightLast_;rightLast_=other;}
        return {sample,other};
    }
    struct Epoch {double source{},period{},ratio{1};std::uint64_t generation{};double measured{-1};};
    struct Grain {double center{},source{},period{},ratio{1};std::uint64_t generation{};
        HarmonicEnvelope::Table table{},tableR{};bool envelopeValid{};
        double modelSource{},modelPeriod{},modelRatio{1};};
    static constexpr unsigned capacity=8192,mask=capacity-1,epochCapacity=128;
    void addEpoch(double pos,double period,double ratio,double measured)noexcept{
        epochs_[epochCount_&(epochCapacity-1)]={pos,period,ratio,generation_,measured};++epochCount_;
    }
    template<bool Stereo>
    bool makeGrain(double center,std::uint64_t generation,Grain& g,double outputStart,
                   std::uint64_t now,double timelineRatio,const Grain* previous) noexcept{
        double best=1e30;const Epoch* chosen=nullptr;
        const auto count=std::min<std::uint64_t>(epochCount_,epochCapacity);
        for(std::uint64_t i=0;i<count;++i){
            const auto& e=epochs_[(epochCount_-1-i)&(epochCapacity-1)];
            if(e.generation!=generation)continue;
            // A grain read must never require future PCM. At short delay use
            // a retained same-generation epoch rather than a future mark.
            if(causalHistory_&&(e.source>center+double(delay_)-2||e.source+outputStart-center<0))continue;
            if constexpr(Stereo)if(e.source+outputStart-center<double(modeStart_))continue;
            const double d=std::abs(e.source-center);
            if(d<best){best=d;chosen=&e;}
            else if(chosen&&e.source<center)break;
        }
        if(!chosen||best>chosen->period*(causalHistory_?2.25:.8))return false;
        if(causalHistory_&&best>chosen->period*.8)++historicalGrains_;
        g={center,chosen->source,chosen->period,causalHistory_?std::clamp(timelineRatio,.8,1.25):chosen->ratio,generation};
        if(causalHistory_&&generation==generation_){
            // The spectral table is referenced to a cycle landmark, not
            // the overlap-dependent waveform-alignment offset.
            const double measured=chosen->measured;
            // Preserve the verified time-domain source schedule when the
            // harmonic model is not admitted. Actual landmarks are used
            // only for the cycle-domain model, never blindly substituted.
            if(measured>=0&&measured-2*g.period>=double(generationStart_)&&
               measured<=g.center+double(delay_)-2&&measured+outputStart-g.center>=0&&
               g.period>=rate_/300&&g.period<=rate_/85){
                if(previous&&previous->envelopeValid&&previous->generation==generation&&
                   reusableEnvelope(*previous,measured,g.period,g.ratio,now,false)&&
                   (!Stereo||reusableEnvelope(*previous,measured,g.period,g.ratio,now,true))){
                    g.table=previous->table;if constexpr(Stereo)g.tableR=previous->tableR;g.envelopeValid=true;
                    g.modelSource=previous->modelSource;g.modelPeriod=previous->modelPeriod;g.modelRatio=previous->modelRatio;
                    ++envelopeReuses_;
                }else{
                    g.envelopeValid=envelope_.build(measured,g.period,g.ratio,[&](double p,double& v){return read(p,now,v);},g.table);
                    if constexpr(Stereo){
                        double scale=0;
                        if(g.envelopeValid){
                            if(proportionalCycles(measured,g.period,now,scale)){
                                for(unsigned i=0;i<HarmonicEnvelope::size;++i)g.tableR[i]=static_cast<float>(scale*g.table[i]);
                                ++sharedModels_;
                            }else{
                                g.envelopeValid=envelope_.build(measured,g.period,g.ratio,[&](double p,double& v){return readRight(p,now,v);},g.tableR);
                                if(g.envelopeValid)++dualModels_;
                            }
                        }else if(proportionalCycles(measured,g.period,now,scale,true)&&scale==0){
                            // A genuinely silent left channel must not veto
                            // the right's otherwise eligible periodic model.
                            // The mirrored hard-panned case is symmetric.
                            g.envelopeValid=envelope_.build(measured,g.period,g.ratio,[&](double p,double& v){return readRight(p,now,v);},g.tableR);
                            if(g.envelopeValid){g.table.fill(0);++sharedModels_;}
                        }
                    }
                    if(g.envelopeValid){g.modelSource=measured;g.modelPeriod=g.period;g.modelRatio=g.ratio;}
                }
                if(g.envelopeValid){g.source=measured;++envelopeGrains_;}
            }
            if(!g.envelopeValid&&desiredSimilarity(g,previous,outputStart,now))++refinements_;
        }
        return true;
    }
    // A cycle may reuse the table only if it still agrees with the
    // ORIGINAL measured model cycle, not a chain of preceding copies.
    // Bound model age by 20ms and compare real PCM, level and ratio.
    bool reusableEnvelope(const Grain& old,double source,double period,double ratio,std::uint64_t now,bool right)const noexcept {
        if(source<old.modelSource||source-old.modelSource>rate_*.020||
           std::abs(period/old.modelPeriod-1)>.025||std::abs(ratio-old.modelRatio)>.002)return false;
        if(source==old.modelSource&&period==old.modelPeriod&&ratio==old.modelRatio)return true;
        double aa=0,bb=0,ab=0,diff=0,peak=0;
        for(unsigned j=0;j<24;++j){
            const double u=(j+.5)/24;double a=0,b=0;
            const auto get=[&](double p,double& v){return right?readRight(p,now,v):read(p,now,v);};
            if(!get(old.modelSource-old.modelPeriod+u*old.modelPeriod,a)||
               !get(source-period+u*period,b))return false;
            aa+=a*a;bb+=b*b;ab+=a*b;diff+=(a-b)*(a-b);peak=std::max(peak,std::abs(b));
        }
        if(!(aa>1e-14&&bb>1e-14&&ab>=.995*std::sqrt(aa*bb)&&
               bb>=.96*aa&&bb<=1.04*aa&&diff<=.012*aa))return false;
        // Reuse must satisfy the current source-cycle peak, too. The cheap
        // sampled lower bound usually suffices; only then scan host PCM.
        double modelPeak=0;
        for(float v:right?old.tableR:old.table)modelPeak=std::max(modelPeak,std::abs(double(v)));
        if(peak>=modelPeak)return true;
        for(double p=std::ceil(source-period);p<=source;++p){
            double v=0;if(!(right?readRight(p,now,v):read(p,now,v)))return false;
            if(std::abs(v)>=modelPeak)return true;
        }
        return false;
    }
    // Bounded reference history at hostRate/4 (4096 host samples).
    // Compare a backward-only pre-roll at the overlap entry. The candidate
    // remains inside the existing causal read budget. No per-sample search.
    static constexpr unsigned referenceStride=4,referenceCapacity=1024,referenceMask=referenceCapacity-1;
    bool refRead(double pos,std::uint64_t now,double& value)const noexcept {
        const double end=double(now/referenceStride*referenceStride);
        if(pos<double(generationStart_)||pos<0||pos+referenceStride>end||
           end-pos>=double((referenceCapacity-1)*referenceStride))return false;
        const double q=pos/referenceStride;const auto i=static_cast<std::uint64_t>(q);
        const double a=reference_[i&referenceMask],b=reference_[(i+1)&referenceMask];
        value=a+(b-a)*(q-double(i));return true;
    }
    // Measured pitch-synchronous landmark: select the strongest local
    // guide slope in a bounded window about the prior mark trajectory.
    // Not an EGG-validated GCI. Prediction remains a confidence fallback.
    double anchorMark(double predicted,double period,std::uint64_t now) noexcept {
        const double center=lastMark_>=0?lastMark_+period:predicted-.5*period;
        const double radius=period*(lastMark_>=0?.13:.23);
        if(lastMark_>=0){
            // Track the same waveform landmark, not just the strongest
            // slope (which may alternate among harmonics/polarities).
            const double spacing=std::max(4.,period/16);
            std::array<double,12> target{};double aa=0;
            bool valid=true;
            for(unsigned j=0;j<target.size();++j){
                if(!refRead(lastMark_-(j+1)*spacing,now,target[j])){valid=false;break;}
                aa+=target[j]*target[j];
            }
            if(valid&&aa>1e-16){
                auto score=[&](double offset) noexcept {
                    double bb=0,ab=0;
                    for(unsigned j=0;j<target.size();++j){
                        double x=0;if(!refRead(center+offset-(j+1)*spacing,now,x))return -2.;
                        bb+=x*x;ab+=target[j]*x;
                    }
                    return bb>1e-16?ab/std::sqrt(aa*bb):-2.;
                };
                double best=score(0),shift=0;
                // Exact recurrence wins on a stable periodic waveform.
                if(best<.998)for(int k=-8;k<=8;++k)if(k){
                    const double d=radius*k/8,s=score(d)-.015*std::abs(k)/8.;
                    if(s>best){best=s;shift=d;}
                }
                const double p=center+shift;
                if(best>=.83&&p<=predicted&&p>lastMark_+.7*period){
                    lastMark_=p;++anchoredMarks_;return p;
                }
            }
            lastMark_=-1; // no unbounded propagation of an unverified mark
        }
        // Seed from a measured high-slope landmark in completed history.
        const double seed=predicted-.5*period;
        double best=0,position=seed,energy=0;unsigned count=0;
        for(int k=-8;k<=8;++k){
            const double p=seed+period*.23*k/8;double a=0,b=0;
            if(!refRead(p-2,now,a)||!refRead(p+2,now,b))continue;
            const double slope=std::abs(b-a);energy+=slope*slope;++count;
            const double score=slope*(1-.12*std::abs(k)/8.);
            if(score>best){best=score;position=p;}
        }
        if(count>=9&&energy>1e-18&&best>=.8*std::sqrt(energy/count)&&position>=double(generationStart_)){
            lastMark_=position;++anchoredMarks_;return position;
        }
        return predicted;
    }
    bool desiredSimilarity(Grain& g,const Grain* previous,double outputStart,std::uint64_t now) const noexcept {
        if(previous&&previous->generation!=g.generation)return false;
        const double anchor=previous?previous->source+outputStart-previous->center:outputStart;
        const double incoming=g.source+outputStart-g.center;
        const double period=g.period;
        // Narrow local correction for overlap; wider phase alignment only
        // for wet entry. Keep the waveform itself at original sample rate.
        const double radius=period*(previous?.065:.5);
        const double spacing=std::max(4.,period/16);
        std::array<double,12> target{};double aa=0;
        for(unsigned j=0;j<target.size();++j){
            if(!refRead(anchor-(j+1)*spacing,now,target[j]))return false;
            aa+=target[j]*target[j];
        }
        if(aa<1e-16)return false;
        auto score=[&](double shift) noexcept {
            if(g.source+shift>g.center+double(delay_)-2||incoming+shift<0)return -2.;
            double bb=0,ab=0;
            for(unsigned j=0;j<target.size();++j){
                double b=0;
                if(!refRead(incoming+shift-(j+1)*spacing,now,b))return -2.;
                bb+=b*b;ab+=target[j]*b;
            }
            if(bb<1e-16)return -2.;
            return ab/std::sqrt(aa*bb);
        };
        const double base=score(0);if(base> .995)return false;
        double best=base,offset=0;
        for(int k=-4;k<=4;++k)if(k){
            const double shift=radius*k/4;
            const double s=score(shift)-.012*std::abs(k)/4;
            if(s>best){best=s;offset=shift;}
        }
        if(offset==0||best<.65||best<base+.025)return false;
        g.source+=offset;return true;
    }
    // A shared table is allowed only after checking actual full-rate PCM
    // across both completed cycles. Nonproportional stereo gets its own
    // table under the SAME admission and synthesis schedule.
    bool proportionalCycles(double source,double period,std::uint64_t now,double& scale,bool swap=false)const noexcept {
        const double start=std::floor(source-2*period),end=std::ceil(source);
        if(start<double(modeStart_)||start<0||end>double(now)||double(now)-start>=capacity-1)return false;
        const auto first=static_cast<std::uint64_t>(start),last=static_cast<std::uint64_t>(end);
        const auto& primary=swap?rightSamples_:samples_;
        const auto& secondary=swap?samples_:rightSamples_;
        double peak=0,otherPeak=0,pivot=0,pivotR=0;
        for(auto i=first;i<=last;++i){
            const double a=primary[i&mask],b=secondary[i&mask];
            if(std::abs(a)>peak){peak=std::abs(a);pivot=a;pivotR=b;}
            otherPeak=std::max(otherPeak,std::abs(b));
        }
        if(peak<1e-9)return false;
        scale=pivotR/pivot;
        if(std::abs(scale)>1e6)return false;
        const double tolerance=otherPeak*2e-7;
        for(auto i=first;i<=last;++i)
            if(std::abs(double(secondary[i&mask])-scale*double(primary[i&mask]))>tolerance)return false;
        return true;
    }
    template<bool Stereo>
    bool grainSample(const Grain& g,std::uint64_t n,std::uint64_t now,HarmonicEnvelope::Index ix,double& a,double& ar)const noexcept {
        if(g.envelopeValid){
            a=HarmonicEnvelope::sampleAt(g.table,ix);
            if constexpr(Stereo)ar=HarmonicEnvelope::sampleAt(g.tableR,ix);
            return true;
        }
        const double pos=g.source+double(n)-g.center;
        return read(pos,now,a)&&(!Stereo||readRight(pos,now,ar));
    }
    bool readRight(double pos,std::uint64_t now,double& value)const noexcept {
        if(pos<double(modeStart_)||pos<0||pos>=double(now)||double(now)-pos>=capacity-1)return false;
        const auto i=static_cast<std::uint64_t>(pos);const double a=rightSamples_[i&mask],b=rightSamples_[(i+1)&mask];
        value=a+(b-a)*(pos-double(i));return true;
    }
    bool read(double pos,std::uint64_t now,double& value)const noexcept{
        if(pos<0||pos>=double(now)||double(now)-pos>=capacity-1)return false;
        const auto i=static_cast<std::uint64_t>(pos);const double a=samples_[i&mask],b=samples_[(i+1)&mask];
        value=a+(b-a)*(pos-double(i));return true;
    }
    std::array<float,capacity> samples_{},rightSamples_{};
    std::array<float,referenceCapacity> reference_{};
    std::array<std::uint64_t,capacity> control_{};
    std::array<Epoch,epochCapacity> epochs_{};
    HarmonicEnvelope envelope_{};Grain left_{},right_{};double rate_{},phase_{},mix_{},actualRatio_{1};
    std::uint64_t clock_{},epochCount_{},generation_{},faults_{};
    unsigned delay_{},bridgeLength_{},bridgeRemaining_{};bool ready_{},causalHistory_{},lastVoiced_{},active_{},hadWet_{};
    float bridgeStart_{},lastOutput_{},previousOutput_{};
    double bridgeSlope_{},bridgePeak_{},smoothRatio_{1},ratioAlpha_{};
    std::uint64_t bridgeCount_{},historicalGrains_{},refinements_{},generationStart_{},anchoredMarks_{},plannedReleases_{},envelopeGrains_{},envelopeReuses_{},releaseGeneration_{},releaseDeadline_{};
    double lastMark_{-1};
    std::array<std::uint64_t,3> seamReasons_{};unsigned lastSeamReason_{};
    unsigned tailRemaining_{},tailLength_{};std::uint64_t tailReleases_{};bool wetRequested_{};
    float rightLast_{},rightPrevious_{},rightBridgeStart_{};
    double rightBridgeSlope_{},rightBridgePeak_{};
    bool stereoMode_{};std::uint64_t modeStart_{},sharedModels_{},dualModels_{};
    static constexpr unsigned windowSize=1024;
    std::array<double,windowSize+1> window_{};
    unsigned releaseSamples_{},primeSamples_{};double mixStep_{};
};
}
