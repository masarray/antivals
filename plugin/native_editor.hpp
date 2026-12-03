#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"
#include <cstdint>
#include <string>
#include "../model/workflow.hpp"
namespace antivals::host {
struct NativeTelemetry {std::uint64_t live{},orb{},music{};};
bool nativeLinked(Steinberg::Vst::EditController* controller);
std::wstring nativeLinkCode(Steinberg::Vst::EditController* controller,bool create);
bool nativeJoinLink(Steinberg::Vst::EditController* controller,const std::wstring& code);
void nativeLeaveLink(Steinberg::Vst::EditController* controller);
void nativePublishLink(Steinberg::Vst::EditController* controller,const Config& before);
void nativeLinkDrag(Steinberg::Vst::EditController* controller,bool active);
bool nativeAudition(Steinberg::Vst::EditController* controller,unsigned note);
ui::Workflow& nativeWorkflow(Steinberg::Vst::EditController* controller);
NativeTelemetry requestNativeTelemetry(Steinberg::Vst::EditController* controller);
Steinberg::IPlugView* createNativeEditor(Steinberg::Vst::EditController* controller);
}
