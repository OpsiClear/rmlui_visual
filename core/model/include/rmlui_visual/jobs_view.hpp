#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual {

struct JobEntry {
    std::string id, label, phase, error;
    double fraction = 0.0;
    bool running = false;
    bool cancelled = false;
    bool cancellable = true;
    bool finished = false;
    bool indeterminate = false;
    std::optional<double> eta_seconds;
};

struct JobsSnapshot {
    std::string view_id;
    std::uint64_t revision = 0;
    std::vector<JobEntry> entries;
};

} // namespace rmlui_visual
