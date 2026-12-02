#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace antivals {
struct PitchEstimate {
    double hz{};
    double periodicity{};
    bool voiced{};
};
struct Candidates { PitchEstimate yin, nsdf; };

// Experimental frame baseline, not a streaming detector. One owner per instance.
// Fixed work/storage; input is already anti-aliased at the analysis sample rate.
class PitchLab {
public:
    bool prepare(double rate, double low = 70, double high = 1000) noexcept {
        ready_ = false;
        if (!std::isfinite(rate) || !std::isfinite(low) || !std::isfinite(high) ||
            rate < 8000 || rate > 24000 || low < 70 || high > 1000 || low >= high)
            return false;
        rate_ = rate; low_ = low; high_ = high;
        first_ = static_cast<int>(std::floor(rate / high));
        last_ = static_cast<int>(std::ceil(rate / low)) + 1;
        window_ = 2 * last_;
        ready_ = last_ < static_cast<int>(capacity);
        return ready_;
    }
    [[nodiscard]] std::size_t requiredSamples() const noexcept {
        return ready_ ? static_cast<std::size_t>(window_ + last_) : 0;
    }
    [[nodiscard]] Candidates analyze(std::span<const float> input) noexcept {
        if (!ready_ || input.size() != requiredSamples()) return {};
        double peak = 0;
        for (float sample : input) {
            if (!std::isfinite(sample)) return {};
            peak = std::max(peak, std::abs(static_cast<double>(sample)));
        }
        if (peak < 1e-12) return {};
        double mean = 0;
        for (std::size_t i = 0; i < input.size(); ++i) {
            normalized_[i] = input[i] / peak;
            mean += normalized_[i];
        }
        mean /= static_cast<double>(input.size());
        double energy = 0;
        for (std::size_t i = 0; i < input.size(); ++i) {
            normalized_[i] -= mean;
            energy += normalized_[i] * normalized_[i];
        }
        if (energy < 1e-12) return {};
        double running = 0;
        yin_[0] = 1; nsdf_[0] = 1; difference_[0] = 0;
        for (int lag = 1; lag <= last_; ++lag) {
            double diff = 0, norm = 0, cross = 0;
            for (int j = 0; j < window_; ++j) {
                const double a = normalized_[j], b = normalized_[j + lag];
                const double d = a - b;
                diff += d*d; norm += a*a + b*b; cross += a*b;
            }
            difference_[lag] = diff;
            running += diff;
            yin_[lag] = running > 0 ? diff * lag / running : 1;
            nsdf_[lag] = norm > 0 ? 2 * cross / norm : 0;
        }
        int yi = 0, ni = 0;
        double best = 0;
        for (int i = first_; i < last_; ++i) {
            if (!yi && yin_[i] <= 0.15 && yin_[i] <= yin_[i-1] && yin_[i] < yin_[i+1]) yi = i;
            if (nsdf_[i] >= nsdf_[i-1] && nsdf_[i] > nsdf_[i+1]) best = std::max(best, nsdf_[i]);
        }
        for (int i = first_; i < last_; ++i) {
            if (nsdf_[i] >= std::max(0.8, 0.9*best) && nsdf_[i] >= nsdf_[i-1] && nsdf_[i] > nsdf_[i+1]) {
                ni = i; break;
            }
        }
        return {estimate(difference_, yi, true), estimate(nsdf_, ni, false)};
    }
private:
    static constexpr std::size_t capacity = 346;
    PitchEstimate estimate(const std::array<double, capacity>& curve, int i, bool minimum) const noexcept {
        if (!i) return {};
        const double a = curve[i-1], b = curve[i], c = curve[i+1], den = a - 2*b + c;
        const double offset = std::abs(den) > 1e-15 ? std::clamp(0.5*(a-c)/den, -0.5, 0.5) : 0;
        const double hz = rate_ / (i + offset);
        if (hz < low_ || hz > high_) return {};
        return {hz, std::clamp(minimum ? 1-yin_[i] : b, 0.0, 1.0), true};
    }
    std::array<double, capacity*3> normalized_{};
    std::array<double, capacity> yin_{}, nsdf_{}, difference_{};
    double rate_{}, low_{}, high_{};
    int first_{}, last_{}, window_{};
    bool ready_{};
};

// Strict SPSC: one producer, one consumer. Full means reject, never overwrite.
// Only trivial payloads; destruction/reset requires both endpoints quiescent.
template<class T, std::size_t N> class Spsc {
    static_assert(N >= 2 && (N & (N-1)) == 0 && N <= 0x40000000u);
    static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_copy_assignable_v<T>);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
public:
    bool push(const T& value) noexcept {
        const auto w = write_.load(std::memory_order_relaxed);
        if (w - read_.load(std::memory_order_acquire) == N) return false;
        slots_[w & (N-1)] = value;
        write_.store(w+1, std::memory_order_release);
        return true;
    }
    bool pop(T& value) noexcept {
        const auto r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false;
        value = slots_[r & (N-1)];
        read_.store(r+1, std::memory_order_release);
        return true;
    }
private:
    alignas(64) std::atomic<std::uint32_t> write_{0};
    alignas(64) std::atomic<std::uint32_t> read_{0};
    alignas(64) std::array<T,N> slots_{};
};
} // namespace antivals
