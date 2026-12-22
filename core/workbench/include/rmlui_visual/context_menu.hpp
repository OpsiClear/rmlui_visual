#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/accessibility.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Rml { class Element; }

namespace rmlui_visual {

// An empty label shows the action's title in the selected language. A given one is shown as it is.
struct ContextMenuItem {
    std::string action_id, label;
    bool enabled = true;
};

class ContextMenu {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    ContextMenu(Rml::Element& parent, ActionRegistry& actions);
    ~ContextMenu();
    // Position and bounds are in pixels relative to the parent.
    void open(float x, float y, Rect bounds, const std::vector<ContextMenuItem>& items,
        ActionContext context = {});
    void close();
    bool is_open() const;
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool accessibility_request(const AccessibilityRequest& request);
};

}
