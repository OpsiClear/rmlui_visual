#include <rmlui_visual/visible_containers_tracker.hpp>

#include <utility>

namespace rmlui_visual {

void VisibleContainersTracker::reconcile(const ViewLayout& layout, bool chrome_suppressed) {
    for (std::size_t i = 0; i < dock_area_count; ++i) {
        const ViewArea area = dock_areas[i];
        RegionOccupancy stats{};
        stats.area = area;
        const auto containers = layout.containers(area);
        stats.total_containers = containers.size();
        for (const auto container : containers) {
            const auto views = layout.views(container);
            if (!views.empty()) ++stats.populated_containers;
            for (const auto view : views) {
                if (layout.open(view)) ++stats.open_views;
            }
        }
        stats.has_selection = !layout.selected(area).empty();
        stats.visible = !chrome_suppressed && stats.has_selection && !layout.collapsed(area);
        occupancy_[i] = stats;
    }
}

void VisibleContainersTracker::present_sidebars(bool primary, bool secondary) {
    const auto project = [&](ViewArea area, bool shown) {
        auto& stats = occupancy_[dock_area_index(area)];
        stats.constrained = stats.visible && !shown;
        stats.visible = stats.visible && shown;
    };
    project(ViewArea::PrimarySideBar, primary);
    project(ViewArea::SecondarySideBar, secondary);
    if (!primary) {
        last_activity_plan_.show_inline_bar = false;
        for (auto& item : last_activity_plan_.items) item.selected = false;
    }
}

const RegionOccupancy& VisibleContainersTracker::occupancy(ViewArea area) const {
    const std::size_t idx = dock_area_index(area);
    return idx < dock_area_count ? occupancy_[idx] : empty_occupancy_;
}

bool VisibleContainersTracker::has_views(const ViewLayout& layout, ViewArea area) const {
    for (const auto container : layout.containers(area)) {
        if (!layout.views(container).empty()) return true;
    }
    return false;
}

bool VisibleContainersTracker::has_open_views(const ViewLayout& layout, ViewArea area) const {
    for (const auto container : layout.containers(area)) {
        for (const auto view : layout.views(container)) {
            if (layout.open(view)) return true;
        }
    }
    return false;
}

bool VisibleContainersTracker::panel_actions_allowed(const ViewLayout& layout, bool chrome_suppressed) const {
    return !chrome_suppressed && has_views(layout, ViewArea::Panel) && !layout.selected(ViewArea::Panel).empty();
}

std::size_t VisibleContainersTracker::collapse_empty_regions(ViewLayout& layout) {
    std::size_t collapsed_count = 0;
    for (const ViewArea area : dock_areas) {
        if (!has_open_views(layout, area) && !layout.collapsed(area)) {
            layout.set_collapsed(area, true);
            ++collapsed_count;
        }
    }
    reconcile(layout, false);
    return collapsed_count;
}

ActivityBarPlan VisibleContainersTracker::compute_activity_bar_plan(const ViewLayout& layout,
        const ActivityBar& activity, const LayoutStateModel& state, HorizontalActivityBarMode horizontal_mode,
        bool show_sidebars, const std::vector<ActivityDestination>& contributed) const {
    ActivityBarPlan plan{};
    plan.effective_position = state.effective_activity_bar_position(layout);

    std::vector<ActivityItem> all_items = activity.present(contributed);
    plan.primary_has_button = !all_items.empty();

    const bool active = show_sidebars && !state.chrome_suppressed() && plan.primary_has_button;
    plan.show_external_rail = active && plan.effective_position == ActivityBarPosition::Side;
    plan.show_horizontal_strip = active && horizontal_activity_bar(plan.effective_position) &&
        horizontal_mode == HorizontalActivityBarMode::ExternalStrip;
    const bool primary_open = !layout.selected(ViewArea::PrimarySideBar).empty();
    plan.show_inline_bar = active && horizontal_activity_bar(plan.effective_position) &&
        horizontal_mode == HorizontalActivityBarMode::InlineHeader && primary_open;

    if (plan.show_external_rail || plan.show_horizontal_strip) {
        plan.items = std::move(all_items);
    }
    return plan;
}

const ActivityBarPlan& VisibleContainersTracker::plan_activity_bar(const ViewLayout& layout,
        const ActivityBar& activity, const LayoutStateModel& state, HorizontalActivityBarMode horizontal_mode,
        bool show_sidebars, const std::vector<ActivityDestination>& contributed) {
    last_activity_plan_ = compute_activity_bar_plan(
        layout, activity, state, horizontal_mode, show_sidebars, contributed);
    return last_activity_plan_;
}

} // namespace rmlui_visual
