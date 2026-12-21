#pragma once

#include <rmlui_visual/views.hpp>
#include <rmlui_visual/workbench_contracts.hpp>

#include <array>

namespace rmlui_visual {

struct ZenSnapshot {
    bool active = false;
    std::array<bool, dock_area_count> area_collapsed{true, true, true};
    ActivityBarPosition activity_bar_position = ActivityBarPosition::Hidden;
};

class LayoutStateModel {
    ActivityBarPosition remembered_bar_position_ = ActivityBarPosition::Side;
    SideBarPreference sidebar_preference_ = SideBarPreference::Automatic;
    ZenSnapshot zen_{};
    bool editor_only_ = false;

public:
    LayoutStateModel() = default;
    explicit LayoutStateModel(ActivityBarPosition initial_bar_position);

    void remember_activity_bar_position(ActivityBarPosition position);
    void sync_from(const ViewLayout& layout);
    ActivityBarPosition remembered_activity_bar_position() const { return remembered_bar_position_; }

    SideBarPreference sidebar_preference() const { return sidebar_preference_; }
    void set_sidebar_preference(SideBarPreference choice) { sidebar_preference_ = choice; }
    void prefer_sidebar(ViewArea area) {
        if (area == ViewArea::PrimarySideBar) sidebar_preference_ = SideBarPreference::Primary;
        else if (area == ViewArea::SecondarySideBar) sidebar_preference_ = SideBarPreference::Secondary;
    }

    void set_activity_bar_position(ViewLayout& layout, ActivityBarPosition position);
    ActivityBarPosition toggle_activity_bar_visibility(ViewLayout& layout);

    void set_editor_only(bool enabled) { editor_only_ = enabled; }
    bool editor_only() const { return editor_only_; }

    bool enter_zen(const ViewLayout& layout);
    bool exit_zen(ViewLayout& layout);
    bool zen_active() const { return zen_.active; }
    const ZenSnapshot& zen_snapshot() const { return zen_; }

    bool chrome_suppressed() const { return editor_only_ || zen_.active; }
    ActivityBarPosition effective_activity_bar_position(const ViewLayout& layout) const;
};

class LayoutStateView final : public ILayoutStateView {
    const ViewLayout& layout_;
    const LayoutStateModel& state_;

public:
    LayoutStateView(const ViewLayout& layout, const LayoutStateModel& state)
        : layout_(layout), state_(state) {}

    ActivityBarPosition activity_bar_position() const override {
        return state_.effective_activity_bar_position(layout_);
    }
    ActivityBarPosition remembered_activity_bar_position() const override {
        return state_.remembered_activity_bar_position();
    }
    SideBarPosition sidebar_position() const override {
        return layout_.sidebar_position();
    }
    PanelPosition panel_position() const override {
        return layout_.panel_position();
    }
    PanelAlignment panel_alignment() const override {
        return layout_.panel_alignment();
    }
    bool zen_mode() const override {
        return state_.zen_active();
    }
    bool chrome_suppressed() const override {
        return state_.chrome_suppressed();
    }
};

} // namespace rmlui_visual
