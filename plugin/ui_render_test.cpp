#include "ui_surface.hpp"
#include <iostream>
using namespace antivals::ui;
int main(){
    Surface surface;if(!surface.open()){std::cerr<<"asset open failed\n";return 1;}
    EditorState state;
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    auto render=[&](const wchar_t* file,int scale){
        Gdiplus::Bitmap b(width*scale,height*scale,PixelFormat32bppPARGB);
        {Gdiplus::Graphics g(&b);g.ScaleTransform(float(scale),float(scale));surface.paint(g,state);}
        if(b.GetLastStatus()!=Gdiplus::Ok||b.Save(file,&png)!=Gdiplus::Ok)return false;
        return true;
    };
    if(!render(L"ui-default.png",1))return 1;
    state.config.set(antivals::ParameterId::Speed,12);
    state.config.set(antivals::ParameterId::Amount,100);
    state.config.set(antivals::ParameterId::Sustain,-100);
    state.config.set(antivals::ParameterId::ManualMask,scaleMask(4,true));
    state.telemetry={64,-24,1};state.fresh=true;state.detailed=true;state.renderedCents=-21;state.wet=96;state.serial=42;state.orbAvailable=true;state.orb={.45f,.72f,.95f,.68f,.83f,.54f,.50f,.70f,.87f,.73f,.78f,.59f};
    for(int i=0;i<80;++i)state.history[i]=int(-21+15*std::sin(i*.2));state.historyCount=80;
    if(!render(L"ui-active.png",1)||!render(L"ui-active-200.png",2))return 1;
    state.orb={};state.fresh=false;state.config.set(antivals::ParameterId::Bypass,1);
    if(!render(L"ui-bypass.png",1))return 1;
    std::cout<<"native renderer snapshots written (offscreen, not host integration)\n";
}
