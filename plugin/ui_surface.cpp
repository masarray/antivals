#include "ui_surface.hpp"
#include "ui_ticks.hpp"
#include <cwchar>
#include <numbers>
namespace antivals::ui {
using namespace Gdiplus;
namespace {
const Color whiteInk(255,232,226,241),muted(255,184,174,201),accent(255,168,235,226);
const wchar_t* notes[]={L"C",L"C\u266f",L"D",L"D\u266f",L"E",L"F",L"F\u266f",L"G",L"G\u266f",L"A",L"A\u266f",L"B"};
const wchar_t* sources[]={L"Manual",L"Listen",L"Music",L"MIDI"};
void label(Graphics& g,const wchar_t* s,float x,float y,float w,float h,float size,Color color,bool center=true){
    Font f(L"Segoe UI",size,FontStyleRegular,UnitPixel);
    SolidBrush b(color);StringFormat fmt;
    fmt.SetAlignment(center?StringAlignmentCenter:StringAlignmentNear);
    fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    g.DrawString(s,-1,&f,RectF(x,y,w,h),&fmt,&b);
}
void roundFill(Graphics& g,antivals::ui::Rect r,Color c,int radius){
    GraphicsPath p;const int d=radius*2;
    p.AddArc(r.x,r.y,d,d,180.f,90.f);p.AddArc(r.x+r.w-d,r.y,d,d,270.f,90.f);
    p.AddArc(r.x+r.w-d,r.y+r.h-d,d,d,0.f,90.f);p.AddArc(r.x,r.y+r.h-d,d,d,90.f,90.f);p.CloseFigure();
    SolidBrush b(c);g.FillPath(&b,&p);
}
void crop(Graphics& g,Bitmap& atlas,antivals::ui::Rect dest,int x,int y,int w,int h){
    g.DrawImage(&atlas,Gdiplus::Rect(dest.x,dest.y,dest.w,dest.h),x,y,w,h,UnitPixel);
}
template<std::size_t N>void ring(Graphics& g,const Tick(&ticks)[N],double value){
    const auto n=static_cast<std::size_t>(std::clamp(std::llround(value*N),0ll,static_cast<long long>(N)));
    for(std::size_t i=0;i<n;++i){
        const double a=double(i)/N;Pen p(Color(255,static_cast<BYTE>(219-42*a),static_cast<BYTE>(205-61*a),static_cast<BYTE>(250-6*a)),ticks[i].width);
        g.DrawLine(&p,ticks[i].x1,ticks[i].y1,ticks[i].x2,ticks[i].y2);
    }
}
void digits(Graphics& g,Bitmap& atlas,int value,int cx,int top,double glyphScale){
    const auto s=std::to_wstring(value);
    const int h=int(std::round(37*glyphScale)),w=int(std::round(18*glyphScale)),step=int(std::round(22*glyphScale));
    const int start=cx-(int(s.size()-1)*step+w)/2;
    for(std::size_t i=0;i<s.size();++i){int d=s[i]==L'-'?10:s[i]-L'0';crop(g,atlas,{start+int(i)*step,top,w,h},d*24+2,850,18,37);}
}
}
Surface::~Surface(){atlas_.reset();if(stream_)stream_->Release();if(token_)GdiplusShutdown(token_);}
bool Surface::open()noexcept{
    if(atlas_)return true;if(token_)return false;
    GdiplusStartupInput input;if(GdiplusStartup(&token_,&input,nullptr)!=Ok){token_=0;return false;}
    static const int moduleAnchor=0;HMODULE module=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&moduleAnchor),&module))return false;
    const auto resource=FindResourceW(module,MAKEINTRESOURCEW(101),MAKEINTRESOURCEW(10));
    if(!resource)return false;
    auto handle=LoadResource(module,resource);const auto* bytes=static_cast<const BYTE*>(LockResource(handle));const auto size=SizeofResource(module,resource);
    if(!bytes||!size)return false;
    stream_=SHCreateMemStream(bytes,size);if(!stream_)return false;
    try{atlas_=std::make_unique<Bitmap>(stream_);}catch(...){return false;}
    if(atlas_->GetLastStatus()!=Ok||atlas_->GetWidth()!=1080||atlas_->GetHeight()!=900){atlas_.reset();return false;}
    return true;
}
void Surface::paint(Graphics& g,const EditorState& s)const{
    if(!atlas_)return;
    g.Clear(Color(255,25,23,31));g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    auto& a=*atlas_;const auto& c=s.config;
    crop(g,a,{0,0,width,height},0,0,width,height);
    const auto src=std::clamp(int(c.get(ParameterId::Source)),0,3);
    label(g,sources[src],270,14,61,33,13,whiteInk,false);
    label(g,presetName(c),373,14,197,33,13,whiteInk);
    label(g,src==1||src==2?L"MANUAL FALLBACK":L"AUDITION",650,14,200,33,11,muted);
    const bool isBypassed=c.get(ParameterId::Bypass)!=0;
    if(isBypassed)roundFill(g,{978,14,83,33},Color(255,94,68,119),16);
    label(g,isBypassed?L"Bypassed":L"Bypass",978,14,83,33,13,whiteInk);
    const int mask=int(c.get(ParameterId::ManualMask));
    label(g,L"Select",254,88,74,28,13,whiteInk,false);
    label(g,mask==4095?L"Chromatic":L"Custom",375,88,115,28,13,whiteInk,false);
    auto tuning=std::to_wstring(int(std::lround(c.get(ParameterId::Reference))))+L" Hz";
    label(g,tuning.c_str(),737,88,101,28,13,whiteInk,false);
    label(g,c.get(ParameterId::ExactMidi)?L"Advanced \u00b7 Exact":L"Advanced",890,88,140,28,13,whiteInk,false);
    ring(g,speedTicks,normalize(ParameterId::Speed,c.get(ParameterId::Speed)));
    ring(g,amountTicks,normalize(ParameterId::Amount,c.get(ParameterId::Amount)));
    ring(g,sustainTicks,normalize(ParameterId::Sustain,c.get(ParameterId::Sustain)));
    digits(g,a,int(std::lround(c.get(ParameterId::Speed))),139,255,1.10);
    digits(g,a,int(std::lround(c.get(ParameterId::Amount))),941,174,.85);
    const int sv=int(std::lround(c.get(ParameterId::Sustain)));
    digits(g,a,sv,941,336,sv<=-100?.72:.85);
    const int detected=s.fresh&&s.telemetry.note>=0&&s.telemetry.note<=127?s.telemetry.note:-1;
    // Render past poses oldest first, then the live closed loop. No static
    // ribbon underneath; all 24 fine lines are actual previous loop shapes.
    static_assert(std::size(masterRibbon)==ribbonCount);
    static_assert(std::size(masterRibbon[0].points)==ribbonSegments+1);
    for(int age=int(trailCount)-1;age>=0;--age){
        const auto& pose=s.ribbonMotion.at(unsigned(age));
        if(age&&pose.activity<=.003f)continue;
        const float morph=std::clamp(pose.morph,0.f,float(ribbonCount-1));
        const int lo=int(morph),hi=std::min(lo+1,ribbonCount-1);
        const float fraction=morph-lo;
        const auto& a=masterRibbon[lo];const auto& b=masterRibbon[hi];
        const float fade=1.f-float(age)/float(trailCount);
        const float alpha=age?(.09f+.46f*fade*fade)*pose.activity:.16f+.79f*std::min(1.f,pose.activity*1.4f);
        std::array<PointF,ribbonSegments+1> points{};
        float x0=10000.f,y0=10000.f,x1=-10000.f,y1=-10000.f;
        for(int i=0;i<=ribbonSegments;++i){
            const OrbPoint base{a.points[i].x+(b.points[i].x-a.points[i].x)*fraction,a.points[i].y+(b.points[i].y-a.points[i].y)*fraction};
            const auto p=deformRibbon(base,pose,i);
            points[i]=PointF(p.x,p.y);x0=std::min(x0,p.x);x1=std::max(x1,p.x);y0=std::min(y0,p.y);y1=std::max(y1,p.y);
        }
        const auto opacity=BYTE(std::clamp(std::lround(255.f*alpha),0l,255l));
        Color colors[5];REAL positions[5];
        for(unsigned k=0;k<4;++k){const auto& stop=masterRibbonStops[k];colors[k]=Color(opacity,BYTE(stop.r),BYTE(stop.g),BYTE(stop.b));positions[k]=stop.position/1.1f;}
        colors[4]=colors[3];positions[4]=1.f;
        LinearGradientBrush gradient(PointF(0.f,0.f),PointF(1.1f,.88f),colors[0],colors[4]);
        gradient.SetInterpolationColors(colors,positions,5);
        Matrix transform(std::max(1.f,x1-x0),0.f,0.f,std::max(1.f,y1-y0),x0,y0);
        gradient.SetTransform(&transform);
        if(age==0&&pose.activity>.003f){
            Pen wide(Color(BYTE(opacity*.09f),182,139,241),5.f);g.DrawLines(&wide,points.data(),int(points.size()));
            Pen glow(Color(BYTE(opacity*.22f),166,178,255),2.8f);g.DrawLines(&glow,points.data(),int(points.size()));
        }
        Pen line(&gradient,age==0?1.45f:.55f+.25f*fade);g.DrawLines(&line,points.data(),int(points.size()));
    }
    if(detected>=0){
        const auto note=std::wstring(notes[detected%12])+std::to_wstring(detected/12-1);
        label(g,note.c_str(),272,240,500,80,65,whiteInk);
        const int value=s.detailed?s.renderedCents:s.telemetry.commandCents;
        auto cents=(value<0?std::wstring(L"\u2212"):value>0?std::wstring(L"+"):std::wstring())+std::to_wstring(std::abs(value))+L" cents";
        label(g,cents.c_str(),272,316,500,31,18,Color(255,213,188,255));
        const auto status=isBypassed?std::wstring(L"BYPASSED"):s.detailed&&s.wet>0?std::wstring(L"CORRECTING"):std::wstring(L"DETECTED");
        label(g,status.c_str(),272,346,500,18,10,accent);
    }else{
        label(g,L"\u2014",272,240,500,80,65,whiteInk);
        label(g,s.fresh?L"No voiced input":L"Waiting for host pitch data",272,316,500,31,18,Color(255,213,188,255));
        label(g,isBypassed?L"BYPASSED":s.fresh?L"LISTENING":L"NO TELEMETRY",272,346,500,18,10,muted);
    }
    // Two original luminous strips. Batch rectangles by measured energy code;
    // empty history has no artificial activity and no extra status text.
    if(s.energyHistory.nonzero){
        std::array<RectF,EnergyHistory::columns*2> cells{};
        for(unsigned code=1;code<=15;++code){
            unsigned count=0;
            for(unsigned row=0;row<2;++row)for(unsigned col=0;col<EnergyHistory::columns;++col)
                if(s.energyHistory.at(row,col)==code)cells[count++]=RectF(365.f+3.015f*col,497.f+18.f*row,2.65f,16.f);
            if(!count)continue;
            const float level=float(code)/15.f;
            const BYTE alpha=BYTE(std::lround(190.f*level*level));
            const float blend=std::clamp((level-.5f)*2.f,0.f,1.f);
            const BYTE r=BYTE(179.f+(136.f-179.f)*blend),gc=BYTE(160.f+(199.f-160.f)*blend),b=BYTE(255.f+(218.f-255.f)*blend);
            SolidBrush ink(Color(alpha,r,gc,b));g.FillRectangles(&ink,cells.data(),int(count));
        }
    }
    const wchar_t* st[]={L"Off",L"Short",L"Mid",L"Long"};
    const int selected=int(c.get(ParameterId::Stabilizer));
    for(int i=0;i<4;++i){if(i==selected)roundFill(g,{24+70*i,506,70,26},Color(255,102,79,139),13);label(g,st[i],24+70*i,504,70,30,12,i==selected?whiteInk:muted);}
    for(int i=0;i<7;++i){
        const auto r=whiteKey(i);int n=whiteNotes[i],sprite=(mask&(1<<n))?0:124;
        if(detected>=0&&detected%12==n)sprite=248;
        crop(g,a,r,sprite,720,122,112);
        label(g,notes[n],float(r.x),648,float(r.w),28,15,Color(255,42,34,57));
    }
    for(int i=0;i<5;++i){
        const auto r=blackKey(i);int n=blackNotes[i];
        crop(g,a,r,(mask&(1<<n))?444:372,720,70,68);
        label(g,notes[n],float(r.x),585,float(r.w),36,12,whiteInk);
        if(detected>=0&&detected%12==n){Pen outline(accent,2.f);g.DrawRectangle(&outline,r.x+5,r.y+2,r.w-10,r.h-9);SolidBrush b(accent);g.FillRectangle(&b,r.x+9,r.y+r.h-13,r.w-18,3);}
    }
    int count=0;for(int i=0;i<12;++i)count+=(mask>>i)&1;
    auto n=std::to_wstring(count)+L"/12";label(g,n.c_str(),906,591,152,49,31,Color(255,210,184,255));
}
}
