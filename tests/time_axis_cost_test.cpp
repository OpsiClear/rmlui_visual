#include <rmlui_visual/time_axis.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <chrono>
#include <cstddef>

using namespace rmlui_visual;

namespace {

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
    return run_cases("time_axis_cost_test.cpp", {
        {"tick_cost_follows_the_ticks_not_the_range", [] {
            // About 100 ticks over 1,000 frames (10 frames apart) and over 3.6 * 10^11 frames (an hour apart).
            check(constant_cost([] { return tick_run(1); }, [] { return tick_run(3.6e8); }),
                "the cost grows with the range");
        }},
    });
}
