#include "native_editor.hpp"
#include "ui_surface.hpp"
#include <windowsx.h>
#include <cstring>
#include <cwchar>
#include <vector>
namespace antivals::host {
using namespace Steinberg;using namespace Steinberg::Vst;using namespace antivals::ui;
namespace {
ViewRect initialRect{0,0,width,height};
class NativeEditor final:public EditorView {
public:
    explicit NativeEditor(EditController* owner):EditorView(owner,&initialRect){}
    ~NativeEditor()override{close();}
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type)override{return type&&std::strcmp(type,kPlatformTypeHWND)==0?kResultTrue:kResultFalse;}
    tresult PLUGIN_API attached(void* parent,FIDString type)override{
        if(hwnd_||!parent||isPlatformTypeSupported(type)!=kResultTrue||!surface_.open())return kResultFalse;
        static int anchor;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&anchor),&module_))return kResultFalse;
        swprintf_s(className_,L"AntiValsEditor_%p",static_cast<void*>(this));
        WNDCLASSW wc{};wc.lpfnWndProc=windowProc;wc.hInstance=module_;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));wc.lpszClassName=className_;
        if(!RegisterClassW(&wc))return kResultFalse;
        registered_=true;
        hwnd_=CreateWindowExW(0,className_,L"AntiVals",WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS,0,0,width,height,static_cast<HWND>(parent),nullptr,module_,this);
        if(!hwnd_){close();return kResultFalse;}
        const auto result=EditorView::attached(parent,type);
        if(result!=kResultTrue){close();return result;}
        lastTelemetry_=controller->getParamNormalized(telemetryId);lastPacket_=0;lastLive_=0;haveOrbSerial_=false;lastPoll_=lastTick_=0;orbTarget_={};state_=EditorState{};
        refresh(true);SetTimer(hwnd_,1,16,nullptr);
        return result;
    }
    tresult PLUGIN_API removed()override{close();return EditorView::removed();}
    tresult PLUGIN_API onSize(ViewRect* size)override{
        if(!size||size->getWidth()<=0||size->getHeight()<=0)return kResultFalse;
        if(hwnd_)SetWindowPos(hwnd_,nullptr,0,0,size->getWidth(),size->getHeight(),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        return EditorView::onSize(size);
    }
private:
    HWND hwnd_{};HMODULE module_{};wchar_t className_[64]{};bool registered_{};
    struct PopupItem {std::wstring title;int value;};
    std::vector<PopupItem> popup_;Rect popupRect_{};int popupKind_{-1},popupHover_{-1},popupRows_{};
    int hoverControl_{-1};
    std::uint64_t lastLive_{};unsigned lastOrbSerial_{};bool haveOrbSerial_{};ULONGLONG lastPoll_{},lastTick_{};OrbLevels orbTarget_{};
    Surface surface_;EditorState state_{};std::unique_ptr<Gdiplus::Bitmap> buffer_;
    double lastTelemetry_=0,dragStart_{};ULONGLONG lastPacket_{};int dragY_{};ParameterId drag_{};
    void close(){
        if(hwnd_){finishDrag();KillTimer(hwnd_,1);DestroyWindow(hwnd_);hwnd_=nullptr;}
        if(registered_){UnregisterClassW(className_,module_);registered_=false;}
        buffer_.reset();popup_.clear();popupKind_=-1;popupHover_=-1;
    }
    void refresh(bool force=false){
        EditorState next=state_;
        for(auto& p:parameterSchema){const auto n=controller->getParamNormalized(static_cast<ParamID>(p.id));if(std::isfinite(n))next.config.set(p.id,denormalize(p.id,n));}
        const auto now=GetTickCount64();
        // Called on UI thread only. No host queue forwarding needed for a
        // connected component/controller. Old output parameter is fallback.
        const bool poll=!force&&(!lastPoll_||now-lastPoll_>=45);
        const auto packet=poll?requestNativeTelemetry(controller):NativeTelemetry{};
        if(poll)lastPoll_=now;
        const auto live=packet.live;
        if(live&&live!=lastLive_){
            const auto frame=unpackLive(live);lastLive_=live;lastPacket_=now;
            next.telemetry=frame.pitch;next.renderedCents=frame.renderedCents;next.wet=frame.wet;next.serial=frame.serial;next.detailed=true;
            next.history[next.historyHead]=frame.pitch.note>=0?frame.renderedCents:1000;
            next.historyHead=(next.historyHead+1)%next.history.size();next.historyCount=std::min<unsigned>(next.historyCount+1,unsigned(next.history.size()));
        }else if(poll&&!lastLive_){
            const auto value=controller->getParamNormalized(telemetryId);
            if(std::isfinite(value)&&value!=lastTelemetry_){next.telemetry=unpackTelemetry(value);lastTelemetry_=value;lastPacket_=now;next.serial++;next.detailed=false;}
        }
        next.fresh=lastPacket_&&now-lastPacket_<600;
        if(poll&&live){const auto frame=unpackLive(live);if(decodeOrb(packet.orb,frame.serial,orbTarget_)){
            next.orbAvailable=true;
            if(!haveOrbSerial_||frame.serial!=lastOrbSerial_){
                if(haveOrbSerial_){const unsigned delta=(frame.serial-lastOrbSerial_)&65535u;if(delta>1)next.energyHistory.gap(delta-1);}
                next.energyHistory.append(orbTarget_);lastOrbSerial_=frame.serial;haveOrbSerial_=true;
            }
        }}
        if(!next.fresh){next.historyCount=0;next.wet=0;orbTarget_={};haveOrbSerial_=false;next.energyHistory={};}
        if(!force){const float dt=lastTick_?float(now-lastTick_)*.001f:.016f;lastTick_=now;smoothOrb(next.orb,orbTarget_,dt);
            const float k=1-std::exp(-std::clamp(dt,0.f,.1f)/.055f);
            const auto ease=[k](float value,float target){return std::abs(value-target)<.01f?target:value+k*(target-value);};
            next.ribbonCents=ease(next.ribbonCents,next.fresh?float(next.renderedCents):0.f);
            next.ribbonWet=ease(next.ribbonWet,next.fresh?float(next.wet)/100.f:0.f);
            next.ribbonMotion.advance(next.orb,next.ribbonCents,next.ribbonWet,dt);
        }
        const bool changed=force||!same(next,state_);state_=next;if(changed&&hwnd_)InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void edit(ParameterId id,double normalized,bool oneShot){
        auto tag=static_cast<ParamID>(id);normalized=std::clamp(normalized,0.,1.);
        if(std::abs(controller->getParamNormalized(tag)-normalized)<1e-12)return;
        if(oneShot)controller->beginEdit(tag);
        controller->setParamNormalized(tag,normalized);controller->performEdit(tag,normalized);
        if(oneShot)controller->endEdit(tag);refresh(true);
    }
    void finishDrag(){if(static_cast<unsigned>(drag_)){controller->endEdit(static_cast<ParamID>(drag_));drag_=static_cast<ParameterId>(0);}}
    std::pair<double,double> logical(int x,int y)const{
        RECT rc{};GetClientRect(hwnd_,&rc);return {double(x)*width/std::max(1L,rc.right),double(y)*height/std::max(1L,rc.bottom)};
    }
    void dismiss(){popupKind_=-1;popupHover_=-1;popup_.clear();InvalidateRect(hwnd_,nullptr,FALSE);}
    void menu(int type,Rect anchor){
        if(popupKind_==type){dismiss();return;}
        popup_.clear();popupKind_=type;popupHover_=-1;
        const wchar_t* notes[]={L"C",L"C#",L"D",L"D#",L"E",L"F",L"F#",L"G",L"G#",L"A",L"A#",L"B"};
        if(type==0){const wchar_t* names[]={L"Manual",L"Listen (manual fallback)",L"Follow Music (manual fallback)",L"MIDI Targets"};for(int i=0;i<4;++i)popup_.push_back({names[i],i});}
        if(type==1){popup_.push_back({L"Chromatic",4095});for(int m=0;m<2;++m)for(int i=0;i<12;++i)popup_.push_back({std::wstring(notes[i])+(m?L" Minor":L" Major"),scaleMask(i,m!=0)});}
        if(type==2){for(int i:{400,415,430,432,440,442,444,460,480})popup_.push_back({std::to_wstring(i)+L" Hz",i});}
        if(type==3)popup_.push_back({L"Exact MIDI note",1});
        if(type==4)for(int i=0;i<int(vocalPresets.size());++i)popup_.push_back({vocalPresets[i].name,i});
        popupRows_=type==1?13:int(popup_.size());
        const int w=type==1?304:std::max(200,anchor.w);
        popupRect_={std::min(anchor.x,width-w-10),anchor.y+anchor.h+4,w,8+24*popupRows_};
        SetFocus(hwnd_);InvalidateRect(hwnd_,nullptr,FALSE);
    }
    int menuHit(double x,double y)const{
        if(popupKind_<0||!popupRect_.contains(x,y)||y<popupRect_.y+4)return -1;
        const int col=popupKind_==1&&x>=popupRect_.x+popupRect_.w/2?1:0;
        const int row=int(y-popupRect_.y-4)/24,index=row+col*popupRows_;
        return row<popupRows_&&index<int(popup_.size())?index:-1;
    }
    bool selected(int i)const{
        const int value=popup_[i].value;
        switch(popupKind_){
        case 0:return value==int(state_.config.get(ParameterId::Source));
        case 1:return value==int(state_.config.get(ParameterId::ManualMask));
        case 2:return value==int(std::lround(state_.config.get(ParameterId::Reference)));
        case 3:return state_.config.get(ParameterId::ExactMidi)!=0;
        case 4:return std::wstring(presetName(state_.config))==popup_[i].title;
        default:return false;}
    }
    void choose(int index){
        if(index<0){dismiss();return;}
        const int kind=popupKind_,value=popup_[index].value;dismiss();
        if(kind==0)edit(ParameterId::Source,normalize(ParameterId::Source,value),true);
        if(kind==1)edit(ParameterId::ManualMask,normalize(ParameterId::ManualMask,value),true);
        if(kind==2)edit(ParameterId::Reference,normalize(ParameterId::Reference,value),true);
        if(kind==3)edit(ParameterId::ExactMidi,state_.config.get(ParameterId::ExactMidi)?0.:1.,true);
        if(kind==4){
            const auto& p=vocalPresets[value];
            edit(ParameterId::Speed,normalize(ParameterId::Speed,p.speed),true);
            edit(ParameterId::Amount,normalize(ParameterId::Amount,p.amount),true);
            edit(ParameterId::Sustain,normalize(ParameterId::Sustain,p.sustain),true);
            edit(ParameterId::Stabilizer,normalize(ParameterId::Stabilizer,p.stabilizer),true);
        }
    }
    void paintPopup(Gdiplus::Graphics& g){
        if(popupKind_<0)return;
        using namespace Gdiplus;
        const auto r=popupRect_;SolidBrush shadow(Color(115,0,0,0)),bg(Color(255,35,31,44)),active(Color(255,82,65,111)),hover(Color(255,57,49,74)),ink(Color(255,232,226,241)),muted(Color(255,178,164,205));Pen edge(Color(255,102,87,126),1);
        g.FillRectangle(&shadow,r.x+4,r.y+5,r.w,r.h);g.FillRectangle(&bg,r.x,r.y,r.w,r.h);g.DrawRectangle(&edge,r.x,r.y,r.w,r.h);
        Font font(L"Segoe UI",13,FontStyleRegular,UnitPixel);StringFormat fmt;fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        const int w=popupKind_==1?r.w/2:r.w;
        for(int i=0;i<int(popup_.size());++i){
            const int x=r.x+(i/popupRows_)*w,y=r.y+4+(i%popupRows_)*24;
            const bool sel=selected(i);if(sel||i==popupHover_)g.FillRectangle(sel?&active:&hover,x+4,y,w-8,24);
            g.DrawString(popup_[i].title.c_str(),-1,&font,RectF(float(x+12),float(y),float(w-30),24),&fmt,&ink);
            if(sel)g.DrawString(L"\u2713",-1,&font,RectF(float(x+w-23),float(y),18,24),&fmt,&muted);
        }
    }
    void click(int x,int y){
        auto [px,py]=logical(x,y);if(popupKind_>=0){const auto hit=menuHit(px,py);if(hit>=0){choose(hit);return;}dismiss();}auto id=dialAt(px,py);
        if(static_cast<unsigned>(id)){drag_=id;dragStart_=normalize(id,state_.config.get(id));dragY_=int(py);controller->beginEdit(static_cast<ParamID>(id));SetCapture(hwnd_);return;}
        if(source.contains(px,py)){menu(0,source);return;}
        if(preset.contains(px,py)){menu(4,preset);return;}
        if(scale.contains(px,py)||key.contains(px,py)){menu(1,scale.contains(px,py)?scale:key);return;}
        if(reference.contains(px,py)){menu(2,reference);return;}
        if(advanced.contains(px,py)){menu(3,advanced);return;}
        if(bypass.contains(px,py)){edit(ParameterId::Bypass,state_.config.get(ParameterId::Bypass)?0.:1.,true);return;}
        if(stabilizer.contains(px,py)){edit(ParameterId::Stabilizer,normalize(ParameterId::Stabilizer,std::clamp(int((px-24)/70),0,3)),true);return;}
        if(resetMask.contains(px,py)){edit(ParameterId::ManualMask,1,true);return;}
        const int note=hitKey(px,py);if(note>=0){const int mask=int(state_.config.get(ParameterId::ManualMask))^(1<<note);edit(ParameterId::ManualMask,normalize(ParameterId::ManualMask,mask),true);}
    }
    static LRESULT CALLBACK windowProc(HWND window,UINT msg,WPARAM w,LPARAM l){
        auto* self=reinterpret_cast<NativeEditor*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(msg==WM_NCCREATE){self=static_cast<NativeEditor*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));self->hwnd_=window;}
        if(!self)return DefWindowProcW(window,msg,w,l);
        switch(msg){
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);RECT r{};GetClientRect(window,&r);
            if(r.right>0&&r.bottom>0){
                try{
                    if(!self->buffer_||self->buffer_->GetWidth()!=static_cast<UINT>(r.right)||self->buffer_->GetHeight()!=static_cast<UINT>(r.bottom))
                        self->buffer_=std::make_unique<Gdiplus::Bitmap>(r.right,r.bottom,PixelFormat32bppPARGB);
                    {Gdiplus::Graphics off(self->buffer_.get());off.ScaleTransform(float(r.right)/width,float(r.bottom)/height);self->surface_.paint(off,self->state_);self->paintPopup(off);}
                    Gdiplus::Graphics on(dc);on.DrawImage(self->buffer_.get(),0,0);
                }catch(...){FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));}
            }EndPaint(window,&ps);return 0;}
        case WM_TIMER:self->refresh();return 0;
        case WM_LBUTTONDOWN:self->click(GET_X_LPARAM(l),GET_Y_LPARAM(l));return 0;
        case WM_KEYDOWN:if(w==VK_ESCAPE&&self->popupKind_>=0){self->dismiss();return 0;}break;
        case WM_KILLFOCUS:if(self->popupKind_>=0)self->dismiss();break;
        case WM_MOUSEMOVE:if(self->popupKind_>=0){auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));const int i=self->menuHit(x,y);if(i!=self->popupHover_){self->popupHover_=i;InvalidateRect(window,nullptr,FALSE);}return 0;}if(static_cast<unsigned>(self->drag_)){auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));(void)x;self->edit(self->drag_,self->dragStart_+(self->dragY_-y)/((w&MK_SHIFT)?1000.:200.),false);}return 0;
        case WM_MOUSEWHEEL:{POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(window,&p);auto [x,y]=self->logical(p.x,p.y);const auto id=dialAt(x,y);if(static_cast<unsigned>(id)){const double delta=double(GET_WHEEL_DELTA_WPARAM(w))/WHEEL_DELTA;self->edit(id,normalize(id,self->state_.config.get(id)+delta),true);return 0;}if(reference.contains(x,y)){self->edit(ParameterId::Reference,normalize(ParameterId::Reference,self->state_.config.get(ParameterId::Reference)+(GET_WHEEL_DELTA_WPARAM(w)>0?1:-1)),true);return 0;}break;}
        case WM_LBUTTONUP:self->finishDrag();if(GetCapture()==window)ReleaseCapture();return 0;
        case WM_CAPTURECHANGED:self->finishDrag();return 0;
        case WM_NCDESTROY:self->finishDrag();SetWindowLongPtrW(window,GWLP_USERDATA,0);self->hwnd_=nullptr;break;
        default:break;
        }return DefWindowProcW(window,msg,w,l);
    }
};
}
IPlugView* createNativeEditor(EditController* controller){return new NativeEditor(controller);}
}
