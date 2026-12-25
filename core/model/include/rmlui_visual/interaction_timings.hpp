#pragma once

#include <rmlui_visual/wait_tier.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace rmlui_visual {

inline constexpr std::size_t interaction_timing_capacity = 4096;   // chosen: hours of commands in about 64 KiB

struct InteractionEvent {
    double ms = 0, budget_ms = 0;
};

// A bounded ring of how long interactions took. A command sample is written when its handler returns
// and stays open until the first presented frame rewrites it to invocation-to-frame. Not thread safe:
// it belongs to the UI thread like ActionRegistry.
class InteractionTimings {
public:
    explicit InteractionTimings(MonotonicMs clock = {}, std::size_t capacity = interaction_timing_capacity);
    std::uint64_t command_started();
    void command_finished(std::uint64_t token);
    void frame_presented();
    void sample(double ms, double budget_ms);
    std::vector<InteractionEvent> events() const;
    std::string json() const;
    void clear();

private:
    struct Entry {
        InteractionEvent event;
        double start_ms = 0;
        std::uint64_t seq = 0;
    };
    double now() const;
    void push(Entry entry);

    MonotonicMs clock_;
    std::size_t capacity_;
    std::deque<Entry> ring_;
    std::uint64_t next_seq_ = 0;     // ring_.front() has seq next_seq_ - ring_.size()
    std::uint64_t next_token_ = 1;
    std::unordered_map<std::uint64_t, double> started_;
    std::deque<std::uint64_t> open_;   // seqs awaiting a frame, never more than the ring holds
};

}
