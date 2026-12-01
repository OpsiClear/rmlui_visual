#pragma once

#include <cstddef>
#include <vector>

namespace rmlui_visual {

// The most ticks TimeAxis::ticks() returns, whatever the range and the scale.
inline constexpr std::size_t time_axis_max_ticks = 4096;

struct TimeTick {
    double frame = 0;
    bool major = false;
};

// A horizontal frame axis in dp: frame first_frame sits at x = left, and one dp spans frames_per_dp frames.
struct TimeAxis {
    double first_frame = 0, frames_per_dp = 1;
    float left = 0, width = 0;

    float x(double frame) const;
    double frame_at(float x) const;
    // Divides frames_per_dp by the factor, keeping frame_at(x). A factor that is not positive and finite changes
    // nothing, and neither does one that would round frames_per_dp to 0 or leave a field that is not finite.
    void zoom_at(float x, double factor);
    // Moves the axis by a distance in dp: a positive distance shows later frames. A distance that would leave
    // first_frame not finite changes nothing.
    void scroll(float dp);
    // The ticks for the frames from frame_at(left) to frame_at(left + width), both included, in order. They lie at the
    // multiples of a step, the first of 1, 2, 5 and 10 frames, then 1, 2, 5, 10, 15 and 30 seconds, then 1, 2, 5, 10,
    // 15, 30 and 60 minutes whose spacing (the step over frames_per_dp) is at least min_spacing_dp and at least
    // width / (time_axis_max_ticks - 1); a spacing exactly at the minimum takes the step. So zooming in never coarsens
    // the ticks, at most time_axis_max_ticks return, and the cost follows the ticks, not the range. Seconds and minutes
    // take part only for a positive, finite frames_per_second; a min_spacing_dp that is not positive counts as 0. A
    // tick is major when its index (the frame over the step) is a multiple of 5, so frame 0 is major and the ticks
    // before it have negative indices. Each frame is computed from its index as whole frames, or whole seconds times
    // frames_per_second, so 24000/1001 does not drift. No ticks when no step qualifies, for a negative width, for a
    // field that is not finite or a frames_per_dp that is not positive, or for a range more than 2^50 frames (or
    // seconds, for those steps) from zero.
    std::vector<TimeTick> ticks(float min_spacing_dp, double frames_per_second) const;
};

}
