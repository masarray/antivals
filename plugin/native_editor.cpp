#include "native_editor.hpp"
#include "ui_surface.hpp"
#include <windowsx.h>
#include <cstring>
#include <cwchar>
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
        lastTelemetry_=controller->getParamNormalized(telemetryId);lastPacket_=0;state_.fresh=false;
        refresh(true);SetTimer(hwnd_,1,50,nullptr);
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
    Surface surface_;EditorState state_{};std::unique_ptr<Gdiplus::Bitmap> buffer_;
    double lastTelemetry_=0,dragStart_{};ULONGLONG lastPacket_{};int dragY_{};ParameterId drag_{};
    void close(){
        if(hwnd_){finishDrag();KillTimer(hwnd_,1);DestroyWindow(hwnd_);hwnd_=nullptr;}
        if(registered_){UnregisterClassW(className_,module_);registered_=false;}
        buffer_.reset();
    }
    void refresh(bool force=false){
        EditorState next=state_;
        for(auto& p:parameterSchema){const auto n=controller->getParamNormalized(static_cast<ParamID>(p.id));if(std::isfinite(n))next.config.set(p.id,denormalize(p.id,n));}
        const auto value=controller->getParamNormalized(telemetryId);const auto now=GetTickCount64();
        if(std::isfinite(value)&&value!=lastTelemetry_){next.telemetry=unpackTelemetry(value);lastTelemetry_=value;lastPacket_=now;}
        next.fresh=lastPacket_&&now-lastPacket_<600;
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
    void menu(int type,int x,int y){
        HMENU m=CreatePopupMenu();if(!m)return;
        const wchar_t* notes[]={L"C",L"C#",L"D",L"D#",L"E",L"F",L"F#",L"G",L"G#",L"A",L"A#",L"B"};
        if(type==0){const wchar_t* names[]={L"Manual",L"Listen (manual fallback)",L"Follow Music (manual fallback)",L"MIDI Targets"};for(int i=0;i<4;++i)AppendMenuW(m,MF_STRING|(int(state_.config.get(ParameterId::Source))==i?MF_CHECKED:0),i+1,names[i]);}
        if(type==1){AppendMenuW(m,MF_STRING,1,L"Chromatic");for(int i=0;i<12;++i){auto a=std::wstring(notes[i])+L" Major",b=std::wstring(notes[i])+L" Minor";AppendMenuW(m,MF_STRING,2+i,a.c_str());AppendMenuW(m,MF_STRING,14+i,b.c_str());}}
        if(type==2){for(int i=400;i<=480;++i){auto a=std::to_wstring(i)+L" Hz";AppendMenuW(m,MF_STRING|(int(std::round(state_.config.get(ParameterId::Reference)))==i?MF_CHECKED:0),i,a.c_str());}}
        if(type==3)AppendMenuW(m,MF_STRING|(state_.config.get(ParameterId::ExactMidi)?MF_CHECKED:0),1,L"Exact MIDI note (rather than pitch class)");
        POINT pt{x,y};ClientToScreen(hwnd_,&pt);
        // Menu enters modal message loop. Hold this view alive until return.
        addRef();
        const auto cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,pt.x,pt.y,0,hwnd_,nullptr);DestroyMenu(m);
        if(cmd&&hwnd_){
            if(type==0)edit(ParameterId::Source,normalize(ParameterId::Source,cmd-1),true);
            if(type==1){const int value=cmd==1?4095:scaleMask(int(cmd>=14?cmd-14:cmd-2),cmd>=14);edit(ParameterId::ManualMask,normalize(ParameterId::ManualMask,value),true);}
            if(type==2)edit(ParameterId::Reference,normalize(ParameterId::Reference,cmd),true);
            if(type==3)edit(ParameterId::ExactMidi,state_.config.get(ParameterId::ExactMidi)?0.:1.,true);
        }release();
    }
    void click(int x,int y){
        auto [px,py]=logical(x,y);auto id=dialAt(px,py);
        if(static_cast<unsigned>(id)){drag_=id;dragStart_=normalize(id,state_.config.get(id));dragY_=int(py);controller->beginEdit(static_cast<ParamID>(id));SetCapture(hwnd_);return;}
        if(source.contains(px,py)){menu(0,x,y);return;}
        if(preset.contains(px,py)||scale.contains(px,py)){menu(1,x,y);return;}
        if(reference.contains(px,py)){menu(2,x,y);return;}
        if(advanced.contains(px,py)){menu(3,x,y);return;}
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
                    {Gdiplus::Graphics off(self->buffer_.get());off.ScaleTransform(float(r.right)/width,float(r.bottom)/height);self->surface_.paint(off,self->state_);}
                    Gdiplus::Graphics on(dc);on.DrawImage(self->buffer_.get(),0,0);
                }catch(...){FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));}
            }EndPaint(window,&ps);return 0;}
        case WM_TIMER:self->refresh();return 0;
        case WM_LBUTTONDOWN:self->click(GET_X_LPARAM(l),GET_Y_LPARAM(l));return 0;
        case WM_MOUSEMOVE:if(static_cast<unsigned>(self->drag_)){auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));(void)x;self->edit(self->drag_,self->dragStart_+(self->dragY_-y)/((w&MK_SHIFT)?1000.:200.),false);}return 0;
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
