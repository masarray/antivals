#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"
namespace antivals::host {
Steinberg::IPlugView* createNativeEditor(Steinberg::Vst::EditController* controller);
}
