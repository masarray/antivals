#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
namespace antivals {
struct PitchEstimate { double hz{}; double periodicity{}; bool voiced{}; };
struct Candidates { PitchEstimate yin, nsdf; };
// Preserve distinct measured lag extrema, not synthetic octave guesses.
struct PitchHypotheses {
    std::array<PitchEstimate,6> values{};
    std::size_t count{};
    void add(PitchEstimate p) noexcept {
        if(!p.voiced||count>=values.size())return;
        if(count&&std::abs(1200*std::log2(p.hz/values[count-1].hz))<35)return;
        values[count++]=p;
    }
};
// Legacy conservative agreement is also the reference comparator.
inline PitchEstimate agreedPitch(const Candidates& c) noexcept {
    const auto valid=[](const PitchEstimate& e){return e.voiced&&std::isfinite(e.hz)&&e.hz>=69.7&&e.hz<=1003&&std::isfinite(e.periodicity)&&e.periodicity>=.8&&e.periodicity<=1;};
    if(!valid(c.yin)||!valid(c.nsdf))return {};
    if(std::abs(1200*std::log2(c.yin.hz/c.nsdf.hz))>35)return {};
    return {std::sqrt(c.yin.hz*c.nsdf.hz),std::min(c.yin.periodicity,c.nsdf.periodicity),true};
}
}
