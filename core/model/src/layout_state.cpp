#include <rmlui_visual/layout_state.hpp>

namespace rmlui_visual {

LayoutStateModel::LayoutStateModel(ActivityBarPosition initial_bar_position) {
    remember_activity_bar_position(initial_bar_position);
}

void LayoutStateModel::remember_activity_bar_position(ActivityBarPosition position) {
    if (!zen_.active && position != ActivityBarPosition::Hidden) {
        remembered_bar_position_ = position;
    }
}

void LayoutStateModel::sync_from(const ViewLayout& layout) {
    remember_activity_bar_position(layout.activity_bar_position());
}

void LayoutStateModel::set_activity_bar_position(ViewLayout& layout, ActivityBarPosition position) {
    if (zen_.active) return;
    remember_activity_bar_position(position);
    layout.set_activity_bar_position(position);
}

ActivityBarPosition LayoutStateModel::toggle_activity_bar_visibility(ViewLayout& layout) {
    const ActivityBarPosition current = layout.activity_bar_position();
    if (zen_.active) return current;
    if (current == ActivityBarPosition::Hidden) {
        layout.set_activity_bar_position(remembered_bar_position_);
        return remembered_bar_position_;
    }
    remember_activity_bar_position(current);
    layout.set_activity_bar_position(ActivityBarPosition::Hidden);
    return ActivityBarPosition::Hidden;
}

bool LayoutStateModel::enter_zen(const ViewLayout& layout) {
    if (zen_.active) return false;
    for (std::size_t i = 0; i < dock_area_count; ++i) {
        zen_.area_collapsed[i] = layout.collapsed(dock_areas[i]);
    }
    zen_.activity_bar_position = layout.activity_bar_position();
    remember_activity_bar_position(zen_.activity_bar_position);
    zen_.active = true;
    return true;
}

bool LayoutStateModel::exit_zen(ViewLayout& layout) {
    if (!zen_.active) return false;
    // Empty areas retain their expansion preference independently of provider availability.
    for (std::size_t i = 0; i < dock_area_count; ++i) {
        layout.set_collapsed(dock_areas[i], zen_.area_collapsed[i]);
    }
    layout.set_activity_bar_position(zen_.activity_bar_position);
    zen_ = {};
    return true;
}

ActivityBarPosition LayoutStateModel::effective_activity_bar_position(const ViewLayout& layout) const {
    return chrome_suppressed() ? ActivityBarPosition::Hidden : layout.activity_bar_position();
}

} // namespace rmlui_visual
