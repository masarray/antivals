#include "native_window.hpp"
#include "ui_surface.hpp"
#include <windowsx.h>
#include <cstring>
#include <cwchar>
#include <vector>
#include <commdlg.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
namespace antivals::ui {
namespace {
class NativeEditor final:public NativeWindow {
public:
    explicit NativeEditor(NativeEditorBackend& owner):controller(&owner){}
    ~NativeEditor()override{close();}
    bool attach(HWND parent)override{
        if(hwnd_||!parent||!surface_.open())return false;
        static int anchor;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&anchor),&module_))return false;
        swprintf_s(className_,L"AntiValsEditor_%p",static_cast<void*>(this));
        WNDCLASSW wc{};wc.style=CS_DBLCLKS;wc.lpfnWndProc=windowProc;wc.hInstance=module_;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));wc.lpszClassName=className_;
        if(!RegisterClassW(&wc))return false;
        registered_=true;
        hwnd_=CreateWindowExW(0,className_,L"AntiVals",WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS,0,0,width,height,parent,nullptr,module_,this);
        if(!hwnd_){close();return false;}
        lastTelemetry_=controller->getParamNormalized(telemetryId);lastPacket_=0;lastLive_=0;haveOrbSerial_=false;lastPoll_=lastTick_=0;orbTarget_={};state_=EditorState{};noteLatch_.reset();
        refresh(true);framePeriod_=idlePaintMs;SetTimer(hwnd_,1,framePeriod_,nullptr);
        return true;
    }
    void detach()override{close();}
    void resize(int w,int h)override{
        if(hwnd_&&w>0&&h>0)SetWindowPos(hwnd_,nullptr,0,0,w,h,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    }
    HWND handle()const noexcept override{return hwnd_;}
private:
    NativeEditorBackend* controller;
    HWND hwnd_{};HMODULE module_{};wchar_t className_[64]{};bool registered_{};
    struct PopupItem {std::wstring title;int value;};
    std::vector<std::filesystem::path> userPresets_;
    std::vector<PopupItem> popup_;Rect popupRect_{};int popupKind_{-1},popupHover_{-1},popupRows_{};
    const wchar_t* groupNotice_{};ULONGLONG groupNoticeUntil_{};
    int hoverControl_{-1},captionPressed_{-1};FeedbackTarget feedback_{};unsigned framePeriod_{idlePaintMs};
    Config dragBefore_{};ParameterId numericId_{};std::string numeric_;bool numericReplace_{},numericError_{};
    const wchar_t* tip_{};ULONGLONG tipSince_{};double tipX_{},tipY_{};
    std::uint64_t lastLive_{};unsigned lastOrbSerial_{};bool haveOrbSerial_{};ULONGLONG lastPoll_{},lastTick_{};OrbLevels orbTarget_{};
    Surface surface_;EditorState state_{};DisplayNoteLatch noteLatch_{};std::unique_ptr<Gdiplus::Bitmap> buffer_;
    double lastTelemetry_=0,dragStart_{};ULONGLONG lastPacket_{};int dragY_{};ParameterId drag_{};
    Workflow& workflow(){return controller->workflow();}
    Config currentConfig()const{
        Config result;for(const auto& p:parameterSchema){const auto v=controller->getParamNormalized(static_cast<std::uint32_t>(p.id));if(std::isfinite(v))result.set(p.id,denormalize(p.id,v));}return result;
    }
    void close(){
        if(hwnd_){finishDrag();KillTimer(hwnd_,1);DestroyWindow(hwnd_);hwnd_=nullptr;}
        if(registered_){UnregisterClassW(className_,module_);registered_=false;}
        buffer_.reset();popup_.clear();popupKind_=-1;popupHover_=-1;numericId_={};numeric_.clear();tip_=nullptr;
    }
    void setFramePeriod(unsigned period){
        if(hwnd_&&period!=framePeriod_&&SetTimer(hwnd_,1,period,nullptr))framePeriod_=period;
    }
    void onFrameTimer(){
        if(!hwnd_)return;
        if(!IsWindowVisible(hwnd_)||IsIconic(GetAncestor(hwnd_,GA_ROOT))){
            lastTick_=0;setFramePeriod(hiddenPaintMs);return;
        }
        refresh();
    }
    void refresh(bool force=false){
        EditorState next=state_;
        next.config=currentConfig();if(!static_cast<unsigned>(drag_))workflow().observe(next.config);
        const auto now=GetTickCount64();
        // Called on UI thread only. No host queue forwarding needed for a
        // connected component/controller. Old output parameter is fallback.
        const bool poll=!force&&(!lastPoll_||now-lastPoll_>=45);
        const auto packet=poll?controller->telemetry():NativeTelemetry{};
        if(poll)lastPoll_=now;
        if(poll||force){next.hostCaption=controller->hasHostCaption();next.captionPower=next.hostCaption?controller->hostCaptionPower():-1;}
        const auto live=packet.live;
        if(live&&live!=lastLive_){
            const auto frame=unpackLive(live);lastLive_=live;lastPacket_=now;
            next.telemetry=frame.pitch;noteLatch_.observe(frame.pitch.note,now);next.renderedCents=frame.renderedCents;next.wet=frame.wet;next.effectiveSpeedMs=frame.effectiveSpeedMs;next.serial=frame.serial;next.detailed=true;
            next.history[next.historyHead]=frame.pitch.note>=0?frame.renderedCents:1000;
            next.historyHead=(next.historyHead+1)%next.history.size();next.historyCount=std::min<unsigned>(next.historyCount+1,unsigned(next.history.size()));
        }else if(poll&&!lastLive_){
            const auto value=controller->getParamNormalized(telemetryId);
            if(std::isfinite(value)&&value!=lastTelemetry_){next.telemetry=unpackTelemetry(value);noteLatch_.observe(next.telemetry.note,now);lastTelemetry_=value;lastPacket_=now;next.serial++;next.detailed=false;}
        }
        next.fresh=lastPacket_&&now-lastPacket_<600;
        if(poll&&live){const auto frame=unpackLive(live);if(decodeOrb(packet.orb,frame.serial,orbTarget_)){
            next.orbAvailable=true;
            if(!haveOrbSerial_||frame.serial!=lastOrbSerial_){
                if(haveOrbSerial_){const unsigned delta=(frame.serial-lastOrbSerial_)&65535u;if(delta>1)next.energyHistory.gapCalm(delta-1);}
                next.energyHistory.appendCalm(orbTarget_);lastOrbSerial_=frame.serial;haveOrbSerial_=true;
            }
        }}
        if(poll&&live){const auto m=unpackMusic(packet.music);if(m.serial==unpackLive(live).serial)next.music=m;}
        if(!next.fresh){noteLatch_.reset();next.music={};next.historyCount=0;next.wet=0;next.effectiveSpeedMs=-1;orbTarget_={};haveOrbSerial_=false;next.energyHistory={};}
        next.displayTracked=true;next.displayNote=noteLatch_.shown;
        if(!force){const float dt=lastTick_?float(now-lastTick_)*.001f:.016f;lastTick_=now;smoothOrb(next.orb,orbTarget_,dt);
            const float k=1-std::exp(-std::clamp(dt,0.f,.1f)/.105f);
            const auto ease=[k](float value,float target){return std::abs(value-target)<.01f?target:value+k*(target-value);};
            next.ribbonCents=ease(next.ribbonCents,next.fresh?float(next.renderedCents):0.f);
            next.ribbonWet=ease(next.ribbonWet,next.fresh?float(next.wet)/100.f:0.f);
            next.ribbonMotion.advance(next.orb,next.ribbonCents,next.ribbonWet,dt);
            setFramePeriod(ribbonPaintInterval(framePeriod_,next.orb,orbTarget_,shownNote(next)>=0,true));
        }
        const bool changed=force||!same(next,state_);state_=next;if(changed&&hwnd_)InvalidateRect(hwnd_,nullptr,FALSE);
    }
    // All UI mutations use the host's parameter gestures. A preset or drag
    // is one local history transaction, not one undo step per sample/mouse move.
    void send(ParameterId id,double value,bool gesture){
        const auto tag=static_cast<std::uint32_t>(id);value=std::clamp(value,0.,1.);
        if(std::abs(controller->getParamNormalized(tag)-value)<1e-12)return;
        if(gesture)controller->beginEdit(tag);
        controller->setParamNormalized(tag,value);controller->performEdit(tag,value);
        if(gesture)controller->endEdit(tag);
    }
    void applyConfig(const Config& c){
        const auto before=currentConfig();
        const bool grouped=controller->beginGroup();
        for(const auto& p:parameterSchema)send(p.id,normalize(p.id,c.get(p.id)),true);
        if(grouped)controller->finishGroup();
        controller->publishLink(before);refresh(true);
    }
    void transaction(const Config& c){
        const auto before=currentConfig();workflow().commit(before,c);
        applyConfig(c);
    }
    void edit(ParameterId id,double value,bool oneShot){
        if(oneShot){auto c=currentConfig();if(c.set(id,denormalize(id,value)))transaction(c);}
        else {send(id,value,false);refresh(true);}
    }
    void finishDrag(){
        if(!static_cast<unsigned>(drag_))return;
        controller->endEdit(static_cast<std::uint32_t>(drag_));const auto after=currentConfig();
        auto before=after;before.set(drag_,dragBefore_.get(drag_));
        drag_={};workflow().commit(before,after);controller->linkDrag(false);controller->publishLink(before);if(hwnd_)InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void historyAction(bool redo){
        finishDrag();Config c;const bool ok=redo?workflow().redo(currentConfig(),c):workflow().undo(currentConfig(),c);
        if(ok)applyConfig(c);
    }
    void chooseSlot(unsigned slot){finishDrag();const auto old=workflow().active();const auto c=workflow().select(slot,currentConfig());applyConfig(c);if(old!=workflow().active())controller->setDirty(true);}
    static std::filesystem::path presetDirectory(){
        wchar_t base[MAX_PATH]{};
        const auto count=GetEnvironmentVariableW(L"LOCALAPPDATA",base,MAX_PATH);
        if(!count||count>=MAX_PATH)return {};
        auto dir=std::filesystem::path(base)/L"ArSonMiX"/L"AntiVals"/L"Presets";
        std::error_code ec;std::filesystem::create_directories(dir,ec);
        return ec?std::filesystem::path{}:dir;
    }
    bool copyLink(const std::wstring& code){
        if(code.size()!=38)return false;
        const auto bytes=(code.size()+1)*sizeof(wchar_t);
        HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,bytes);if(!data)return false;
        auto* p=GlobalLock(data);if(!p){GlobalFree(data);return false;}
        std::memcpy(p,code.c_str(),bytes);GlobalUnlock(data);
        if(!OpenClipboard(hwnd_)){GlobalFree(data);return false;}
        const bool ok=EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,data)!=nullptr;
        CloseClipboard();if(!ok)GlobalFree(data);return ok;
    }
    std::wstring clipboardLink(){
        std::wstring result;if(!OpenClipboard(hwnd_))return result;
        if(auto data=GetClipboardData(CF_UNICODETEXT)){
            const auto size=GlobalSize(data)/sizeof(wchar_t);
            if(size>=39&&size<=4096){
                if(auto* p=static_cast<const wchar_t*>(GlobalLock(data))){
                    if(p[38]==0)result.assign(p,38);GlobalUnlock(data);
                }
            }
        }
        CloseClipboard();return result;
    }
    void groupAction(int action){
        finishDrag();
        bool ok=false;
        try{
            if(action==10)ok=copyLink(controller->linkCode(true));
            if(action==11)ok=controller->joinLink(clipboardLink());
            if(action==12){controller->leaveLink();ok=true;}
        }catch(...){}
        groupNotice_=ok?(action==10?L"Link code copied. Join from another AntiVals.":action==11?L"Instance linked":L"Instance unlinked"):L"Link failed: same host process and valid code required";
        groupNoticeUntil_=GetTickCount64()+3500;refresh(true);
    }
    void scanPresets(){
        userPresets_.clear();
        try{
            const auto directory=presetDirectory();if(directory.empty())return;
            std::error_code ec;unsigned visited=0;
            for(std::filesystem::directory_iterator it(directory,ec),end;!ec&&it!=end&&visited<512;it.increment(ec),++visited){
                std::error_code entryError;
                if(it->is_regular_file(entryError)&&!entryError&&_wcsicmp(it->path().extension().c_str(),L".avpreset")==0)userPresets_.push_back(it->path());
            }
            std::sort(userPresets_.begin(),userPresets_.end(),[](const auto& a,const auto& b){return _wcsicmp(a.filename().c_str(),b.filename().c_str())<0;});
            if(userPresets_.size()>12)userPresets_.resize(12);
        }catch(...){userPresets_.clear();}
    }
    bool loadPreset(const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);std::array<char,4097> bytes{};
        if(!in)return false;
        in.read(bytes.data(),bytes.size());Config c;
        if(in.bad()||in.gcount()>4096||!decodePreset(std::string_view(bytes.data(),static_cast<std::size_t>(in.gcount())),c))return false;
        transaction(c);return true;
    }
    void presetFile(bool save){
        finishDrag();dismiss();
        wchar_t path[MAX_PATH]{};
        OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=hwnd_;
        dialog.lpstrFilter=L"AntiVals preset (*.avpreset)\0*.avpreset\0All files\0*.*\0\0";
        dialog.lpstrFile=path;dialog.nMaxFile=MAX_PATH;dialog.lpstrDefExt=L"avpreset";
        std::filesystem::path directory;try{directory=presetDirectory();}catch(...){}if(!directory.empty())dialog.lpstrInitialDir=directory.c_str();
        dialog.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if(!(save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog)))return;
        bool ok=false;
        try{
            const std::filesystem::path file(path);
            if(save){
                // Same-directory temporary file; replace only after a complete write.
                auto directory=file.parent_path();wchar_t tmp[MAX_PATH]{};
                if(GetTempFileNameW(directory.c_str(),L"AVP",0,tmp)){
                    {std::ofstream out(std::filesystem::path(tmp),std::ios::binary|std::ios::trunc);
                     const auto data=encodePreset(currentConfig());out.write(data.data(),static_cast<std::streamsize>(data.size()));out.close();
                     ok=bool(out);}
                    if(ok)ok=MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
                    if(!ok)DeleteFileW(tmp);
                }
            }else ok=loadPreset(file);
        }catch(...){ok=false;}
        if(!ok)MessageBoxW(hwnd_,save?L"Could not save preset.":L"Invalid or unreadable AntiVals preset. No settings changed.",L"AntiVals",MB_OK|MB_ICONWARNING);
    }
    void beginNumeric(ParameterId id){
        finishDrag();dismiss();numericId_=id;numericError_=false;numericReplace_=true;
        std::ostringstream os;os.imbue(std::locale::classic());const auto c=currentConfig();os<<std::setprecision(6)<<(id==ParameterId::Speed&&c.get(id)==0?-c.get(ParameterId::HardLead):c.get(id));numeric_=os.str();
        SetFocus(hwnd_);InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void endNumeric(bool apply){
        if(!static_cast<unsigned>(numericId_))return;
        const auto id=numericId_;double value{};
        const bool negativeSpeed=id==ParameterId::Speed&&!numeric_.empty()&&numeric_[0]=='-';
        const bool valid=negativeSpeed?parseNumber(std::string_view(numeric_).substr(1),ParameterId::HardLead,value):parseNumber(numeric_,id,value);
        if(apply&&!valid){numericError_=true;InvalidateRect(hwnd_,nullptr,FALSE);return;}
        numericId_={};numeric_.clear();numericError_=false;
        if(apply&&id==ParameterId::Speed){auto c=currentConfig();c.set(id,negativeSpeed?0:value);c.set(ParameterId::HardLead,negativeSpeed?value:0);transaction(c);}
        else if(apply)edit(id,normalize(id,value),true);
        InvalidateRect(hwnd_,nullptr,FALSE);
    }
    void numericChar(wchar_t ch){
        if(ch==13){endNumeric(true);return;}if(ch==27){endNumeric(false);return;}
        if(ch==8){if(numericReplace_)numeric_.clear();else if(!numeric_.empty())numeric_.pop_back();numericReplace_=false;}
        else if((ch>=L'0'&&ch<=L'9')||ch==L'-'||ch==L'+'||ch==L'.'){
            if(numericReplace_)numeric_.clear();numericReplace_=false;if(numeric_.size()<24)numeric_.push_back(char(ch));
        }
        numericError_=false;InvalidateRect(hwnd_,nullptr,FALSE);
    }
    const wchar_t* tooltip(double x,double y)const noexcept{
        if(undoButton.contains(x,y))return L"Undo last edit (Ctrl+Z)";
        if(redoButton.contains(x,y))return L"Redo last edit (Ctrl+Y)";
        if(aButton.contains(x,y)||bButton.contains(x,y))return L"Compare independent A/B snapshots";
        if(copyButton.contains(x,y))return L"Copy active snapshot to the other";
        if(openPresetButton.contains(x,y))return L"Open validated AntiVals preset";
        if(savePresetButton.contains(x,y))return L"Save settings as AntiVals preset";
        const auto id=dialAt(x,y);
        if(id==ParameterId::Speed)return L"Retune time; double-click: -3 to 200 ms";
        if(id==ParameterId::Amount)return L"Correction strength; double-click for exact value";
        if(id==ParameterId::Sustain)return L"Held-note expression";
        if(reference.contains(x,y))return L"Concert A reference in Hz; wheel or double-click";
        if(key.contains(x,y)||scale.contains(x,y))return L"Choose scale; keyboard edits individual notes";
        if(stabilizer.contains(x,y))return L"Stabilize brief note changes";
        if(hitKey(x,y)>=0)return L"Click: scale note; right-click: quiet reference tone";
        return nullptr;
    }
    int captionHit(double x,double y)const noexcept{return !state_.hostCaption?-1:hostPower.contains(x,y)?0:hostClose.contains(x,y)?1:-1;}
    void captionPaint(Gdiplus::Graphics& g){
        if(!state_.hostCaption)return;
        for(int i=0;i<2;++i){
            auto* pixels=controller->hostCaptionPixels(i==1,state_.captionPower,hoverControl_==i,captionPressed_==i&&hoverControl_==i);
            if(!pixels)continue;
            Gdiplus::Bitmap b(48,48,48*4,PixelFormat32bppARGB,reinterpret_cast<BYTE*>(const_cast<std::uint32_t*>(pixels)));
            auto r=i==0?hostPower:hostClose;
            g.DrawImage(&b,Gdiplus::Rect(r.x,r.y,r.w,r.h),0,0,48,48,Gdiplus::UnitPixel);
        }
    }
    void paintInteractionFeedback(Gdiplus::Graphics& g){
        using namespace Gdiplus;
        if(popupKind_>=0||static_cast<unsigned>(numericId_))return;
        auto f=feedback_;
        const bool dragging=static_cast<unsigned>(drag_)!=0;
        if(dragging)f={drag_==ParameterId::Speed?speed:amount,FeedbackKind::Dial};
        if(f.kind==FeedbackKind::None)return;
        if((f.bounds==undoButton&&!workflow().canUndo())||(f.bounds==redoButton&&!workflow().canRedo()))return;
        auto r=f.bounds;
        if(f.kind==FeedbackKind::Dial){
            const float inset=10.f;
            Pen soft(Color(dragging?120:52,182,137,255),dragging?5.f:3.f);
            g.DrawEllipse(&soft,float(r.x)+inset,float(r.y)+inset,float(r.w)-2*inset,float(r.h)-2*inset);
        }else{
            // Soft light inside the actual interactive surface, rather than
            // a focus rectangle or full-panel border.
            if(f.kind==FeedbackKind::WhiteKey){r.y+=r.h-39;r.h=37;}
            RectF area(float(r.x+3),float(r.y+3),float(r.w-6),float(r.h-6));
            LinearGradientBrush light(PointF(area.X,area.Y),PointF(area.X,area.GetBottom()),
                Color(47,178,228,255),Color(8,171,121,255));
            g.FillRectangle(&light,area);
            Pen glint(Color(85,211,241,255),1.f);
            g.DrawLine(&glint,area.X+2,area.Y+1,area.GetRight()-2,area.Y+1);
        }
    }
    void paintWorkflow(Gdiplus::Graphics& g){
        using namespace Gdiplus;
        const auto& w=workflow();
        Font font(L"Segoe UI",16,FontStyleRegular,UnitPixel);
        StringFormat fmt;fmt.SetAlignment(StringAlignmentCenter);fmt.SetLineAlignment(StringAlignmentCenter);
        const auto button=[&](antivals::ui::Rect r,const wchar_t* text,bool selected,bool enabled){
            SolidBrush bg(selected?Color(255,76,58,105):Color(255,36,33,44));
            SolidBrush fg(enabled?Color(255,235,227,245):Color(255,105,98,117));
            Pen edge(Color(255,65,59,77),1);
            g.FillRectangle(&bg,r.x,r.y+3,r.w,r.h-6);g.DrawRectangle(&edge,r.x,r.y+3,r.w,r.h-6);
            g.DrawString(text,-1,&font,RectF(float(r.x),float(r.y),float(r.w),float(r.h)),&fmt,&fg);
        };
        button(undoButton,L"\u21B6",false,w.canUndo());button(redoButton,L"\u21B7",false,w.canRedo());
        button(aButton,L"A",w.active()==0,true);button(copyButton,w.active()==0?L"\u2192":L"\u2190",false,true);button(bButton,L"B",w.active()==1,true);
        button(openPresetButton,L"Open",false,true);button(savePresetButton,L"Save",false,true);captionPaint(g);
        if(groupNotice_&&GetTickCount64()<groupNoticeUntil_){
            RectF box(630.f,124.f,427.f,26.f);SolidBrush bg(Color(245,31,27,42)),ink(Color(255,230,221,245));
            Pen edge(Color(255,91,77,113),1);g.FillRectangle(&bg,box);g.DrawRectangle(&edge,box);
            g.DrawString(groupNotice_,-1,&font,box,&fmt,&ink);
        }
        if(static_cast<unsigned>(numericId_)){
            const antivals::ui::Rect r=numericId_==ParameterId::Speed?speed:numericId_==ParameterId::Amount?amount:numericId_==ParameterId::Sustain?antivals::ui::Rect{879,122,179,38}:reference;
            RectF box(float(r.x),float(r.y+r.h/2-19),float(r.w),38);
            SolidBrush bg(Color(255,28,24,37)),ink(Color(255,244,237,255));
            Pen edge(numericError_?Color(255,234,113,113):Color(255,159,129,211),1.5f);
            g.FillRectangle(&bg,box);g.DrawRectangle(&edge,box);
            const std::wstring text(numeric_.begin(),numeric_.end());Font f(L"Segoe UI",20,FontStyleRegular,UnitPixel);
            g.DrawString(text.c_str(),-1,&f,box,&fmt,&ink);
        }else if(popupKind_<0&&tip_&&GetTickCount64()-tipSince_>=550&&!static_cast<unsigned>(drag_)){
            const float x=float(std::clamp(tipX_+9.,4.,double(width-330))),y=float(std::clamp(tipY_+19.,5.,double(height-32)));
            RectF box(x,y,326,27);SolidBrush bg(Color(248,31,27,42)),ink(Color(255,231,223,243));Pen edge(Color(255,91,77,113),1);
            g.FillRectangle(&bg,box);g.DrawRectangle(&edge,box);g.DrawString(tip_,-1,&font,box,&fmt,&ink);
        }
    }
    std::pair<double,double> logical(int x,int y)const{
        RECT rc{};GetClientRect(hwnd_,&rc);return {double(x)*width/std::max(1L,rc.right),double(y)*height/std::max(1L,rc.bottom)};
    }
    void dismiss(){popupKind_=-1;popupHover_=-1;popup_.clear();InvalidateRect(hwnd_,nullptr,FALSE);}
    void menu(int type,Rect anchor){
        if(popupKind_==type){dismiss();return;}
        popup_.clear();popupKind_=type;popupHover_=-1;
        const wchar_t* notes[]={L"C",L"C#",L"D",L"D#",L"E",L"F",L"F#",L"G",L"G#",L"A",L"A#",L"B"};
        if(type==0){popup_.push_back({L"Manual",0});if(controller->supportsMusic()){popup_.push_back({L"Listen",1});popup_.push_back({L"Follow Music",2});}if(controller->supportsMidi())popup_.push_back({L"MIDI Targets",3});if(controller->hasMusicSourcePicker())popup_.push_back({L"Select music channel...",4});}
        if(type==1){popup_.push_back({L"Chromatic",4095});for(int m=0;m<2;++m)for(int i=0;i<12;++i)popup_.push_back({std::wstring(notes[i])+(m?L" Minor":L" Major"),scaleMask(i,m!=0)});}
        if(type==2){for(int i:{400,415,430,432,440,442,444,460,480})popup_.push_back({std::to_wstring(i)+L" Hz",i});}
        if(type==3){
            popup_.push_back({L"Sustain: "+std::to_wstring(int(std::lround(currentConfig().get(ParameterId::Sustain))))+L"% — adjust",3});
            if(controller->supportsMidi())popup_.push_back({L"Exact MIDI note",1});
            if(state_.fresh&&state_.music.mask)popup_.push_back({L"Apply detected scale",2});
            if(controller->supportsLink()){if(controller->linked()){popup_.push_back({L"Copy linked group code",10});popup_.push_back({L"Leave linked group",12});}
            else {popup_.push_back({L"Create link & copy code",10});popup_.push_back({L"Join link from clipboard",11});}}
        }
        if(type==4){
            for(int i=0;i<int(vocalPresets.size());++i)popup_.push_back({vocalPresets[i].name,i});
            scanPresets();
            for(unsigned i=0;i<userPresets_.size();++i)popup_.push_back({L"User: "+userPresets_[i].stem().wstring(),100+int(i)});
            popup_.push_back({L"Browse user presets...",-1});
        }
        popupRows_=type==1?13:int(popup_.size());
        const int w=type==1?340:type==3?330:type==4?300:std::max(250,anchor.w);
        popupRect_={std::min(anchor.x,width-w-10),anchor.y+anchor.h+4,w,8+popupRowH*popupRows_};
        SetFocus(hwnd_);InvalidateRect(hwnd_,nullptr,FALSE);
    }
    int menuHit(double x,double y)const{
        if(popupKind_<0||!popupRect_.contains(x,y)||y<popupRect_.y+4)return -1;
        const int col=popupKind_==1&&x>=popupRect_.x+popupRect_.w/2?1:0;
        const int row=int(y-popupRect_.y-4)/popupRowH,index=row+col*popupRows_;
        return row<popupRows_&&index<int(popup_.size())?index:-1;
    }
    bool selected(int i)const{
        const int value=popup_[i].value;
        switch(popupKind_){
        case 0:return value==int(state_.config.get(ParameterId::Source));
        case 1:return value==int(state_.config.get(ParameterId::ManualMask));
        case 2:return value==int(std::lround(state_.config.get(ParameterId::Reference)));
        case 3:return value==1&&state_.config.get(ParameterId::ExactMidi)!=0;
        case 4:return value>=0&&value<int(vocalPresets.size())&&std::wstring(presetName(state_.config))==popup_[i].title;
        default:return false;}
    }
    void choose(int index){
        if(index<0){dismiss();return;}
        const int kind=popupKind_,value=popup_[index].value;dismiss();
        if(kind==0){if(value==4)controller->chooseMusicSource();else edit(ParameterId::Source,normalize(ParameterId::Source,value),true);}
        if(kind==1)edit(ParameterId::ManualMask,normalize(ParameterId::ManualMask,value),true);
        if(kind==2)edit(ParameterId::Reference,normalize(ParameterId::Reference,value),true);
        if(kind==3&&value==1)edit(ParameterId::ExactMidi,state_.config.get(ParameterId::ExactMidi)?0.:1.,true);
        if(kind==3&&value==2&&state_.fresh&&state_.music.mask)edit(ParameterId::ManualMask,normalize(ParameterId::ManualMask,state_.music.mask),true);
        if(kind==3&&value==3){beginNumeric(ParameterId::Sustain);return;}
        if(kind==3&&value>=10){groupAction(value);return;}
        if(kind==4&&value==-1){presetFile(false);return;}
        if(kind==4&&value>=100){
            bool ok=false;try{const auto i=static_cast<unsigned>(value-100);if(i<userPresets_.size())ok=loadPreset(userPresets_[i]);}catch(...){}
            if(!ok)MessageBoxW(hwnd_,L"Invalid or unreadable preset. No settings changed.",L"AntiVals",MB_OK|MB_ICONWARNING);
            return;
        }
        if(kind==4&&value>=0&&value<int(vocalPresets.size())){const auto& p=vocalPresets[value];auto c=currentConfig();c.set(ParameterId::Speed,p.speed);c.set(ParameterId::HardLead,0);c.set(ParameterId::Amount,p.amount);c.set(ParameterId::Sustain,p.sustain);c.set(ParameterId::Stabilizer,p.stabilizer);transaction(c);}
    }
    void paintPopup(Gdiplus::Graphics& g){
        if(popupKind_<0)return;
        using namespace Gdiplus;
        const auto r=popupRect_;SolidBrush shadow(Color(115,0,0,0)),bg(Color(255,35,31,44)),active(Color(255,82,65,111)),hover(Color(255,57,49,74)),ink(Color(255,232,226,241)),muted(Color(255,178,164,205));Pen edge(Color(255,102,87,126),1);
        g.FillRectangle(&shadow,r.x+4,r.y+5,r.w,r.h);g.FillRectangle(&bg,r.x,r.y,r.w,r.h);g.DrawRectangle(&edge,r.x,r.y,r.w,r.h);
        Font font(L"Segoe UI",17,FontStyleRegular,UnitPixel);StringFormat fmt;fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetFormatFlags(StringFormatFlagsNoWrap);fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        const int w=popupKind_==1?r.w/2:r.w;
        for(int i=0;i<int(popup_.size());++i){
            const int x=r.x+(i/popupRows_)*w,y=r.y+4+(i%popupRows_)*popupRowH;
            const bool sel=selected(i);if(sel||i==popupHover_)g.FillRectangle(sel?&active:&hover,x+4,y,w-8,popupRowH);
            g.DrawString(popup_[i].title.c_str(),-1,&font,RectF(float(x+12),float(y),float(w-30),float(popupRowH)),&fmt,&ink);
            if(sel)g.DrawString(L"\u2713",-1,&font,RectF(float(x+w-23),float(y),18,float(popupRowH)),&fmt,&muted);
        }
    }
    void click(int x,int y){
        SetFocus(hwnd_);endNumeric(false);tip_=nullptr;auto [px,py]=logical(x,y);if(popupKind_>=0){const auto hit=menuHit(px,py);if(hit>=0){choose(hit);return;}dismiss();}auto id=dialAt(px,py);
        if(undoButton.contains(px,py)){historyAction(false);return;}if(redoButton.contains(px,py)){historyAction(true);return;}
        if(aButton.contains(px,py)||bButton.contains(px,py)){chooseSlot(bButton.contains(px,py)?1:0);return;}
        if(copyButton.contains(px,py)){workflow().copyToOther(currentConfig());controller->setDirty(true);return;}
        if(openPresetButton.contains(px,py)||savePresetButton.contains(px,py)){presetFile(savePresetButton.contains(px,py));return;}
        if(static_cast<unsigned>(id)){dragBefore_=currentConfig();drag_=id;controller->linkDrag(true);dragStart_=normalize(id,state_.config.get(id));dragY_=int(py);controller->beginEdit(static_cast<std::uint32_t>(id));SetCapture(hwnd_);InvalidateRect(hwnd_,nullptr,FALSE);return;}
        if(source.contains(px,py)){menu(0,source);return;}
        if(preset.contains(px,py)){menu(4,preset);return;}
        if(scale.contains(px,py)||key.contains(px,py)){menu(1,scale.contains(px,py)?scale:key);return;}
        if(reference.contains(px,py)){menu(2,reference);return;}
        if(advanced.contains(px,py)){menu(3,advanced);return;}
        if(!state_.hostCaption&&bypass.contains(px,py)){edit(ParameterId::Bypass,state_.config.get(ParameterId::Bypass)?0.:1.,true);return;}
        if(stabilizer.contains(px,py)){edit(ParameterId::Stabilizer,normalize(ParameterId::Stabilizer,std::clamp(int((px-24)/70),0,3)),true);return;}
        if(resetMask.contains(px,py)){edit(ParameterId::ManualMask,1,true);return;}
        const int note=hitKey(px,py);if(note>=0){const int mask=int(state_.config.get(ParameterId::ManualMask))^(1<<note);edit(ParameterId::ManualMask,normalize(ParameterId::ManualMask,mask),true);}
    }
    void render(HDC dc){
        if(!dc||!hwnd_)return;RECT r{};GetClientRect(hwnd_,&r);
        if(r.right<=0||r.bottom<=0)return;
        try{
            if(!buffer_||buffer_->GetWidth()!=static_cast<UINT>(r.right)||buffer_->GetHeight()!=static_cast<UINT>(r.bottom))
                buffer_=std::make_unique<Gdiplus::Bitmap>(r.right,r.bottom,PixelFormat32bppPARGB);
            {Gdiplus::Graphics off(buffer_.get());off.ScaleTransform(float(r.right)/width,float(r.bottom)/height);surface_.paint(off,state_);paintWorkflow(off);paintInteractionFeedback(off);paintPopup(off);}
            Gdiplus::Graphics on(dc);on.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);on.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);on.DrawImage(buffer_.get(),Gdiplus::Rect(0,0,r.right,r.bottom),0,0,r.right,r.bottom,Gdiplus::UnitPixel);
        }catch(...){FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));}
    }
    static LRESULT CALLBACK windowProc(HWND window,UINT msg,WPARAM w,LPARAM l){
        auto* self=reinterpret_cast<NativeEditor*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(msg==WM_NCCREATE){self=static_cast<NativeEditor*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));self->hwnd_=window;}
        if(!self)return DefWindowProcW(window,msg,w,l);
        switch(msg){
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);self->render(dc);EndPaint(window,&ps);return 0;}
        case WM_PRINTCLIENT:self->render(reinterpret_cast<HDC>(w));return 0;
        case WM_TIMER:self->onFrameTimer();return 0;
        case WM_LBUTTONDOWN:{
            auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));const auto cap=self->captionHit(x,y);
            if(cap>=0){self->captionPressed_=self->hoverControl_=cap;SetCapture(window);InvalidateRect(window,nullptr,FALSE);return 0;}
            if(self->state_.hostCaption&&x<250&&y<60&&self->popupKind_<0){self->controller->requestHostDrag();return 0;}
            self->click(GET_X_LPARAM(l),GET_Y_LPARAM(l));return 0;}
        case WM_RBUTTONDOWN:{auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));const int note=hitKey(x,y);if(note>=0){self->controller->audition(unsigned(60+note));return 0;}break;}
        case WM_LBUTTONDBLCLK:{auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));const auto id=dialAt(x,y);if(static_cast<unsigned>(id)){self->beginNumeric(id);return 0;}if(reference.contains(x,y)){self->beginNumeric(ParameterId::Reference);return 0;}break;}
        case WM_CHAR:if(static_cast<unsigned>(self->numericId_)){self->numericChar(wchar_t(w));return 0;}break;
        case WM_KEYDOWN:if(w==VK_ESCAPE&&self->popupKind_>=0){self->dismiss();return 0;}if(static_cast<unsigned>(self->numericId_)){if(w==VK_ESCAPE)self->endNumeric(false);return 0;}if(GetKeyState(VK_CONTROL)&0x8000){if(w=='Z'||w=='Y'){self->historyAction(w=='Y');return 0;}}break;
        case WM_KILLFOCUS:if(self->popupKind_>=0)self->dismiss();self->endNumeric(false);self->tip_=nullptr;break;
        case WM_MOUSELEAVE:self->tip_=nullptr;self->hoverControl_=-1;self->feedback_={};InvalidateRect(window,nullptr,FALSE);return 0;
        case WM_MOUSEMOVE:{auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));const auto cap=self->captionHit(x,y);const auto feedback=feedbackAt(x,y,self->state_.hostCaption);if(feedback!=self->feedback_){self->feedback_=feedback;InvalidateRect(window,nullptr,FALSE);}{static const HCURSOR arrow=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)),hand=LoadCursorW(nullptr,MAKEINTRESOURCEW(32649)),vertical=LoadCursorW(nullptr,MAKEINTRESOURCEW(32645));SetCursor(static_cast<unsigned>(self->drag_)||feedback.kind==FeedbackKind::Dial?vertical:cap>=0||feedback.kind!=FeedbackKind::None?hand:arrow);}if(cap!=self->hoverControl_){self->hoverControl_=cap;InvalidateRect(window,nullptr,FALSE);}const auto tip=self->tooltip(x,y);if(tip!=self->tip_){self->tip_=tip;self->tipSince_=GetTickCount64();self->tipX_=x;self->tipY_=y;}TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT),TME_LEAVE,window,0};TrackMouseEvent(&track);}if(self->popupKind_>=0){auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));const int i=self->menuHit(x,y);if(i!=self->popupHover_){self->popupHover_=i;InvalidateRect(window,nullptr,FALSE);}return 0;}if(static_cast<unsigned>(self->drag_)){auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));(void)x;self->edit(self->drag_,self->dragStart_+(self->dragY_-y)/((w&MK_SHIFT)?1000.:200.),false);}return 0;
        case WM_MOUSEWHEEL:{POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(window,&p);auto [x,y]=self->logical(p.x,p.y);const auto id=dialAt(x,y);if(static_cast<unsigned>(id)){const double delta=double(GET_WHEEL_DELTA_WPARAM(w))/WHEEL_DELTA;self->edit(id,normalize(id,self->state_.config.get(id)+delta),true);return 0;}if(reference.contains(x,y)){self->edit(ParameterId::Reference,normalize(ParameterId::Reference,self->state_.config.get(ParameterId::Reference)+(GET_WHEEL_DELTA_WPARAM(w)>0?1:-1)),true);return 0;}break;}
        case WM_LBUTTONUP:{
            const auto cap=self->captionPressed_;self->captionPressed_=-1;
            if(cap>=0){auto [x,y]=self->logical(GET_X_LPARAM(l),GET_Y_LPARAM(l));const bool activate=self->captionHit(x,y)==cap;
                if(GetCapture()==window)ReleaseCapture();InvalidateRect(window,nullptr,FALSE);
                if(activate&&cap==1)self->controller->requestHostClose();
                else if(activate&&cap==0&&(self->state_.captionPower==0||self->state_.captionPower==1))
                    {self->controller->setHostCaptionBypass(self->state_.captionPower==0);self->refresh(true);}
                return 0;}
            self->finishDrag();if(GetCapture()==window)ReleaseCapture();return 0;}
        case WM_CAPTURECHANGED:self->captionPressed_=-1;self->finishDrag();InvalidateRect(window,nullptr,FALSE);return 0;
        case WM_NCDESTROY:self->finishDrag();SetWindowLongPtrW(window,GWLP_USERDATA,0);self->hwnd_=nullptr;break;
        default:break;
        }return DefWindowProcW(window,msg,w,l);
    }
};
}
std::unique_ptr<NativeWindow> makeNativeWindow(NativeEditorBackend& controller){return std::make_unique<NativeEditor>(controller);}
}
