#include <rmlui_visual/interaction_timings.hpp>
#include <rmlui_visual/ux_contracts_generated.hpp>

#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

namespace rmlui_visual {

static_assert(interaction_timing_capacity == ux_contract::interaction_timing_capacity,
    "interaction_timing_capacity must match ux_contracts_generated.hpp");
static_assert(command_budget_ms == ux_contract::command_budget_ms,
    "command_budget_ms must match ux_contracts_generated.hpp");

InteractionTimings::InteractionTimings(MonotonicMs clock, std::size_t capacity)
    : clock_(std::move(clock)),
      capacity_(capacity > 0 ? capacity : 1) {}

double InteractionTimings::now() const {
    if (clock_) return clock_();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void InteractionTimings::push(Entry entry) {
    // Drop non-finite samples so json() never emits NaN or Infinity.
    if (!std::isfinite(entry.event.ms) || !std::isfinite(entry.event.budget_ms)) return;
    entry.seq = next_seq_++;
    ring_.push_back(entry);
    if (ring_.size() > capacity_) ring_.pop_front();
    const std::uint64_t min_seq = next_seq_ - ring_.size();
    while (!open_.empty() && open_.front() < min_seq) open_.pop_front();
}

std::uint64_t InteractionTimings::command_started() {
    const std::uint64_t token = next_token_++;
    started_.emplace(token, now());
    return token;
}

void InteractionTimings::command_finished(std::uint64_t token) {
    const auto it = started_.find(token);
    if (it == started_.end()) return;
    const double start = it->second;
    started_.erase(it);
    const double ms = now() - start;
    const double budget = ux_contract::command_budget_ms;
    if (!std::isfinite(ms) || !std::isfinite(budget)) return;
    const std::uint64_t seq = next_seq_;
    push({InteractionEvent{ms, budget}, start, seq});
    open_.push_back(seq);
}

void InteractionTimings::frame_presented() {
    const double presented_ms = now();
    if (open_.empty() || ring_.empty()) {
        open_.clear();
        return;
    }
    const std::uint64_t min_seq = next_seq_ - ring_.size();
    for (const std::uint64_t seq : open_) {
        if (seq < min_seq) continue;
        const std::size_t index = static_cast<std::size_t>(seq - min_seq);
        if (index < ring_.size()) {
            const double ms = presented_ms - ring_[index].start_ms;
            if (std::isfinite(ms)) ring_[index].event.ms = ms;
        }
    }
    open_.clear();
}

void InteractionTimings::sample(double ms, double budget_ms) {
    push({InteractionEvent{ms, budget_ms}, 0.0, 0});
}

std::vector<InteractionEvent> InteractionTimings::events() const {
    std::vector<InteractionEvent> out;
    out.reserve(ring_.size());
    for (const auto& entry : ring_) out.push_back(entry.event);
    return out;
}

std::string InteractionTimings::json() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    out << '[';
    for (std::size_t i = 0; i < ring_.size(); ++i) {
        if (i > 0) out << ',';
        const double ms = ring_[i].event.ms == 0.0 ? 0.0 : ring_[i].event.ms;
        const double budget = ring_[i].event.budget_ms == 0.0 ? 0.0 : ring_[i].event.budget_ms;
        out << "{\"ms\":" << ms << ",\"budget_ms\":" << budget << '}';
    }
    out << ']';
    return out.str();
}

void InteractionTimings::clear() {
    ring_.clear();
    open_.clear();
    started_.clear();
}

} // namespace rmlui_visual
