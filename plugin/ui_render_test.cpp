#include "ui_surface.hpp"
#include <iostream>
#include <cwchar>
#include <chrono>
#include <algorithm>
using namespace antivals::ui;
int main(){
    Surface surface;if(!surface.open()){std::cerr<<"asset open failed\n";return 1;}
    EditorState state;
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    auto render=[&](const wchar_t* file,float scale){
        Gdiplus::Bitmap b(int(std::lround(width*scale)),int(std::lround(height*scale)),PixelFormat32bppPARGB);
        {Gdiplus::Graphics g(&b);g.ScaleTransform(float(scale),float(scale));surface.paint(g,state);}
        if(b.GetLastStatus()!=Gdiplus::Ok||b.Save(file,&png)!=Gdiplus::Ok)return false;
        return true;
    };
    for(int i=0;i<60;++i)state.ribbonMotion.advance(OrbLevels{},0,0,trailStep);
    if(!render(L"ui-default.png",1)||!render(L"ui-default-compact.png",.75f))return 1;
    for(int i=0;i<90;++i)state.ribbonMotion.advance(OrbLevels{},0,0,trailStep);
    if(state.ribbonMotion.at(0).activity!=0||!render(L"ui-idle-later-compact.png",.75f))return 1;
    state.config.set(antivals::ParameterId::Speed,12);
    state.config.set(antivals::ParameterId::Amount,100);
    state.config.set(antivals::ParameterId::Sustain,-100);
    state.config.set(antivals::ParameterId::ManualMask,scaleMask(4,true));
    state.telemetry={64,-24,1};state.fresh=true;state.detailed=true;state.renderedCents=-21;state.wet=96;state.serial=42;state.orbAvailable=true;state.orb={.45f,.72f,.95f,.68f,.83f,.54f,.50f,.70f,.87f,.73f,.78f,.59f};
    state.ribbonCents=-21;state.ribbonWet=.96f;
    // Explicit synthetic fixture only for offscreen snapshots. Two distinct
    // envelopes mimic phrase bursts; runtime is populated only by PCM packets.
    for(unsigned i=0;i<EnergyHistory::columns;++i){
        const float a=std::max(0.f,float(std::sin(i*.11)))*std::max(0.f,float(std::sin(i*.037+.2)));
        const float b=std::max(0.f,float(std::sin((i-4.)*.11)))*std::max(0.f,float(std::sin(i*.037+.1)));
        state.energyHistory.push(unsigned(std::lround(15*a)),unsigned(std::lround(15*b)));
    }
    for(int i=0;i<60;++i)state.ribbonMotion.advance(state.orb,state.ribbonCents,state.ribbonWet,trailStep);
    if(!render(L"ui-active.png",1)||!render(L"ui-active-200.png",2)||!render(L"ui-active-compact.png",.75f))return 1;
    state.telemetry.note=61;
    if(!render(L"ui-black-detected-compact.png",.75f))return 1;
    state.telemetry.note=64;
    // FollowMusic must visibly distinguish a weak/unqualified reference
    // from an accepted guide, even if the last detector mask is retained.
    state.config.set(antivals::ParameterId::Source,2);
    state.music={scaleMask(2,false),42,true,false,true};state.wet=0;
    if(!render(L"ui-follow-waiting-compact.png",.75f))return 1;
    state.music.following=true;state.wet=96;
    if(!render(L"ui-follow-active-compact.png",.75f))return 1;
    state.music.following=false; // same accepted key remains readable during a breath
    if(!render(L"ui-follow-breath-compact.png",.75f))return 1;
    state.music.mask=0; // real loss clears the displayed music key
    if(!render(L"ui-follow-lost-compact.png",.75f))return 1;
    state.config.set(antivals::ParameterId::Source,0);state.music={};
    // Cache-warm active animation measurement, not PNG compression time.
    Gdiplus::Bitmap bench(width,height,PixelFormat32bppPARGB);
    std::array<double,120> ms{};
    for(auto& t:ms){
        state.ribbonMotion.advance(state.orb,state.ribbonCents,state.ribbonWet,trailStep);
        const auto start=std::chrono::steady_clock::now();
        {Gdiplus::Graphics g(&bench);surface.paint(g,state);}
        t=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
    std::sort(ms.begin(),ms.end());
    std::cout<<"active cached paint median_ms="<<ms[60]<<" p95_ms="<<ms[113]<<" max_ms="<<ms.back()<<'\n';
    // Consecutive native frames of a held vocal-level fixture: identical PCM
    // envelope, distinct temporal trail poses. Not an audio recording.
    for(int i=0;i<24;++i){
        state.ribbonMotion.advance(state.orb,state.ribbonCents,state.ribbonWet,trailStep);
        wchar_t name[64]{};swprintf_s(name,L"ui-trail-%02d.png",i);
        if(!render(name,1))return 1;
    }
    for(unsigned i=0;i<trailCount+2;++i)state.ribbonMotion.advance(OrbLevels{},0,0,trailStep);
    state.orb={};state.energyHistory={};state.ribbonCents=state.ribbonWet=0;state.fresh=false;state.config.set(antivals::ParameterId::Bypass,1);
    if(!render(L"ui-bypass.png",1)||!render(L"ui-bypass-compact.png",.75f))return 1;
    state.config.set(antivals::ParameterId::Bypass,0);
    std::array<double,60> idleMs{};
    for(auto& t:idleMs){
        state.ribbonMotion.advance(OrbLevels{},0,0,2*trailStep);
        const auto start=std::chrono::steady_clock::now();
        {Gdiplus::Graphics g(&bench);surface.paint(g,state);}
        t=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
    std::sort(idleMs.begin(),idleMs.end());
    std::cout<<"idle cached paint median_ms="<<idleMs[30]<<" p95_ms="<<idleMs[56]<<" max_ms="<<idleMs.back()<<'\n';
    std::cout<<"native renderer snapshots written (offscreen, not host integration)\n";
}
