#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/activity_bar.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/editor_groups.hpp>
#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/layout_state.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/pane_region_part.hpp>
#include <rmlui_visual/view_header.hpp>
#include <rmlui_visual/view_stack.hpp>
#include <rmlui_visual/visible_containers_tracker.hpp>
#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/workbench_contracts.hpp>
#include <rmlui_visual/workbench_layout.hpp>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

struct ContainerDescriptor {
    std::string id, title, activity_glyph;
    ViewArea default_area = ViewArea::PrimarySideBar;
    ContainerPolicy policy{};
    bool stacked = false;
    bool show_in_activity_bar = true;
    std::function<std::string()> badge{};
    std::string activity_group{};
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
    // Pure availability query for hosts that own an editor's close policy. Fixed editors never close from the UI.
    std::function<bool()> can_close;
    // Editor-area views: the title is a document's own name, so its tab shows it untranslated.
    bool document_title = false;
};

enum class EditorClose { Tab, Selected, Others, ToRight, Saved, All };

struct EditorCloseAction {
    EditorClose action;
    const char* id;
    const char* title;
};

inline constexpr EditorCloseAction editor_close_actions[]{
    {EditorClose::Others, "close-others", message("Close Others")},
    {EditorClose::ToRight, "close-right", message("Close to the Right")},
    {EditorClose::Saved, "close-saved", message("Close Saved")},
    {EditorClose::All, "close-all", message("Close All")},
};

// A nonempty primary names a registered editor whose document survives closing any of its tabs.
// Disposable copies can be recreated by the live primary; the workbench never retains a view or callback.
struct RetainedEditor {
    std::string_view primary;
    bool dirty = false;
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

        bool matches(const ContextKeyService& context) const {
            return !when_clause || when_clause->evaluate(context);
        }
    };
    // The tab whose context menu holds the Quick Pick, and the Quick Pick session the menu opened.
    struct TabMenu {
        std::size_t group = 0;
        std::string tab;
        std::uint64_t session = 0, registration = 0;
        const Workbench* workbench = nullptr;
    };

    ViewLayout& layout_;
    ActionRegistry& actions_;
    ContextKeyService& context_;
    std::optional<std::size_t> host_editor_group_count_;
    std::optional<bool> host_editor_has_document_;
    Extensions* extensions_ = nullptr;

    ActivityBar activity_;
    std::array<PaneRegionPart, dock_area_count> regions_;
    LayoutStateModel layout_state_;
    VisibleContainersTracker tracker_;
    HorizontalActivityBarMode horizontal_bar_mode_ = HorizontalActivityBarMode::ExternalStrip;
    std::map<std::string, std::unique_ptr<ViewStack>, std::less<>> stacks_;
    std::map<std::string, RegisteredView, std::less<>> views_;
    std::set<std::string, std::less<>> mounted_collections_;
    std::uint64_t next_registration_ = 0;
    std::vector<ContainerDescriptor> containers_;
    std::vector<std::string> location_keys_;  // In step with containers_.
    std::map<std::string, std::string, std::less<>> activity_actions_;
    WorkbenchLayout last_layout_{Rect{}};
    std::string pending_focus_view_;
    bool pending_tab_focus_ = false, pending_content_focus_ = false;
    std::array<std::string, dock_area_count> presented_views_;  // The selected view of each part in the last frame.
    // What had the keyboard when Zen Mode hid it: a control of the workbench, or else the view of a mounted pane.
    std::string zen_control_, zen_view_;
    bool zen_presented_ = false;
    float last_scale_ = 1.f;
    bool blocked_ = false;
    bool layout_actions_registered_ = false;
    ViewHeader::Translate translate_;
    EditorGroups<std::string> editors_;
    std::vector<std::pair<std::size_t, Rect>> editor_groups_;
    Rect editor_area_{}, viewport_{};
    std::size_t editor_mounts_ = 0;
    bool editors_placed_ = false;
    struct ContainerBadge {
        std::string text;
        bool alert = false;
    };
    std::map<std::string, ContainerBadge, std::less<>> container_badges_;
    std::vector<std::string> unhandled_commands_;
    std::optional<TabMenu> tab_menu_;
    PinnedTabSizing pinned_sizing_ = PinnedTabSizing::Normal;
    bool pinned_row_ = false, dim_inactive_ = false;
    bool hide_single_editor_tab_ = false;
    bool defer_editor_open_ = false;
    struct SashRollback {
        std::string id;
        float fraction = 0.f;
        std::optional<Grid> grid;
    };
    std::optional<SashRollback> sash_rollback_;
    struct DetachedEditor {
        std::size_t group, position;
        bool pinned, locked, maximized;
        std::optional<Grid> split;
        std::string companion;
        bool dirty = false;
    };
    std::map<std::string, DetachedEditor, std::less<>> detached_;
    struct EditorRegistration {
        std::string id;
        std::uint64_t registration = 0;
    };
    struct CloseTarget {
        EditorRegistration view, companion, source;
        bool recoverable = false;
    };
    struct ClosedEditor {
        EditorRegistration view, source;
        std::size_t group, position;
        bool pinned, locked;
        std::optional<Grid> split;
    };
    std::deque<ClosedEditor> closed_;
    std::function<RetainedEditor(std::string_view)> retained_editor_;
    std::function<bool(std::string_view)> can_float_;
    std::function<void(std::string_view, EditorWindowRequest)> float_editor_;
    struct EditorVisits {
        std::deque<std::string> back, forward;
        std::vector<std::string> recent;
        std::string current;

        void promote();
        void visit(const std::string& id, bool cycling = false);
        void forget(const std::string& id);
        bool can_step(int direction) const;
        bool step(int direction);
    } visits_;

    void select_editor(bool request_keyboard = true);
    std::optional<std::string> copy_editor(std::string_view view, bool restoring = false);
    bool editor_closable(const std::string& id) const;
    bool close_targets(std::string_view view, EditorClose action, std::vector<CloseTarget>* targets) const;
    bool apply_editor_close(std::string_view view, EditorClose action, bool remember);
    bool can_reopen(const ClosedEditor& saved) const;
    void forget_closed_editor(std::string_view view, std::uint64_t restoring_source = 0);
    void finish_editor_close(const std::string& id, std::uint64_t registration = 0);

    // Reports a click on a container's activity icon as its mapped action. The click itself is unchanged.
    template <class Handler>
    void report_activity(std::string_view container, Handler&& handler) {
        const auto action = activity_actions_.find(container);
        const bool mapped = action != activity_actions_.end();
        observe_action(mapped ? actions_.observer() : nullptr, mapped ? action->second : std::string_view{},
            ActionTrigger::Click, std::forward<Handler>(handler));
    }
    // Returns the view whose mounted pane had the keyboard and is hidden now, if any.
    std::string_view notify_visibility(const Workbench& workbench);
    bool editor_view(std::string_view id) const;
    void place_tab_menu(Workbench& workbench);
    bool single_editor_tab_hidden() const;
    void flush_editor_focus(Workbench& workbench, bool tabless);
    void dispatch_editors(Workbench& workbench);

public:
    WorkbenchController(ViewLayout& layout, ActionRegistry& actions, ContextKeyService& context,
        Extensions* extensions = nullptr, std::string panel_actions_surface = {});

    void register_container(ContainerDescriptor container);
    void register_view(ViewPaneDescriptor view);
    bool unregister_view(std::string_view id);

    void register_layout_actions(std::string_view layout_menu_surface = "view.layout",
        std::string_view palette_surface = "palette", const std::function<bool()>& is_blocked = {});
    // A host can keep its local commands in a separate namespace and list the same choices in Customize Layout.
    void register_layout_actions(std::string_view layout_menu_surface, std::string_view palette_surface,
        const std::function<bool()>& is_blocked, std::string_view id_prefix, std::string_view customize_surface);

    ActivityBar& activity_bar() { return activity_; }
    const ActivityBar& activity_bar() const { return activity_; }
    PaneRegionPart& region(ViewArea area);
    const PaneRegionPart& region(ViewArea area) const;
    ViewHeader& header(ViewArea area);
    const ViewHeader& header(ViewArea area) const;
    ContextKeyService& context_keys() { return context_; }
    const ContextKeyService& context_keys() const { return context_; }
    LayoutStateModel& layout_state() { return layout_state_; }
    const LayoutStateModel& layout_state() const { return layout_state_; }
    const VisibleContainersTracker& tracker() const { return tracker_; }
    ViewLayoutRegistryView view_registry() const { return ViewLayoutRegistryView{layout_}; }
    LayoutStateView layout_state_view() const { return LayoutStateView{layout_, layout_state_}; }
    void set_horizontal_activity_bar_mode(HorizontalActivityBarMode mode) { horizontal_bar_mode_ = mode; }
    HorizontalActivityBarMode horizontal_activity_bar_mode() const { return horizontal_bar_mode_; }

    // Dynamic per-container ViewStack management (replaces fixed-size arrays).
    ViewLayout& layout() { return layout_; }
    const ViewLayout& layout() const { return layout_; }
    ViewStack& stack_for(std::string_view container_id);
    void hide_unused_stacks(Workbench& workbench, const std::set<std::string_view>& presented);
    bool input_stacks(Workbench& workbench, const Input& input, int keyboard_resize, bool blocked);
    void dispatch_stacks(Workbench& workbench);
    bool stack_resizing() const;
    bool stack_sash_contains(float x, float y) const;
    std::string_view focused_stack_view(const Workbench& workbench) const;
    std::string_view stack_tab_to_body(const Workbench& workbench) const;
    bool focus_stack_view(Workbench& workbench, std::string_view view) const;
    bool focus_stack_view(Workbench& workbench, std::string_view view, FocusOrigin origin) const;

    // The editor keys describe editors(). A host that draws its own editors passes their group count and document state
    // instead, which present() then keeps.
    void sync_context_keys(const Workbench* workbench = nullptr, std::string_view focused_view = {},
        std::optional<std::size_t> editor_group_count = {}, std::optional<bool> editor_has_document = {},
        bool modal_open = false);
    // Only modalOpen. Input can open or close a dialog after present(), so sync this before reading a command's status.
    void sync_modal_key(const Workbench* workbench, bool modal_open);

    // A temporary editor-only presentation does not change the portable layout shared with other hosts.
    void set_editor_only(bool enabled) { layout_state_.set_editor_only(enabled); }
    bool editor_only() const { return layout_state_.editor_only(); }
    bool enter_zen_mode() { return layout_state_.enter_zen(layout_); }
    bool exit_zen_mode() { return layout_state_.exit_zen(layout_); }
    bool zen_mode() const { return layout_state_.zen_active(); }
    bool chrome_suppressed() const { return layout_state_.chrome_suppressed(); }
    ActivityBarPosition toggle_activity_bar_visibility();
    bool should_show_external_rail() const;
    bool should_show_inline_bar() const;

    // Full managed region presentation, input, and dispatch for pure-RmlUi hosts (e.g. Notes).
    void set_container_badge(std::string_view container_id, std::string badge, bool alert = false);
    void activate_activity(std::string_view id, const std::vector<ActivityDestination>& contributed = {});
    // Maps container IDs to the action IDs that the registry's observer sees when their activity icons are clicked.
    void set_activity_actions(std::map<std::string, std::string, std::less<>> actions) {
        activity_actions_ = std::move(actions);
    }
    // Dock selects and expands the destination, reopening a withdrawn provider if needed.
    // Close withdraws the provider without losing its placement or closing individual views.
    bool can_dock_container(std::string_view id, ViewArea area) const;
    bool dock_container(std::string_view id, ViewArea area);
    bool can_close_container(std::string_view id) const;
    bool close_container(std::string_view id);
    bool show_area(ViewArea area);
    bool toggle_area(ViewArea area);
    ActionStatus area_status(ViewArea area, bool blocked = false) const;
    WorkbenchLayout present(Workbench& workbench, const Frame& frame, WorkbenchInsets insets,
        const ViewHeader::Translate& translate = {}, bool show_sidebars = true,
        bool finish_collections = false);
    bool input(Workbench& workbench, const Input& input, int stack_resize = 0);
    void dispatch(Workbench& workbench);
    std::vector<std::string> take_unhandled_commands();

    WorkbenchRegion focus_region(const Workbench& workbench,
        const std::function<WorkbenchRegion()>& host_fallback = {}) const;
    std::string_view focused_view(const Workbench& workbench) const;
    // A closed dock pane can still be revealed. A replacement using its ID has a different registration.
    std::optional<std::uint64_t> available_view_registration(std::string_view id) const;
    bool cycle_focus(Workbench& workbench, int step,
        const std::function<bool(WorkbenchRegion)>& host_focus = {});

    void request_focus(std::string_view view) {
        if (!view.empty() && layout_.has_view(view)) layout_state_.prefer_sidebar(layout_.area(view));
        pending_focus_view_ = view;
        pending_tab_focus_ = pending_content_focus_ = false;
    }
    std::string_view pending_focus() const { return pending_focus_view_; }
    void flush_pending_focus(Workbench& workbench);
    // The logical splits used for resizing. present() returns the pixel-aligned content slots.
    const WorkbenchLayout& last_layout() const { return last_layout_; }

    // Views registered with ViewArea::Editor stay out of the ViewLayout and open as tabs in editor groups that the
    // controller owns, in an unlocked group when open_by_default is set. They ignore when, collection, container and
    // move_targets. Their tabs are not persisted and are not part of ViewLayout::serialize(). unregister_view()
    // closes a view's tab, reports on_visibility_changed(false) when it showed, and does not run on_close. When an
    // editor view's on_focus returns true, the view took keyboard focus in the host's content, and the controller
    // clears the workbench's focus. Navigating the strip and moving tabs instead keep focus on the selected tab.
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
    // Show both tabs and focus view. If already in separate groups, reposition the group without reopening its tabs.
    bool open_editor_beside(std::string_view view, std::string_view beside, SplitDirection direction);
    bool preview_editor(std::string_view view);
    bool keep_editor(std::string_view view);
    bool set_editor_dirty(std::string_view view, bool dirty);
    bool select_all_editors();
    bool close_selected_editors(std::string_view view);
    // Closes the view's tab and runs its on_close.
    bool close_editor(std::string_view view);
    // Roll back a failed split or window operation, releasing the copy without recording a user closure.
    bool discard_editor_copy(std::string_view view);
    // Bulk closes are group-local and preserve pins and unretained changes. Saved also keeps retained changes.
    bool can_close_editors(std::string_view view, EditorClose action) const;
    bool close_editors(std::string_view view, EditorClose action);
    void set_retained_editor_provider(std::function<RetainedEditor(std::string_view)> provider);
    bool can_reopen_closed_editor() const;
    bool reopen_closed_editor();
    // The host calls this when replacing the document or workspace behind existing registrations.
    void clear_closed_editors();
    // Splits the view's group, moving the view out, or through duplicate when the view is its group's only tab.
    bool split_editor(std::string_view view, SplitDirection direction);
    const EditorGroups<std::string>& editors() const { return editors_; }
    std::string_view editor_title(std::string_view view) const;
    // New copies are untargeted opens, unlike open_editor() and split_editor().
    bool can_duplicate_editor(std::string_view view) const;
    bool duplicate_editor(std::string_view view);
    std::optional<std::string> duplicate_editor_here(std::string_view view, bool preview = false);
    bool split_editor_in_group(std::string_view view);
    bool join_editor_in_group(std::string_view view);
    bool focus_editor_group(std::size_t group);
    std::optional<std::size_t> adjacent_editor_group(SplitDirection direction) const;
    // Content presses and focus events already transfer keyboard focus in the host.
    void activate_editor_at(float x, float y);
    bool move_editor(std::string_view view, int step, bool between_groups);
    bool pin_editor(std::string_view view, bool pinned);
    bool set_editor_locked(std::size_t group, bool locked);
    bool set_editor_maximized(bool value);
    void reset_editor_sizes() { editors_.reset_sizes(); }
    const Grid& editor_sizes() const { return editors_.grid(); }
    bool restore_editor_sizes(const Grid& saved) { return editors_.restore_sizes(saved); }
    void set_editor_appearance(PinnedTabSizing sizing, bool pinned_row, bool dim_inactive);
    // A lone fixed editor can replace its tab with its own focusable content. Splits and tab state still show.
    void set_hide_single_editor_tab(bool hide) { hide_single_editor_tab_ = hide; }
    const std::vector<std::string>& recent_editors() const { return visits_.recent; }
    bool cycle_editor(int direction);
    void end_editor_cycle() { visits_.promote(); }
    bool can_navigate_editor(int direction) const { return visits_.can_step(direction); }
    bool navigate_editor(int direction);
    // Detached editors keep their registration, but their host supplies layout and focus until docking.
    bool detach_editor(std::string_view view);
    bool editor_detached(std::string_view view) const;
    void set_editor_window_handler(std::function<bool(std::string_view)> can_float,
            std::function<void(std::string_view, EditorWindowRequest)> request) {
        can_float_ = std::move(can_float);
        float_editor_ = std::move(request);
    }
    bool dock_editor(std::string_view view);
    // True while a tab's context menu holds the Quick Pick. Meanwhile the host neither places the Quick Pick nor
    // takes its result.
    bool editor_menu_open() const;
};

}
