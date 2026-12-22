#pragma once
// Host-independent message-thread binding for the canonical native editor.
// No Steinberg or JUCE dependency. Backend must outlive Window.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <memory>
#include <cstdint>
#include <string>
#include "../model/workflow.hpp"
namespace antivals::ui {
struct NativeTelemetry {std::uint64_t live{},orb{},music{};};
struct NativeEditorBackend {
    virtual ~NativeEditorBackend()=default;
    virtual double getParamNormalized(std::uint32_t)=0;
    virtual void beginEdit(std::uint32_t)=0;
    virtual void setParamNormalized(std::uint32_t,double)=0;
    virtual void performEdit(std::uint32_t,double)=0;
    virtual void endEdit(std::uint32_t)=0;
    virtual bool beginGroup()=0;
    virtual void finishGroup()=0;
    virtual void setDirty(bool)=0;
    virtual Workflow& workflow()=0;
    virtual NativeTelemetry telemetry()=0;
    virtual bool audition(unsigned)=0;
    virtual bool supportsLink()const noexcept{return true;}
    virtual bool supportsMidi()const noexcept{return true;}
    virtual bool supportsMusic()const noexcept{return true;}
    virtual bool hasMusicSourcePicker()const noexcept{return false;}
    virtual void chooseMusicSource(){}
    // Optional native mixer caption. Standalone/VST retain their own host chrome.
    virtual bool hasHostCaption()const noexcept{return false;}
    virtual int hostCaptionPower(){return -1;}
    virtual bool setHostCaptionBypass(bool){return false;}
    virtual void requestHostClose(){}
    virtual void requestHostDrag(){}
    virtual const std::uint32_t* hostCaptionPixels(bool,int,bool,bool){return nullptr;}
    virtual bool linked()=0;
    virtual std::wstring linkCode(bool)=0;
    virtual bool joinLink(const std::wstring&)=0;
    virtual void leaveLink()=0;
    virtual void publishLink(const Config&)=0;
    virtual void linkDrag(bool)=0;
};
struct NativeWindow {
    virtual ~NativeWindow()=default;
    virtual bool attach(HWND)=0;
    virtual void detach()=0;
    virtual void resize(int,int)=0;
    virtual HWND handle()const noexcept=0;
};
std::unique_ptr<NativeWindow> makeNativeWindow(NativeEditorBackend&);
}
