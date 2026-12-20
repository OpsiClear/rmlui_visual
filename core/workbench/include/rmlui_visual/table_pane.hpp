#pragma once

#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/widgets.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace rmlui_visual {

class Workbench;
struct QuickPickInput;

// A retained table in the workbench's pane document. Starts hidden; bounds and caret use logical window coordinates.
class TablePane {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    TablePane(Workbench& workbench, TableView::Interaction on_table, std::function<void(std::string_view)> on_action);
    ~TablePane();
    void set_visible(bool visible);
    void place(Rect bounds, float framebuffer_scale = 1.f);
    // Source choices precede commands. IDs are unique across both lists; selected marks the active source.
    void set_toolbar(const std::vector<ActionBarItem>& sources, const std::vector<ActionBarItem>& actions,
        std::string_view summary = {});
    void update(const TableSnapshot& snapshot, std::string_view label = {}, std::string_view empty_message = {});
    // After an explicit navigation, reveal the primary in the supplied page without changing focus or selection.
    void reveal_primary();
    void focus();
    void blur();
    bool keyboard_active() const;
    // Include outside presses and releases. Returns true over the pane and through release of a captured press.
    bool input(const QuickPickInput& input);
    std::optional<Rect> caret() const;
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool accessibility_request(const AccessibilityRequest& request);
};

}
