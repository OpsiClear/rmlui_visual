#pragma once

#include <rmlui_visual/appearance_contract.hpp>
#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/grid.hpp>
#include <rmlui_visual/views.hpp>
#include <array>
#include <string_view>
#include <vector>

namespace rmlui_visual {

enum class WorkbenchRegion {
    ActivityBar, PrimarySideBar, EditorToolbar, Editor, SecondarySideBar, Panel, StatusBar, CommandBar, None
};

// The host measures its command bar and status bar. All sizes and bounds are
// in the same logical coordinates as Workbench placement and input.
struct WorkbenchInsets {
    float command_height = 0, activity_width = 0, status_height = 0;
    // A separate horizontal strip. Without one Top and Bottom use the primary header.
    float activity_height = 0;
    // Fixed-layout hosts may specify a logical sidebar admission width and
    // use minimum_editor for the canvas instead of responsive breakpoints.
    float fixed_sidebar_minimum = -1.f;
};

struct EditorDropTarget {
    SplitDirection direction = SplitDirection::Right;
    bool center = true;
    Rect preview;
};

struct WorkbenchLayout {
    Rect command_bar, activity_bar, status_bar;
    Rect work_area, dock_area, primary_sidebar, editor, secondary_sidebar, panel;
    SideBarPosition sidebar_position = SideBarPosition::Left;
    PanelPosition panel_position = PanelPosition::Bottom;
    ActivityBarPosition activity_position = ActivityBarPosition::Side;

    explicit WorkbenchLayout(Rect viewport, WorkbenchInsets insets = {});

    // Full VS Code-style region composition honoring ActivityBarPosition, SideBarPosition,
    // PanelPosition, and PanelAlignment.
    static WorkbenchLayout compose(Rect viewport, WorkbenchInsets insets, const ViewLayout& views,
        float scale, bool show_primary = true, bool show_secondary = true, bool show_panel = true,
        float minimum_editor = design::editor_minimum,
        bool compact = std::string_view(contract::density_default) == "compact",
        float text_size = contract::text_size_default,
        SideBarPreference preferred = SideBarPreference::Automatic);

    // Pixel widths fit within the work area. Saved fractions describe each
    // sidebar against the full work area; an absent fraction omits that slot.
    void place_sidebars(float primary_width, float secondary_width);
    void restore_sidebars(std::optional<float> primary_fraction, std::optional<float> secondary_fraction,
        SideBarPreference preferred = SideBarPreference::Automatic);

    // A native dock host may supply the editor's actual bounds before
    // measuring or placing an editor-width Panel.
    Rect panel_space(PanelAlignment alignment) const;
    void place_panel(PanelAlignment alignment, float height);
    Rect view_drop_area(ViewArea area, PanelAlignment alignment, float scale) const;

    // Interactive sashes for the composed primary sidebar, secondary sidebar, and panel.
    std::vector<SashDescriptor> sashes(const ViewLayout& views, float scale) const;
    bool apply_sash_delta(ViewLayout& views, std::string_view sash_id, float delta, float scale) const;

private:
    float scale_ = 1.f, fixed_sidebar_minimum_ = -1.f;
    float sidebar_budget_ = 0.f;
    float minimum_editor_ = design::editor_minimum;
    bool compact_ = std::string_view(contract::density_default) == "compact";
    float text_size_ = contract::text_size_default;
};

// The editor minimum is in unscaled units and includes its native toolbar.
float workbench_panel_height(const PanelSize& size, float available, float scale,
    float minimum_editor = design::editor_minimum,
    bool compact = std::string_view(contract::density_default) == "compact",
    float text_size = contract::text_size_default);
Rect workbench_view_body(Rect slot, float header_height);
std::array<Rect, 2> workbench_editor_columns(Rect editor, bool left, bool right, float scale);
EditorDropTarget workbench_editor_drop_target(Rect group_rect, float x, float y, bool allow_split = true);

// Try each region in order and skip those whose retained or native control
// can't receive focus. The host calls this only when no modal owns input.
template<class Focus>
bool cycle_workbench_focus(WorkbenchRegion current, int direction, Focus&& focus) {
    constexpr int count = static_cast<int>(WorkbenchRegion::None);
    if (!direction) return false;
    const int step = direction > 0 ? 1 : -1;
    int position = static_cast<int>(current);
    if (position == count) position = step > 0 ? count - 1 : 0;
    for (int i = 0; i < count; ++i) {
        position = (position + step + count) % count;
        if (focus(static_cast<WorkbenchRegion>(position))) return true;
    }
    return false;
}

}
