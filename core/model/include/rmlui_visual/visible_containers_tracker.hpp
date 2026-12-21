#pragma once

#include <rmlui_visual/activity_bar.hpp>
#include <rmlui_visual/layout_state.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/workbench_contracts.hpp>

#include <array>
#include <cstddef>
#include <vector>

namespace rmlui_visual {

struct RegionOccupancy {
    ViewArea area = ViewArea::PrimarySideBar;
    std::size_t total_containers = 0;
    std::size_t populated_containers = 0;
    std::size_t open_views = 0;
    bool has_selection = false;
    bool visible = false;
    bool constrained = false;
};

struct ActivityBarPlan {
    ActivityBarPosition effective_position = ActivityBarPosition::Hidden;
    std::vector<ActivityItem> items;
    bool show_external_rail = false;
    bool show_horizontal_strip = false;
    bool show_inline_bar = false;
    bool primary_has_button = false;
};

class VisibleContainersTracker {
    std::array<RegionOccupancy, dock_area_count> occupancy_{};
    RegionOccupancy empty_occupancy_{};
    ActivityBarPlan last_activity_plan_{};

public:
    VisibleContainersTracker() = default;

    void reconcile(const ViewLayout& layout, bool chrome_suppressed = false);
    // Apply the actual workspace geometry without changing the saved selection.
    void present_sidebars(bool primary, bool secondary);
    const RegionOccupancy& occupancy(ViewArea area) const;

    bool has_views(const ViewLayout& layout, ViewArea area) const;
    bool has_open_views(const ViewLayout& layout, ViewArea area) const;
    bool panel_actions_allowed(const ViewLayout& layout, bool chrome_suppressed) const;

    std::size_t collapse_empty_regions(ViewLayout& layout);

    ActivityBarPlan compute_activity_bar_plan(const ViewLayout& layout, const ActivityBar& activity,
        const LayoutStateModel& state, HorizontalActivityBarMode horizontal_mode, bool show_sidebars,
        const std::vector<ActivityDestination>& contributed = {}) const;

    const ActivityBarPlan& plan_activity_bar(const ViewLayout& layout, const ActivityBar& activity,
        const LayoutStateModel& state, HorizontalActivityBarMode horizontal_mode, bool show_sidebars,
        const std::vector<ActivityDestination>& contributed = {});
    const ActivityBarPlan& last_activity_plan() const { return last_activity_plan_; }
};

} // namespace rmlui_visual
