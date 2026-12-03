#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"
#include <cstdint>
#include "../model/workflow.hpp"
namespace antivals::host {
struct NativeTelemetry {std::uint64_t live{},orb{},music{};};
bool nativeAudition(Steinberg::Vst::EditController* controller,unsigned note);
ui::Workflow& nativeWorkflow(Steinberg::Vst::EditController* controller);
NativeTelemetry requestNativeTelemetry(Steinberg::Vst::EditController* controller);
Steinberg::IPlugView* createNativeEditor(Steinberg::Vst::EditController* controller);
}
