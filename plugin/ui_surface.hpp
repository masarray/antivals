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
    // Fixed-size, message-thread-only ink cache: no repeated allocation of
    // identical gradient brushes/pens on continuous visualizer repaint.
    static constexpr unsigned inkBuckets=64;
    struct RibbonInk {
        std::unique_ptr<Gdiplus::LinearGradientBrush> brush;
        std::unique_ptr<Gdiplus::Pen> pen;
    };
    mutable std::array<RibbonInk,inkBuckets*3> ribbonInk_{};
    Gdiplus::Pen* ribbonPen(float alpha,unsigned age)const;
    void paintRibbon(Gdiplus::Graphics&,const RibbonMotion&,unsigned age)const;
    void paintFarRibbons(Gdiplus::Graphics&,const RibbonMotion&,float sx,float sy,bool cacheable)const;
    mutable std::unique_ptr<Gdiplus::Bitmap> farRibbonLayer_;
    mutable unsigned farHead_{};
    mutable float farPhase_{},farScaleX_{},farScaleY_{};
    mutable bool farValid_{},farActive_{};
    mutable std::array<std::unique_ptr<Gdiplus::Bitmap>,2> historyStrips_{};
    mutable EnergyHistory cachedHistory_{};
    mutable bool historyValid_{};
    void paintHistory(Gdiplus::Graphics&,const EnergyHistory&)const;
};
}
