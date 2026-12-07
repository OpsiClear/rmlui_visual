#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/activity_bar.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/editor_groups.hpp>
#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/view_header.hpp>
#include <rmlui_visual/view_stack.hpp>
#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/workbench_layout.hpp>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

struct ContainerDescriptor {
    std::string id, title, activity_glyph;
    ViewArea default_area = ViewArea::PrimarySideBar;
    ContainerPolicy policy{};
    bool stacked = false;
    bool show_in_activity_bar = true;
};

struct ViewPaneDescriptor {
    std::string id, container, title, when;
    ViewArea default_area = ViewArea::PrimarySideBar;
    std::vector<std::string> move_targets;
    bool open_by_default = true;
    bool fixed_container = false;
    std::function<std::shared_ptr<const CollectionSnapshot>()> collection;
    std::function<void(const Rect&)> on_layout;
    std::function<void(const CollectionInteraction&)> on_interaction;
    std::function<void(bool)> on_visibility_changed;
    std::function<bool()> on_focus;
    // Editor-area views: registers a copy of this view and returns its ID, or nothing when it cannot. Split Right
    // and Split Down open the copy beside the original.
    std::function<std::optional<std::string>()> duplicate;
    // Editor-area views: runs after the view's tab closed. A copy made by duplicate unregisters itself here.
    // unregister_view() closes the tab without running it.
    std::function<void()> on_close;
};

// Unified VS Code-style part/container/view-pane lifecycle manager.
// Manages declarative registrations, dynamic per-container ViewStacks,
// context key synchronization, region layout actions, and focus routing.
class WorkbenchController {
    struct RegisteredView {
        ViewPaneDescriptor descriptor;
        std::optional<WhenClause> when_clause;
        bool last_visible = false;
        std::uint64_t registration = 0;
    };
    // The tab whose context menu holds the Quick Pick, and the Quick Pick session the menu opened.
    struct TabMenu {
        std::size_t group = 0;
        std::string tab;
        std::uint64_t session = 0;
        const Workbench* workbench = nullptr;
    };

    ViewLayout& layout_;
    ActionRegistry& actions_;
    ContextKeyService& context_;
    std::size_t last_editor_group_count_ = 1;
    bool last_editor_has_document_ = false;
    Extensions* extensions_ = nullptr;

    ActivityBar activity_;
    ViewHeader primary_header_;
    ViewHeader secondary_header_;
    ViewHeader panel_header_;
    std::map<std::string, std::unique_ptr<ViewStack>, std::less<>> stacks_;
    std::map<std::string, RegisteredView, std::less<>> views_;
    std::uint64_t next_registration_ = 0;
    std::vector<ContainerDescriptor> containers_;
    WorkbenchLayout last_layout_{Rect{}};
    std::string pending_focus_view_;
    std::string_view primary_mount_ = "primary";
    std::string_view secondary_mount_ = "secondary";
    std::string_view panel_mount_ = "";
    float last_scale_ = 1.f;
    bool blocked_ = false;
    bool layout_actions_registered_ = false;
    ViewHeader::Translate translate_;
    EditorGroups<std::string> editors_;
    std::vector<std::pair<std::size_t, Rect>> editor_groups_;
    Rect editor_area_{}, viewport_{};
    std::size_t editor_mounts_ = 0;
    bool editors_placed_ = false;
    std::optional<TabMenu> tab_menu_;

    void notify_visibility();
    bool editor_view(std::string_view id) const;
    void closed_editors(const std::vector<std::string>& before);
    void place_tab_menu(Workbench& workbench);
    void flush_editor_focus(Workbench& workbench);
    void dispatch_editors(Workbench& workbench);

public:
    WorkbenchController(ViewLayout& layout, ActionRegistry& actions, ContextKeyService& context,
        Extensions* extensions = nullptr, std::string panel_actions_surface = {});

    void register_container(ContainerDescriptor container);
    void register_view(ViewPaneDescriptor view);
    bool unregister_view(std::string_view id);

    void register_layout_actions(std::string_view layout_menu_surface = "view.layout",
        std::string_view palette_surface = "palette", const std::function<bool()>& is_blocked = {});

    ActivityBar& activity_bar() { return activity_; }
    const ActivityBar& activity_bar() const { return activity_; }
    ViewHeader& header(ViewArea area);
    const ViewHeader& header(ViewArea area) const;

    // Dynamic per-container ViewStack management (replaces fixed-size arrays).
    ViewStack& stack_for(std::string_view container_id);
    void hide_unused_stacks(Workbench& workbench, const std::set<std::string_view>& presented);
    bool input_stacks(Workbench& workbench, const Input& input, int keyboard_resize, bool blocked);
    void dispatch_stacks(Workbench& workbench);
    bool stack_resizing() const;
    std::string_view focused_stack_view(const Workbench& workbench) const;
    std::string_view stack_tab_to_body(const Workbench& workbench) const;
    bool focus_stack_view(Workbench& workbench, std::string_view view) const;

    void sync_context_keys(const Workbench* workbench = nullptr, std::string_view focused_view = {},
        std::size_t editor_group_count = 1, bool editor_has_document = false, bool modal_open = false);

    // Full managed region presentation, input, and dispatch for pure-RmlUi hosts (e.g. Notes).
    WorkbenchLayout present(Workbench& workbench, const Frame& frame, WorkbenchInsets insets,
        const ViewHeader::Translate& translate = {}, bool show_sidebars = true,
        bool finish_collections = false);
    bool input(Workbench& workbench, const Input& input, int stack_resize = 0);
    void dispatch(Workbench& workbench);

    WorkbenchRegion focus_region(const Workbench& workbench,
        const std::function<WorkbenchRegion()>& host_fallback = {}) const;
    std::string_view focused_view(const Workbench& workbench) const;
    bool cycle_focus(Workbench& workbench, int step,
        const std::function<bool(WorkbenchRegion)>& host_focus = {});

    void request_focus(std::string_view view) { pending_focus_view_ = view; }
    std::string_view pending_focus() const { return pending_focus_view_; }
    void flush_pending_focus(Workbench& workbench);
    const WorkbenchLayout& last_layout() const { return last_layout_; }

    // Views registered with ViewArea::Editor stay out of the ViewLayout and open as tabs in editor groups that the
    // controller owns, in the focused group when open_by_default is set. They ignore when, collection, container and
    // move_targets. Their tabs are not persisted and are not part of ViewLayout::serialize(). unregister_view()
    // closes a view's tab, reports on_visibility_changed(false) when it showed, and does not run on_close. When an
    // editor view's on_focus returns true, the view took keyboard focus in the host's content, and the controller
    // clears the workbench's focus.
    // place_editors() lays them out inside area, in logical coordinates: a tab strip per group, sashes between
    // groups, and each selected view's body through on_layout. Call it after present(), whose scale, blocked state
    // and translate it uses, either before or after dispatch(); that translate must stay valid through dispatch().
    // Called after, dispatch() acts on the groups that the previous frame placed, which are the ones the user saw,
    // and each view's on_layout sees the frame's gestures in the same frame; the tab menu may then be placed twice on
    // the frame that opens it. Hosts that draw their own editors never call it, and then dispatch() leaves editor tab
    // gestures to them. On a frame that calls it, or that follows one that did, dispatch() drains every editor tab
    // gesture, so the host draws no editor tab strips of its own.
    void place_editors(Workbench& workbench, const Rect& area);
    // Opens the view's tab in the focused group, or selects it where it is open.
    bool open_editor(std::string_view view);
    // Closes the view's tab and runs its on_close.
    bool close_editor(std::string_view view);
    // Splits the view's group, moving the view out, or through duplicate when the view is its group's only tab.
    bool split_editor(std::string_view view, SplitDirection direction);
    const EditorGroups<std::string>& editors() const { return editors_; }
    // True while a tab's context menu holds the Quick Pick. Meanwhile the host neither places the Quick Pick nor
    // takes its result.
    bool editor_menu_open() const;
};

}
