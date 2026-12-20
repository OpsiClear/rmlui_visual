#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/table.hpp>

#include <functional>
#include <memory>

namespace Rml { class Element; }

namespace rmlui_visual {

class TableView {
    friend class TablePane;
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    using Interaction = std::function<void(std::string_view view_id, std::string_view row_id,
        std::string_view sort_col, bool ascending, std::string_view filter, std::size_t offset,
        std::size_t limit, bool ctrl, bool shift)>;

    TableView(Rml::Element& parent, Interaction on_interaction);
    ~TableView();
    void update(const TableSnapshot& snapshot);
    // Refresh the visible window after the host resizes the pane.
    void layout();
    bool focus();
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool accessibility_request(const AccessibilityRequest& request);
};

}
