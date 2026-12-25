#pragma once

#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual {

// Wait thresholds follow rule time-response-tiers: under 100 ms no indicator, 0.1-1 s a subtle
// busy cue, 1-10 s labelled progress, over 10 s a background state with a way out.
inline constexpr double wait_brief_ms = 100;    // time-response-tiers
inline constexpr double wait_short_ms = 1000;   // time-response-tiers
inline constexpr double wait_long_ms = 10000;   // time-response-tiers
// Rule time-indicator-delay: a busy cue waits out the instant tier, so a quick reply never flashes it.
inline constexpr double indicator_delay_ms = wait_brief_ms;
inline constexpr double indicator_min_visible_ms = 500;   // chosen: long enough to read as one state, not a flash
inline constexpr double command_budget_ms = 400;          // time-command-speed
inline constexpr double command_ack_timeout_ms = wait_long_ms;   // an unanswered command is a long wait
inline constexpr double display_refresh_hz = 60;          // display.refresh_hz of the default rules profile
inline constexpr double frame_budget_ms = 1000 / display_refresh_hz;

enum class WaitTier { Instant, Brief, Short, Long };

// Empty means std::chrono::steady_clock. Tests inject their own.
using MonotonicMs = std::function<double()>;

// A tier starts at elapsed >= its threshold so a timer set for a threshold lands in the new tier.
// Negative and NaN elapsed times are instant.
constexpr WaitTier wait_tier(double elapsed_ms) {
    if (elapsed_ms >= wait_long_ms) return WaitTier::Long;
    if (elapsed_ms >= wait_short_ms) return WaitTier::Short;
    if (elapsed_ms >= wait_brief_ms) return WaitTier::Brief;
    return WaitTier::Instant;
}

// What a busy indicator shows now: nothing before the delay, the wait's tier after it, and after a
// settle the tier it had then until it has been visible for the minimum.
inline std::optional<WaitTier> indicator_tier(double pending_since_ms, std::optional<double> settled_at_ms, double now_ms) {
    if (!settled_at_ms) {
        const double elapsed = now_ms - pending_since_ms;   // a clock that stepped backwards shows nothing
        if (!(elapsed >= indicator_delay_ms)) return std::nullopt;
        return wait_tier(elapsed);
    }
    const double settled_elapsed = *settled_at_ms - pending_since_ms;
    if (!(settled_elapsed >= indicator_delay_ms)) return std::nullopt;
    if (now_ms >= pending_since_ms + indicator_delay_ms + indicator_min_visible_ms) return std::nullopt;
    return wait_tier(settled_elapsed);
}

// Milliseconds until indicator_tier can next change; infinity when it never will.
inline double next_indicator_change_ms(double pending_since_ms, std::optional<double> settled_at_ms, double now_ms) {
    constexpr double never = std::numeric_limits<double>::infinity();
    if (settled_at_ms) {
        if (!(*settled_at_ms - pending_since_ms >= indicator_delay_ms)) return never;
        const double release = pending_since_ms + indicator_delay_ms + indicator_min_visible_ms - now_ms;
        return release > 0 ? release : never;
    }
    const double elapsed = now_ms - pending_since_ms;
    for (const double threshold : {indicator_delay_ms, wait_short_ms, wait_long_ms})
        if (!(elapsed >= threshold)) return pending_since_ms + threshold - now_ms;
    return never;
}

// Copy is provisional: the error-wording plan owns the final text.
inline std::string long_wait_message(std::string_view noun, std::string_view remedy) {
    std::string text = "Still loading ";
    text += noun;
    text += ". The host has not answered for " + std::to_string(static_cast<long long>(wait_long_ms / 1000)) + " seconds. ";
    text += remedy;
    return text;
}

// Tracks one wait. A wait that settles and restarts while its cue is still held continues from its
// first start, so typing in a filter keeps the cue up without restarting its delay.
class WaitIndicator {
public:
    explicit WaitIndicator(MonotonicMs clock = {}) : clock_(std::move(clock)) {}

    void set_pending(bool pending) {
        if (pending == pending_) return;
        const double now = now_ms();
        if (pending) {
            if (!(settled_at_ && indicator_tier(since_, settled_at_, now))) since_ = now;
            settled_at_.reset();
        } else {
            settled_at_ = now;
        }
        pending_ = pending;
    }

    bool pending() const { return pending_; }

    std::optional<WaitTier> shown() const {
        if (!started_()) return std::nullopt;
        return indicator_tier(since_, settled_at_, now_ms());
    }

    // Seconds until shown() can change; infinity when it never will. For arming a timer.
    double next_change_seconds() const {
        if (!started_()) return std::numeric_limits<double>::infinity();
        return next_indicator_change_ms(since_, settled_at_, now_ms()) / 1000;
    }

    double now_ms() const {
        if (clock_) return clock_();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

private:
    bool started_() const { return pending_ || settled_at_; }

    MonotonicMs clock_;
    bool pending_ = false;
    double since_ = 0;
    std::optional<double> settled_at_;
};

}  // namespace rmlui_visual
