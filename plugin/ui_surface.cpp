#include "ui_surface.hpp"
#include "ui_ticks.hpp"
#include "ui_chrome.hpp"
#include "../model/audition_profile.hpp"
#include <cwchar>
#include <numbers>
namespace antivals::ui {
using namespace Gdiplus;
namespace {
const Color whiteInk(255,232,226,241),muted(255,184,174,201),accent(255,168,235,226);
const wchar_t* notes[]={L"C",L"C\u266f",L"D",L"D\u266f",L"E",L"F",L"F\u266f",L"G",L"G\u266f",L"A",L"A\u266f",L"B"};
const wchar_t* sources[]={L"Manual",L"Listen",L"Music",L"MIDI"};
void label(Graphics& g,const wchar_t* s,float x,float y,float w,float h,float size,Color color,bool center=true,bool bold=false,bool right=false){
    Font f(bold?L"Segoe UI":L"Segoe UI Semibold",size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
    SolidBrush b(color);StringFormat fmt;
    fmt.SetAlignment(right?StringAlignmentFar:center?StringAlignmentCenter:StringAlignmentNear);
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
void digits(Graphics& g,int value,int cx,int top,double glyphScale){
    const auto text=std::to_wstring(value);const float scale=float(glyphScale),step=22*scale;
    const float start=float(cx)-(float(text.size()-1)*step+18*scale)*.5f;
    SolidBrush lit(Color(255,246,242,252)),unlit(Color(155,57,52,65));
    for(unsigned i=0;i<text.size();++i){
        const unsigned mask=digitMasks[text[i]==L'-'?10:unsigned(text[i]-L'0')];
        for(unsigned seg=0;seg<7;++seg){
            const auto& shape=digitSegments[seg];PointF pts[6];
            for(unsigned j=0;j<shape.count;++j)pts[j]=PointF(start+i*step+shape.points[j][0]*scale,top+shape.points[j][1]*scale);
            g.FillPolygon(mask&(1u<<seg)?&lit:&unlit,pts,shape.count);
        }
    }
}
}
Surface::~Surface(){staticLayer_.reset();for(auto& strip:historyStrips_)strip.reset();atlas_.reset();if(stream_)stream_->Release();if(token_)GdiplusShutdown(token_);}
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
    // Decode the PNG once to a native premultiplied surface, so crop operations
    // do not repeatedly traverse the encoded image/convert its pixel format.
    try{
        auto decoded=std::make_unique<Bitmap>(1080,900,PixelFormat32bppPARGB);
        if(decoded->GetLastStatus()==Ok){
            Status result;
            {Graphics g(decoded.get());g.SetCompositingMode(CompositingModeSourceCopy);result=g.DrawImage(atlas_.get(),Gdiplus::Rect(0,0,1080,900),0,0,1080,900,UnitPixel);}
            if(result==Ok){atlas_=std::move(decoded);stream_->Release();stream_=nullptr;}
        }
    }catch(...){} // original decoded stream remains a safe fallback
    return true;
}
void Surface::paintHistory(Graphics& g,const EnergyHistory& history)const{
    if(!history.nonzero){historyValid_=false;return;}
    for(auto& strip:historyStrips_){
        if(!strip)strip=std::make_unique<Bitmap>(EnergyHistory::columns,1,PixelFormat32bppARGB);
        if(strip->GetLastStatus()!=Ok){strip.reset();historyValid_=false;return;}
    }
    if(!historyValid_||cachedHistory_!=history){
        for(unsigned row=0;row<2;++row)for(unsigned col=0;col<EnergyHistory::columns;++col){
            const float level=history.smoothAt(row,col);
            const float blend=std::clamp((level-.4f)/.6f,0.f,1.f);
            const BYTE alpha=BYTE(std::lround(220.f*level*level));
            const BYTE r=BYTE(179.f+(136.f-179.f)*blend),gc=BYTE(160.f+(220.f-160.f)*blend),b=BYTE(255.f+(230.f-255.f)*blend);
            if(historyStrips_[row]->SetPixel(col,0,Color(alpha,r,gc,b))!=Ok){historyValid_=false;return;}
        }
        cachedHistory_=history;historyValid_=true;
    }
    ImageAttributes attributes;attributes.SetWrapMode(WrapModeTileFlipXY);
    const auto previous=g.GetInterpolationMode();g.SetInterpolationMode(InterpolationModeBilinear);
    for(unsigned row=0;row<2;++row)
        g.DrawImage(historyStrips_[row].get(),RectF(365.f,497.f+18.f*row,609.f,16.f),
            0.f,0.f,float(EnergyHistory::columns),1.f,UnitPixel,&attributes);
    g.SetInterpolationMode(previous);
}
void Surface::paintStatic(Graphics& g,const EditorState& s)const{
    if(!atlas_)return;
    g.Clear(Color(255,25,23,31));g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    auto& a=*atlas_;const auto& c=s.config;
    crop(g,a,{0,0,width,height},0,0,width,height);
    // All fixed captions are vector text at actual device scale.
    for(const auto& t:staticCaptions){
        const Color ink(255,BYTE(t.rgb>>16),BYTE(t.rgb>>8),BYTE(t.rgb));
        const float span=t.anchor?240.f:std::min(260.f,float(width)-t.x);
        const float x=t.anchor==1?t.x-span*.5f:t.anchor==2?t.x-span+2.f:t.x-2.f;
        label(g,t.text,x,t.y-t.size*1.03f,span,t.size*1.24f,t.size,ink,t.anchor==1,t.bold,t.anchor==2);
    }
    const auto src=std::clamp(int(c.get(ParameterId::Source)),0,3);
    label(g,sources[src],270,14,61,33,13,whiteInk,false);
    label(g,presetName(c),373,14,197,33,13,whiteInk);
    // Workflow controls occupy this header region in NativeEditor.
    const bool isBypassed=c.get(ParameterId::Bypass)!=0;
    if(isBypassed)roundFill(g,{978,14,83,33},Color(255,94,68,119),16);
    label(g,isBypassed?L"Bypassed":L"Bypass",978,14,83,33,13,whiteInk);
    const int mask=int(c.get(ParameterId::ManualMask));
    const int root=majorRootForMask(mask);
    const auto keys=root<0?std::wstring(L"Select"):std::wstring(notes[root])+L" / "+notes[(root+9)%12];
    label(g,keys.c_str(),254,88,74,28,13,whiteInk,false);
    label(g,mask==4095?L"Chromatic":root>=0?L"Maj / Min":L"Custom",375,88,115,28,13,whiteInk,false);
    const auto profile=std::wstring(L"Live audition \u00b7 ")+std::to_wstring(liveAuditionDelayMs)+L" ms";
    label(g,profile.c_str(),537,88,164,28,13,whiteInk,false);
    auto tuning=std::to_wstring(int(std::lround(c.get(ParameterId::Reference))))+L" Hz";
    label(g,tuning.c_str(),737,88,101,28,13,whiteInk,false);
    label(g,c.get(ParameterId::ExactMidi)?L"Advanced \u00b7 Exact":L"Advanced",890,88,140,28,13,whiteInk,false);
    ring(g,speedTicks,normalize(ParameterId::Speed,c.get(ParameterId::Speed)));
    ring(g,amountTicks,normalize(ParameterId::Amount,c.get(ParameterId::Amount)));
    ring(g,sustainTicks,normalize(ParameterId::Sustain,c.get(ParameterId::Sustain)));
    const double displayedSpeed=c.get(ParameterId::Speed)==0?-c.get(ParameterId::HardLead):c.get(ParameterId::Speed);
    digits(g,int(std::lround(displayedSpeed)),139,255,1.10);
    digits(g,int(std::lround(c.get(ParameterId::Amount))),941,174,.85);
    const int sv=int(std::lround(c.get(ParameterId::Sustain)));
    digits(g,sv,941,336,sv<=-100?.72:.85);

    const int detected=s.fresh&&s.telemetry.note>=0&&s.telemetry.note<=127?s.telemetry.note:-1;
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
void Surface::paint(Graphics& g,const EditorState& s)const{
    if(!atlas_)return;
    Matrix transform;g.GetTransform(&transform);REAL m[6]{};transform.GetElements(m);
    // The native editor and snapshot harness use positive axis-aligned scale.
    // Cache at actual device resolution, not a resampled 1x screenshot.
    const auto w=std::lround(width*m[0]),h=std::lround(height*m[3]);
    const int detected=s.fresh&&s.telemetry.note>=0&&s.telemetry.note<=127?s.telemetry.note%12:-1;
    bool changed=!staticValid_||cachedDetected_!=detected;
    for(const auto& p:parameterSchema)changed|=cachedConfig_.get(p.id)!=s.config.get(p.id);
    const bool cacheable=m[1]==0&&m[2]==0&&m[0]>0&&m[3]>0&&w>0&&h>0&&w<=4320&&h<=2840;
    if(cacheable){
        if(!staticLayer_||staticLayer_->GetWidth()!=w||staticLayer_->GetHeight()!=h){
            staticLayer_=std::make_unique<Bitmap>(int(w),int(h),PixelFormat32bppPARGB);changed=true;staticValid_=false;
        }
        if(staticLayer_->GetLastStatus()==Ok){
            if(changed){Graphics cached(staticLayer_.get());cached.ScaleTransform(m[0],m[3]);paintStatic(cached,s);
                cachedConfig_=s.config;cachedDetected_=detected;staticValid_=true;}
            // Exactly one pixel-aligned copy of the complete opaque background.
            const auto mode=g.GetCompositingMode();const auto interpolation=g.GetInterpolationMode();
            g.SetCompositingMode(CompositingModeSourceCopy);g.SetInterpolationMode(InterpolationModeNearestNeighbor);
            g.DrawImage(staticLayer_.get(),RectF(0,0,float(width),float(height)),0.f,0.f,float(w),float(h),UnitPixel);
            g.SetCompositingMode(mode);g.SetInterpolationMode(interpolation);
        }else {staticLayer_.reset();staticValid_=false;paintStatic(g,s);}
    }else paintStatic(g,s);
    g.SetSmoothingMode(SmoothingModeAntiAlias);g.SetInterpolationMode(InterpolationModeHighQualityBilinear);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const auto& c=s.config;const auto src=std::clamp(int(c.get(ParameterId::Source)),0,3);
    const bool isBypassed=c.get(ParameterId::Bypass)!=0;
    if(s.fresh&&s.effectiveSpeedMs>=0&&!isBypassed){
        const auto text=std::wstring(L"Effective ~")+std::to_wstring(s.effectiveSpeedMs)+L" ms";
        label(g,text.c_str(),39,391,200,23,11,accent);
    }
    for(const auto r:{source,preset,bypass,key,scale,reference,advanced,resetMask})
        actionOverlay(g,r,s.motion,(r.x==bypass.x||r.x==preset.x)?14:7);
    for(const auto r:{source,preset,key,scale,reference,advanced})controlChevron(g,r,s.motion,r.x==advanced.x);
    for(unsigned i=14;i<18;++i)actionOverlay(g,actionRects[i],s.motion,12);
    // White keys first, black keys last. Overlay only the hovered surface;
    // no geometry motion or changes to scale mask / actual note detection.
    {const auto saved=g.Save();g.SetClip(RectF(23.f,638.f,868.f,44.f),CombineModeIntersect);
    for(unsigned i=24;i<actionRects.size();++i)actionOverlay(g,actionRects[i],s.motion,3);
    g.Restore(saved);}
    for(unsigned i=19;i<24;++i)actionOverlay(g,actionRects[i],s.motion,5);
    // One circular radial waveform and its previous poses. Fixed gradient
    // coordinates keep the palette steady while the shape flexes.
    for(int age=int(trailCount)-1;age>=0;--age){
        const auto& pose=s.ribbonMotion.at(unsigned(age));
        const float alpha=ringOpacity(pose,unsigned(age));
        if(alpha<.018f)continue;
        const RingGeometry geometry(pose);
        std::array<PointF,ribbonSegments+1> points{};
        for(int i=0;i<=ribbonSegments;++i){const auto p=geometry.point(i);points[i]=PointF(p.x,p.y);}
        const auto opacity=BYTE(std::clamp(std::lround(255.f*alpha),0l,255l));
        Color colors[5];REAL positions[5];
        for(unsigned k=0;k<4;++k){const auto& stop=masterRibbonStops[k];colors[k]=Color(opacity,BYTE(stop.r),BYTE(stop.g),BYTE(stop.b));positions[k]=stop.position/1.1f;}
        colors[4]=colors[3];positions[4]=1.f;
        LinearGradientBrush gradient(PointF(0.f,0.f),PointF(1.1f,.88f),colors[0],colors[4]);
        gradient.SetInterpolationColors(colors,positions,5);
        Matrix transform(288.f*ringAspect,0.f,0.f,288.f,ringX-144.f*ringAspect,ringY-144.f);
        gradient.SetTransform(&transform);
        if(age==0){
            Pen halo(Color(BYTE(17+13*pose.activity),111,132,248),15.f);g.DrawLines(&halo,points.data(),int(points.size()));
            Pen glow(Color(BYTE(35+24*pose.activity),157,173,255),6.f);g.DrawLines(&glow,points.data(),int(points.size()));
            Pen inner(Color(BYTE(45+25*pose.activity),194,204,255),2.7f);g.DrawLines(&inner,points.data(),int(points.size()));
        }
        Pen line(&gradient,ringStroke(unsigned(age)));g.DrawLines(&line,points.data(),int(points.size()));
    }
    // Note display has its own visual timeline; raw telemetry and DSP
    // state remain untouched. Silent input fades to a clean empty center.
    if(s.motion.shownNote>=0&&s.motion.opacity>0){
        const int n=s.motion.shownNote;
        const auto note=std::wstring(notes[n%12])+std::to_wstring(n/12-1);
        label(g,note.c_str(),ringX-250,ringY-51,500,102,76,
              Color(BYTE(std::lround(255*s.motion.opacity)),247,244,255),true,true);
    }
    if(src==1||src==2){
        std::wstring status;
        if(!s.fresh||!s.music.routed)status=L"Music reference not routed";
        else if(!s.music.supported)status=L"Music reference unavailable";
        else if(!s.music.mask)status=L"Analyzing music / manual fallback";
        else {
            const int root=majorRootForMask(int(s.music.mask));
            status=s.music.following?L"Following ":L"Detected ";
            if(root>=0)status+=std::wstring(notes[root])+L" maj / "+notes[(root+9)%12]+L" min";
        }
        label(g,status.c_str(),272,448,500,20,11,s.music.mask?accent:muted);
    }
    paintHistory(g,s.energyHistory);

}
}
