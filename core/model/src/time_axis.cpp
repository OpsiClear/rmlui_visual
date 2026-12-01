#include <rmlui_visual/time_axis.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rmlui_visual {

namespace {

struct TickStep {
    std::int64_t count = 1;
    bool seconds = false;
};

constexpr TickStep tick_steps[] = {
    {1}, {2}, {5}, {10},
    {1, true}, {2, true}, {5, true}, {10, true}, {15, true}, {30, true},
    {60, true}, {120, true}, {300, true}, {600, true}, {900, true}, {1800, true}, {3600, true},
};

// Indices times counts stay below 2^53, so each converts to a double exactly and consecutive ticks stay distinct.
constexpr double tick_unit_limit = 1125899906842624.0;  // 2^50

std::vector<TimeTick> ticks_at(double start, double end, std::int64_t count, double unit) {
    if (std::abs(start) / unit > tick_unit_limit || std::abs(end) / unit > tick_unit_limit) return {};
    const auto frame = [&](std::int64_t index) { return double(index * count) * unit; };
    const double step = double(count) * unit;
    auto first = std::int64_t(std::ceil(start / step));
    auto last = std::int64_t(std::floor(end / step));
    // The quotient may round across a multiple; the frames themselves decide.
    while (frame(first) < start) ++first;
    while (frame(first - 1) >= start) --first;
    while (frame(last) > end) --last;
    while (frame(last + 1) <= end) ++last;
    if (last < first) return {};
    const auto size = std::min<std::int64_t>(last - first + 1, std::int64_t(time_axis_max_ticks));
    std::vector<TimeTick> ticks;
    ticks.reserve(std::size_t(size));
    for (auto index = first; index < first + size; ++index) ticks.push_back({frame(index), index % 5 == 0});
    return ticks;
}

}

float TimeAxis::x(double frame) const {
    return float(double(left) + (frame - first_frame) / frames_per_dp);
}

double TimeAxis::frame_at(float x) const {
    return first_frame + (double(x) - double(left)) * frames_per_dp;
}

void TimeAxis::zoom_at(float x, double factor) {
    if (!(factor > 0) || !std::isfinite(factor)) return;
    const double scale = frames_per_dp / factor;
    if (!(scale > 0) || !std::isfinite(scale)) return;
    const double first = frame_at(x) - (double(x) - double(left)) * scale;
    if (!std::isfinite(first)) return;
    frames_per_dp = scale;
    first_frame = first;
}

void TimeAxis::scroll(float dp) {
    const double first = first_frame + double(dp) * frames_per_dp;
    if (std::isfinite(first)) first_frame = first;
}

std::vector<TimeTick> TimeAxis::ticks(float min_spacing_dp, double frames_per_second) const {
    if (!std::isfinite(first_frame) || !std::isfinite(frames_per_dp) || !(frames_per_dp > 0)) return {};
    if (!std::isfinite(left) || !std::isfinite(width) || !(width >= 0)) return {};
    const double start = first_frame, end = first_frame + double(width) * frames_per_dp;
    if (!std::isfinite(end)) return {};
    const double spacing = std::max(min_spacing_dp > 0 ? double(min_spacing_dp) : 0.0,
            double(width) / double(time_axis_max_ticks - 1));
    const bool timed = frames_per_second > 0 && std::isfinite(frames_per_second);
    for (const auto& step : tick_steps) {
        if (step.seconds && !timed) break;
        const double unit = step.seconds ? frames_per_second : 1;
        if (double(step.count) * unit / frames_per_dp >= spacing) return ticks_at(start, end, step.count, unit);
    }
    return {};
}

}
