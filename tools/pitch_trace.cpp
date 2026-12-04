#include "streaming_pitch.hpp"
#include "temporal_pitch.hpp"
#include <array>
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
int main(int argc,char** argv){
    if(argc!=2){std::cerr<<"Usage: pitch_trace RATE < mono-s16le.pcm > trace.csv\n";return 2;}
    const std::string_view arg(argv[1]);int rate=0;const auto r=std::from_chars(arg.data(),arg.data()+arg.size(),rate);
    antivals::StreamingPitch pitch;antivals::TemporalPitch tracker;
    if(r.ec!=std::errc{}||r.ptr!=arg.data()+arg.size()||!pitch.prepare(rate)){std::cerr<<"Unsupported rate\n";return 2;}
#ifdef _WIN32
    if(_setmode(_fileno(stdin),_O_BINARY)==-1)return 2;
#endif
    std::ios::sync_with_stdio(false);
    std::cout<<std::setprecision(12)<<"end_sample,evidence_samples,yin_hz,nsdf_hz,agreed_hz,tracked_hz\n";
    std::array<unsigned char,8192> bytes{};
    while(std::cin){
        std::cin.read(reinterpret_cast<char*>(bytes.data()),bytes.size());const auto n=std::cin.gcount();
        if(n%2!=0){std::cerr<<"Truncated PCM16 sample\n";return 2;}
        for(std::streamsize i=0;i<n;i+=2){const int raw=bytes[i]+256*bytes[i+1];const float x=static_cast<float>(raw>=32768?raw-65536:raw)/32768.0f;
            if(pitch.push(x)){const auto& o=pitch.latest();std::cout<<o.endSample<<','<<o.evidenceSamples<<','<<o.candidates.yin.hz<<','<<o.candidates.nsdf.hz<<','<<antivals::agreedPitch(o.candidates).hz<<','<<tracker.update(o.candidates,o.hypotheses,o.inputFault).hz<<'\n';}}
    }
    return std::cin.bad()||!std::cout?1:0;
}
