#include "workbench_impl.hpp"

#include "title_bar_frame.hpp"

#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/translate.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

Rect Workbench::snap_bounds(Rect bounds) const {
    const float ratio = impl_->frame.framebuffer_scale;
    const float left = std::round(bounds.x * ratio), top = std::round(bounds.y * ratio);
    const float right = std::round((bounds.x + bounds.width) * ratio);
    const float bottom = std::round((bounds.y + bounds.height) * ratio);
    return {left / ratio, top / ratio, (right - left) / ratio, (bottom - top) / ratio};
}

std::vector<SashDescriptor> Workbench::snap_docks(WorkbenchLayout& geometry, const ViewLayout& views) {
    auto& p = *impl_;
    const float ratio = p.frame.framebuffer_scale;
    const float border = design_metric(*p.document, "--border-width") * std::max(1.f, p.frame.scale);
    const float stroke = std::max(1.f, std::round(border * ratio));
    const bool swapped = geometry.sidebar_position == SideBarPosition::Right;
    auto& left = swapped ? geometry.secondary_sidebar : geometry.primary_sidebar;
    auto& right = swapped ? geometry.primary_sidebar : geometry.secondary_sidebar;

    // Saved widths end at the sash center. As in AppLayout.css, snap the editor-facing edge
    // once, from the outside of each track, and give the entire stroke to the divider.
    const float start = std::round(geometry.dock_area.x * ratio);
    const float end = std::round((geometry.dock_area.x + geometry.dock_area.width) * ratio);
    const auto track = [&](const Rect& side, float available) {
        const float width = std::min(available, std::round(side.width * ratio + stroke * .5f));
        return width > stroke ? width : 0.f;
    };
    const float leading = track(left, end - start);
    const float trailing = track(right, end - start - leading);
    const float start_line = leading > 0 ? stroke : 0.f, end_line = trailing > 0 ? stroke : 0.f;
    if (p.dock_start_px != start_line || p.dock_end_px != end_line) p.toolbar_fit_dirty = true;
    p.dock_start_px = start_line;
    p.dock_end_px = end_line;

    for (auto* box : {&geometry.command_bar, &geometry.status_bar, &geometry.activity_bar,
            &geometry.work_area, &geometry.dock_area, &geometry.panel, &geometry.editor, &left, &right})
        *box = snap_bounds(*box);
    left.x = start / ratio;
    left.width = (leading - start_line) / ratio;
    right.width = (trailing - end_line) / ratio;
    right.x = (end - trailing + end_line) / ratio;
    geometry.editor.x = (start + leading) / ratio;
    geometry.editor.width = (end - start - leading - trailing) / ratio;
    p.docked_editor = geometry.editor;
    auto& panel = geometry.panel;
    if (panel.height > 0 && horizontal_panel(geometry.panel_position)) {
        const auto space = geometry.panel_space(views.panel_alignment());
        panel.x = space.x;
        panel.width = space.width;
    }

    auto sashes = geometry.sashes(views, p.frame.scale);
    for (auto& sash : sashes) {
        auto& line = sash.line_rect;
        auto& hit = sash.hit_rect;
        if (sash.orientation == Orientation::Horizontal) {
            line.height = std::min(panel.height, stroke / ratio);
            line.y = geometry.panel_position == PanelPosition::Top ? panel.y + panel.height - line.height : panel.y;
            hit.y = line.y + (line.height - hit.height) * .5f;
        } else {
            line.width = stroke / ratio;
            if (sash.id == "sash.panel") {
                line.width = std::min(panel.width, line.width);
                line.x = geometry.panel_position == PanelPosition::Left ? panel.x + panel.width - line.width : panel.x;
            } else {
                const bool on_right = (sash.id == "sash.primary") == swapped;
                line.x = (on_right ? end - trailing : start + leading - stroke) / ratio;
            }
            hit.x = line.x + (line.width - hit.width) * .5f;
        }
    }
    return sashes;
}

void Workbench::Impl::style_rail(Rml::Element& element) const {
    element.SetClass("top", activity_position == ActivityBarPosition::Top);
    element.SetClass("bottom", activity_position == ActivityBarPosition::Bottom);
    element.SetClass("horizontal", horizontal_activity_bar(activity_position));
    element.SetClass("compact", activity_position == ActivityBarPosition::Side && compact_activity);
    element.SetClass("labeled", options.activity_bar_labels && activity_position == ActivityBarPosition::Side && !compact_activity);
    element.SetClass("right", activity_position == ActivityBarPosition::Side && sidebar_position == SideBarPosition::Right);
    element.SetClass("hidden", activity_position == ActivityBarPosition::Hidden);
}

void Workbench::Impl::reveal_activity() const {
    if (!rail_visible || activity_position != ActivityBarPosition::Side ||
            !activity_element || activity_element->GetClientHeight() <= 0 ||
            activity_element->GetScrollHeight() <= activity_element->GetClientHeight()) return;
    auto* target = focused ? context->GetFocusElement() : nullptr;
    if (!belongs_to(target, activity_element)) {
        const auto active = std::find_if(activity_buttons.begin(), activity_buttons.end(),
            [](auto* button) { return button->IsClassSet("selected"); });
        if (active == activity_buttons.end()) return;
        target = *active;
    }
    target->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
}

void Workbench::Impl::sync_activity(bool blocked) {
    for (std::size_t i = 0; i < activities.size(); ++i)
        apply_activity_item(activity_buttons[i], activities[i], blocked);
}

float Workbench::rail_width() const {
    if (impl_->activity_position != ActivityBarPosition::Side) return 0.f;
    return impl_->rail_element->GetBox().GetSize(Rml::BoxArea::Border).x / impl_->frame.framebuffer_scale;
}

float Workbench::rail_height() const {
    const auto& p = *impl_;
    if (!horizontal_activity_bar(p.activity_position)) return 0.f;
    return design_metric(*p.rail_element, "--size-rail-compact") * p.frame.scale;
}

void Workbench::set_activity_compact(bool compact) {
    auto& p = *impl_;
    if (std::exchange(p.compact_activity, compact) == compact || p.activity_position != ActivityBarPosition::Side)
        return;
    p.invalidate_dock_surface(p.rail_element);
    p.style_rail(*p.rail_element);
    p.context->Update();
    p.reveal_activity();
}

void Workbench::set_activity_position(ActivityBarPosition position, SideBarPosition sidebar) {
    auto& p = *impl_;
    if (p.activity_position == position && p.sidebar_position == sidebar) return;
    p.invalidate_dock_surface(p.rail_element);
    p.activity_position = position;
    p.sidebar_position = sidebar;
    p.style_rail(*p.rail_element);
    p.rail_element->RemoveProperty("width");
    p.rail_element->RemoveProperty("height");
    p.rail_element->RemoveProperty("display");
    p.rail_visible = true;
    p.rail = {};
    p.rail_placed_scale = 0;
    p.context->Update();
}

void Workbench::set_activity(const std::vector<ActivityItem>& items) {
    auto& p = *impl_;
    if (!p.activity_element) throw std::runtime_error("Workspace activity slot is missing");
    const auto same_content = p.activity_supplied && p.activities.size() == items.size() &&
        std::equal(p.activities.begin(), p.activities.end(), items.begin(), [](const auto& old, const auto& next) {
            return old.id == next.id && old.glyph == next.glyph && old.badge == next.badge &&
                old.badge_alert == next.badge_alert && old.separator_before == next.separator_before;
        });
    if (!same_content) {
        if (std::any_of(p.options.controls.begin(), p.options.controls.end(), [](const auto& control) {
                return control.section == Section::Activity;
            })) throw std::invalid_argument("Activity destinations share a slot with registered controls");
        std::unordered_set<std::string_view> ids;
        for (const auto& item : items)
            if (!valid_id(item.id) || !ids.insert(item.id).second || p.find_control(item.id))
                throw std::invalid_argument("Invalid or duplicate activity ID: " + item.id);
    }
    // Reordering or selecting a destination should reveal it; refreshing a badge should not undo a user's scroll.
    bool reveal = !same_content && (p.activities.size() != items.size() ||
        !std::equal(p.activities.begin(), p.activities.end(), items.begin(), [](const auto& old, const auto& next) {
            return old.id == next.id && old.separator_before == next.separator_before && old.selected == next.selected;
        }));
    const bool restore = !same_content && p.focused && belongs_to(p.context->GetFocusElement(), p.activity_element);
    const auto previous = restore ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same_content) {
        p.invalidate_dock_surface(p.activity_element);
        if (restore) clear_focus();
        if (belongs_to(p.hover, p.activity_element)) p.hover = nullptr;
        p.activity_buttons = render_activity(p.activity_element, items, p.options);
        p.activities = items;
        p.activity_supplied = true;
    }
    bool claimed = false, changed = !same_content;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& next = items[i];
        auto& item = p.activities[i];
        const bool selected = claim_activity(claimed, next.selected, next.expanded);
        if (same_content) {
            if (item.selected == selected && item.expanded == next.expanded && item.title == next.title) continue;
            if (item.title != next.title) {
                item.title = next.title;
                if (p.options.activity_bar_labels)
                    child_with_class(p.activity_buttons[i], "activity-label")->SetInnerRML(escaped(item.title));
            }
            reveal |= item.selected != selected;
            item.expanded = next.expanded;
        }
        item.selected = selected;
        apply_activity_item(p.activity_buttons[i], item, p.frame.blocked);
        changed = true;
    }
    if (!changed) return;
    p.context->Update();
    if (restore && !p.restore_button(previous, keyboard)) focus_section(Section::Activity, focus_origin());
    if (reveal) p.reveal_activity();
}

void Workbench::place_rail(float x, float y, float height) {
    place_rail({x, y, 0, height});
}

void Workbench::place_rail(const Rect& bounds) {
    auto& p = *impl_;
    const auto scale = p.frame.framebuffer_scale;
    if (same_rect(p.rail, bounds) && p.rail_placed_scale == scale) return;
    p.invalidate_dock_surface(p.rail_element);
    p.rail = bounds;
    if (bounds.height <= 0.f || (horizontal_activity_bar(p.activity_position) && bounds.width <= 0.f)) {
        const bool had_focus = p.focused && belongs_to(p.context->GetFocusElement(), p.rail_element);
        p.rail_visible = false;
        p.rail_element->SetProperty("display", "none");
        p.rail_element->RemoveProperty("width");
        p.rail_element->RemoveProperty("height");
        if (belongs_to(p.hover, p.rail_element)) {
            p.hover = nullptr;
            p.tooltip->SetProperty("display", "none");
        }
        if (had_focus) clear_focus();
        p.rail_placed_scale = scale;
        p.context->Update();
        return;
    }
    p.rail_visible = true;
    p.rail_element->RemoveProperty("display");
    if (p.activity_position == ActivityBarPosition::Side) {
        place(p.rail_element, {bounds.x, bounds.y, 0.f, bounds.height}, scale);
        p.rail_element->RemoveProperty("width");
    } else {
        place(p.rail_element, p.rail, scale);
    }
    p.context->Update();
    p.rail_placed_scale = scale;
    p.reveal_activity();
}

float Workbench::place_toolbar(float x, float y, float width, std::string_view title, std::string_view overflow_label,
        bool overflow_actions) {
    set_toolbar_visible(true);
    auto& p = *impl_;
    const bool editor_toolbar = !p.options.document && !overflow_label.empty() &&
        x == p.docked_editor.x && y == p.docked_editor.y && width == p.docked_editor.width;
    if (p.toolbar.width != width || p.toolbar_caption != title || p.toolbar_more_label != overflow_label ||
            p.toolbar_extra_actions != overflow_actions || p.editor_toolbar != editor_toolbar) {
        p.editor_toolbar = editor_toolbar;
        p.toolbar_caption = title;
        p.toolbar_more_label = overflow_label;
        p.toolbar_extra_actions = overflow_actions;
        p.toolbar_fit_dirty = true;
    }
    p.toolbar = {x, y, width, 0};
    place(p.toolbar_element, p.toolbar, p.frame.framebuffer_scale);
    p.context->Update();
    p.fit_toolbar();
    return p.toolbar_element->GetBox().GetSize(Rml::BoxArea::Border).y / p.frame.framebuffer_scale;
}

const std::vector<std::string>& Workbench::toolbar_overflow() const { return impl_->overflowed_tools; }

void Workbench::set_toolbar_visible(bool visible) {
    auto& p = *impl_;
    if (p.toolbar_visible == visible) return;
    p.toolbar_visible = visible;
    if (visible) {
        p.toolbar_element->RemoveProperty("display");
    } else {
        p.toolbar_element->SetProperty("display", "none");
        auto* focus = p.context->GetFocusElement();
        if (belongs_to(focus, p.toolbar_element)) clear_focus();
        if (belongs_to(p.hover, p.toolbar_element)) p.hover = nullptr;
        p.tooltip->SetProperty("display", "none");
    }
    p.context->Update();
}

Rect Workbench::bounds(std::string_view id) const {
    const auto& p = *impl_;
    if (id == "tooltip") return p.button_bounds(p.tooltip);
    if (id == toolbar_title_id) return p.button_bounds(p.toolbar_title);
    if (id.rfind("toolbar-divider-", 0) == 0 && p.toolbar_element)
        return p.button_bounds(p.toolbar_element->GetOwnerDocument()->GetElementById(std::string(id)));
    if (auto* button = p.find_button(id)) return p.button_bounds(button);
    if (auto* item = p.status.element(id)) return p.button_bounds(item);
    for (const auto& [mount, collection] : p.collections) {
        const auto rect = collection.bounds(id, p.frame.framebuffer_scale);
        if (rect.width > 0 && rect.height > 0) return rect;
    }
    return {};
}

std::string command_center_control(CommandCenterAction action) {
    return view_mount_control_id(command_center_mount,
        view_header_id(ViewHeaderAction::Command, action == CommandCenterAction::QuickOpen ? quick_open : command_palette));
}

float Workbench::control_size() const {
    return design_metric(*impl_->document, "--size-control") * impl_->frame.scale;
}

float Workbench::view_header_height() const {
    return design_metric(*impl_->document, "--size-view-header") * impl_->frame.scale;
}

Rect Workbench::place_command_center(const Rect& slot, const CommandCenterLabels& labels,
        bool quick_open_enabled, bool palette_enabled) {
    auto& p = *impl_;
    if (!std::isfinite(slot.x) || !std::isfinite(slot.y) || !std::isfinite(slot.width) ||
            !std::isfinite(slot.height) || slot.width < 0 || slot.height < 0)
        throw std::invalid_argument("Invalid command center slot");
    p.top_bar_bottom = std::clamp(slot.y + slot.height, 0.f, static_cast<float>(p.frame.height));
    const auto scale = p.frame.scale;
    const float height = design_metric(*p.document, "--size-command-center") * scale;
    const float minimum = design_metric(*p.document, "--size-command-center-min") * scale;
    if (slot.width < minimum || slot.height < height) {
        hide_view_header(command_center_mount);
        return {};
    }
    const float maximum = design_metric(*p.document, "--size-quick-pick") * scale;
    // Snap both sides together, as in the web title bar. The palette follows the right edge, not the center.
    const float side = p.frame.width * (1.f - command_center_share) / 2;
    const float inset = std::round(side * p.frame.framebuffer_scale) / p.frame.framebuffer_scale;
    const float width = std::clamp(std::min(p.frame.width - 2 * inset, maximum), minimum, slot.width);
    const bool compact = width < design_metric(*p.document, "--size-command-center-compact") * scale;
    const float x = std::clamp((p.frame.width - width) / 2, slot.x, slot.x + (slot.width - width));
    const float y = slot.y + (slot.height - height) / 2;
    std::vector<ViewHeaderItem> items;
    items.reserve(2);
    items.emplace_back(ViewHeaderAction::Command, quick_open, std::string(labels.quick_open), 0, false, quick_open_enabled);
    items.emplace_back(ViewHeaderAction::Command, command_palette, std::string(labels.command_palette), 0, false, palette_enabled);
    if (compact) items.front().glyph = labels.compact_search;
    items.back().glyph = "$(chevron_right)";
    place_view_header(items, x, y, width, slot.y + slot.height - y, command_center_mount);
    // The search part shows a search icon before its label. A rebuilt header writes the label alone, so the icon goes
    // back in whenever it is missing.
    auto* search = p.headers.find(command_center_mount)->second.buttons.front();
    if (!search->GetNumChildren() || !search->GetChild(0)->IsClassSet("icon")) {
        search->SetClass("command-center-search", true);
        const auto label = compact && !labels.compact_search.empty() ? labels.compact_search : labels.quick_open;
        search->SetInnerRML(label_markup("$(search)") + "<span class=\"command-center-label\">" + escaped(label) + "</span>");
        p.context->Update();
    }
    return view_header_bounds(command_center_mount);
}

std::string title_bar_control(std::string_view control) {
    return std::string(title_bar_id) + "-" + std::string(control);
}

std::string menu_bar_title(std::string_view menu) {
    return "workbench-menu-bar-" + std::string(menu);
}

float Frame::bar_height(double height_dp) const {
    return static_cast<float>(std::round((height_dp + design::text_extra(appearance.text_size)) * scale));
}

float Workbench::place_title_bar(const TitleBarContent& content,
        const std::function<std::string(std::string_view)>& translate) {
    auto& p = *impl_;
    auto& bar = p.title_bar;
    // Unknown icons and controls throw before any state changes.
    glyph_markup(content.app_icon);
    std::unordered_set<std::string_view> layout_ids;
    for (const auto& id : content.layout_controls) {
        if (!p.find_control(id)) throw std::invalid_argument("Unknown title bar layout control: " + id);
        if (!layout_ids.insert(id).second) throw std::invalid_argument("Duplicate title bar control: " + id);
    }
    std::unordered_set<std::string_view> menu_ids;
    for (const auto& menu : content.menus) {
        if (!valid_id(menu.id) || menu.title.empty() || menu.surface.empty())
            throw std::invalid_argument("Invalid menu bar menu: " + menu.id);
        if (!menu_ids.insert(menu.id).second) throw std::invalid_argument("Duplicate menu bar menu: " + menu.id);
    }
    const auto text = [&](std::string_view source) { return translated(translate, source); };
    const bool custom = p.title_frame && p.title_frame->active();
    const bool maximized = custom && p.title_frame->maximized();
    if (bar.app_glyph != content.app_icon) {
        bar.app_glyph = content.app_icon;
        bar.show_app_icon();
    }
    const auto same_menu = [](const MenuBarMenu& a, const MenuBarMenu& b) {
        return a.id == b.id && a.title == b.title && a.surface == b.surface;
    };
    auto application_label = text(message("Application Menu"));
    if (bar.application_label != application_label || bar.menus.size() != content.menus.size() ||
            !std::equal(bar.menus.begin(), bar.menus.end(), content.menus.begin(), same_menu)) {
        if (p.focused && belongs_to(p.context->GetFocusElement(), bar.menubar)) clear_focus();
        if (belongs_to(p.hover, bar.menubar)) p.hover = nullptr;
        p.menu_request.reset();
        bar.menus = content.menus;
        bar.application_label = std::move(application_label);
        bar.rebuild_menus();
        if (auto* session = p.active_menu()) {
            const auto found = std::find_if(bar.menus.begin(), bar.menus.end(), [&](const auto& menu) {
                return menu.id == session->id && menu.surface == session->surface;
            });
            if (bar.menus.empty() || (!session->id.empty() && found == bar.menus.end())) close_quick_pick();
            else {
                session->menu = static_cast<std::size_t>(found - bar.menus.begin());
                bar.set_open(session->menu);
            }
        }
        // Styled now, the new titles stack in document order under a pointer that rests on them.
        p.document->UpdateDocument();
    }
    if (!p.active_menu()) bar.set_open({});
    if (bar.layout_ids != content.layout_controls) {
        if (p.focused && bar.layout && belongs_to(p.context->GetFocusElement(), bar.layout)) clear_focus();
        if (belongs_to(p.hover, bar.layout)) p.hover = nullptr;
        bar.layout_ids = content.layout_controls;
        bar.rebuild_layout(p.options, p.states);
    } else bar.sync_layout(p.options, p.states);
    if (bar.window_controls != custom) {
        bar.window_controls = custom;
        bar.window_group->SetClass("hidden", !custom);
    }
    bar.set_maximized(maximized);
    bar.set_labels({text(message("Minimize")), text(maximized ? message("Restore") : message("Maximize")),
        text(message("Close"))});
    bar.maximize->SetClass("hover", custom && p.title_frame->maximize_hovered());
    if (!bar.visible) {
        bar.root->RemoveProperty("display");
        bar.visible = true;
    }
    bar.width = static_cast<float>(p.frame.width);
    set_px(bar.root, "width", bar.width * p.frame.framebuffer_scale);
    if (content.height_dp > 0)
        set_px(bar.root, "height", p.frame.bar_height(content.height_dp) * p.frame.framebuffer_scale);
    else
        bar.root->RemoveProperty("height");
    p.context->Update();

    const float height = p.element_bounds(bar.root).height;
    // The parts at the right keep their width. The menu titles collapse when they would leave the command center
    // less than its minimum width.
    float right = static_cast<float>(p.frame.width);
    for (auto* group : {bar.layout, bar.window_group}) right -= p.element_bounds(group).width;
    if (!bar.menus.empty()) {
        const float ratio = p.frame.scale * p.frame.framebuffer_scale;
        if (bar.collapsed && bar.expanded_scale != ratio) {
            bar.show_collapsed(false);
            p.context->Update();
        }
        const auto titles = p.element_bounds(bar.menubar);
        // The titles keep their width in a narrow bar, so the last one's edge measures them all.
        if (!bar.collapsed) {
            const auto last = p.element_bounds(bar.menu_titles.back());
            bar.expanded_width = last.x + last.width - titles.x;
            bar.expanded_scale = ratio;
        }
        const float minimum = content.command_center_visible ?
            design_metric(*p.document, "--size-command-center-min") * p.frame.scale : 0.f;
        const bool collapse = right - (titles.x + bar.expanded_width) < minimum;
        if (collapse != bar.collapsed) {
            const auto focused_menu = p.focused_menu();
            bar.show_collapsed(collapse);
            p.context->Update();
            if (focused_menu)
                p.focus_button(bar.shown_title(*focused_menu < bar.menus.size() ? *focused_menu : 0), p.keyboard_navigation);
        }
    }
    const auto app = p.element_bounds(bar.app_icon);
    const auto titles = p.element_bounds(bar.menubar);
    const float left = titles.width > 0 ? titles.x + titles.width : app.width > 0 ? app.x + app.width : 0.f;
    const float available = content.command_center_visible ? std::max(0.f, right - left) : 0.f;
    const auto center = place_command_center({left, 0, available, height}, content.labels,
        content.quick_open_enabled, content.palette_enabled);
    if (custom) {
        // On Windows a GLFW window's coordinates are client pixels, so the bounds serve the frame unchanged.
        TitleBarGeometry geometry;
        geometry.bar_height = height;
        geometry.minimize = p.element_bounds(bar.minimize);
        geometry.maximize = p.element_bounds(bar.maximize);
        geometry.close = p.element_bounds(bar.close);
        if (center.width > 0) geometry.interactive.push_back(center);
        for (auto* button : bar.layout_buttons) geometry.interactive.push_back(p.element_bounds(button));
        for (std::size_t i = 0; i <= bar.menu_titles.size(); ++i) {
            const auto title = p.button_bounds(bar.menu_title(i));
            if (title.width > 0) geometry.interactive.push_back(title);
        }
        p.title_frame->set_geometry(std::move(geometry));
        p.title_frame->set_dark(
            p.theme_type == ColorThemeType::Dark || p.theme_type == ColorThemeType::HighContrastDark);
    }
    return height;
}

std::vector<CommandCenterAction> Workbench::take_command_center_actions() {
    std::vector<CommandCenterAction> result;
    for (const auto& command : take_view_commands(command_center_mount)) {
        if (command == view_header_id(ViewHeaderAction::Command, quick_open)) result.push_back(CommandCenterAction::QuickOpen);
        else if (command == view_header_id(ViewHeaderAction::Command, command_palette)) result.push_back(CommandCenterAction::CommandPalette);
    }
    return result;
}

void Workbench::place_status_bar(const Rect& slot, const StatusBarSnapshot& snapshot) {
    auto& p = *impl_;
    p.status.validate(snapshot, slot);
    const bool changing = !p.status.same_structure(snapshot) || slot.width <= 0 || slot.height <= 0;
    const bool restore = status_bar_focused();
    const auto previous = changing && restore ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (changing && restore) clear_focus();
    if (changing && p.status.owns(p.hover)) p.hover = nullptr;
    p.status.present(snapshot, slot, p.frame);
    if (!restore || p.frame.blocked) return;
    if (changing) {
        if (p.restore_button(previous, keyboard)) return;
    } else {
        // A narrower slot can hide the focused action without rebuilding the bar.
        const auto* focus = p.context->GetFocusElement();
        if (p.status.owns(focus) && focus->IsVisible(true) && !focus->HasAttribute("disabled")) return;
    }
    if (!p.focus_button(p.status.first_action(), keyboard)) clear_focus();
}

std::vector<StatusInvocation> Workbench::take_status_actions() { return impl_->status.take_actions(); }

bool Workbench::focus_status_bar() { return focus_status_bar(FocusOrigin::Keyboard); }

bool Workbench::focus_status_bar(FocusOrigin origin) {
    return impl_->focus_button(impl_->status.first_action(), origin == FocusOrigin::Keyboard);
}

bool Workbench::status_bar_focused() const {
    const auto& p = *impl_;
    return p.focused && p.status.owns(p.context->GetFocusElement());
}


float Workbench::place_view_header(const std::vector<ViewHeaderItem>& all_items, float x, float y, float width,
        float maximum_height, std::string_view mount, bool compact, std::optional<ViewArea> area) {
    auto& p = *impl_;
    if (all_items.empty()) { hide_view_header(mount); return 0; }
    // An unknown icon throws before any state changes, so the mount never pairs new items with old buttons.
    for (const auto& item : all_items) glyph_markup(item.glyph);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || width <= 0 ||
        !std::isfinite(maximum_height) || maximum_height < 0 || (!mount.empty() && !valid_id(mount)))
        throw std::invalid_argument("Invalid view header placement");
    std::vector<ViewHeaderItem> items, menu;
    for (const auto& item : all_items) (item.menu_entry ? menu : items).push_back(item);
    if (!items.empty() && !items.front().editor_tab().empty() && items.front().row != items.back().row &&
            maximum_height > 0 && maximum_height < 2 * view_header_height())
        for (auto& item : items) item.row = 1;
    if (items.empty()) { hide_view_header(mount); return 0; }
    auto at = p.headers.find(mount);
    const bool inserted = at == p.headers.end();
    if (inserted) at = p.headers.try_emplace(std::string(mount)).first;
    auto& header = at->second;
    if (inserted) {
        try { header.attach(*p.document, mount, p.frame); }
        catch (...) { p.headers.erase(at); throw; }
    }
    const bool panel = area == ViewArea::Panel;
    if (header.panel != panel) {
        header.panel = panel;
        header.root->SetClass("panel", panel);
    }
    header.menu = std::move(menu);
    const bool sidebar = (p.dock_start_px > 0 || p.dock_end_px > 0) &&
        (area == ViewArea::PrimarySideBar || area == ViewArea::SecondarySideBar);
    const auto same_content = header.sidebar == sidebar && header.items.size() == items.size() &&
        std::equal(header.items.begin(), header.items.end(), items.begin(), [](const auto& previous, const auto& next) {
            return previous.id == next.id && previous.title == next.title && previous.row == next.row &&
                previous.glyph == next.glyph && previous.editor == next.editor && previous.command_role == next.command_role;
        });
    const auto same_state = same_content && header.area == area &&
        std::equal(header.items.begin(), header.items.end(), items.begin(), [](const auto& previous, const auto& next) {
            return previous.enabled == next.enabled && previous.selected == next.selected &&
                previous.draggable == next.draggable && previous.drag_container == next.drag_container &&
                previous.expanded == next.expanded &&
                previous.pinned == next.pinned && previous.pinned_sizing == next.pinned_sizing &&
                previous.dirty == next.dirty && previous.preview == next.preview && previous.marked == next.marked &&
                previous.disabled_reason == next.disabled_reason && previous.help == next.help &&
                previous.first_section == next.first_section && previous.single_view() == next.single_view();
        });
    const float scale = p.frame.scale * p.frame.framebuffer_scale;
    const float dock_start = p.toolbar_visible && p.editor_toolbar && !items.front().editor_tab().empty()
        ? p.dock_start_px : 0.f;
    const bool fit = !same_state || header.compact != compact || header.box.width != width ||
        header.maximum_height != maximum_height || header.measured_scale != scale || !header.visible ||
        header.dock_start_px != dock_start;
    if (same_state && !fit && header.visible && header.box.x == x && header.box.y == y &&
            header.placed_scale == p.frame.framebuffer_scale) {
        p.sync_view_menu(*this, mount, header);
        return header.cached_height;
    }
    p.invalidate_dock_surface(header.root);
    header.area = area;
    const bool restore_focus = fit && view_header_focused(mount);
    const std::string previous_focus = restore_focus ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same_content) {
        if (restore_focus) clear_focus();
        if (belongs_to(p.hover, header.root)) p.hover = nullptr;
        header.items = std::move(items);
        header.rebuild(mount, p.frame.blocked);
    } else if (!same_state) {
        header.items = std::move(items);
        header.sync(p.frame.blocked);
    }
    if (!header.visible) {
        header.root->RemoveProperty("display");
        header.visible = true;
    }
    if (header.compact != compact) header.root->SetClass("compact", compact);
    header.compact = compact;
    if (fit)
        for (auto* button : header.buttons) button->SetClass("overflowed", false);
    header.box = {x, y, width, 0};
    header.maximum_height = maximum_height;
    header.dock_start_px = dock_start;
    header.sidebar = sidebar;
    header.position(p.frame);
    p.context->Update();
    if (fit) {
        header.measured_scale = scale;
        if (header.fit_labels(scale)) p.context->Update();
    }
    if (restore_focus && (p.context->GetFocusElement() == nullptr ||
            p.context->GetFocusElement()->GetId() != previous_focus ||
            !p.context->GetFocusElement()->IsVisible(true)) &&
            !p.restore_button(previous_focus, keyboard)) {
        const auto overflow = view_mount_control_id(mount, view_header_id(ViewHeaderAction::Overflow, {}));
        if (!p.restore_button(overflow, keyboard)) focus_view_header(mount, focus_origin());
    }
    header.placed_scale = p.frame.framebuffer_scale;
    header.cached_height = p.element_bounds(header.root).height;
    p.sync_view_menu(*this, mount, header);
    return header.cached_height;
}

void Workbench::place_view_sashes(std::string_view mount, const std::vector<Rect>& boxes) {
    auto& p = *impl_;
    auto at = p.sashes.find(mount);
    if (boxes.empty() && at == p.sashes.end()) return;
    if (at == p.sashes.end()) at = p.sashes.try_emplace(std::string(mount)).first;
    auto& elements = at->second;
    while (elements.size() > boxes.size()) {
        p.document->RemoveChild(elements.back());
        elements.pop_back();
    }
    while (elements.size() < boxes.size()) {
        auto sash = p.document->CreateElement("div");
        sash->SetClass("workbench-view-sash", true);
        elements.push_back(p.document->AppendChild(std::move(sash)));
    }
    for (std::size_t i = 0; i < boxes.size(); ++i) place(elements[i], boxes[i], p.frame.framebuffer_scale);
    if (elements.empty()) {
        p.sashes.erase(at);
        const bool any_other_sash = !p.sashes.empty();
        if (!any_other_sash) {
            p.view_sash_hovered_or_active = false;
            p.sync_sash_cursor();
        }
    }
    p.context->Update();
}

void Workbench::set_view_sash_state(std::string_view mount, std::optional<std::size_t> hovered,
        std::optional<std::size_t> active) {
    auto& p = *impl_;
    const auto at = p.sashes.find(mount);
    if (at == p.sashes.end()) return;
    p.view_sash_hovered_or_active = hovered.has_value() || active.has_value();
    p.sync_sash_cursor();
    bool changed = false;
    for (std::size_t i = 0; i < at->second.size(); ++i) {
        auto* element = at->second[i];
        if (element->IsClassSet("hovered") == (hovered == i) && element->IsClassSet("active") == (active == i)) continue;
        element->SetClass("hovered", hovered == i);
        element->SetClass("active", active == i);
        changed = true;
    }
    if (changed) p.context->Update();
}

void Workbench::set_view_drop_zones(std::vector<ViewDropZone> zones) {
    auto& p = *impl_;
    if (const auto* dock = p.dock_drag(); dock && dock->preview && !dock->view.empty() &&
            dock->preview->surface == Impl::DropSurface::Area &&
            !std::equal(zones.begin(), zones.end(), p.view_drop_zones.begin(), p.view_drop_zones.end(),
                [](const auto& a, const auto& b) {
                    return a.container == b.container && a.home_area == b.home_area && same_rect(a.bounds, b.bounds);
                })) p.clear_dock_preview();
    p.view_drop_zones = std::move(zones);
}

void Workbench::set_container_drop_zones(std::vector<ContainerDropZone> zones) {
    auto& p = *impl_;
    if (const auto* dock = p.dock_drag(); dock && dock->preview && dock->view.empty() &&
            dock->preview->surface == Impl::DropSurface::Area &&
            !std::equal(zones.begin(), zones.end(), p.container_drop_zones.begin(), p.container_drop_zones.end(),
                [](const auto& a, const auto& b) { return a.area == b.area && same_rect(a.bounds, b.bounds); }))
        p.clear_dock_preview();
    p.container_drop_zones = std::move(zones);
}

void Workbench::set_editor_presentation(std::string_view mount, const Rect& body, bool active, bool dim_inactive) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible) return;
    auto& header = at->second;
    header.active_editor = active;
    header.set_dimmed(*p.document, body, p.frame, dim_inactive && !active);
}

void Workbench::set_editor_drop_zones(std::vector<EditorDropZone> zones) {
    impl_->editor_drop_zones = std::move(zones);
}

bool Workbench::view_drag_active() const {
    return impl_->drag.has_value();
}
bool Workbench::editor_drag_active() const {
    return impl_->drag && std::holds_alternative<Impl::EditorDrag>(impl_->drag->source);
}
Rect Workbench::view_drop_indicator() const { return impl_->drop_indicator; }

std::optional<ViewPlacement> Workbench::take_view_placement() {
    return std::exchange(impl_->pending_placement, {});
}

std::optional<ContainerPlacement> Workbench::take_container_placement() {
    return std::exchange(impl_->pending_container_placement, {});
}

void Workbench::place_sashes(std::string_view mount, const std::vector<SashDescriptor>& sashes) {
    auto& p = *impl_;
    const auto& mounts = p.sash_controller.mounts();
    const auto previous = mounts.find(mount);
    const bool same = previous == mounts.end() ? sashes.empty() :
        std::equal(previous->second.begin(), previous->second.end(), sashes.begin(), sashes.end(),
            [](const auto& a, const auto& b) {
                return a.id == b.id && a.orientation == b.orientation && a.enabled == b.enabled &&
                    same_rect(a.hit_rect, b.hit_rect) && same_rect(a.line_rect, b.line_rect);
            });
    auto at = p.interactive_sashes.find(mount);
    const float scale = p.frame.framebuffer_scale;
    if (same && at != p.interactive_sashes.end() &&
        at->second.scale == scale && at->second.elements.size() == sashes.size()) return;
    const bool same_ids = previous != mounts.end() &&
        std::equal(previous->second.begin(), previous->second.end(), sashes.begin(), sashes.end(),
            [](const auto& a, const auto& b) { return a.id == b.id; });
    if (!same) p.sash_controller.set_sashes(mount, sashes);
    if (sashes.empty() && at == p.interactive_sashes.end()) return;
    if (at == p.interactive_sashes.end()) at = p.interactive_sashes.try_emplace(std::string(mount)).first;
    const bool resized = at->second.elements.size() != sashes.size();
    auto& elements = at->second.elements;
    while (elements.size() > sashes.size()) {
        p.document->RemoveChild(elements.back());
        elements.pop_back();
    }
    while (elements.size() < sashes.size()) {
        auto sash = p.document->CreateElement("div");
        sash->SetClass("workbench-sash", true);
        elements.push_back(p.document->AppendChild(std::move(sash)));
    }
    for (std::size_t i = 0; i < sashes.size(); ++i) {
        elements[i]->SetClass("horizontal", sashes[i].orientation == Orientation::Horizontal);
        elements[i]->SetClass("vertical", sashes[i].orientation == Orientation::Vertical);
        place(elements[i], sashes[i].line_rect, scale);
    }
    at->second.scale = scale;
    if (elements.empty()) p.interactive_sashes.erase(at);
    p.sync_sash_classes(resized || !same_ids);
    p.context->Update();
}

std::vector<SashDelta> Workbench::take_sash_deltas() {
    return impl_->sash_controller.take_deltas();
}

bool Workbench::sash_active() const {
    return impl_->sash_controller.active();
}

SashCursor Workbench::sash_cursor() const {
    return impl_->sash_controller.cursor();
}

float Workbench::place_breadcrumbs(std::string_view mount, const Rect& slot, const std::vector<BreadcrumbItem>& items) {
    auto& p = *impl_;
    if (items.empty() || slot.width <= 0.f || slot.height <= 0.f) {
        hide_breadcrumbs(mount);
        return 0.f;
    }
    auto at = p.breadcrumbs.find(mount);
    const bool inserted = at == p.breadcrumbs.end();
    if (inserted) at = p.breadcrumbs.try_emplace(std::string(mount)).first;
    auto& bc = at->second;
    if (inserted) {
        try { bc.attach(*p.document, mount, p.frame); }
        catch (...) { p.breadcrumbs.erase(at); throw; }
    }
    const bool same = bc.items.size() == items.size() &&
        std::equal(bc.items.begin(), bc.items.end(), items.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.label == b.label && a.detail == b.detail && a.enabled == b.enabled;
        });
    if (same && bc.visible && same_rect(bc.box, slot) &&
        bc.placed_scale == p.frame.framebuffer_scale && bc.last_blocked == p.frame.blocked)
        return bc.cached_height;
    const bool restore = !same && p.focused && belongs_to(p.context->GetFocusElement(), bc.root);
    const std::string previous = restore ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same) {
        if (restore) clear_focus();
        if (belongs_to(p.hover, bc.root)) p.hover = nullptr;
        bc.items = items;
        bc.rebuild(mount, p.frame.blocked);
    }
    if (!bc.visible) {
        bc.root->RemoveProperty("display");
        bc.visible = true;
    }
    bc.box = slot;
    bc.root->SetClass("editor-header", p.options.compound_editor_header);
    place(bc.root, slot, p.frame.framebuffer_scale);
    p.context->Update();
    if (restore && !p.frame.blocked && !p.restore_button(previous, keyboard) && !bc.buttons.empty())
        p.focus_button(bc.buttons.front(), keyboard);
    bc.placed_scale = p.frame.framebuffer_scale;
    bc.last_blocked = p.frame.blocked;
    bc.cached_height = p.element_bounds(bc.root).height;
    return bc.cached_height;
}

void Workbench::hide_breadcrumbs(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.breadcrumbs.find(mount);
    if (at == p.breadcrumbs.end() || !at->second.visible) return;
    if (belongs_to(p.context->GetFocusElement(), at->second.root)) clear_focus();
    if (belongs_to(p.hover, at->second.root)) p.hover = nullptr;
    at->second.visible = false;
    at->second.placed_scale = 0;
    at->second.activated.reset();
    at->second.root->SetProperty("display", "none");
    p.context->Update();
}

std::optional<std::string> Workbench::take_breadcrumb_activation(std::string_view mount) {
    const auto at = impl_->breadcrumbs.find(mount);
    if (at == impl_->breadcrumbs.end()) return {};
    return std::exchange(at->second.activated, {});
}

Rect Workbench::place_overlay(const OverlayWidgetSpec& spec, const Rect& viewport) {
    auto& p = *impl_;
    if (spec.id.empty() || viewport.width <= 0.f || viewport.height <= 0.f) {
        hide_overlay(spec.id);
        return {};
    }
    auto [at, inserted] = p.overlays.try_emplace(spec.id);
    auto& ov = at->second;
    if (inserted) {
        try { ov.attach(*p.document, spec.id, p.frame); }
        catch (...) { p.overlays.erase(at); throw; }
    }
    const bool same_actions = ov.spec.actions.size() == spec.actions.size() &&
        std::equal(ov.spec.actions.begin(), ov.spec.actions.end(), spec.actions.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.label == b.label && a.primary == b.primary && a.enabled == b.enabled;
        });
    const bool same = ov.spec.title == spec.title && ov.spec.message == spec.message &&
        ov.spec.severity == spec.severity && ov.spec.dismissible == spec.dismissible && same_actions &&
        ov.language == language_revision();
    if (same && ov.visible && same_rect(ov.viewport, viewport) && ov.spec.anchor == spec.anchor &&
        same_rect(ov.spec.explicit_rect, spec.explicit_rect) &&
        ov.placed_scale == p.frame.framebuffer_scale && ov.last_blocked == p.frame.blocked)
        return ov.cached_bounds;
    const bool restore = !same && p.focused && belongs_to(p.context->GetFocusElement(), ov.root);
    const std::string previous = restore ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same) {
        if (restore) clear_focus();
        if (belongs_to(p.hover, ov.root)) p.hover = nullptr;
        ov.spec = spec;
        ov.language = language_revision();
        ov.rebuild(p.frame.blocked);
    } else {
        ov.spec.anchor = spec.anchor;
        ov.spec.explicit_rect = spec.explicit_rect;
    }
    if (!ov.visible) {
        ov.root->RemoveProperty("display");
        ov.visible = true;
    }
    ov.viewport = viewport;
    p.context->Update();
    ov.position(p.frame.scale, p.frame.framebuffer_scale);
    p.context->Update();
    if (restore && !p.frame.blocked) p.restore_button(previous, keyboard);
    ov.placed_scale = p.frame.framebuffer_scale;
    ov.last_blocked = p.frame.blocked;
    ov.cached_bounds = p.element_bounds(ov.root);
    if (point_in(ov.cached_bounds, p.last_pointer.first, p.last_pointer.second)) p.clear_dock_preview();
    return ov.cached_bounds;
}

void Workbench::hide_overlay(std::string_view id) {
    auto& p = *impl_;
    const auto at = p.overlays.find(id);
    if (at == p.overlays.end() || !at->second.visible) return;
    if (belongs_to(p.context->GetFocusElement(), at->second.root)) clear_focus();
    if (belongs_to(p.hover, at->second.root)) p.hover = nullptr;
    at->second.visible = false;
    at->second.placed_scale = 0;
    at->second.root->SetProperty("display", "none");
    p.context->Update();
}

std::optional<OverlayEvent> Workbench::take_overlay_event() {
    return std::exchange(impl_->pending_overlay_event, {});
}

bool Workbench::overlay_contains(float x, float y) const {
    const auto& p = *impl_;
    for (const auto& [oid, ov] : p.overlays)
        if (ov.visible && point_in(p.element_bounds(ov.root), x, y)) return true;
    return false;
}

float Workbench::place_action_bar(std::string_view mount, const Rect& slot, const std::vector<ActionBarItem>& items,
        bool floating, bool align_right) {
    auto& p = *impl_;
    if (items.empty() || slot.width <= 0.f || slot.height <= 0.f) {
        hide_action_bar(mount);
        return 0.f;
    }
    for (const auto& item : items) glyph_markup(item.glyph);
    auto at = p.action_bars.find(mount);
    const bool inserted = at == p.action_bars.end();
    if (inserted) at = p.action_bars.try_emplace(std::string(mount)).first;
    auto& bar = at->second;
    if (inserted) {
        try { bar.attach(*p.document, mount, p.frame); }
        catch (...) { p.action_bars.erase(at); throw; }
    }
    const bool same = bar.items.size() == items.size() &&
        std::equal(bar.items.begin(), bar.items.end(), items.begin(), same_action_item);
    if (same && bar.visible && bar.floating == floating && bar.align_right == align_right &&
        same_rect(bar.box, slot) && bar.placed_scale == p.frame.framebuffer_scale &&
        bar.last_blocked == p.frame.blocked)
        return bar.cached_height;
    if (bar.floating != floating) {
        bar.floating = floating;
        bar.root->SetClass("floating", floating);
    }
    bar.align_right = align_right;
    const bool header = p.options.compound_editor_header && !floating;
    bar.root->SetClass("editor-header", header);
    bar.root->SetClass("align-end", false);
    const bool restore = !same && p.focused && belongs_to(p.context->GetFocusElement(), bar.root);
    const std::string previous = restore ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same) {
        if (restore) clear_focus();
        if (belongs_to(p.hover, bar.root)) p.hover = nullptr;
        bar.items = items;
        bar.rebuild(mount, p.frame.blocked);
    }
    if (!bar.visible) {
        bar.root->RemoveProperty("display");
        bar.visible = true;
    }
    for (auto* btn : bar.buttons) {
        btn->SetClass("overflowed", false);
    }
    bar.box = slot;
    place(bar.root, slot, p.frame.framebuffer_scale);
    if (floating) {
        bar.root->RemoveProperty("width");
        bar.root->RemoveProperty("height");
        set_px(bar.root, "max-width", slot.width * p.frame.framebuffer_scale);
    } else {
        bar.root->RemoveProperty("max-width");
    }
    p.context->Update();

    // Enforce strict zero-overflow inside slot bounds so controls can never bleed across panes.
    const float right_reserve = floating ? (5.f * p.frame.scale) : 0.f;
    const float limit_right = slot.x + slot.width - right_reserve;
    bool hid_any = false;
    for (auto* btn : bar.buttons) {
        const Rect b = p.element_bounds(btn);
        if (b.width > 0.f && b.x + b.width > limit_right) {
            btn->SetClass("overflowed", true);
            hid_any = true;
        }
    }
    // Fit in command order, then align the surviving controls inside the full-width header slot.
    if (header && align_right) bar.root->SetClass("align-end", true);
    if (hid_any || (header && align_right)) p.context->Update();
    if (align_right && !header) {
        const Rect root_box = p.element_bounds(bar.root);
        const float aligned_x = std::max(slot.x, slot.x + slot.width - root_box.width);
        if (set_px(bar.root, "left", aligned_x * p.frame.framebuffer_scale)) {
            p.context->Update();
        }
    }
    if (restore && !p.frame.blocked && !p.restore_button(previous, keyboard) && !bar.buttons.empty())
        p.focus_button(bar.buttons.front(), keyboard);
    bar.placed_scale = p.frame.framebuffer_scale;
    bar.last_blocked = p.frame.blocked;
    bar.cached_height = p.element_bounds(bar.root).height;
    return bar.cached_height;
}

void Workbench::hide_action_bar(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.action_bars.find(mount);
    if (at == p.action_bars.end() || !at->second.visible) return;
    if (belongs_to(p.context->GetFocusElement(), at->second.root)) clear_focus();
    if (belongs_to(p.hover, at->second.root)) p.hover = nullptr;
    at->second.visible = false;
    at->second.placed_scale = 0;
    at->second.commands.clear();
    at->second.root->SetProperty("display", "none");
    p.context->Update();
}

std::vector<std::string> Workbench::take_action_bar_commands(std::string_view mount) {
    const auto at = impl_->action_bars.find(mount);
    if (at == impl_->action_bars.end()) return {};
    return std::exchange(at->second.commands, {});
}

bool Workbench::focus_view_tab(std::string_view view) {
    return focus_view_tab(view, FocusOrigin::Keyboard);
}

bool Workbench::focus_view_tab(std::string_view view, FocusOrigin origin) {
    auto& p = *impl_;
    const bool keyboard = origin == FocusOrigin::Keyboard;
    for (const bool section : {true, false}) for (const auto& [mount, header] : p.headers) if (header.visible) {
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            if (item.view_tab() == view && item.stack_section() == section && (section || item.selected) &&
                    p.focus_button(header.buttons[i], keyboard)) return true;
        }
    }
    // A view without a tab of its own focuses the selected container tab that stands for it.
    for (const auto& [mount, header] : p.headers) if (header.visible)
        for (std::size_t i = 0; i < header.items.size(); ++i)
            if (header.items[i].selected && !header.items[i].is_title() && header.items[i].single_view() == view &&
                    p.focus_button(header.buttons[i], keyboard)) return true;
    return false;
}

std::string_view Workbench::focused_view_tab() const {
    if (!keyboard_active()) return {};
    const auto hit = impl_->header_at(impl_->context->GetFocusElement());
    if (!hit.item || hit.item->is_title()) return {};
    return hit.item->single_view().empty() ? hit.item->view_tab() : hit.item->single_view();
}

void Workbench::hide_view_header(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible) return;
    auto& header = at->second;
    p.invalidate_dock_surface(header.root);
    if (view_header_focused(mount)) clear_focus();
    if (belongs_to(p.hover, header.root)) p.hover = nullptr;
    if (p.view_menu && p.view_menu->mount == mount) {
        if (p.view_menu_live()) close_quick_pick();
        p.view_menu.reset();
    }
    header.menu.clear();
    header.menu_refused = false;
    header.set_dimmed(*p.document, {}, p.frame, false);
    header.active_editor = false;
    header.visible = false;
    header.placed_scale = 0;
    header.commands.clear();
    header.root->SetProperty("display", "none");
    p.context->Update();
}

Rect Workbench::view_header_bounds(std::string_view mount) const {
    const auto at = impl_->headers.find(mount);
    return at != impl_->headers.end() && at->second.visible ? impl_->element_bounds(at->second.root) : Rect{};
}

std::vector<EditorTabGesture> Workbench::take_editor_tab_gestures() {
    return std::exchange(impl_->editor_gestures, {});
}

bool Workbench::focus_editor_header() {
    // A host can also mount its own strips without a controller to designate the active group.
    for (const bool active : {true, false})
        for (const auto& [mount, header] : impl_->headers)
            if (header.visible && header.editor_strip && header.active_editor == active && focus_view_header(mount))
                return true;
    auto& p = *impl_;
    if (!p.options.compound_editor_header) return false;
    // A compound header can be assembled in any mount order. Enter it in visual reading order.
    Rml::Element* first = nullptr;
    Rect position;
    const auto consider = [&](const auto& row) {
        for (auto* button : row.buttons) {
            if (button->HasAttribute("disabled")) continue;
            const auto box = p.button_bounds(button);
            if (box.width <= 0 || box.height <= 0) continue;
            if (!first || row.box.y < position.y || (row.box.y == position.y && row.box.x < position.x)) {
                first = button;
                position = row.box;
            }
            break;
        }
    };
    for (const auto& [mount, bar] : p.action_bars) if (bar.visible && !bar.floating) consider(bar);
    for (const auto& [mount, bc] : p.breadcrumbs) if (bc.visible) consider(bc);
    return p.focus_button(first);
}

bool Workbench::editor_header_focused() const {
    const auto& p = *impl_;
    if (!p.focused) return false;
    const auto* focus = p.context->GetFocusElement();
    for (const auto& [mount, header] : p.headers)
        if (header.visible && header.editor_strip && belongs_to(focus, header.root)) return true;
    if (p.options.compound_editor_header) {
        for (const auto& [mount, bar] : p.action_bars)
            if (bar.visible && !bar.floating && belongs_to(focus, bar.root)) return true;
        for (const auto& [mount, bc] : p.breadcrumbs)
            if (bc.visible && belongs_to(focus, bc.root)) return true;
    }
    return false;
}

bool Workbench::focus_view_header(std::string_view mount) {
    return focus_view_header(mount, FocusOrigin::Keyboard);
}

bool Workbench::focus_view_header(std::string_view mount, FocusOrigin origin) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible) return false;
    const auto& header = at->second;
    // The selected view tab comes first, then the selected container tab, then any control.
    for (const int pass : {0, 1, 2}) {
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            const bool view = !item.view_tab().empty() || !item.editor_tab().empty();
            const bool wanted = pass == 2 || (item.selected && (pass == 0 ? view : !item.container_tab().empty()));
            if (!item.is_title() && wanted && p.focus_button(header.buttons[i], origin == FocusOrigin::Keyboard)) return true;
        }
    }
    return false;
}

bool Workbench::view_header_focused(std::string_view mount) const {
    const auto& p = *impl_;
    const auto at = p.headers.find(mount);
    return p.focused && at != p.headers.end() && at->second.visible &&
        belongs_to(p.context->GetFocusElement(), at->second.root);
}

CollectionView& Workbench::Impl::collection_mount(std::string_view mount) {
    if (const auto at = collections.find(mount); at != collections.end()) return at->second;
    if (!mount.empty() && !valid_id(mount)) throw std::invalid_argument("Invalid collection mount ID");
    const auto at = collections.try_emplace(std::string(mount)).first;
    try { at->second.attach(*document, mount, frame); }
    catch (...) { collections.erase(at); throw; }
    return at->second;
}

void Workbench::Impl::sync_collection_rows() {
    bool changed = false;
    for (auto& [mount, collection] : collections) changed |= collection.sync_rows();
    if (changed) context->Update();
}

void Workbench::Impl::submit_collection_accessibility(CollectionView& view) {
    if (!view.submit_accessibility(collection_requests)) return;
    dispatch_due = true;
    context->Update();
    focused = true;
    show_keyboard_navigation(true);
}

void Workbench::place_collection(const CollectionSnapshot& snapshot, const Rect& box, std::string_view mount,
        std::optional<ViewArea> area) {
    auto& p = *impl_;
    auto& view = p.collection_mount(mount);
    const bool restyled = view.use_area(area);
    view.present(snapshot, box, p.frame, p.keyboard_navigation);
    if (restyled) p.context->Update();
    p.submit_collection_accessibility(view);
}

void Workbench::place_collection(std::shared_ptr<const CollectionSnapshot> snapshot, const Rect& box,
        std::string_view mount, std::optional<ViewArea> area) {
    auto& p = *impl_;
    auto& view = p.collection_mount(mount);
    const bool restyled = view.use_area(area);
    view.present(std::move(snapshot), box, p.frame, p.keyboard_navigation);
    if (restyled) p.context->Update();
    p.submit_collection_accessibility(view);
}

void Workbench::hide_collection(std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    if (at == impl_->collections.end()) return;
    if (collection_focused(mount)) clear_focus();
    at->second.hide();
}

void Workbench::finish_collections() {
    impl_->collection_requests.clear();
    for (const auto& [mount, collection] : impl_->collections)
        if (!collection.submitted) hide_collection(mount);
}

Rect Workbench::collection_bounds(std::string_view mount) const {
    const auto& p = *impl_;
    const auto at = p.collections.find(mount);
    return at == p.collections.end() ? Rect{} : at->second.bounds(p.frame.framebuffer_scale);
}

CollectionViewport Workbench::collection_viewport(std::string_view mount) const {
    const auto at = impl_->collections.find(mount);
    return at == impl_->collections.end() ? CollectionViewport{} : at->second.viewport();
}

std::string_view Workbench::collection_selection(std::string_view mount) const {
    const auto at = impl_->collections.find(mount);
    return at == impl_->collections.end() ? std::string_view{} : at->second.selection();
}

bool Workbench::select_collection_row(std::string_view row, std::string_view mount, bool reveal) {
    const auto at = impl_->collections.find(mount);
    return at != impl_->collections.end() && at->second.select(row, reveal);
}

bool Workbench::reveal_collection_row(std::string_view row, std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    return at != impl_->collections.end() && at->second.scroll_to(row);
}

std::optional<std::string> Workbench::take_collection_activation(std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    if (at == impl_->collections.end()) return {};
    auto interaction = at->second.take_interaction();
    if (!interaction || interaction->action != at->second.activation_action()) return {};
    return std::move(interaction->row);
}

std::optional<CollectionInteraction> Workbench::take_collection_interaction(std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    return at == impl_->collections.end() ? std::nullopt : at->second.take_interaction();
}

void Workbench::select_collection_rows(std::string_view primary, const std::function<bool(std::string_view)>& selected,
        std::string_view mount) {
    const auto at = impl_->collections.find(mount);
    if (at != impl_->collections.end()) at->second.select_rows(primary, selected);
}

bool Workbench::focus_collection(std::string_view mount) {
    return focus_collection(mount, FocusOrigin::Keyboard);
}

bool Workbench::focus_collection(std::string_view mount, FocusOrigin origin) {
    auto& p = *impl_;
    const auto at = p.collections.find(mount);
    const bool keyboard = origin == FocusOrigin::Keyboard;
    if (at == p.collections.end() || !at->second.focus_current(keyboard)) return false;
    p.focused = true;
    p.show_keyboard_navigation(keyboard);
    return true;
}

bool Workbench::collection_focused() const {
    const auto& p = *impl_;
    return p.focused && std::any_of(p.collections.begin(), p.collections.end(), [&](const auto& entry) {
        return entry.second.owns(p.context->GetFocusElement());
    });
}

bool Workbench::collection_focused(std::string_view mount) const {
    const auto& p = *impl_;
    const auto at = p.collections.find(mount);
    return p.focused && at != p.collections.end() && at->second.owns(p.context->GetFocusElement());
}

} // namespace rmlui_visual
