#include "native_editor.hpp"
#include "native_window.hpp"
#include "../model/editor_vm.hpp"
#include <cstring>
namespace antivals::host {
using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
class VstBackend final:public ui::NativeEditorBackend {
public:
    explicit VstBackend(EditController* c):c_(c){}
    double getParamNormalized(std::uint32_t id)override{return c_->getParamNormalized(id);}
    void beginEdit(std::uint32_t id)override{c_->beginEdit(id);}
    void setParamNormalized(std::uint32_t id,double v)override{c_->setParamNormalized(id,v);}
    void performEdit(std::uint32_t id,double v)override{c_->performEdit(id,v);}
    void endEdit(std::uint32_t id)override{c_->endEdit(id);}
    bool beginGroup()override{FUnknownPtr<IComponentHandler2> h(c_->getComponentHandler());return h&&h->startGroupEdit()==kResultOk;}
    void finishGroup()override{FUnknownPtr<IComponentHandler2> h(c_->getComponentHandler());if(h)h->finishGroupEdit();}
    void setDirty(bool dirty)override{c_->setDirty(dirty);}
    ui::Workflow& workflow()override{return nativeWorkflow(c_);}
    ui::NativeTelemetry telemetry()override{const auto t=requestNativeTelemetry(c_);return {t.live,t.orb,t.music};}
    bool audition(unsigned n)override{return nativeAudition(c_,n);}
    bool linked()override{return nativeLinked(c_);}
    std::wstring linkCode(bool create)override{return nativeLinkCode(c_,create);}
    bool joinLink(const std::wstring& s)override{return nativeJoinLink(c_,s);}
    void leaveLink()override{nativeLeaveLink(c_);}
    void publishLink(const Config& c)override{nativePublishLink(c_,c);}
    void linkDrag(bool active)override{nativeLinkDrag(c_,active);}
private:EditController* c_;
};
ViewRect initialRect{0,0,ui::width,ui::height};
class VstWindow final:public EditorView {
public:
    explicit VstWindow(EditController* c):EditorView(c,&initialRect),backend_(c),window_(ui::makeNativeWindow(backend_)){}
    ~VstWindow()override{window_->detach();}
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type)override{return type&&std::strcmp(type,kPlatformTypeHWND)==0?kResultTrue:kResultFalse;}
    tresult PLUGIN_API attached(void* parent,FIDString type)override{
        if(isPlatformTypeSupported(type)!=kResultTrue||!window_->attach(static_cast<HWND>(parent)))return kResultFalse;
        const auto result=EditorView::attached(parent,type);if(result!=kResultTrue)window_->detach();return result;
    }
    tresult PLUGIN_API removed()override{window_->detach();return EditorView::removed();}
    tresult PLUGIN_API onSize(ViewRect* size)override{
        if(!size||size->getWidth()<=0||size->getHeight()<=0)return kResultFalse;
        window_->resize(size->getWidth(),size->getHeight());return EditorView::onSize(size);
    }
private:VstBackend backend_;std::unique_ptr<ui::NativeWindow> window_;
};
}
IPlugView* createNativeEditor(EditController* controller){return new VstWindow(controller);}
}
