#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <utility>

// Cost cases compare two sizes, never absolute times, so a slow machine or a Debug build passes. Each is sized so its
// small run takes about 2 ms or more in Release.
using Seconds = std::chrono::duration<double>;

// One timed run of a case. A trial keeps what it prepares alive, so both sizes exist while their runs interleave.
using Trial = std::function<Seconds()>;

// n against 8n, linear against quadratic: eight times the size may cost at most 24 times as long, in the fastest of
// five measurements. Linear work measures about 8, or 10 to 14 once the larger size outgrows the caches, and quadratic
// work about 64.
inline constexpr int linear_runs = 5;
inline constexpr double linear_bound = 24;
// 8n against n, constant against linear: eight times the size may cost at most three times as long, in the fastest of
// five runs. Constant work measures about 1, and linear work about 8.
inline constexpr int constant_runs = 5;
inline constexpr double constant_bound = 3;
// The fastest small measurement a ratio may rest on. A shorter one measures the timer and the scheduler more than the
// work, so measure_ratio() then measures again over twice as many runs. A case never takes a looser bound.
inline constexpr Seconds min_small_run{0.002};
// How often a ratio over its bound is measured before it counts. A busy moment of the machine passes, while work that
// grows too fast exceeds the bound every time.
inline constexpr int attempts = 3;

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

// The fastest of the given number of measurements of large over the fastest of as many of small, interleaved so a busy
// moment of the machine slows both. A measurement is one run, or the sum of as many as a fast machine needs to reach
// min_small_run. Throws std::runtime_error when the small case has no work to time.
inline double measure_ratio(const Trial& small, const Trial& large, int runs) {
    for (int repeats = 1; repeats <= 1024; repeats *= 2) {
        const auto measure = [repeats](const Trial& trial) {
            Seconds total{};
            for (int i = 0; i < repeats; ++i) total += trial();
            return total;
        };
        auto best_small = measure(small), best_large = measure(large);
        for (int i = 1; i < runs; ++i) {
            best_small = std::min(best_small, measure(small));
            best_large = std::min(best_large, measure(large));
        }
        if (best_small >= min_small_run) return best_large / best_small;
    }
    throw std::runtime_error("The small run has no work to time");
}

// The first measured ratio below the bound, or the lowest of all attempts.
inline double cost_ratio(const Trial& small, const Trial& large, int runs, double bound) {
    auto ratio = measure_ratio(small, large, runs);
    for (int i = 1; i < attempts && ratio >= bound; ++i) ratio = std::min(ratio, measure_ratio(small, large, runs));
    return ratio;
}

// The cost of large, of 8n, over that of small, of n. Eight runs of small count as one, so both sides take about as
// long: on a busy machine, a single short run slips in between interruptions that the long one always meets.
inline double linear_ratio(const Trial& small, const Trial& large, double bound = linear_bound) {
    const Trial eight = [&small] {
        Seconds total{};
        for (int i = 0; i < 8; ++i) total += small();
        return total;
    };
    return 8 * cost_ratio(eight, large, linear_runs, bound / 8);
}

// The cost of large, of 8n, over that of small, of n, for work that should not grow.
inline double constant_ratio(const Trial& small, const Trial& large, double bound = constant_bound) {
    return cost_ratio(small, large, constant_runs, bound);
}

// Whether the ratio is below the bound. Prints one that is not, to tell a close miss from work that grows too fast.
inline bool below(double ratio, double bound) {
    if (ratio >= bound) std::fprintf(stderr, "The cost ratio %.1f is not below %.0f\n", ratio, bound);
    return ratio < bound;
}

// Whether large, of 8n, costs as linear work against small, of n.
inline bool linear_cost(const Trial& small, const Trial& large, double bound = linear_bound) {
    return below(linear_ratio(small, large, bound), bound);
}

// Whether large, of 8n, costs about what small, of n, costs.
inline bool constant_cost(const Trial& small, const Trial& large, double bound = constant_bound) {
    return below(constant_ratio(small, large, bound), bound);
}
