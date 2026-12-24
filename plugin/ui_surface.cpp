#include "ui_surface.hpp"
#include "ui_ticks.hpp"
#include "../model/audition_profile.hpp"
#include <cwchar>
#include <numbers>
#include <string_view>
namespace antivals::ui {
using namespace Gdiplus;
namespace {
const Color whiteInk(255,232,226,241),muted(255,184,174,201),accent(255,105,255,218);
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
        const double a=double(i)/N;
        const BYTE r=static_cast<BYTE>(177+78*a),gc=static_cast<BYTE>(241-116*a);
        // Cached static outer glow + bright LED core, no real-time blur.
        Pen halo(Color(38,r,gc,255),ticks[i].width+6.f);
        Pen glow(Color(115,r,gc,255),ticks[i].width+2.8f);
        Pen p(Color(255,r,gc,255),ticks[i].width+.55f);
        g.DrawLine(&halo,ticks[i].x1,ticks[i].y1,ticks[i].x2,ticks[i].y2);
        g.DrawLine(&glow,ticks[i].x1,ticks[i].y1,ticks[i].x2,ticks[i].y2);
        g.DrawLine(&p,ticks[i].x1,ticks[i].y1,ticks[i].x2,ticks[i].y2);
    }
}
void dotoText(Graphics& g,Bitmap& a,std::wstring_view text,int cx,int cy,float scale){
    if(text.empty())return;
    constexpr std::wstring_view alphabet=L"ABCDEFGHILMNORSTU#bm/";
    const float advance=36.f*scale,w=52.f*scale,h=60.f*scale;
    const float left=float(cx)-(float(text.size()-1)*advance+w)*.5f;
    ImageAttributes attrs;attrs.SetWrapMode(WrapModeTileFlipXY);
    for(unsigned i=0;i<text.size();++i){
        const wchar_t c=text[i]==L'\u266f'?L'#':text[i]==L'\u266d'?L'b':text[i];
        int sx=0,sy=840;
        if(c>=L'0'&&c<=L'9')sx=int(c-L'0')*52;
        else if(c==L'-'||c==L'\u2212'||c==L'\u2014')sx=520;
        else {const auto idx=alphabet.find(c);if(idx==alphabet.npos)continue;
            if(idx<20){sx=520+int(idx%10)*52;sy=720+int(idx/10)*60;}else sx=572;}
        g.DrawImage(&a,RectF(left+i*advance,float(cy)-h*.5f,w,h),float(sx),float(sy),52.f,60.f,UnitPixel,&attrs);
    }
}
void digits(Graphics& g,Bitmap& a,int value,int cx,int cy,float scale){
    dotoText(g,a,std::to_wstring(value),cx,cy,scale);
}
void activeKeyLamp(Graphics& g,const antivals::ui::Rect& r,bool black){
    const RectF face(float(r.x+5),float(r.y+3),float(r.w-10),float(r.h-(black?9:8)));
    LinearGradientBrush glass(PointF(face.X,face.Y),PointF(face.X,face.Y+face.Height),
        Color(255,235,255,249),Color(255,0,180,151));
    Color stops[]={Color(255,216,255,246),Color(255,99,255,217),Color(255,6,221,181),Color(255,0,171,143)};
    REAL at[]={0.f,.22f,.76f,1.f};glass.SetInterpolationColors(stops,at,4);
    g.FillRectangle(&glass,face);
    Pen halo(Color(105,29,255,205),5.f),core(Color(250,166,255,239),1.7f);
    g.DrawRectangle(&halo,face);g.DrawRectangle(&core,face);
    SolidBrush highlight(Color(255,230,255,251));g.FillRectangle(&highlight,face.X+3,face.GetBottom()-4,face.Width-6,2.5f);
}
}
Surface::~Surface(){staticLayer_.reset();farRibbonLayer_.reset();for(auto& strip:historyStrips_)strip.reset();for(auto& ink:ribbonInk_){ink.pen.reset();ink.brush.reset();}atlas_.reset();if(stream_)stream_->Release();if(token_)GdiplusShutdown(token_);}
bool Surface::open()noexcept{
    if(atlas_)return true;if(token_)return false;
    GdiplusStartupInput input;if(GdiplusStartup(&token_,&input,nullptr)!=Ok){token_=0;return false;}
    static const int moduleAnchor=0;HMODULE module=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&moduleAnchor),&module))return false;
    const auto resource=FindResourceW(module,L"ANTIVALS_UI_ATLAS",MAKEINTRESOURCEW(10));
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
            const BYTE alpha=BYTE(std::lround(242.f*level*(.43f+.57f*level)));
            // Keep actual zero-energy cells dark; distinguish IN and OUT.
            const BYTE r=BYTE(row?61.f+82.f*blend:158.f+85.f*blend);
            const BYTE gc=BYTE(row?192.f+63.f*blend:85.f+75.f*blend);
            const BYTE b=BYTE(row?228.f+17.f*blend:255.f);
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
void Surface::paintStatic(Graphics& g,const EditorState& s,KeyPanel kp)const{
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
    label(g,sources[src],264,headerY,76,headerH,16,whiteInk,false);
    label(g,presetName(c),383,headerY,187,headerH,17,whiteInk);
    // Workflow controls occupy this header region in NativeEditor.
    const bool isBypassed=c.get(ParameterId::Bypass)!=0||(s.hostCaption&&s.captionPower>0);
    if(!s.hostCaption){
        roundFill(g,bypass,isBypassed?Color(255,94,68,119):Color(255,38,35,45),16);
        label(g,isBypassed?L"Bypassed":L"Bypass",978,headerY,83,headerH,16,whiteInk);
    }
    const int mask=int(c.get(ParameterId::ManualMask));
    const int root=majorRootForMask(mask);
    const auto keys=root<0?std::wstring(L"Select"):std::wstring(notes[root])+L" / "+notes[(root+9)%12];
    label(g,keys.c_str(),254,setupY,74,setupH,16,whiteInk,false);
    label(g,mask==4095?L"Chromatic":root>=0?L"Maj / Min":L"Custom",375,setupY,115,setupH,16,whiteInk,false);
    const auto profile=std::wstring(L"Live \u00b7 ")+std::to_wstring(liveAuditionDelayMs)+L" ms";
    label(g,profile.c_str(),537,setupY,164,setupH,16,whiteInk,false);
    auto tuning=std::to_wstring(int(std::lround(c.get(ParameterId::Reference))))+L" Hz";
    label(g,tuning.c_str(),737,setupY,101,setupH,16,whiteInk,false);
    label(g,c.get(ParameterId::ExactMidi)?L"Advanced \u00b7 Exact":L"Advanced",890,setupY,140,setupH,16,whiteInk,false);
    ring(g,speedTicks,normalize(ParameterId::Speed,c.get(ParameterId::Speed)));
    ring(g,amountTicks,normalize(ParameterId::Amount,c.get(ParameterId::Amount)));
    const double displayedSpeed=c.get(ParameterId::Speed)==0?-c.get(ParameterId::HardLead):c.get(ParameterId::Speed);
    digits(g,a,int(std::lround(displayedSpeed)),139,278,56.f/65.f);
    digits(g,a,int(std::lround(c.get(ParameterId::Amount))),941,277,52.f/65.f);

    const int detected=shownNote(s);
    const wchar_t* st[]={L"Off",L"Short",L"Mid",L"Long"};
    const int selected=int(c.get(ParameterId::Stabilizer));
    for(int i=0;i<4;++i){if(i==selected)roundFill(g,{24+70*i,stabilizer.y+2,70,stabilizer.h-4},Color(255,102,79,139),13);label(g,st[i],24+70*i,stabilizer.y,70,stabilizer.h,16,i==selected?whiteInk:muted);}
    for(int i=0;i<7;++i){
        const auto r=whiteKey(i);int n=whiteNotes[i],sprite=(mask&(1<<n))?0:124;
        if(detected>=0&&detected%12==n)sprite=248;
        crop(g,a,r,sprite,720,122,112);
        if(detected>=0&&detected%12==n)activeKeyLamp(g,r,false);
        label(g,notes[n],float(r.x),648,float(r.w),28,15,Color(255,42,34,57));
    }
    for(int i=0;i<5;++i){
        const auto r=blackKey(i);int n=blackNotes[i];
        crop(g,a,r,(mask&(1<<n))?444:372,720,70,68);
        const bool lit=detected>=0&&detected%12==n;
        if(lit)activeKeyLamp(g,r,true);
        label(g,notes[n],float(r.x),585,float(r.w),36,12,lit?Color(255,15,52,55):whiteInk);
    }
    // The keyboard is the manual note editor, not the live guide readout.
    label(g,src>=2?L"Manual scale":L"Scale",22,539,190,24,15,muted,false);
    std::wstring value;
    const wchar_t* detail=L"";
    switch(kp.mode){
        case KeyPanelMode::ChooseMusic:value=L"NO SOURCE";detail=L"Choose music";break;
        case KeyPanelMode::Listening:value=L"LISTENING";detail=L"Play music";break;
        case KeyPanelMode::Unavailable:value=L"NO GUIDE";detail=L"Music unavailable";break;
        case KeyPanelMode::Midi:value=L"MIDI";detail=L"Note control";break;
        default:{
            const int keyRoot=majorRootForMask(kp.mask);
            if(kp.mask==4095){value=L"CHROMATIC";detail=kp.mode==KeyPanelMode::Music?L"From music":L"All notes";}
            else if(kp.mask==0){value=L"OFF";detail=L"No notes selected";}
            else if(keyRoot>=0){value=std::wstring(notes[keyRoot])+L" / "+notes[(keyRoot+9)%12]+L"m";
                detail=kp.mode==KeyPanelMode::Music?L"From music":L"Major / minor";}
            else{value=kp.mode==KeyPanelMode::Music?L"MUSIC NOTES":L"CUSTOM";detail=kp.mode==KeyPanelMode::Music?L"From music":L"Selected notes";}
        }break;
    }
    label(g,L"KEY / SCALE",906,574,152,24,14,muted);
    const float panelScale=std::min(value.size()>8?20.f/65.f:.68f,132.f/(36.f*float(value.size()-1)+52.f));
    dotoText(g,a,value,982,624,panelScale);
    label(g,detail,908,644,148,24,12,muted);
}
Gdiplus::Pen* Surface::ribbonPen(float alpha,unsigned age)const{
    const auto bucket=unsigned(std::clamp(std::lround(alpha*(inkBuckets-1)),0l,long(inkBuckets-1)));
    auto& ink=ribbonInk_[ringInkClass(age)*inkBuckets+bucket];
    if(ink.pen)return ink.pen.get();
    const auto opacity=BYTE(std::lround(float(bucket)*255.f/(inkBuckets-1)));
    try{
        Color colors[5];REAL positions[5];
        for(unsigned k=0;k<4;++k){const auto& stop=masterRibbonStops[k];colors[k]=Color(opacity,BYTE(stop.r),BYTE(stop.g),BYTE(stop.b));positions[k]=stop.position/1.1f;}
        colors[4]=colors[3];positions[4]=1.f;
        auto gradient=std::make_unique<LinearGradientBrush>(PointF(0.f,0.f),PointF(1.1f,.88f),colors[0],colors[4]);
        if(gradient->GetLastStatus()!=Ok||gradient->SetInterpolationColors(colors,positions,5)!=Ok)return nullptr;
        Matrix transform(288.f*ringAspect,0.f,0.f,288.f,ringX-144.f*ringAspect,ringY-144.f);
        if(gradient->SetTransform(&transform)!=Ok)return nullptr;
        auto pen=std::make_unique<Pen>(gradient.get(),ringStroke(age));
        if(pen->GetLastStatus()!=Ok)return nullptr;
        ink.brush=std::move(gradient);ink.pen=std::move(pen);
        return ink.pen.get();
    }catch(...){return nullptr;} // safe solid-line fallback for resource pressure
}
void Surface::paintRibbon(Graphics& g,const RibbonMotion& motion,unsigned age)const{
    const auto& pose=motion.at(age);
    const float alpha=ringOpacity(pose,age);
    if(alpha<.018f)return;
    const auto draw=[&](const auto& cached){
        // Preserve exact cached temporal geometry; separate adjacent light
        // filaments optically with a cheap radial transform about the LCD.
        auto points=cached;
        if(age){
            const float scale=ringTrailScale(pose,age);
            for(auto& p:points){p.X=ringX+(p.X-ringX)*scale;p.Y=ringY+(p.Y-ringY)*scale;}
        }
        if(age==0){
            Pen halo(Color(BYTE(29+46*pose.activity),94,123,255),15.f);g.DrawLines(&halo,points.data(),int(points.size()));
            Pen glow(Color(BYTE(62+78*pose.activity),142,168,255),7.5f);g.DrawLines(&glow,points.data(),int(points.size()));
            Pen inner(Color(BYTE(90+75*pose.activity),207,222,255),4.5f);g.DrawLines(&inner,points.data(),int(points.size()));
        }
        if(auto* line=ribbonPen(alpha,age))g.DrawLines(line,points.data(),int(points.size()));
        else{
            Pen fallback(Color(BYTE(std::clamp(std::lround(255.f*alpha),0l,255l)),142,168,255),ringStroke(age));
            g.DrawLines(&fallback,points.data(),int(points.size()));
        }
    };
    if(age<fullResolutionTrailCount)draw(ribbonPoints_.resolve(motion,age));
    else draw(ribbonPoints_.resolveCoarse(motion,age));
}
void Surface::paintFarRibbons(Graphics& g,const RibbonMotion& motion,float sx,float sy,bool cacheable)const{
    constexpr float x=ringX-244.f,y=ringY-160.f,w=488.f,h=320.f;
    const auto drawFar=[&](Graphics& target){
        for(unsigned age=trailCount;age-->fullResolutionTrailCount;)paintRibbon(target,motion,age);
    };
    if(!cacheable){drawFar(g);return;}
    const int px=int(std::ceil(w*sx)),py=int(std::ceil(h*sy));
    if(px<=0||py<=0){drawFar(g);return;}
    try{
        if(!farRibbonLayer_||farRibbonLayer_->GetWidth()!=px||farRibbonLayer_->GetHeight()!=py||
           farScaleX_!=sx||farScaleY_!=sy){
            farRibbonLayer_=std::make_unique<Bitmap>(px,py,PixelFormat32bppPARGB);
            farValid_=false;farScaleX_=sx;farScaleY_=sy;
        }
        if(farRibbonLayer_->GetLastStatus()!=Ok){farRibbonLayer_.reset();farValid_=false;drawFar(g);return;}
        const bool active=motion.at(0).activity>.025f;
        const unsigned steps=(motion.head+trailCount-farHead_)%trailCount;
        // Distant, dim temporal traces are intentionally calmer. Refresh at
        // 30 Hz active / 15 Hz idle, while the luminous core remains at the
        // original 60 / 30 Hz. One alpha composite replaces many repeated
        // antialiased DrawLines on the intervening frames.
        if(!farValid_||active!=farActive_||steps>=(active?2u:4u)||
           (motion.phase==0.f&&farPhase_!=0.f)){
            Graphics cached(farRibbonLayer_.get());cached.Clear(Color(0,0,0,0));
            cached.SetSmoothingMode(SmoothingModeAntiAlias);
            Matrix map(sx,0.f,0.f,sy,-x*sx,-y*sy);cached.SetTransform(&map);
            drawFar(cached);farHead_=motion.head;farPhase_=motion.phase;farActive_=active;farValid_=true;
        }
        const auto oldMode=g.GetCompositingMode();const auto oldInterpolation=g.GetInterpolationMode();
        g.SetCompositingMode(CompositingModeSourceOver);g.SetInterpolationMode(InterpolationModeNearestNeighbor);
        g.DrawImage(farRibbonLayer_.get(),RectF(x,y,w,h),0.f,0.f,float(px),float(py),UnitPixel);
        g.SetCompositingMode(oldMode);g.SetInterpolationMode(oldInterpolation);
    }catch(...){farRibbonLayer_.reset();farValid_=false;drawFar(g);}
}
void Surface::paint(Graphics& g,const EditorState& s)const{
    if(!atlas_)return;
    Matrix transform;g.GetTransform(&transform);REAL m[6]{};transform.GetElements(m);
    // The native editor and snapshot harness use positive axis-aligned scale.
    // Cache at actual device resolution, not a resampled 1x screenshot.
    const auto w=std::lround(width*m[0]),h=std::lround(height*m[3]);
    const int detected=shownNote(s)>=0?shownNote(s)%12:-1;
    const auto panel=keyPanelTracker_.observe(s);
    bool changed=!staticValid_||cachedDetected_!=detected||cachedHostCaption_!=s.hostCaption||cachedCaptionPower_!=s.captionPower||cachedKeyPanel_!=panel;
    for(const auto& p:parameterSchema)changed|=cachedConfig_.get(p.id)!=s.config.get(p.id);
    const bool cacheable=m[1]==0&&m[2]==0&&m[0]>0&&m[3]>0&&w>0&&h>0&&w<=4320&&h<=2840;
    if(cacheable){
        if(!staticLayer_||staticLayer_->GetWidth()!=w||staticLayer_->GetHeight()!=h){
            staticLayer_=std::make_unique<Bitmap>(int(w),int(h),PixelFormat32bppPARGB);changed=true;staticValid_=false;
        }
        if(staticLayer_->GetLastStatus()==Ok){
            if(changed){Graphics cached(staticLayer_.get());cached.ScaleTransform(m[0],m[3]);paintStatic(cached,s,panel);
                cachedConfig_=s.config;cachedKeyPanel_=panel;cachedDetected_=detected;cachedHostCaption_=s.hostCaption;cachedCaptionPower_=s.captionPower;staticValid_=true;}
            // Exactly one pixel-aligned copy of the complete opaque background.
            const auto mode=g.GetCompositingMode();const auto interpolation=g.GetInterpolationMode();
            g.SetCompositingMode(CompositingModeSourceCopy);g.SetInterpolationMode(InterpolationModeNearestNeighbor);
            g.DrawImage(staticLayer_.get(),RectF(0,0,float(width),float(height)),0.f,0.f,float(w),float(h),UnitPixel);
            g.SetCompositingMode(mode);g.SetInterpolationMode(interpolation);
        }else {staticLayer_.reset();staticValid_=false;paintStatic(g,s,panel);}
    }else paintStatic(g,s,panel);
    g.SetSmoothingMode(SmoothingModeAntiAlias);g.SetInterpolationMode(InterpolationModeHighQualityBilinear);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const auto& c=s.config;const auto src=std::clamp(int(c.get(ParameterId::Source)),0,3);
    const bool isBypassed=c.get(ParameterId::Bypass)!=0||(s.hostCaption&&s.captionPower>0);
    const int noteDetected=shownNote(s);
    paintFarRibbons(g,s.ribbonMotion,m[0],m[3],cacheable);
    for(unsigned age=fullResolutionTrailCount;age-->0;)paintRibbon(g,s.ribbonMotion,age);
    if(noteDetected>=0){
        const auto note=std::wstring(notes[noteDetected%12])+std::to_wstring(noteDetected/12-1);
        dotoText(g,*atlas_,note,int(ringX),292,72.f/65.f);
    }else{
        dotoText(g,*atlas_,L"\u2014",int(ringX),292,72.f/65.f);
    }
    // One concise status only when its information matters.
    if(isBypassed)label(g,L"Bypassed",ringX-200,410,400,21,12,muted);
    else if(src==2&&panel.mode!=KeyPanelMode::Music)
        label(g,s.music.routed?L"Listening for music":L"Choose music source",ringX-200,410,400,21,12,muted);
    paintHistory(g,s.energyHistory);

}
}
