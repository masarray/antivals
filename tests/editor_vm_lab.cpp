#include "../model/editor_vm.hpp"
#include <cstdlib>
#include <iostream>
using namespace antivals;using namespace antivals::ui;
void check(bool b){if(!b)std::exit(1);}
int main(){
    for(auto& p:parameterSchema)for(double v:{p.min,p.initial,p.max})check(std::abs(denormalize(p.id,normalize(p.id,v))-v)<1e-10);
    for(int note=-1;note<=127;++note)for(int cents=-400;cents<=400;cents+=10)for(unsigned seq:{0u,1u,63u}){
        const auto t=unpackTelemetry(packTelemetry({note,cents,seq}));check(t.note==note&&t.commandCents==cents&&t.sequence==seq);}
    check(scaleMask(0,false)==0xab5&&scaleMask(4,true)==0xad5);
    check(hitKey(146,600)==1&&hitKey(146,665)==-1&&hitKey(84,665)==0);
    check(dialAt(139,295)==ParameterId::Speed&&dialAt(49,205)==static_cast<ParameterId>(0));
    for(int c:{-400,0,400})for(int wet:{0,50,100}){
        auto f=unpackLive(packLive({{64,-24,63},c,wet,65535}));check(f.pitch.note==64&&f.pitch.commandCents==-24&&f.renderedCents==c&&f.wet==wet&&f.serial==65535);
    }
    Config defaults;check(std::wstring_view(presetName(defaults))==L"Natural Vocal");
    EditorState a,b;check(same(a,b));b.config.set(ParameterId::Amount,90);check(!same(a,b));
    std::cout<<"VM normalization, telemetry, geometry and scale masks PASS\n";
}
