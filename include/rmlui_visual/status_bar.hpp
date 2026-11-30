#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

enum class StatusAlignment { Left, Right };

struct StatusItem {
    std::string id, label;
    std::string compact_label, description, target;
    bool action = true, enabled = true, alert = false;
    StatusAlignment alignment = StatusAlignment::Left;
};

struct StatusBarSnapshot {
    std::string id, label;
    std::vector<StatusItem> items;
};

struct StatusInvocation {
    std::string id, target;
};

inline std::string status_control_id(std::string_view item) {
    return "status-control-" + std::string(item);
}

}
