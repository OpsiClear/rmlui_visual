#include <rmlui_visual/time_axis.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

using namespace rmlui_visual;

namespace {

constexpr double inf = std::numeric_limits<double>::infinity();
constexpr double ntsc = 24000.0 / 1001;

// The distance between the first two ticks in frames, or 0 when fewer than two are returned.
double step_of(const std::vector<TimeTick>& ticks) {
    return ticks.size() < 2 ? 0 : ticks[1].frame - ticks[0].frame;
}

bool ordered(const std::vector<TimeTick>& ticks) {
    for (std::size_t i = 1; i < ticks.size(); ++i)
        if (!(ticks[i - 1].frame < ticks[i].frame)) return false;
    return true;
}

const TimeTick* tick_at(const std::vector<TimeTick>& ticks, double frame) {
    for (const auto& tick : ticks)
        if (tick.frame == frame) return &tick;
    return nullptr;
}

// Zooming out never makes the step finer, and the ruler never runs out of steps.
void steps_grow_with_the_scale(double frames_per_second, double max_scale) {
    double previous = 0;
    for (double scale = 2e-3; scale < max_scale; scale *= 1.01) {
        const TimeAxis axis{-123.5, scale, 0, 1000};
        const auto ticks = axis.ticks(8, frames_per_second);
        check(ordered(ticks), "ticks out of order");
        check(ticks.size() >= 2, "a wide axis returned fewer than two ticks");
        const auto step = step_of(ticks);
        check(step / scale >= 8, "ticks closer than the minimum spacing");
        check(step >= previous, "zooming out made the ticks finer");
        check(ticks.front().frame >= axis.frame_at(0) && ticks.back().frame <= axis.frame_at(1000),
                "a tick outside the visible range");
        previous = step;
    }
}

struct LadderStep {
    double minor = 0, major = 0;  // frames
};

struct RateLadder {
    double rate = 0;
    std::vector<LadderStep> steps;
};

Seconds tick_run(double frames_per_dp) {
    const TimeAxis axis{-5e11, frames_per_dp, 0, 1000};
    std::size_t total = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 8000; ++i) total += axis.ticks(8, 1e6).size();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    check(total >= 8000 * 99 && total <= 8000 * 101, "not about 100 ticks per call");
    return Seconds(elapsed);
}

}

int main() {
    return run_cases("time_axis_test", {
        {"unchanged_zoom_scale_preserves_the_origin", [] {
            TimeAxis axis{1, std::ldexp(1.0, 53), 0, 2};
            const auto scale = axis.frames_per_dp;
            axis.zoom_at(1, 1);
            check(axis.first_frame == 1 && axis.frames_per_dp == scale, "unity zoom rounded the origin");
        }},
        {"finite_affine_results_survive_intermediate_overflow", [] {
            TimeAxis axis{-1e308, 1e308, 0, 2};
            check(axis.frame_at(0) == -1e308 && axis.frame_at(2) == 1e308, "finite endpoint overflowed");
            check(axis.x(-1e308) == 0 && axis.x(1e308) == 2, "finite inverse mapping overflowed");
            const auto ticks = axis.ticks(1, 1e308);
            check(ticks.size() == 3 && ticks[0].index == -1 && ticks[1].index == 0 && ticks[2].index == 1,
                "finite second ticks were dropped");
            axis.scroll(2);
            check(axis.first_frame == 1e308, "finite scroll overflowed");
        }},
        {"x_and_frame_at_invert", [] {
            TimeAxis axis{10, 0.5, 100, 400};
            check(axis.x(10) == 100 && axis.x(12) == 104 && axis.frame_at(104) == 12, "mapping");
        }},
        {"zoom_keeps_the_frame_under_the_point", [] {
            TimeAxis axis{0, 1, 0, 400};
            const auto before = axis.frame_at(150);
            axis.zoom_at(150, 2);
            check(axis.frame_at(150) == before && axis.frames_per_dp == 0.5, "zoom");
            axis.zoom_at(150, 0);
            axis.zoom_at(150, std::nan(""));
            check(axis.frames_per_dp == 0.5, "an invalid factor changed the axis");
            // Frame 75 sits at x = 0 after the zoom, and 20 dp span 10 frames.
            axis.scroll(20);
            check(axis.first_frame == 85, "scroll");
        }},
        {"ticks_step_through_frames_seconds_and_minutes", [] {
            TimeAxis axis{0, 0.25, 0, 100};                       // 25 frames visible
            auto ticks = axis.ticks(8, 24);                      // 1 frame = 4 dp < 8, 2 frames = 8 dp
            check(ticks.front().frame == 0 && ticks[1].frame == 2 && ticks.front().major && !ticks[1].major &&
                ticks[5].major && ticks[5].frame == 10, "frame steps");
            axis.frames_per_dp = 2;                              // 10 frames = 5 dp; 1 s = 12 dp
            check(axis.ticks(8, 24)[1].frame == 24, "seconds");
            axis.frames_per_dp = 1000;                           // minutes
            check(axis.ticks(8, 24)[1].frame == 24 * 60 * 10, "minutes");  // 5 minutes = 7.2 dp < 8, 10 minutes = 14.4 dp
            check(TimeAxis{0, 1, 0, 0}.ticks(8, 24).size() <= 1, "an empty width");
        }},
        {"zooming_in_never_coarsens_the_ticks", [] {
            // Past an hour at 24, 23.976 and 5 frames per second, and past the hours for a tiny rate.
            steps_grow_with_the_scale(24, 1e7);
            steps_grow_with_the_scale(ntsc, 1e7);
            steps_grow_with_the_scale(5, 1e7);     // a second is finer than 10 frames
            steps_grow_with_the_scale(0, 1e7);     // frames only
            steps_grow_with_the_scale(1e-8, 1e7);  // frames again once the hours reach 2^50 seconds
            for (const auto rate : {24.0, 25.0, 30.0, 48.0, 50.0, 59.94, 60.0, 120.0, 1000.0})
                steps_grow_with_the_scale(rate, 1e7);
        }},
        {"some_step_fits_at_every_scale", [] {
            const double rates[] = {0, 1e-8, 1e-3, 0.5, 5, 24, ntsc, 60, 1000, 1e6};
            for (const auto rate : rates)
                for (double scale = 1e-6; scale <= 1e6; scale *= 1.1) {
                    const auto ticks = TimeAxis{0, scale, 0, 1000}.ticks(8, rate);
                    check(!ticks.empty() && ticks.front().frame == 0 && ticks.front().major, "no step fits");
                    check(ticks.size() <= time_axis_max_ticks, "more ticks than the bound");
                    check(ticks.size() < 2 || step_of(ticks) / scale >= 8, "ticks closer than the minimum spacing");
                }
        }},
        {"a_scale_on_a_threshold_takes_the_finer_step", [] {
            // 2 frames span exactly 8 dp at 0.25 frames per dp.
            check(step_of(TimeAxis{0, 0.25, 0, 100}.ticks(8, 24)) == 2, "on the threshold");
            check(step_of(TimeAxis{0, std::nextafter(0.25, 1.0), 0, 100}.ticks(8, 24)) == 5, "past the threshold");
            // 1 s spans exactly 12 dp at 2 frames per dp.
            check(step_of(TimeAxis{0, 2, 0, 1000}.ticks(12, 24)) == 24, "a second on the threshold");
            check(step_of(TimeAxis{0, std::nextafter(2.0, 3.0), 0, 1000}.ticks(12, 24)) == 48, "past it");
        }},
        {"every_step_of_the_ladder_and_its_majors", [] {
            // Minor and major steps in frames at 24 frames per second: 1, 2, 5 and 10 frames; 1, 2, 5, 10, 15 and 30
            // seconds and minutes, with majors on 5, 10, 30, 60, 60 and 60; then hours in 1-2-5 decades.
            const LadderStep timed[] = {{1, 5}, {2, 10}, {5, 10}, {10, 50},
                {24, 120}, {48, 240}, {120, 720}, {240, 1440}, {360, 1440}, {720, 1440},
                {1440, 7200}, {2880, 14400}, {7200, 43200}, {14400, 86400}, {21600, 86400}, {43200, 86400},
                {86400, 432000}, {172800, 864000}, {432000, 864000}, {864000, 4320000}, {1728000, 8640000},
                {4320000, 8640000}};
            // Without a rate, frames in 1-2-5 decades.
            const LadderStep untimed[] = {{1, 5}, {2, 10}, {5, 10}, {10, 50}, {20, 100}, {50, 100}, {100, 500},
                {200, 1000}, {500, 1000}, {1000, 5000}};
            const auto run = [](const LadderStep& step, double rate) {
                // The step spans about 10.5 dp, and the finer steps at most 7.
                const auto ticks = TimeAxis{0, step.minor / 10.5, 0, 1000}.ticks(10, rate);
                check(step_of(ticks) == step.minor, "a step of the ladder was skipped");
                check(ticks.size() == 96, "one tick per 10.5 dp from 0 to 1000 dp");
                const auto every = std::size_t(std::llround(step.major / step.minor));
                for (std::size_t i = 0; i < ticks.size(); ++i)
                    check(ticks[i].frame == double(i) * step.minor && ticks[i].index == std::int64_t(i) &&
                            ticks[i].major == (i % every == 0), "a major off its step");
            };
            for (const auto& step : timed) run(step, 24);
            for (const auto& step : untimed) run(step, 0);
            // From 10 frames to one second: frame steps continue in 1-2-5 decades while a step is at most half a
            // second, so 24, 25 and 30 frames per second go straight to the second.
            const RateLadder rates[] = {
                {24, {{10, 50}, {24, 120}}},
                {25, {{10, 50}, {25, 125}}},
                {30, {{10, 50}, {30, 150}}},
                {48, {{10, 50}, {20, 100}, {48, 240}}},
                {50, {{10, 50}, {20, 100}, {50, 250}}},
                {59.94, {{10, 50}, {20, 100}, {59.94, 299.7}}},
                {60, {{10, 50}, {20, 100}, {60, 300}}},
                {120, {{10, 50}, {20, 100}, {50, 100}, {120, 600}}},
                {1000, {{10, 50}, {20, 100}, {50, 100}, {100, 500}, {200, 1000}, {500, 1000}, {1000, 5000}}},
            };
            for (const auto& ladder : rates)
                for (const auto& step : ladder.steps) run(step, ladder.rate);
        }},
        {"frame_steps_continue_up_to_half_a_second", [] {
            // At 60 frames per second and 1.25 frames per dp, 10 frames span 8 dp, 20 frames 16 dp and a second 48.
            const auto ticks = TimeAxis{0, 1.25, 0, 1000}.ticks(10, 60);
            check(step_of(ticks) == 20 && ticks.size() >= 40, "a 1,000 dp ruler at 60 frames per second");
            // At 24 frames per second 20 frames exceed half a second, so a second follows 10 frames.
            check(step_of(TimeAxis{0, 1.25, 0, 1000}.ticks(10, 24)) == 24, "24 frames per second changed");
            // A step of exactly half a second takes part, and one just over it does not.
            check(step_of(TimeAxis{0, 2, 0, 1000}.ticks(10, 40)) == 20, "half a second on the threshold");
            check(step_of(TimeAxis{0, 2, 0, 1000}.ticks(10, std::nextafter(40.0, 0.0))) != 20,
                    "a step just over half a second");
        }},
        {"negative_frames_take_the_multiple_below", [] {
            const auto ticks = TimeAxis{-7, 1, 0, 20}.ticks(4, 24);  // 5 frames = 5 dp
            check(ticks.size() == 4 && ticks[0].frame == -5 && !ticks[0].major && ticks[1].frame == 0 &&
                    ticks[1].major && ticks[3].frame == 10, "the tick before zero");
            // Majors of the 5-frame step fall every 10 frames.
            const auto before = TimeAxis{-27, 1, 0, 20}.ticks(4, 24);
            check(before.size() == 4 && before[0].frame == -25 && !before[0].major && before[1].frame == -20 &&
                    before[1].major && before[3].frame == -10 && before[3].major, "a range below zero");
            const auto edge = TimeAxis{-10, 1, 0, 10}.ticks(4, 24);
            check(edge.size() == 3 && edge.front().frame == -10 && edge.back().frame == 0, "both ends included");
        }},
        {"a_tick_keeps_its_index_across_pans", [] {
            // The step is 2 frames; a tick's frame is its index times the step.
            const auto here = TimeAxis{-7, 0.25, 0, 100}.ticks(8, 24);
            check(here.front().frame == -6 && here.front().index == -3 && here[3].index == 0 && here[3].frame == 0,
                    "indexes before frame 0 are negative");
            for (const auto& tick : here) check(tick.frame == double(tick.index) * 2, "a frame off its index");
            const auto panned = TimeAxis{-5, 0.25, 0, 100}.ticks(8, 24);
            check(panned.size() == here.size(), "a pan by a whole step changed the count");
            for (std::size_t i = 0; i < here.size(); ++i)
                check(panned[i].index == here[i].index + 1 && panned[i].frame == here[i].frame + 2 &&
                        panned[i].major == (panned[i].index % 5 == 0), "a pan by one step shifts every index by one");
            // A second step at 23.976 frames per second keeps its indexes too.
            const auto seconds = TimeAxis{-50 * ntsc, 2, 0, 1000}.ticks(8, ntsc);
            check(seconds.front().index == -50 && seconds.front().frame == -50 * ntsc, "seconds before frame 0");
        }},
        {"empty_inverted_and_non_finite_input", [] {
            check(TimeAxis{0, 1, 0, -1}.ticks(8, 24).empty(), "an inverted range");
            check(TimeAxis{0, 1, 0, 0}.ticks(8, 24).size() == 1, "frame 0 alone");
            check(TimeAxis{0.5, 1, 0, 0}.ticks(8, 24).empty(), "an empty range between ticks");
            const double bad[] = {std::nan(""), inf, -inf};
            for (const auto value : bad) {
                check(TimeAxis{value, 1, 0, 100}.ticks(8, 24).empty(), "a first frame that is not finite");
                check(TimeAxis{0, value, 0, 100}.ticks(8, 24).empty(), "a scale that is not finite");
                check(TimeAxis{0, 1, float(value), 100}.ticks(8, 24).empty(), "a left that is not finite");
                check(TimeAxis{0, 1, 0, float(value)}.ticks(8, 24).empty(), "a width that is not finite");
            }
            check(TimeAxis{0, 0, 0, 100}.ticks(8, 24).empty() && TimeAxis{0, -1, 0, 100}.ticks(8, 24).empty(),
                    "a scale that is not positive");
            check(TimeAxis{0, 1, 0, 100}.ticks(float(inf), 24).empty(), "an infinite spacing");
            // A spacing that is not positive counts as none: every frame, within the bound.
            for (const auto spacing : {0.0f, -5.0f, float(std::nan(""))})
                check(step_of(TimeAxis{0, 1, 0, 100}.ticks(spacing, 24)) == 1, "a spacing that is not positive");
            // Without a positive finite rate only the frame steps take part.
            for (const auto rate : {0.0, -24.0, std::nan(""), inf}) {
                check(step_of(TimeAxis{0, 1, 0, 100}.ticks(8, rate)) == 10, "frames without a rate");
                check(step_of(TimeAxis{0, 2, 0, 100}.ticks(8, rate)) == 20, "no seconds without a rate");
            }
            // More than 2^50 steps from zero the ticks are not distinct, so none.
            check(TimeAxis{1e300, 1, 0, 100}.ticks(8, 24).empty() && TimeAxis{-1e300, 1, 0, 100}.ticks(8, 24).empty(),
                    "a far range");
            check(TimeAxis{2e16, 1, 0, 100}.ticks(8, 24).empty(), "a range just beyond the limit");
            check(TimeAxis{1e16, 1, 0, 100}.ticks(8, 24).size() == 11, "a range just within the limit");
        }},
        {"an_invalid_zoom_or_scroll_changes_nothing", [] {
            TimeAxis axis{10, 1e-300, 0, 100};
            axis.zoom_at(50, 1e300);  // the scale would round to zero
            check(axis.frames_per_dp == 1e-300 && axis.first_frame == 10, "a zoom to zero");
            axis = {10, 1e300, 0, 100};
            axis.zoom_at(50, 1e-300);  // the scale would overflow
            check(axis.frames_per_dp == 1e300 && axis.first_frame == 10, "a zoom to infinity");
            axis.zoom_at(50, -2);
            axis.zoom_at(50, inf);
            check(axis.frames_per_dp == 1e300, "a negative or infinite factor");
            axis = {10, 1, 0, 100};
            axis.scroll(float(std::nan("")));
            axis.scroll(float(inf));
            check(axis.first_frame == 10, "a distance that is not finite");
            axis.scroll(-30);
            check(axis.first_frame == -20 && axis.frame_at(0) == -20, "a negative distance shows earlier frames");
        }},
        {"rates_that_are_not_whole_do_not_drift", [] {
            // One second at 24000/1001 frames per second spans 12 dp, so the step is one second.
            for (const auto seconds : {3600.0, 36000.0}) {
                const double exact = seconds * 24000 / 1001;
                const TimeAxis axis{exact - 50, 2, 0, 100};
                const auto ticks = axis.ticks(8, ntsc);
                const auto* hour = tick_at(ticks, seconds * ntsc);
                check(hour && hour->major, "the hour is not a major tick");
                check(std::abs(hour->frame - exact) <= 1e-8, "the hour drifted");
                check(std::abs(step_of(ticks) - ntsc) <= 1e-8, "the step is not one second");
                for (const auto& tick : ticks) {
                    const auto second = std::round(tick.frame / ntsc);
                    check(tick.frame == second * ntsc, "a tick is not computed from its index");
                    check(std::abs(tick.frame - second * 24000 / 1001) <= 1e-8, "a tick drifted");
                }
            }
            // Ten minutes at the same rate.
            const auto minutes = TimeAxis{0, 1000, 0, 1000}.ticks(8, ntsc);
            check(step_of(minutes) == 600 * ntsc && minutes[6].frame == 3600 * ntsc, "ten minutes");
        }},
        {"ticks_are_bounded_for_any_range", [] {
            // 10^12 frames in 1000 dp: the five-minute step at a million frames per second keeps 3,334 ticks.
            const auto many = TimeAxis{0, 1e9, 0, 1000}.ticks(0, 1e6);
            check(!many.empty() && many.size() <= time_axis_max_ticks, "a range of 10^12 frames");
            check(step_of(many) == 3e8 && many.size() == 3334, "the step that keeps the bound");
            // At 24 frames per second the bound takes 5,000 hours: 2,315 ticks.
            const auto hours = TimeAxis{0, 1e9, 0, 1000}.ticks(0, 24);
            check(step_of(hours) == 5000.0 * 3600 * 24 && hours.size() == 2315, "hours keep the bound");
            // No step of 2^50 frames or less keeps the bound over 10^30 dp.
            check(TimeAxis{0, 1, 0, 1e30f}.ticks(8, 24).empty(), "an absurd width");
            // The count follows the width over the spacing.
            for (const auto width : {10.0f, 100.0f, 1000.0f, 8000.0f, 32000.0f}) {
                const auto ticks = TimeAxis{0.25, 1, 0, width}.ticks(8, 24);
                check(ticks.size() <= std::size_t(width / 8) + 1, "more ticks than the width allows");
            }
            check(TimeAxis{0, 1, 0, 100000}.ticks(0, 24).size() <= time_axis_max_ticks, "no spacing");
        }},
        {"tick_cost_follows_the_ticks_not_the_range", [] {
            // About 100 ticks over 1,000 frames (10 frames apart) and over 3.6 * 10^11 frames (an hour apart).
            check(constant_cost([] { return tick_run(1); }, [] { return tick_run(3.6e8); }),
                    "the cost grows with the range");
        }},
    });
}
