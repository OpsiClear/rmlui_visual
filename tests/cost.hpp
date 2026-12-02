#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

// Cost cases compare two sizes, never absolute times, so a slow machine or a Debug build passes. Each is sized so its
// small run takes at least 2 ms in Release.
using Seconds = std::chrono::duration<double>;

// One timed run of a case. A trial keeps what it prepares alive, so both sizes exist while their runs interleave.
using Trial = std::function<Seconds()>;

// n against 8n, linear against quadratic: eight times the size may cost at most 24 times as long, in the fastest of
// five runs. Linear work measures about 8, or 10 to 14 once the larger size outgrows the caches, and quadratic work
// about 64.
inline constexpr int linear_runs = 5;
inline constexpr double linear_bound = 24;
// 8n against n, constant against linear: eight times the size may cost at most three times as long, in the fastest of
// five runs. Constant work measures about 1, and linear work about 8.
inline constexpr int constant_runs = 5;
inline constexpr double constant_bound = 3;
// The fastest small run a ratio may rest on. A shorter run measures the timer and the scheduler more than the work, so
// cost_ratio() refuses it and the case must do more work, never take a looser bound.
inline constexpr Seconds min_small_run{0.002};

// A trial that runs setup, then times run.
inline Trial timed(std::function<void()> setup, std::function<void()> run) {
    return [setup = std::move(setup), run = std::move(run)] {
        setup();
        const auto start = std::chrono::steady_clock::now();
        run();
        return Seconds(std::chrono::steady_clock::now() - start);
    };
}

// The fastest of the given number of runs, so a pause on a busy machine does not count.
inline Seconds fastest(const Trial& trial, int runs = constant_runs) {
    auto best = trial();
    for (int i = 1; i < runs; ++i) best = std::min(best, trial());
    return best;
}

// The fastest of the given number of runs of large over the fastest of as many of small, with the runs interleaved so
// a busy moment of the machine slows both. Throws std::runtime_error when the fastest small run took less than
// min_small_run.
inline double cost_ratio(const Trial& small, const Trial& large, int runs = constant_runs) {
    auto best_small = small(), best_large = large();
    for (int i = 1; i < runs; ++i) {
        best_small = std::min(best_small, small());
        best_large = std::min(best_large, large());
    }
    if (best_small < min_small_run)
        throw std::runtime_error("The small run is too short to time: " + std::to_string(best_small.count() * 1000) +
            " ms");
    return best_large / best_small;
}

// Whether large, of 8n, costs as linear work against small, of n.
inline bool linear_cost(const Trial& small, const Trial& large) {
    return cost_ratio(small, large, linear_runs) < linear_bound;
}

// Whether large, of 8n, costs about what small, of n, costs.
inline bool constant_cost(const Trial& small, const Trial& large) {
    return cost_ratio(small, large, constant_runs) < constant_bound;
}
