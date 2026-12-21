#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

enum class ViewArea { PrimarySideBar, SecondarySideBar, Panel, Editor, Floating };
enum class PanelAlignment { FullWidth, EditorWidth, Left, Right };
enum class PanelPosition { Bottom, Left, Right, Top };
enum class ActivityBarPosition { Side, Top, Hidden, Bottom };
enum class SideBarPosition { Left, Right };
// Temporary choice when the workspace has room for only one sidebar.
enum class SideBarPreference { Automatic = -1, Neither, Primary, Secondary };

constexpr bool horizontal_panel(PanelPosition position) {
    return position == PanelPosition::Bottom || position == PanelPosition::Top;
}

constexpr bool horizontal_activity_bar(ActivityBarPosition position) {
    return position == ActivityBarPosition::Top || position == ActivityBarPosition::Bottom;
}

// Layout snapshots and the workbench's context keys share these names.
std::string_view panel_position_name(PanelPosition position);
std::string_view panel_alignment_name(PanelAlignment alignment);
std::string_view activity_bar_position_name(ActivityBarPosition position);
std::string_view sidebar_position_name(SideBarPosition position);

struct ContainerPlacement {
    std::string container;
    ViewArea area = ViewArea::PrimarySideBar;
    std::string anchor_container;
    bool after = false;
};

struct ViewContribution {
    std::string id;
    ViewArea default_area;
    bool open_by_default = true;
    std::string title;
    // A host can declare the containers that can mount this view. Its default
    // container is implicit. An empty list keeps ordinary container behavior.
    std::vector<std::string> move_targets;
    bool fixed_container = false;
};

struct ContainerPolicy {
    bool fixed_area = false;
    bool private_views = false;
    // Incoming views need to name this container in their move targets.
    bool explicit_members = false;
    bool sidebars_only = false;
    // The provider owns the group's membership and when its views are open.
    bool host_managed = false;
};

struct ContainerContribution {
    std::string id;
    ViewArea default_area;
    std::vector<std::string> views;
    std::string title;
    ContainerPolicy policy;
};

struct PanelSize {
    float fraction = .3f;
    bool maximized = false;

    float height(float available, float minimum_panel, float minimum_editor) const;
    void resize(float height, float available);
};

struct ViewPlacement {
    std::string view, container, anchor;
    bool after = false;
};

// Each loose view gets its own container. A container can provide tabs or a
// stack of views. The host maps the area and selection to its dock widgets.
class ViewLayout {
    static constexpr auto area_count = static_cast<std::size_t>(ViewArea::Floating) + 1;
    struct View {
        ViewContribution definition;
        std::size_t default_container, container, default_position;
        bool open;
        bool collapsed = false;
        float weight = 1.f;
    };
    struct Container {
        std::string id;
        ViewArea default_area, area;
        std::vector<std::size_t> views;
        std::optional<std::size_t> preferred;
        bool loose = false;
        std::string title;
        ContainerPolicy policy;
        bool available = true;
        bool stacked = false;
        bool default_stacked = false;
        bool allow_floating = false;
        bool allows_area(ViewArea destination) const;
        bool allows_dock(ViewArea destination) const;
    };
    struct Region {
        std::vector<std::size_t> containers;
        std::optional<std::size_t> selected;
        PanelSize extent;
        bool collapsed = false;
    };
    struct MissingContainer {
        std::string id, preferred;
        std::size_t area, position;
        std::vector<std::pair<std::size_t, std::string>> members;
        bool stacked = false;
    };
    struct MissingView {
        std::string id;
        bool open, collapsed;
        float weight = 1.f;
    };
    std::vector<View> views_;
    std::vector<Container> containers_;
    std::size_t contribution_revision_ = 0;
    std::array<Region, area_count> regions_{};
    PanelAlignment panel_alignment_ = PanelAlignment::FullWidth;
    PanelPosition panel_position_ = PanelPosition::Bottom;
    ActivityBarPosition activity_bar_position_ = ActivityBarPosition::Side;
    SideBarPosition sidebar_position_ = SideBarPosition::Left;
    std::array<std::string, area_count> missing_selection_{};
    std::vector<MissingContainer> missing_containers_;
    std::vector<MissingView> missing_views_;
    std::optional<std::size_t> find(std::string_view id) const;
    std::optional<std::size_t> find_container(std::string_view id) const;
    bool available(const View&) const;
    std::string_view preferred(const Container& container) const;
    std::optional<std::size_t> preferred_container(ViewArea area) const;
    bool accepts_view(const View&, std::size_t destination, bool interactive) const;
    std::size_t view_home_position(const View&) const;
    std::size_t container_home_position(std::size_t container) const;
    std::optional<std::size_t> placement_index(const ContainerPlacement&, bool capability = false) const;
    std::optional<std::size_t> placement_index(const ViewPlacement&) const;
    bool restore_snapshot(std::string_view serialized, bool preserve_managed);

public:
    explicit ViewLayout(std::vector<ViewContribution> views,
        const std::vector<ContainerContribution>& containers = {});

    // Registration preserves live placement and selection. Pass the new
    // contributions before restoring a saved layout for a newly opened host.
    void add_container(std::string id, ViewArea area, std::string title = {}, ContainerPolicy policy = {},
        bool stacked = false);
    void add_view(ViewContribution view, std::string_view container);
    // Remove the views declared by this container. Their portable layout IDs
    // remain dormant and can be recovered by a later contribution.
    bool remove_container(std::string_view id);
    // An unavailable container keeps its layout and selections for when its provider returns.
    bool set_container_available(std::string_view id, bool available);
    // A native host can opt into explicit floating windows without making
    // Floating a drop target or relaxing its docked placement policy.
    bool set_container_policy(std::string_view id, ContainerPolicy policy, bool allow_floating = false);
    std::size_t contribution_revision() const { return contribution_revision_; }
    bool container_available(std::string_view id) const;
    std::optional<ViewArea> container_area(std::string_view id) const;
    bool has_view(std::string_view id) const;
    bool view_available(std::string_view id) const;
    bool host_managed(std::string_view view) const;
    std::string_view view_title(std::string_view id) const;
    std::string_view container_title(std::string_view id) const;
    bool select_container(ViewArea area, std::string_view id);
    void reset();
    ViewArea area(std::string_view id) const;
    void place(std::string_view id, ViewArea area);
    bool move_container(std::string_view id, ViewArea area, std::optional<std::size_t> position = {});
    // User destinations are not drag slots. A withdrawn group can return to its saved
    // area; an available group must change areas. Provider lifecycle is independent.
    bool can_dock_container(std::string_view id, ViewArea area) const;
    bool can_close_container(std::string_view id) const;
    // Without an anchor this checks area eligibility, including the current area.
    bool can_place_container(const ContainerPlacement&) const;
    // A drop always requires a change, including an unanchored append.
    bool can_drop_container(const ContainerPlacement&) const;
    bool place_container(const ContainerPlacement&);
    bool can_move_view(std::string_view id, std::string_view container) const;
    std::vector<std::string_view> view_destinations(std::string_view id) const;
    std::string_view home_in(std::string_view id, ViewArea area) const;
    bool move_view(std::string_view id, std::string_view container, std::size_t position);
    // An empty anchor appends to the destination. Other anchors refer to a
    // sibling by ID, so placement cannot drift across a view refresh.
    bool can_place_view(const ViewPlacement&) const;
    bool place_view(const ViewPlacement&);
    bool can_reset_view_location(std::string_view id) const;
    void reset_view_location(std::string_view id);
    std::string_view container(std::string_view id) const;
    std::vector<std::string_view> containers(ViewArea area) const;
    std::vector<std::string_view> views(std::string_view container) const;
    std::vector<std::string_view> available_views() const;
    std::string_view preferred_view(std::string_view container) const;
    std::string_view selected_container(ViewArea area) const;
    void prefer(std::string_view id);
    void reveal(std::string_view id);
    std::string_view reveal_container(std::string_view id);
    void close(std::string_view id);
    bool open(std::string_view id) const;
    bool visible(std::string_view id) const;
    void set_view_collapsed(std::string_view id, bool collapsed);
    bool view_collapsed(std::string_view id) const;
    bool set_stacked(std::string_view container, bool stacked);
    bool stacked(std::string_view container) const;
    float stack_weight(std::string_view id) const;
    // Initialize whole stacks, including hidden members. Unspecified members
    // share the remainder; fully specified stacks normalize independently.
    // Invalid fractions throw std::invalid_argument without changing any stack.
    void set_stack_fractions(const std::map<std::string, double, std::less<>>& fractions);
    // Adjust a neighboring expanded pair while keeping their combined weight.
    bool resize_stack_pair(std::string_view first, std::string_view second, float fraction);

    void set_collapsed(ViewArea area, bool collapsed);
    bool collapsed(ViewArea area) const;
    std::string_view preferred(ViewArea area) const;
    std::string_view selected(ViewArea area) const;
    PanelSize& extent(ViewArea area);
    const PanelSize& extent(ViewArea area) const;
    PanelAlignment panel_alignment() const { return panel_alignment_; }
    void set_panel_alignment(PanelAlignment value) { panel_alignment_ = value; }
    PanelPosition panel_position() const { return panel_position_; }
    void set_panel_position(PanelPosition value) { panel_position_ = value; }
    ActivityBarPosition activity_bar_position() const { return activity_bar_position_; }
    void set_activity_bar_position(ActivityBarPosition value) { activity_bar_position_ = value; }
    SideBarPosition sidebar_position() const { return sidebar_position_; }
    void set_sidebar_position(SideBarPosition value) { sidebar_position_ = value; }

    // The one-line snapshot contains stable IDs and logical geometry. Restore
    // applies known contributions, retains missing IDs for a future restore,
    // and leaves the model intact on a parse error.
    std::string serialize() const;
    bool restore(std::string_view serialized);
    // User preferences can select active provider pages, not reopen or dismiss them.
    bool restore_user_layout(std::string_view serialized);
};

}
