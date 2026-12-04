#include "engine_core.hpp"
#include <array>
#include <charconv>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <string_view>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
// Little endian PCM16 mono stdin, float32 little endian stdout, latency trimmed.
// No hidden clipping. File I/O is outside the callback core.
int main(int argc,char** argv){
    if(argc!=2&&argc!=3){std::cerr<<"Usage: render_pcm RATE [DELAY_MS] < input.s16le > output.f32le\n";return 2;}
    const std::string_view a(argv[1]);int rate=0;const auto parsed=std::from_chars(a.data(),a.data()+a.size(),rate);
    double ms=24;
    if(argc==3){const std::string_view delay(argv[2]);const auto p=std::from_chars(delay.data(),delay.data()+delay.size(),ms);if(p.ec!=std::errc{}||p.ptr!=delay.data()+delay.size())return 2;}
    antivals::EngineCore e;
    if(parsed.ec!=std::errc{}||parsed.ptr!=a.data()+a.size()||!e.prepare(rate,ms,ms<32))return 2;
#ifdef _WIN32
    if(_setmode(_fileno(stdin),_O_BINARY)==-1||_setmode(_fileno(stdout),_O_BINARY)==-1)return 2;
#endif
    std::ios::sync_with_stdio(false);std::array<unsigned char,8192> data{};
    std::uint64_t in=0,out=0,wet=0;double peak=0;const auto latency=e.latency();
    const bool trace=std::getenv("ANTIVALS_TRACE_EVENTS")!=nullptr;
    std::uint64_t lastSeams=0,lastRelease=0,lastTail=0;bool lastWet=false;
    auto sample=[&](float x){float y=e.push(x);if(e.latest().wetMix>.5)++wet;
        if(in++>=latency){
            if(trace){
                const auto& o=e.latest();const bool wetNow=o.wetMix>.5;
                const auto event=[&](const char* type,unsigned reason){
                    std::cerr<<"event sample="<<out<<" type="<<type<<" reason="<<reason
                             <<" hz="<<o.inputHz<<" ratio="<<o.renderRatio<<" wet="<<o.wetMix<<'\n';
                };
                if(e.bridgedSeams()!=lastSeams)event("bridge",e.lastSeamReason());
                if(e.plannedReleases()!=lastRelease)event("release",0);
                if(e.tailReleases()!=lastTail)event("tail",0);
                if(wetNow!=lastWet)event(wetNow?"wet_on":"wet_off",0);
                lastSeams=e.bridgedSeams();lastRelease=e.plannedReleases();lastTail=e.tailReleases();lastWet=wetNow;
            }
            std::cout.write(reinterpret_cast<const char*>(&y),sizeof(y));++out;peak=std::max(peak,std::abs(double(y)));}};
    while(std::cin){std::cin.read(reinterpret_cast<char*>(data.data()),data.size());auto n=std::cin.gcount();if(n%2)return 2;
        for(std::streamsize i=0;i<n;i+=2){int v=data[i]+256*data[i+1];sample(static_cast<float>(v>=32768?v-65536:v)/32768.f);}}
    if(std::cin.bad())return 1;
    for(unsigned i=0;i<latency;++i)sample(0);
    std::cerr<<"samples="<<out<<" wet_samples="<<wet<<" peak="<<peak<<" faults="<<e.latest().rendererFaults<<" seams="<<e.bridgedSeams()<<" phase_refinements="<<e.phaseRefinements()<<" anchored_marks="<<e.anchoredMarks()<<" planned_releases="<<e.plannedReleases()<<" envelope_grains="<<e.envelopeGrains()<<" envelope_reuses="<<e.envelopeReuses()<<" tail_releases="<<e.tailReleases()<<" seam_generation="<<e.seamReasons()[0]<<" seam_grain="<<e.seamReasons()[1]<<" seam_read="<<e.seamReasons()[2]<<" latency="<<latency<<'\n';
    return !std::cout?1:0;
}
