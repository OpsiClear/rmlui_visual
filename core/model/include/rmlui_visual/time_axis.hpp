#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace rmlui_visual {

// The most ticks TimeAxis::ticks() returns, whatever the range and the scale.
inline constexpr std::size_t time_axis_max_ticks = 4096;

struct TimeTick {
    double frame = 0;
    bool major = false;
    // The tick sits on its step's grid at index: the index-th multiple of the step, negative before frame 0. It
    // stays with the tick while the step is unchanged; frame is that multiple as ticks() computes it.
    std::int64_t index = 0;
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
    // The ticks for the frames from frame_at(left) to frame_at(left + width), both included, in order, at the
    // multiples of the first step whose spacing (the step over frames_per_dp) is at least min_spacing_dp and at least
    // width / (time_axis_max_ticks - 1). The steps, in order: 1, 2, 5 and 10 frames; with a positive, finite
    // frames_per_second, 20, 50, 100 frames and on in 1-2-5 decades while a step is at most half a second
    // (frames_per_second / 2), then 1, 2, 5, 10, 15 and 30 seconds, the same in minutes, then 1, 2, 5, 10, 20, 50
    // hours and on in 1-2-5 decades; then, with or without a rate, 20, 50, 100 frames and on in 1-2-5 decades. The
    // decades stop at 2^50 seconds or frames. A spacing exactly at the minimum takes the step, so zooming in never
    // coarsens the ticks; at most time_axis_max_ticks return, and the cost follows the ticks, not the range. A
    // min_spacing_dp that is not positive counts as 0. A tick sits at the index-th multiple of its step (a negative
    // index before frame 0), and it is major when the index is a multiple of the step's major count: 5 for a 1-2-5
    // step (frames or hours) led by 1 or 2 and 2 for one led by 5, and 5, 5, 6, 6, 4 and 2 for 1, 2, 5, 10, 15 and 30
    // seconds or minutes, so majors fall on 5, 10, 30 and 60. A frame is whole frames, or whole seconds times
    // frames_per_second, while those stay within 2^50 of zero, so 24000/1001 does not drift; beyond that it is the
    // index times the step. No ticks when no step qualifies, for a negative width, for a field that is not finite or a
    // frames_per_dp that is not positive, or for a range more than 2^50 steps from zero.
    std::vector<TimeTick> ticks(float min_spacing_dp, double frames_per_second) const;
};

}
