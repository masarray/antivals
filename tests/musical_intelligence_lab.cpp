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
    check(tracker.update(both(440),h).hz==220,"measured fundamental survives isolated consensus octave spike");
    check(tracker.update(both(220),h).voiced,"octave spike recovery");
    for(int i=0;i<3;++i)check(tracker.update(both(440),h).hz==220,"measured fundamental survives bounded octave confirmation");
    check(tracker.update(both(440),h).hz==440,"real octave leap admitted on fourth consensus");
    tracker.reset();
    check(tracker.update(both(220),none).hz==220,"unsupported octave case initial lock");
    for(int i=0;i<3;++i)check(!tracker.update(both(440),none).voiced,"no measured prior period must abstain");
    check(tracker.update(both(440),none).hz==440,"unsupported real octave still admitted on fourth consensus");
    for(int i=0;i<8;++i)check(!tracker.update({},none).voiced,"no fabricated F0 in gap");
    check(!tracker.update({p(440),p(220)},h).voiced,"expired trajectory cannot force octave");
    check(tracker.update(both(220),none).voiced,"reacquisition");
    check(!tracker.update(both(220),h,true).voiced,"fault reset");
    check(!tracker.update({p(440),p(220)},h).voiced,"fault clears continuity");
    check(tracker.update(both(220),h).voiced,"new consensus");
    for(int i=0;i<8;++i)check(tracker.update({p(440),p(220)},h).voiced,"bounded alternate support");
    check(!tracker.update({p(440),p(220)},h).voiced,"persistent conflict expires");
    check(!tracker.update({p(440),p(220)},h).voiced,"no indefinite subharmonic lock");
    // Moderate joint periodicity has corrective authority only when the
    // measured hypothesis stays within the established causal trajectory.
    tracker.reset();check(tracker.update(both(220),none).voiced,"weak continuation starts from consensus");
    PitchHypotheses closeWeak;closeWeak.add(p(221,.83));closeWeak.add(p(440,.99));
    check(std::abs(tracker.update({},closeWeak).hz-221)<1e-9,"joint measured weak continuation avoids false gap");
    PitchHypotheses farWeak;farWeak.add(p(255,.83));
    check(!tracker.update({},farWeak).voiced,"weak distant hypothesis cannot invent tone");
    tracker.reset();check(!tracker.update({},closeWeak).voiced,"weak evidence cannot seed a new note");
    // Render real PCM through the same tracker -> note intent -> causal
    // renderer path used by EngineCore. Deliberately inject 1/2/3 frame
    // octave consensus spikes; each frame still contains the measured
    // fundamental of this continuous voice. Compared with identical clean
    // evidence, no audible control/PCM discontinuity may be introduced.
    for(int rate:{44100,48000,96000}){
        TemporalPitch cleanTrack,spikeTrack;NoteIntent cleanIntent,spikeIntent;
        RealtimeRenderer cleanRender,spikeRender;
        check(cleanIntent.prepare(rate)&&spikeIntent.prepare(rate)&&
            cleanRender.prepare(rate,8,true)&&spikeRender.prepare(rate,8,true),"octave continuity prepare");
        Config config;MidiTargets midi;PitchEstimate cleanPitch{},spikePitch{};
        CorrectionIntent cleanCmd{},spikeCmd{};const double hz=midiToHz(57.30);
        unsigned hop=static_cast<unsigned>(std::lround(rate/(rate==96000?8.:4.)*.005))*(rate==96000?8u:4u);
        unsigned observations=0,spikes=0,samplesWet=0;
        double phase=0;
        for(int i=0;i<rate*2;++i){
            if(static_cast<unsigned>(i)%hop==0){
                ++observations;
                const bool spike=observations==121||(observations>=181&&observations<=182)||
                    (observations>=241&&observations<=243);
                PitchHypotheses measured;measured.add(p(hz,.94));measured.add(p(2*hz,.99));
                cleanPitch=cleanTrack.update(both(hz),measured);
                spikePitch=spikeTrack.update(both(spike?2*hz:hz),measured);
                cleanCmd=cleanIntent.update(cleanPitch,i+1,config,midi);
                spikeCmd=spikeIntent.update(spikePitch,i+1,config,midi);
                if(spike){
                    ++spikes;
                    check(spikePitch.voiced&&std::abs(spikePitch.hz-hz)<1e-8&&
                        spikeCmd.target.target.note==cleanCmd.target.target.note,"measured octave ambiguity retains actual note authority");
                }
            }
            phase+=2*std::numbers::pi*hz/rate;
            const float x=static_cast<float>(.45*std::sin(phase)+.22*std::sin(2*phase+.3)+.09*std::sin(3*phase-.2));
            const auto clean=cleanRender.push(x,cleanPitch.hz,cleanCmd.ratio,cleanPitch.voiced);
            const auto spike=spikeRender.push(x,spikePitch.hz,spikeCmd.ratio,spikePitch.voiced);
            check(clean==spike,"transient octave ambiguity introduces no output difference");
            if(i>rate/2&&spikeRender.mix()>.99)++samplesWet;
        }
        std::cout<<"octave_consensus_continuity_rate="<<rate<<" transient_frames="<<spikes
            <<" wet_samples="<<samplesWet<<" PCM_bit_identical=1 faults="<<spikeRender.faults()<<'\n';
        check(spikes==6&&samplesWet>rate*1.4&&spikeRender.faults()==0&&
            spikeRender.latency()==static_cast<unsigned>(std::ceil(rate*.008)),"unchanged delay and sustained wet coverage under measured octave ambiguity");
    }
    // Actual StreamingPitch hypotheses from a deterministic, continuous
    // vocal-like harmonic fixture. Short attenuations of odd harmonics
    // make the two primary detectors briefly agree at the second
    // harmonic while the full-period lag remains measurable. No artificial
    // hypotheses, generation resets or musical audio are injected here.
    for(int rate:{44100,48000,96000}){
        StreamingPitch detector;TemporalPitch temporal;EngineCore engine;
        check(detector.prepare(rate)&&engine.prepare(rate),"harmonic ambiguity pipeline prepare");
        const double hz=220*std::exp2(22./1200);
        PitchEstimate prior{};
        double phase=0;
        unsigned observed=0,measuredConflict=0,unsupported=0,voiced=0,wet=0;
        for(int i=0;i<4*rate;++i){
            const double t=double(i)/rate;
            phase+=2*std::numbers::pi*hz/rate;
            const double z=std::fmod(t,.24);
            const double env=z>.095&&z<.16?.025:1.;
            const float x=static_cast<float>(env*(.42*std::sin(phase)+.09*std::sin(3*phase))+
                .30*std::sin(2*phase+.2)+.10*std::sin(4*phase));
            const auto y=engine.push(x);
            check(std::isfinite(y),"harmonic ambiguity finite rendered PCM");
            if(engine.latest().wetMix>.9)++wet;
            if(!detector.push(x))continue;
            ++observed;const auto& o=detector.latest();
            const auto primary=agreedPitch(o.candidates);
            bool supportingPrior=false;
            if(prior.voiced&&primary.voiced){
                const double delta=1200*std::log2(primary.hz/prior.hz);
                const int octave=static_cast<int>(std::lround(delta/1200));
                if(octave!=0&&std::abs(delta-1200*octave)<170){
                    // A strong measured candidate within 20c of the last
                    // accepted tone must be inside the existing trajectory
                    // search, even at its bounded maximum 35c prediction.
                    for(std::size_t k=0;k<o.hypotheses.count;++k){
                        const auto p=o.hypotheses.values[k];
                        if(p.voiced&&p.periodicity>=.88&&
                           std::abs(1200*std::log2(p.hz/prior.hz))<=20)supportingPrior=true;
                    }
                }
            }
            const auto e=temporal.update(o.candidates,o.hypotheses,o.inputFault);
            if(supportingPrior){++measuredConflict;if(!e.voiced)++unsupported;}
            if(e.voiced){prior=e;++voiced;}
            // This is the actual EngineCore path, not just frame inference:
            // the independent tracker on identical input has to match its
            // voiced authority and measured input frequency exactly.
            check(engine.latest().voiced==e.voiced&&engine.latest().inputHz==e.hz,
                "actual engine consumes the same measured octave decision");
        }
        std::cout<<"harmonic_consensus_rate="<<rate<<" observations="<<observed
            <<" measured_conflicts="<<measuredConflict<<" supported_dry_frames="<<unsupported
            <<" voiced_frames="<<voiced<<" wet_samples="<<wet<<" faults="<<engine.latest().rendererFaults<<'\n';
        check(measuredConflict>=10&&unsupported==0&&wet>static_cast<unsigned>(2.*rate)&&
            engine.latest().rendererFaults==0&&engine.latency()==static_cast<unsigned>(std::ceil(rate*.008)),
            "real measured harmonic ambiguity retains acoustic authority without suppressing sustained wet tuning");
    }
    Config c;c.set(ParameterId::Amount,100);c.set(ParameterId::Speed,45);c.set(ParameterId::Sustain,0);
    NoteIntent n;n.prepare(48000);MidiTargets midi;std::uint64_t frame=0;
    auto step=[&](double m){return n.update(p(midiToHz(m)),++frame*240,c,midi);};
    for(int i=0;i<100;++i)step(69.2);
    // A short consonant can split detector consensus inside a continuous
    // cengkok. The gap itself is always dry, but short musical memory
    // prevents a restart on the adjacent chromatic note at the extremum.
    n.reset();frame=0;
    for(int i=0;i<80;++i)step(57.2);
    for(int i=0;i<5;++i){const auto gap=n.update({},++frame*240,c,midi);check(!gap.voiced&&!gap.target.target.valid&&gap.ratio==1,"25ms unvoiced gap stays dry");}
    check(step(57.69).target.target.note==57,"resume ornament keeps prior note after brief evidence gap");
    for(int i=0;i<30;++i)step(57.06);
    check(step(57.06).target.target.note==57,"return to real center");
    for(int i=0;i<5;++i)n.update({},++frame*240,c,midi);
    check(step(58.02).target.target.note==58,"new semitone landing after gap is admitted directly");
    for(int i=0;i<10;++i)n.update({},++frame*240,c,midi);
    check(step(58.69).target.target.note==59,"long gap clears previous melodic authority");
    n.reset();frame=0;for(int i=0;i<100;++i)step(69.2);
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
    // Real vibrato often continues across a new note rather than stopping
    // at a flat landing. The old identity must not lock the entire phrase;
    // use sustained center evidence while retaining wide held vibrato.
    unsigned vibratoCases=0,stableFrames=0;
    for(double duration:{.10,.15,.20})for(double destination:{70.,71.,72.,76.})
        for(double extent:{.55,.85,1.05}){
            n.reset();frame=0;
            c.set(ParameterId::Speed,45);c.set(ParameterId::Amount,100);
            for(int i=0;i<400;++i){
                const double t=i*.005;
                const double m=69+(destination-69)*std::clamp((t-.6)/duration,0.,1.)
                    +extent*std::sin(2*std::numbers::pi*5*t);
                const auto o=step(m);
                if(t>.3&&t<.6)check(o.target.target.note==69,"same-note vibrato identity preserved");
                if(t>1.3){
                    ++stableFrames;
                    check(o.target.target.note==int(destination),"continuous vibrato lands on the new center");
                    check(std::abs(o.correctionCents)<35,"no wrong-note pull after vibrato landing");
                }
            }
            ++vibratoCases;
        }
    std::cout<<"vibrato_note_changes="<<vibratoCases<<" stable_destination_frames="<<stableFrames<<'\n';
    // Natural retuning must not chase the AC component of a measured
    // vibrato. Its correction should remove only the DC note error, across
    // actual detector cadence, phase, rate and expressive depth.
    unsigned centerCases=0,centerFrames=0;
    double squaredCenterError=0,maxCenterError=0;
    for(int rate:{44100,48000,96000}){
        const int decimation=rate==96000?8:4;
        const int hop=int(std::lround(double(rate)/decimation*.005))*decimation;
        const double dt=double(hop)/rate;
        for(double frequency:{4.,5.,6.5})for(double extent:{.35,.65,.85,1.05})
        for(double bias:{-.2,.2})for(double phase:{0.,1.7,3.4}){
            n.prepare(rate);c.set(ParameterId::Amount,100);c.set(ParameterId::Speed,45);
            c.set(ParameterId::Sustain,0);c.set(ParameterId::Source,0);
            c.set(ParameterId::Stabilizer,1);c.set(ParameterId::ManualMask,4095);
            std::uint64_t sample=0;
            for(int i=0;i<100;++i)
                n.update(p(midiToHz(69+bias)),sample+=hop,c,midi);
            for(int i=1;i*dt<2.5;++i){
                const double t=i*dt;
                const double sung=69+bias+extent*std::min(1.,t/.2)*
                    std::sin(2*std::numbers::pi*frequency*t+phase);
                const auto o=n.update(p(midiToHz(sung)),sample+=hop,c,midi);
                if(t>1.3){
                    check(o.target.target.note==69,"coherent vibrato stays on its note center");
                    const double error=std::abs(o.correctionCents+100*bias);
                    squaredCenterError+=error*error;maxCenterError=std::max(maxCenterError,error);++centerFrames;
                }
            }
            ++centerCases;
        }
    }
    std::cout<<"natural_vibrato_center_cases="<<centerCases<<" frames="<<centerFrames
        <<" rms_command_error_cents="<<std::sqrt(squaredCenterError/centerFrames)
        <<" peak_command_error_cents="<<maxCenterError<<'\n';
    check(centerCases==216&&centerFrames>50000&&std::sqrt(squaredCenterError/centerFrames)<1.5&&
        maxCenterError<5,"Natural keeps periodic expression while correcting sung center");
    // Restore the original detector cadence/settings for subsequent tests.
    n.prepare(48000);
    // A borrowed chord alters the allowed mask while a singer glides
    // through several notes. It must not quantize a new intermediate note
    // while the previous melody note remains valid in the same guide.
    n.reset();frame=0;c.set(ParameterId::Source,2);
    constexpr std::uint16_t cMajor=(1u<<0)|(1u<<2)|(1u<<4)|(1u<<5)|(1u<<7)|(1u<<9)|(1u<<11);
    auto musicStep=[&](double m,std::uint16_t mask,std::uint64_t epoch=7){
        const auto stamp=++frame*240;
        return n.update(p(midiToHz(m)),stamp,c,midi,{epoch,stamp,mask,.95},epoch,48000);
    };
    for(int i=0;i<100;++i)musicStep(69.2,cMajor);
    for(int i=1;i<=70;++i){
        const auto mask=std::uint16_t(i<50?cMajor:cMajor|(1u<<8));
        const auto o=musicStep(69.2+7.*i/70,mask);
        check(o.target.target.note==69,"same-source chord extension preserves glide identity");
    }
    for(int i=0;i<15;++i)musicStep(76.2,cMajor|(1u<<8));
    check(musicStep(76.2,cMajor|(1u<<8)).target.target.note==76,"chord-aware glide lands");
    const auto withoutE=std::uint16_t(cMajor&~(1u<<4));
    check(musicStep(76.2,withoutE).target.target.note!=76,"removed pitch loses authority");
    check(musicStep(76.2,1u<<0,8).target.target.note%12==0,"new source epoch changes authority");
    // Continuous measured singer, uncertain music guide: removing a
    // borrowed G# for 150ms must not yank the same sung tone toward A.
    // This uses exact frame cadence and the Natural Vocal 45ms/85%/Mid
    // settings; absent guide never acquires manual or stale wet authority.
    {
        Config g;g.set(ParameterId::Source,2);g.set(ParameterId::Speed,45);
        g.set(ParameterId::Amount,85);g.set(ParameterId::Sustain,40);
        g.set(ParameterId::Stabilizer,2);
        NoteIntent guideIntent;check(guideIntent.prepare(48000),"music phrase intent prepare");
        const auto borrowed=std::uint16_t(cMajor|(1u<<8));
        std::uint64_t frame=0;
        auto step=[&](double m,std::uint16_t mask,std::uint64_t epoch=7,bool stale=false){
            const auto stamp=++frame*240;
            return guideIntent.update(p(midiToHz(m)),stamp,g,midi,{stale?epoch+1:epoch,stamp,mask,.95},epoch,48000,
                g.get(ParameterId::Speed)==0?ExpressionMode::Hard:ExpressionMode::Natural);
        };
        auto held=[&](std::uint16_t mask,std::uint64_t epoch=7){
            const double m=68.15+.18*std::sin(2*std::numbers::pi*5*(frame+1)*.005);
            return step(m,mask,epoch);
        };
        auto acquire=[&](){
            CorrectionIntent o{};
            for(int i=0;i<200;++i)o=held(borrowed);
            check(o.target.target.valid&&o.target.target.note==68&&
                std::abs(o.correctionCents+12.75)<8,"borrowed note on measured singing");
        };
        acquire();
        for(int k=0;k<3;++k){
            for(int i=0;i<30;++i){
                const auto o=held(cMajor);
                check(o.voiced&&!o.target.target.valid&&o.target.source==EffectiveSource::Dry&&
                    std::abs(o.correctionCents)<25,"withdrawn note releases authority without neighboring note pull");
            }
            const auto reentry=held(borrowed);
            check(reentry.target.target.valid&&reentry.target.target.note==68&&
                std::abs(reentry.correctionCents)<25,"same note reacquired without identity dwell");
            for(int i=0;i<170;++i)held(borrowed);
        }
        for(int i=0;i<36;++i)check(!held(cMajor).target.target.valid,"bounded 180ms contraction releases wet authority");
        const auto changed=held(cMajor);
        check(changed.target.target.valid&&changed.target.target.note!=68,"sustained new context admitted after bounded grace");
        guideIntent.reset();frame=0;acquire();
        check(!held(0).target.target.valid,"music guide absence is dry");
        check(held(borrowed).target.target.note==68,"short absent guide retains measured phrase");
        check(!held(cMajor).target.target.valid,"before actual singer landing");
        check(step(69.2,cMajor).target.target.valid,"actual new sung pitch exits grace");
        guideIntent.reset();frame=0;acquire();
        check(!step(68.15,borrowed,8,true).target.target.valid,"stale new-epoch observation rejected");
        check(step(68.15,cMajor,8).target.target.valid&&step(68.15,cMajor,8).target.target.note!=68,
            "new source epoch cannot retain old identity");
        guideIntent.reset();frame=0;acquire();
        check(!held(cMajor).target.target.valid,"before user source override");
        g.set(ParameterId::Source,0);g.set(ParameterId::ManualMask,1u<<9);
        check(step(68.15,cMajor).target.source==EffectiveSource::Manual,"explicit manual authority takes effect immediately");
        g.set(ParameterId::Source,2);g.set(ParameterId::Speed,0);
        auto hard=step(68.15,cMajor);
        check(hard.target.target.valid&&hard.target.target.note!=68,"hard correction is not subject to natural grace");
        g.set(ParameterId::Speed,45);g.set(ParameterId::Bypass,1);
        check(!held(borrowed).target.target.valid,"bypass cannot invent target");
    }
    // Exercise the actual detector/controller/renderer with the same
    // continuous technical reference signal and guide contraction pattern.
    // Check the no-music path against the exact fixed-delay input, not
    // just a displayed source. No correction is fabricated before music.
    for(int rate:{44100,48000,96000}){
        EngineCore voice;check(voice.prepare(rate),"music phrase engine prepare");
        voice.set(ParameterId::Source,2);voice.set(ParameterId::Stabilizer,2);
        const auto borrowed=std::uint16_t(cMajor|(1u<<8));
        const auto delay=voice.latency();
        std::array<float,768> history{};
        unsigned drySamples=0,withdrawn=0,reacquired=0,changed=0,voiced=0;
        double phase=0;
        constexpr std::uint64_t epoch=7;
        for(int i=0;i<3*rate;++i){
            const double t=double(i)/rate;
            const auto mask=std::uint16_t(t<.25||t>=2.5?0:
                (t>=1.&&t<1.15)||t>=2.?cMajor:borrowed);
            // The native host refreshes the guide on each accepted PCM
            // observation. Explicit zero mask is a valid abstention.
            if(i%64==0)voice.setMusic({epoch,static_cast<std::uint64_t>(i),mask,mask?.8:0.},epoch);
            const double m=68.15+.18*std::sin(2*std::numbers::pi*5*t);
            phase+=2*std::numbers::pi*midiToHz(m)/rate;
            const float x=static_cast<float>(.42*std::sin(phase)+.18*std::sin(2*phase+.2)+.07*std::sin(3*phase-.1));
            const auto pos=static_cast<unsigned>(i)%delay;
            const float expected=history[pos];history[pos]=x;
            const float y=voice.push(x);const auto& o=voice.latest();
            check(std::isfinite(y),"guide transition finite PCM");
            if(t<.24&&i>=static_cast<int>(delay)){
                check(y==expected&&o.source==EffectiveSource::Dry,"no music exact delayed dry");
                ++drySamples;
            }
            if(o.voiced)++voiced;
            if(t>1.025&&t<1.145&&o.voiced){
                check(o.targetNote<0&&std::abs(o.commandCents)<25,"transient contraction does not pull to neighboring note");
                ++withdrawn;
            }
            if(t>1.18&&t<1.30&&o.voiced){
                check(o.targetNote==68&&std::abs(o.commandCents)<25,"same-note reacquisition on actual PCM");
                ++reacquired;
            }
            if(t>2.22&&t<2.45&&o.voiced&&o.targetNote>=0&&o.targetNote!=68)++changed;
        }
        std::cout<<"music_guide_phrase_rate="<<rate<<" delayed_dry="<<drySamples<<" withdrawn="<<withdrawn
                 <<" reacquired="<<reacquired<<" changed="<<changed<<" faults="<<voice.latest().rendererFaults<<'\n';
        check(drySamples>rate*.20&&withdrawn>rate*.10&&reacquired>rate*.10&&changed>rate*.20&&
            voiced>rate*2.8&&voice.latest().rendererFaults==0&&delay==static_cast<unsigned>(std::ceil(rate*.008)),
            "actual natural FollowMusic PCM continuity, bounded guide authority and unchanged latency");
    }
    c.set(ParameterId::Source,0);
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
    // Expressive connected phrases can continue their vibrato cadence across
    // several new note centers. A short cengkok must not be bent back toward
    // an obsolete held identity, even if the periodic gesture flag persists.
    // Exercise the real detector -> intent -> renderer, with the default
    // Natural Vocal 45ms/85%, Chromatic and Short stabilizer.
    constexpr std::array<double,21> phraseTimes{0,.25,.65,.8,1.5,1.65,1.95,2.1,2.5,2.62,2.95,3.05,3.7,3.85,4,4.2,4.7,4.85,5.3,5.45,6};
    constexpr std::array<int,21> phraseNotes{53,53,53,57,57,55,55,53,53,55,55,57,57,65,65,60,60,58,58,53,53};
    for(int rate:{44100,48000,96000}){
        EngineCore phrase;check(phrase.prepare(rate),"connected vocal prepare");
        check(phrase.latency()==static_cast<unsigned>(std::ceil(rate*.008)),"unchanged Live8 PDC");
        double phase=0,maxCommand=0;
        unsigned segment=0,settled=0,corrected=0,voiced=0;
        for(int i=0;i<6*rate;++i){
            const double t=double(i)/rate;
            while(segment+1<phraseTimes.size()-1&&t>=phraseTimes[segment+1])++segment;
            const double u=(t-phraseTimes[segment])/(phraseTimes[segment+1]-phraseTimes[segment]);
            const double sung=std::lerp(double(phraseNotes[segment]),double(phraseNotes[segment+1]),u)+.22+
                (t<.4?0.:.6*std::sin(2*std::numbers::pi*5*t));
            phase+=2*std::numbers::pi*midiToHz(sung)/rate;
            double signal=0;
            for(int k=1;k<=11;++k)signal+=(.42/k)*std::sin(k*phase+std::fmod(k*.49,2*std::numbers::pi));
            signal*=std::clamp(std::min(t/.07,(6-t)/.06),0.,1.);
            const auto y=phrase.push(static_cast<float>(signal)); const auto& o=phrase.latest();
            check(std::isfinite(y),"connected vocal finite PCM");
            if(o.voiced){++voiced;maxCommand=std::max(maxCommand,std::abs(o.commandCents));}
            const bool sustained57=(t>1.28&&t<1.45)||(t>3.48&&t<3.65);
            const bool sustained60=t>4.57&&t<4.68;
            if(sustained57||sustained60){
                ++settled;
                if(o.voiced&&o.targetNote==(sustained57?57:60)&&
                   std::abs(o.commandCents+18.7)<20&&o.wetMix>.9)++corrected;
            }
        }
        std::cout<<"connected_phrase_rate="<<rate<<" max_correction_cents="<<maxCommand
                 <<" sustained_corrected_samples="<<corrected<<"/"<<settled
                 <<" voiced_samples="<<voiced<<" faults="<<phrase.latest().rendererFaults<<'\n';
        check(voiced>static_cast<unsigned>(5.6*rate)&&maxCommand<100&&corrected>.90*settled&&
              phrase.latest().rendererFaults==0,"legato changes never drag back a stale note; held tuning remains active");
    }
    StreamingPitch detector;check(detector.prepare(48000),"candidate detector");
    for(int i=0;i<24000;++i)detector.push(float(.5*std::sin(2*std::numbers::pi*220*i/48000)));
    const auto& obs=detector.latest();
    check(obs.hypotheses.count>=2&&obs.hypotheses.count<=6,"actual measured lag alternatives");
    check(std::abs(obs.hypotheses.values[0].hz-220)<2,"fundamental candidate");
    std::cout<<"hypotheses="<<obs.hypotheses.count<<" engine_bytes="<<sizeof(EngineCore)<<'\n';
    static_assert(sizeof(EngineCore)<=226488+16*1024);
}
