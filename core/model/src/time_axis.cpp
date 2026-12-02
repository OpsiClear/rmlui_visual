#include <rmlui_visual/time_axis.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace rmlui_visual {

namespace {

struct TickStep {
    std::int64_t count = 1;  // frames, or seconds when seconds is set
    bool seconds = false;
    std::int64_t major = 5;  // every major-th index is major
};

struct ClockStep {
    std::int64_t count = 1, major = 5;
};

// Seconds and minutes, with majors on 5, 10, 30, 60, 60 and 60.
constexpr ClockStep clock_steps[] = {{1, 5}, {2, 5}, {5, 6}, {10, 6}, {15, 4}, {30, 2}};

constexpr std::int64_t step_limit = std::int64_t(1) << 50;
constexpr double index_limit = double(step_limit);

std::int64_t leading_digit(std::int64_t value) {
    while (value >= 10) value /= 10;
    return value;
}

// The next of 1, 2, 5, 10, 20, 50 and on.
std::int64_t next_decade(std::int64_t value) {
    return leading_digit(value) == 2 ? value / 2 * 5 : value * 2;
}

std::int64_t decade_major(std::int64_t value) {
    return leading_digit(value) == 5 ? 2 : 5;
}

std::vector<TimeTick> ticks_at(double start, double end, const TickStep& step, double unit) {
    const double size = double(step.count) * unit;
    if (std::abs(start) / size > index_limit || std::abs(end) / size > index_limit) return {};
    // Whole frames or whole seconds times the rate while the product stays exact, so no rate drifts; beyond that the
    // index times the step.
    const bool whole = std::abs(start) / unit <= index_limit && std::abs(end) / unit <= index_limit;
    const auto frame = [&](std::int64_t index) {
        return whole ? double(index * step.count) * unit : double(index) * size;
    };
    auto first = std::int64_t(std::ceil(start / size));
    auto last = std::int64_t(std::floor(end / size));
    // The quotient may round across a multiple; the frames themselves decide.
    while (frame(first) < start) ++first;
    while (frame(first - 1) >= start) --first;
    while (frame(last) > end) --last;
    while (frame(last + 1) <= end) ++last;
    if (last < first) return {};
    const auto count = std::min<std::int64_t>(last - first + 1, std::int64_t(time_axis_max_ticks));
    std::vector<TimeTick> ticks;
    ticks.reserve(std::size_t(count));
    for (auto index = first; index < first + count; ++index)
        ticks.push_back({frame(index), index % step.major == 0, index});
    return ticks;
}

}

float TimeAxis::x(double frame) const {
    const double difference = frame - first_frame;
    const double offset = std::isfinite(difference) ? difference / frames_per_dp
        : frame / frames_per_dp - first_frame / frames_per_dp;
    return float(double(left) + offset);
}

double TimeAxis::frame_at(float x) const {
    return std::fma(double(x) - double(left), frames_per_dp, first_frame);
}

void TimeAxis::zoom_at(float x, double factor) {
    if (!(factor > 0) || !std::isfinite(factor)) return;
    const double scale = frames_per_dp / factor;
    if (!(scale > 0) || !std::isfinite(scale)) return;
    if (scale == frames_per_dp) return;
    const double first = frame_at(x) - (double(x) - double(left)) * scale;
    if (!std::isfinite(first)) return;
    frames_per_dp = scale;
    first_frame = first;
}

void TimeAxis::scroll(float dp) {
    const double first = std::fma(double(dp), frames_per_dp, first_frame);
    if (std::isfinite(first)) first_frame = first;
}

std::vector<TimeTick> TimeAxis::ticks(float min_spacing_dp, double frames_per_second) const {
    if (!std::isfinite(first_frame) || !std::isfinite(frames_per_dp) || !(frames_per_dp > 0)) return {};
    if (!std::isfinite(left) || !std::isfinite(width) || !(width >= 0)) return {};
    const double start = first_frame, end = std::fma(double(width), frames_per_dp, first_frame);
    if (!std::isfinite(end)) return {};
    const double spacing = std::max(min_spacing_dp > 0 ? double(min_spacing_dp) : 0.0,
            double(width) / double(time_axis_max_ticks - 1));
    const bool timed = frames_per_second > 0 && std::isfinite(frames_per_second);
    std::optional<TickStep> chosen;
    const auto consider = [&](const TickStep& step) {
        const double unit = step.seconds ? frames_per_second : 1;
        if (!chosen && double(step.count) * unit / frames_per_dp >= spacing) chosen = step;
    };
    // Frame steps continue while they are at most half a second, so a high rate does not jump from 10 frames to 1 s.
    const auto frame_step = [&](std::int64_t frames) {
        return frames <= 10 || (timed && double(frames) <= frames_per_second / 2);
    };
    for (std::int64_t frames = 1; frames <= step_limit && frame_step(frames); frames = next_decade(frames))
        consider({frames, false, decade_major(frames)});
    if (timed) {
        for (const auto& step : clock_steps) consider({step.count, true, step.major});
        for (const auto& step : clock_steps) consider({step.count * 60, true, step.major});
        for (std::int64_t hours = 1; hours <= step_limit / 3600; hours = next_decade(hours))
            consider({hours * 3600, true, decade_major(hours)});
    }
    for (std::int64_t frames = 20; frames <= step_limit; frames = next_decade(frames))
        consider({frames, false, decade_major(frames)});
    if (!chosen) return {};
    return ticks_at(start, end, *chosen, chosen->seconds ? frames_per_second : 1);
}

}
