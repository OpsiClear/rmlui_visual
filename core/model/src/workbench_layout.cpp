#include <rmlui_visual/workbench_layout.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {

std::array<Rect, 2> workbench_editor_columns(Rect editor, bool left, bool right, float scale) {
    if (!left || !right) return {left ? editor : Rect{}, right ? editor : Rect{}};
    const float gap = std::clamp(4 * scale, 0.f, std::max(0.f, editor.width - 2));
    const float width = (editor.width - gap) / 2;
    return {Rect{editor.x, editor.y, width, editor.height},
            Rect{editor.x + width + gap, editor.y, editor.width - width - gap, editor.height}};
}

EditorDropTarget workbench_editor_drop_target(Rect group_rect, float x, float y, bool allow_split) {
    if (!allow_split || group_rect.width <= 0.f || group_rect.height <= 0.f)
        return {SplitDirection::Right, true, group_rect};
    const float rx = (x - group_rect.x) / group_rect.width;
    const float ry = (y - group_rect.y) / group_rect.height;
    constexpr float edge = 0.25f;
    float best = edge;
    std::optional<SplitDirection> dir;
    if (rx < best) { best = rx; dir = SplitDirection::Left; }
    if (1.f - rx < best) { best = 1.f - rx; dir = SplitDirection::Right; }
    if (ry < best) { best = ry; dir = SplitDirection::Up; }
    if (1.f - ry < best) { best = 1.f - ry; dir = SplitDirection::Down; }
    if (!dir) return {SplitDirection::Right, true, group_rect};
    Rect preview = group_rect;
    switch (*dir) {
    case SplitDirection::Left: preview.width *= 0.5f; break;
    case SplitDirection::Right: preview.x += preview.width * 0.5f; preview.width *= 0.5f; break;
    case SplitDirection::Up: preview.height *= 0.5f; break;
    case SplitDirection::Down: preview.y += preview.height * 0.5f; preview.height *= 0.5f; break;
    }
    return {*dir, false, preview};
}

namespace {
float nonnegative(float size) {
    return std::isfinite(size) && size > 0 ? size : 0;
}

constexpr float panel_minimum = 164.f;
constexpr float compact_panel_height = 72.f;
constexpr float panel_zoom_start = 1.5f, panel_zoom_end = 2.f;
constexpr float panel_minimum_share_limit = .45f;

// Match the default design metrics in shellLayoutState without depending on the renderer:
// inset tabs and sash, two tool rows, a summary, then a heading, two data rows and a scrollbar.
constexpr float panel_chrome = 32.f + 3 * 4.f + 6.f;
constexpr float readable_panel_height = panel_chrome + 2 * 35.f + (22.f + 4.f) + 3 * (22.f + 1.f) + 10.f;

float panel_height_floor(float available, float editor, float scale) {
    const float spare = available - editor;
    const float compact = compact_panel_height * scale;
    const float normal = std::clamp(spare * .5f, compact, panel_minimum * scale);
    if (scale <= panel_zoom_start) return normal;

    // Only borrow spare space beyond a compact strip for the editor. Short windows
    // keep the original split, and fitting the panel never rewrites its saved share.
    const float progress = std::min(1.f, (scale - panel_zoom_start) / (panel_zoom_end - panel_zoom_start));
    const float room = normal * (1 - progress) + (spare - compact) * progress;
    return std::max(normal, std::min({room, available * panel_minimum_share_limit, readable_panel_height * scale}));
}

float sidebar_width(std::optional<float> fraction, float full_width, float remaining) {
    if (!fraction) return 0;
    return std::clamp(nonnegative(*fraction) * full_width, remaining * .1f, remaining * .43f);
}
void exclude_panel(Rect& rect, const Rect& panel, bool top) {
    if (top) {
        const float removed = std::clamp(panel.y + panel.height - rect.y, 0.f, rect.height);
        rect.y += removed;
        rect.height -= removed;
    } else {
        rect.height = std::clamp(panel.y - rect.y, 0.f, rect.height);
    }
}
}

WorkbenchLayout::WorkbenchLayout(Rect viewport, WorkbenchInsets insets) {
    const float width = nonnegative(viewport.width), height = nonnegative(viewport.height);
    const float top = std::min(nonnegative(insets.command_height), height);
    const float status = std::min(nonnegative(insets.status_height), height - top);
    const float activity = std::min(nonnegative(insets.activity_width), width);
    const float main_height = height - top - status;
    command_bar = {viewport.x, viewport.y, width, top};
    status_bar = {viewport.x, viewport.y + height - status, width, status};
    activity_bar = {viewport.x, viewport.y + top, activity, main_height};
    work_area = {viewport.x + activity, viewport.y + top, width - activity, main_height};
    dock_area = editor = work_area;
}

WorkbenchLayout WorkbenchLayout::compose(Rect viewport, WorkbenchInsets insets, const ViewLayout& views,
        float scale, bool show_primary, bool show_secondary, bool show_panel, float minimum_editor) {
    const float width = nonnegative(viewport.width), height = nonnegative(viewport.height);
    const float top = std::min(nonnegative(insets.command_height), height);
    const float status = std::min(nonnegative(insets.status_height), height - top);
    const float main_height = height - top - status;

    WorkbenchLayout result({viewport.x, viewport.y, width, height}, {top, 0.f, status});
    result.minimum_editor_ = minimum_editor;
    result.sidebar_position = views.sidebar_position();
    result.panel_position = views.panel_position();
    result.activity_position = views.activity_bar_position();

    const float rail_w = std::min(nonnegative(insets.activity_width), width);
    if (result.activity_position == ActivityBarPosition::Side) {
        const bool right_rail = result.sidebar_position == SideBarPosition::Right;
        result.activity_bar = {right_rail ? viewport.x + width - rail_w : viewport.x,
            viewport.y + top, rail_w, main_height};
        result.work_area = {right_rail ? viewport.x : viewport.x + rail_w,
            viewport.y + top, width - rail_w, main_height};
    } else {
        const bool above = result.activity_position == ActivityBarPosition::Top;
        const float strip = horizontal_activity_bar(result.activity_position)
            ? std::min(nonnegative(insets.activity_height), main_height) : 0.f;
        result.activity_bar = strip > 0
            ? Rect{viewport.x, viewport.y + top + (above ? 0.f : main_height - strip), width, strip} : Rect{};
        result.work_area = {viewport.x, viewport.y + top + (above ? strip : 0.f), width, main_height - strip};
    }
    result.dock_area = result.editor = result.work_area;

    std::optional<float> primary_frac, secondary_frac;
    if (show_primary && !views.selected(ViewArea::PrimarySideBar).empty())
        primary_frac = views.extent(ViewArea::PrimarySideBar).fraction;
    if (show_secondary && !views.selected(ViewArea::SecondarySideBar).empty())
        secondary_frac = views.extent(ViewArea::SecondarySideBar).fraction;

    const bool panel_visible = show_panel && !views.selected(ViewArea::Panel).empty();
    const bool panel_maximized = panel_visible && views.extent(ViewArea::Panel).maximized;
    if (panel_visible && !horizontal_panel(result.panel_position)) {
        const auto& size = views.extent(ViewArea::Panel);
        const auto work = result.work_area;
        const float minimum = size.maximized ? std::min(52.f, minimum_editor) : minimum_editor;
        const float min_editor = std::min(nonnegative(minimum) * scale, work.width * .5f);
        const float max_panel = work.width - min_editor;
        const float min_panel = std::min(max_panel, panel_minimum * scale);
        const float requested = work.width * (std::isfinite(size.fraction) ? size.fraction : .3f);
        const float width = size.maximized ? max_panel : std::clamp(requested, min_panel, max_panel);
        const bool left = result.panel_position == PanelPosition::Left;
        if (left) result.dock_area.x += width;
        result.dock_area.width -= width;
        result.panel = {left ? work.x : result.dock_area.x + result.dock_area.width,
            work.y, width, work.height};
    }
    if (panel_maximized && !horizontal_panel(result.panel_position)) {
        primary_frac.reset();
        secondary_frac.reset();
    } else if (primary_frac || secondary_frac) {
        const float min_editor_px = std::min(nonnegative(minimum_editor) * scale, result.dock_area.width);
        const bool swapped = result.sidebar_position == SideBarPosition::Right;
        const auto fits_both = [&](std::optional<float> p, std::optional<float> s) {
            const float l = sidebar_width(swapped ? s : p, result.work_area.width, result.dock_area.width);
            const float r = sidebar_width(swapped ? p : s, result.work_area.width, result.dock_area.width - l);
            return result.dock_area.width - l - r + 0.5f >= min_editor_px;
        };
        if (secondary_frac && !fits_both(primary_frac, secondary_frac)) secondary_frac.reset();
        if (primary_frac && !fits_both(primary_frac, secondary_frac)) primary_frac.reset();
    }
    result.restore_sidebars(primary_frac, secondary_frac);

    if (panel_visible && horizontal_panel(result.panel_position)) {
        const auto alignment = views.panel_alignment();
        const float available = result.panel_space(alignment).height;
        result.place_panel(alignment,
            workbench_panel_height(views.extent(ViewArea::Panel), available, scale, minimum_editor));
    }
    return result;
}

void WorkbenchLayout::place_sidebars(float primary_width, float secondary_width) {
    const bool swapped = sidebar_position == SideBarPosition::Right;
    const float left = std::min(nonnegative(swapped ? secondary_width : primary_width), dock_area.width);
    const float right = std::min(nonnegative(swapped ? primary_width : secondary_width), dock_area.width - left);
    const Rect left_rect{dock_area.x, work_area.y, left, work_area.height};
    editor = {dock_area.x + left, work_area.y, dock_area.width - left - right, work_area.height};
    const Rect right_rect{editor.x + editor.width, work_area.y, right, work_area.height};
    if (sidebar_position == SideBarPosition::Right) {
        secondary_sidebar = left_rect;
        primary_sidebar = right_rect;
    } else {
        primary_sidebar = left_rect;
        secondary_sidebar = right_rect;
    }
}

void WorkbenchLayout::restore_sidebars(std::optional<float> primary_fraction, std::optional<float> secondary_fraction) {
    const bool swapped = sidebar_position == SideBarPosition::Right;
    const float left = sidebar_width(swapped ? secondary_fraction : primary_fraction, work_area.width, dock_area.width);
    const float right = sidebar_width(swapped ? primary_fraction : secondary_fraction, work_area.width, dock_area.width - left);
    place_sidebars(swapped ? right : left, swapped ? left : right);
}

Rect WorkbenchLayout::panel_space(PanelAlignment alignment) const {
    switch (alignment) {
    case PanelAlignment::EditorWidth: return editor;
    case PanelAlignment::Left:
        return {work_area.x, work_area.y, std::max(0.f, (editor.x + editor.width) - work_area.x), work_area.height};
    case PanelAlignment::Right:
        return {editor.x, work_area.y, std::max(0.f, (work_area.x + work_area.width) - editor.x), work_area.height};
    case PanelAlignment::FullWidth:
    default: return work_area;
    }
}

void WorkbenchLayout::place_panel(PanelAlignment alignment, float height) {
    const auto space = panel_space(alignment);
    const float extent = std::min(nonnegative(height), space.height);
    const bool top = panel_position == PanelPosition::Top;
    panel = {space.x, top ? space.y : space.y + space.height - extent, space.width, extent};
    exclude_panel(editor, panel, top);
    const bool swapped = sidebar_position == SideBarPosition::Right;
    if (alignment == PanelAlignment::FullWidth || alignment == PanelAlignment::Left)
        exclude_panel(swapped ? secondary_sidebar : primary_sidebar, panel, top);
    if (alignment == PanelAlignment::FullWidth || alignment == PanelAlignment::Right)
        exclude_panel(swapped ? primary_sidebar : secondary_sidebar, panel, top);
    if (alignment == PanelAlignment::FullWidth) exclude_panel(dock_area, panel, top);
}

Rect WorkbenchLayout::view_drop_area(ViewArea area, PanelAlignment alignment, float scale) const {
    Rect target = panel;
    if (target.height <= 0 || target.width <= 0) {
        if (panel_position == PanelPosition::Left) {
            const float strip = std::min(work_area.width * .25f, 56.f * scale);
            target = {work_area.x, work_area.y, strip, work_area.height};
        } else if (panel_position == PanelPosition::Right) {
            const float strip = std::min(work_area.width * .25f, 56.f * scale);
            target = {work_area.x + work_area.width - strip, work_area.y, strip, work_area.height};
        } else {
            target = panel_space(alignment);
            const auto strip = std::min(target.height * .3f, 56.f * scale);
            if (panel_position == PanelPosition::Bottom) target.y += target.height - strip;
            target.height = strip;
        }
    }
    if (area == ViewArea::Panel) return target;
    if (area != ViewArea::PrimarySideBar && area != ViewArea::SecondarySideBar) return {};
    const bool primary = area == ViewArea::PrimarySideBar;
    const bool on_right = primary ? (sidebar_position == SideBarPosition::Right) : (sidebar_position == SideBarPosition::Left);
    const float measured = (primary ? primary_sidebar : secondary_sidebar).width;
    const float width = measured > 0 ? std::min(measured, dock_area.width) : std::min(dock_area.width * .25f, 64.f * scale);
    Rect drop{on_right ? dock_area.x + dock_area.width - width : dock_area.x, work_area.y, width, work_area.height};
    if (horizontal_panel(panel_position) && (alignment == PanelAlignment::FullWidth ||
            alignment == (on_right ? PanelAlignment::Right : PanelAlignment::Left)))
        exclude_panel(drop, target, panel_position == PanelPosition::Top);
    return drop;
}

std::vector<SashDescriptor> WorkbenchLayout::sashes(const ViewLayout& views, float scale) const {
    std::vector<SashDescriptor> out;
    const float hit = std::max(4.f, 6.f * scale);
    const float line = std::max(1.f, scale);
    auto add_vertical = [&](std::string id, float x, float y, float h) {
        if (h <= 0.f) return;
        out.push_back({std::move(id), Orientation::Vertical,
            {x - hit * 0.5f, y, hit, h}, {x - line * 0.5f, y, line, h}, true});
    };
    auto add_horizontal = [&](std::string id, float x, float y, float w) {
        if (w <= 0.f) return;
        out.push_back({std::move(id), Orientation::Horizontal,
            {x, y - hit * 0.5f, w, hit}, {x, y - line * 0.5f, w, line}, true});
    };
    if (primary_sidebar.width > 0.f && primary_sidebar.height > 0.f) {
        const bool on_right = sidebar_position == SideBarPosition::Right;
        const float edge_x = on_right ? primary_sidebar.x : primary_sidebar.x + primary_sidebar.width;
        add_vertical("sash.primary", edge_x, primary_sidebar.y, primary_sidebar.height);
    }
    if (secondary_sidebar.width > 0.f && secondary_sidebar.height > 0.f) {
        const bool on_right = sidebar_position == SideBarPosition::Left;
        const float edge_x = on_right ? secondary_sidebar.x : secondary_sidebar.x + secondary_sidebar.width;
        add_vertical("sash.secondary", edge_x, secondary_sidebar.y, secondary_sidebar.height);
    }
    if (panel.width > 0.f && panel.height > 0.f && !views.extent(ViewArea::Panel).maximized) {
        if (horizontal_panel(panel_position))
            add_horizontal("sash.panel", panel.x,
                panel_position == PanelPosition::Top ? panel.y + panel.height : panel.y, panel.width);
        else if (panel_position == PanelPosition::Left)
            add_vertical("sash.panel", panel.x + panel.width, panel.y, panel.height);
        else
            add_vertical("sash.panel", panel.x, panel.y, panel.height);
    }
    return out;
}

bool WorkbenchLayout::apply_sash_delta(ViewLayout& views, std::string_view sash_id, float delta, float scale) const {
    if (!std::isfinite(delta) || work_area.width <= 0.f || work_area.height <= 0.f || scale <= 0.f) return false;
    if (sash_id == "sash.primary" && primary_sidebar.width > 0.f) {
        const float signed_delta = sidebar_position == SideBarPosition::Right ? -delta : delta;
        const float available = dock_area.width - (sidebar_position == SideBarPosition::Right ? secondary_sidebar.width : 0.f);
        const float next = std::clamp(primary_sidebar.width + signed_delta,
            available * 0.1f, available * 0.43f);
        views.extent(ViewArea::PrimarySideBar).resize(next, work_area.width);
        return true;
    }
    if (sash_id == "sash.secondary" && secondary_sidebar.width > 0.f) {
        const float signed_delta = sidebar_position == SideBarPosition::Left ? -delta : delta;
        const float available = dock_area.width - (sidebar_position == SideBarPosition::Left ? primary_sidebar.width : 0.f);
        const float next = std::clamp(secondary_sidebar.width + signed_delta,
            available * 0.1f, available * 0.43f);
        views.extent(ViewArea::SecondarySideBar).resize(next, work_area.width);
        return true;
    }
    if (sash_id == "sash.panel" && panel.width > 0.f && panel.height > 0.f && !views.extent(ViewArea::Panel).maximized) {
        if (horizontal_panel(panel_position)) {
            const float avail = editor.height + panel.height;
            if (avail <= 0.f) return false;
            const float signed_delta = panel_position == PanelPosition::Top ? delta : -delta;
            const float next = workbench_panel_height({(panel.height + signed_delta) / avail},
                avail, scale, minimum_editor_);
            if (next != panel.height) views.extent(ViewArea::Panel).resize(next, avail);
        } else {
            const float signed_delta = panel_position == PanelPosition::Right ? -delta : delta;
            const float min_editor = std::min(nonnegative(minimum_editor_) * scale, work_area.width * .5f);
            const float max_panel = std::max(0.f, work_area.width - min_editor);
            const float min_panel = std::min(max_panel, panel_minimum * scale);
            const float next = std::clamp(panel.width + signed_delta, min_panel, max_panel);
            views.extent(ViewArea::Panel).resize(next, work_area.width);
        }
        return true;
    }
    return false;
}

float workbench_panel_height(const PanelSize& size, float available, float scale, float minimum_editor) {
    available = nonnegative(available);
    scale = nonnegative(scale);
    const float editor = nonnegative(minimum_editor) * scale;
    if (size.maximized)
        return std::min(available, std::round(available - std::min({52.f * scale, editor, available * .5f})));
    const float minimum = panel_height_floor(available, editor, scale);
    // Keep two thirds for the editor when even its minimum won't fit.
    const float height = size.height(available, minimum, std::min(editor, available * 2.f / 3.f));
    // Snap before dividing the dock so the editor and panel share one edge.
    return std::min(available, std::round(height));
}

Rect workbench_view_body(Rect slot, float header_height) {
    const float header = std::min(nonnegative(header_height), nonnegative(slot.height));
    return {slot.x, slot.y + header, slot.width, nonnegative(slot.height) - header};
}

}
