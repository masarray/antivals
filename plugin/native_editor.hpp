#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"
#include <cstdint>
namespace antivals::host {
struct NativeTelemetry {std::uint64_t live{},orb{};};
NativeTelemetry requestNativeTelemetry(Steinberg::Vst::EditController* controller);
Steinberg::IPlugView* createNativeEditor(Steinberg::Vst::EditController* controller);
}
