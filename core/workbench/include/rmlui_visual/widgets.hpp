#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/split_view.hpp>
#include <rmlui_visual/views.hpp>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

enum class SashCursor { Default, ResizeEW, ResizeNS };

struct SashDelta {
    std::string id;
    float delta = 0.f;
    bool reset = false;
    bool cancel = false;
};

struct BreadcrumbItem {
    std::string id, label, detail;
    bool enabled = true;
};

inline std::string breadcrumb_control_id(std::string_view mount, std::string_view item_id) {
    return "breadcrumb:" + std::string(mount) + ":" + std::string(item_id);
}

inline std::string overlay_control_id(std::string_view overlay_id, std::string_view action_id = "dismiss") {
    return "overlay:" + std::string(overlay_id) + ":" + std::string(action_id);
}

enum class OverlayAnchor { TopRight, TopLeft, BottomRight, BottomLeft, Center, Explicit };
enum class OverlaySeverity { Info, Warning, Error };

struct OverlayAction {
    std::string id, label;
    bool primary = false;
    bool enabled = true;
};

struct OverlayWidgetSpec {
    std::string id, title, message;
    std::vector<OverlayAction> actions;
    OverlayAnchor anchor = OverlayAnchor::TopRight;
    Rect explicit_rect{};
    OverlaySeverity severity = OverlaySeverity::Info;
    bool dismissible = true;
};

struct OverlayEvent {
    std::string overlay_id, action_id;
    bool dismissed = false;
};

struct ActionBarItem {
    std::string id, label, glyph, disabled_reason;
    bool enabled = true, selected = false;
    bool show_label = false;
    ToolbarRole role = ToolbarRole::Legacy;
};

struct EditorDropZone {
    std::string mount;
    // The editor body, excluding tab rows and other chrome. Headers have their own insertion targets.
    Rect bounds;
    bool allow_split = true;
    // A lone non-copyable tab can accept another group's split, but cannot split its own group.
    bool allow_self_split = true;
};

struct ContainerDropZone {
    ViewArea area = ViewArea::PrimarySideBar;
    Rect bounds;
};

// Tracks interactive sash mounts across pointer hover, drag, double-click reset, and cancel.
class SashController {
    std::map<std::string, std::vector<SashDescriptor>, std::less<>> mounts_;
    struct ActiveDrag {
        std::string id;
        Orientation orientation = Orientation::Vertical;
        float last_pos = 0.f;
        float total_delta = 0.f;
        bool moved = false;
    };
    std::optional<ActiveDrag> active_;
    std::string hovered_;
    std::string last_click_id_;
    std::chrono::steady_clock::time_point last_click_time_{};
    std::vector<SashDelta> pending_;

    const SashDescriptor* find_at(float x, float y) const;
    const SashDescriptor* find_by_id(std::string_view id) const;

public:
    void set_sashes(std::string_view mount, std::vector<SashDescriptor> sashes);
    const std::map<std::string, std::vector<SashDescriptor>, std::less<>>& mounts() const { return mounts_; }

    // Returns true when the sash controller owns the pointer interaction for this event.
    bool handle_pointer(float x, float y, bool down, bool up, bool cancel, bool blocked);
    std::vector<SashDelta> take_deltas();
    bool active() const { return active_.has_value(); }
    std::string_view active_id() const { return active_ ? std::string_view(active_->id) : std::string_view{}; }
    std::string_view hovered_id() const { return hovered_; }
    SashCursor cursor() const;
    void clear_active();
};

}
