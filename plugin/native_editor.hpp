#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"
#include <cstdint>
namespace antivals::host {
std::uint64_t requestNativeTelemetry(Steinberg::Vst::EditController* controller);
Steinberg::IPlugView* createNativeEditor(Steinberg::Vst::EditController* controller);
}
