#include "../model/editor_vm.hpp"
#include <cstdlib>
#include <iostream>
using namespace antivals::ui;
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<"\n";std::exit(1);}}
int main(){
    DisplayNoteLatch latch;
    latch.observe(60,1);require(latch.shown==60,"first note immediate");
    latch.observe(61,46);latch.observe(60,91);require(latch.shown==60,"one-frame octave/neighbor rejected");
    latch.observe(62,136);latch.observe(62,181);require(latch.shown==62,"real note accepted after confirmation");
    latch.observe(-1,226);latch.observe(-1,271);latch.observe(-1,316);require(latch.shown==62,"brief unvoiced gap held");
    latch.observe(-1,361);require(latch.shown==-1,"silence released");
    latch.observe(64,406);latch.reset();require(latch.shown==-1,"stale reset");
    EditorState s{};s.fresh=true;s.telemetry.note=64;s.displayTracked=true;s.displayNote=62;
    require(shownNote(s)==62,"LCD piano same display note, raw unchanged");s.fresh=false;require(shownNote(s)==-1,"stale hides note");
    EnergyHistory h;OrbLevels o{};o[1]=.8f;o[4]=.3f;o[7]=.4f;o[11]=1;
    h.appendCalm(o);require(h.head==2&&h.rows[0][0]==12&&h.rows[1][1]==15,"pooled real peaks, two columns");
    h.gapCalm(3);require(h.head==8&&h.rows[0][2]==0,"gap represented");
    h.gapCalm(200);require(h.nonzero==0,"long gap reset");
    OrbLevels smoothed{},target{};target.fill(1.f);smoothOrb(smoothed,target,.016f);
    require(smoothed[0]>.1f&&smoothed[0]<.3f,"calm attack");
    const auto prior=smoothed[0];target.fill(0);smoothOrb(smoothed,target,.016f);require(smoothed[0]<prior&&smoothed[0]>prior*.9f,"calm release");
    std::cout<<"ANTIVALS_VISUAL_BALLISTICS_PASS\n";
}
