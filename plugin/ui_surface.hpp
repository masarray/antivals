#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <memory>
#include <string>
#include "../model/editor_vm.hpp"
#include "ribbon_point_cache.hpp"
namespace antivals::ui {
class Surface {
public:
    Surface()=default;~Surface();
    Surface(const Surface&)=delete;Surface& operator=(const Surface&)=delete;
    bool open()noexcept;
    void paint(Gdiplus::Graphics&,const EditorState&)const;
private:
    ULONG_PTR token_{};IStream* stream_{};
    std::unique_ptr<Gdiplus::Bitmap> atlas_;
    mutable std::unique_ptr<Gdiplus::Bitmap> staticLayer_;
    mutable KeyPanelTracker keyPanelTracker_{};mutable KeyPanel cachedKeyPanel_{};mutable Config cachedConfig_{};mutable int cachedDetected_{-1};mutable bool staticValid_{},cachedHostCaption_{};mutable int cachedCaptionPower_{-1};
    void paintStatic(Gdiplus::Graphics&,const EditorState&,KeyPanel)const;
    mutable RibbonPointCache<Gdiplus::PointF> ribbonPoints_;
    mutable std::array<std::unique_ptr<Gdiplus::Bitmap>,2> historyStrips_{};
    mutable EnergyHistory cachedHistory_{};
    mutable bool historyValid_{};
    void paintHistory(Gdiplus::Graphics&,const EnergyHistory&)const;
};
}
