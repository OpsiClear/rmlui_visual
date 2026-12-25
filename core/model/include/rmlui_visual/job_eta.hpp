#pragma once

#include <rmlui_visual/wait_tier.hpp>

#include <cmath>
#include <optional>
#include <string>

namespace rmlui_visual {

inline constexpr int eta_min_samples = 3;   // chosen: two intervals, so one burst cannot set the rate
inline constexpr double eta_min_window_ms = wait_short_ms;
// chosen: about 116 days; a longer estimate gives the reader nothing to act on, and the hour count stays small
inline constexpr double eta_max_seconds = 1e7;

// Estimates the time left from the average rate since the first sample. Progress that goes
// backwards restarts the estimate; a stalled or finished job has none.
class JobEtaEstimator {
public:
    void observe(double fraction, double now_ms) {
        if (!std::isfinite(fraction) || !std::isfinite(now_ms)) return;
        if (count_ == 0 || fraction < last_fraction_) {
            first_fraction_ = last_fraction_ = fraction;
            first_ms_ = last_ms_ = now_ms;
            count_ = 1;
        } else if (fraction > last_fraction_) {
            last_fraction_ = fraction;
            last_ms_ = now_ms;
            ++count_;
        }
    }

    std::optional<double> seconds_remaining(double now_ms) const {
        if (count_ < eta_min_samples || last_ms_ - first_ms_ < eta_min_window_ms || last_fraction_ >= 1) return std::nullopt;
        const double rate = (last_fraction_ - first_fraction_) / (last_ms_ - first_ms_);
        const double remaining_ms = (1 - last_fraction_) / rate - (now_ms - last_ms_);
        if (!(remaining_ms > 0)) return std::nullopt;
        return remaining_ms / 1000;
    }

private:
    int count_ = 0;
    double first_fraction_ = 0, last_fraction_ = 0;
    double first_ms_ = 0, last_ms_ = 0;
};

// Empty for no estimate. The cap also keeps every count below in range of an int.
inline std::string eta_label(double seconds) {
    if (!(seconds >= 0 && seconds <= eta_max_seconds)) return {};
    if (seconds < 5) return "A few seconds left";
    if (const double r = std::ceil(seconds / 5) * 5; r < 60) return "About " + std::to_string(static_cast<int>(r)) + " s left";
    if (const double m = std::ceil(seconds / 60); m < 60) return "About " + std::to_string(static_cast<int>(m)) + " min left";
    return "About " + std::to_string(static_cast<int>(std::ceil(seconds / 3600))) + " h left";
}

}   // namespace rmlui_visual
