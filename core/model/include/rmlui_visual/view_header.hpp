#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/views.hpp>
#include <functional>

namespace rmlui_visual {

// Title is a label, never a control: it names the active container in a primary side bar's title row.
enum class ViewHeaderAction { Container, View, Menu, Collapse, Earlier, Later, Move, Reset, Command, Overflow, ContextCommand, StackSection, EditorClose, Title };

std::string view_header_id(ViewHeaderAction action, std::string_view target);

struct ViewHeaderItem {
    std::string id, title;
    std::string glyph;
    std::string disabled_reason;
    unsigned row;
    bool selected = false, enabled = true;
    bool draggable = true;
    bool expanded = true;
    bool editor = false;
    bool pinned = false;
    bool dirty = false;
    // An entry of the view menu. The workbench shows it in a popup under the selected Menu item, not in the row.
    bool menu_entry = false;
    // The first section of a stack draws no separator above it, as VS Code's first pane does not.
    bool first_section = false;
private:
    ViewHeaderAction action;
    std::string target, single_view_;
    friend class ViewHeader;
    friend std::string_view view_tab_target(const std::vector<ViewHeaderItem>&, std::string_view);
public:
    ViewHeaderItem(ViewHeaderAction action, std::string_view target, std::string title,
        unsigned row, bool selected = false, bool enabled = true);
    bool stack_section() const { return action == ViewHeaderAction::StackSection; }
    std::string_view view_tab() const { return !editor && (action == ViewHeaderAction::View || stack_section()) ? target : std::string_view{}; }
    std::string_view editor_tab() const { return editor && action == ViewHeaderAction::View ? target : std::string_view{}; }
    std::string_view editor_close() const { return action == ViewHeaderAction::EditorClose ? target : std::string_view{}; }
    std::string_view container_tab() const { return action == ViewHeaderAction::Container ? target : std::string_view{}; }
    // The only visible view of a container tab's container. The tab stands for that view, which has no tab of its own.
    std::string_view single_view() const { return action == ViewHeaderAction::Container ? single_view_ : std::string_view{}; }
    bool is_menu() const { return action == ViewHeaderAction::Menu || is_overflow(); }
    bool is_overflow() const { return action == ViewHeaderAction::Overflow; }
    bool is_command() const { return action == ViewHeaderAction::Command; }
    bool is_order_action() const { return action == ViewHeaderAction::Earlier || action == ViewHeaderAction::Later; }
    bool is_title() const { return action == ViewHeaderAction::Title; }
};

std::vector<ViewHeaderItem> mounted_view_tabs(const ViewLayout& layout,
    const std::vector<std::string_view>& members, std::string_view selected,
    const std::function<std::string(std::string_view)>& translate = {}, bool blocked = false);
std::string_view view_tab_target(const std::vector<ViewHeaderItem>& tabs, std::string_view command);
std::string view_mount_control_id(std::string_view mount, std::string_view command);

// One header mounts the containers and active view in one workbench region as one title row, as VS Code's parts do.
// A primary side bar names its active container while the activity bar is on the side and shows its containers as
// icons otherwise; a panel or secondary side bar shows them as text tabs. The view menu's entries follow the row.
// Its host renders the body identified by content_view(). Region actions can
// come from the same registry as the host's menus and shortcuts.
class ViewHeader {
    ViewLayout& layout_;
    ViewArea area_;
    const ActionRegistry* actions_;
    std::string surface_, options_for_;
    std::function<ActionContext(std::string_view)> context_;
    std::function<std::string(std::string_view)> container_glyph_;
    std::vector<ActionTarget> menu_actions_;
    std::vector<ViewHeaderItem> items_;

public:
    using Translate = std::function<std::string(std::string_view)>;

    ViewHeader(ViewLayout& layout, ViewArea area, const ActionRegistry* actions = nullptr,
        std::string region_actions = {}, std::function<ActionContext(std::string_view)> context = {});
    // Supplies the glyph of a container's icon tab, such as its activity bar glyph. An empty glyph shows the title.
    void use_container_glyphs(std::function<std::string(std::string_view)> glyph) { container_glyph_ = std::move(glyph); }
    ViewArea area() const { return area_; }
    const std::vector<ViewHeaderItem>& present(const Translate& translate = {}, bool blocked = false);
    const std::vector<ViewHeaderItem>& items() const { return items_; }
    void dismiss_options() { options_for_.clear(); menu_actions_.clear(); }
    bool invoke(std::string_view id);
    std::string_view content_view() const;
};

}
