#include "workbench_impl.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

float Workbench::rail_width() const {
    if (impl_->activity_position != ActivityBarPosition::Side) return 0.f;
    return impl_->rail_element->GetBox().GetSize(Rml::BoxArea::Border).x / impl_->frame.framebuffer_scale;
}

void Workbench::set_activity_position(ActivityBarPosition position, SideBarPosition sidebar) {
    auto& p = *impl_;
    if (p.activity_position == position && p.sidebar_position == sidebar) return;
    p.activity_position = position;
    p.sidebar_position = sidebar;
    p.rail_element->SetClass("top", position == ActivityBarPosition::Top);
    p.rail_element->SetClass("right", position == ActivityBarPosition::Side && sidebar == SideBarPosition::Right);
    p.rail_element->SetClass("hidden", position == ActivityBarPosition::Hidden);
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
                old.badge_alert == next.badge_alert;
        });
    const auto same_state = same_content &&
        std::equal(p.activities.begin(), p.activities.end(), items.begin(), [](const auto& old, const auto& next) {
            return old.title == next.title && old.selected == next.selected;
        });
    if (same_state) return;
    if (!same_content) {
        if (std::any_of(p.options.controls.begin(), p.options.controls.end(), [](const auto& control) {
                return control.section == Section::Activity;
            })) throw std::invalid_argument("Activity destinations share a slot with registered controls");
        std::unordered_set<std::string_view> ids;
        for (const auto& item : items)
            if (!valid_id(item.id) || !ids.insert(item.id).second || p.find_control(item.id))
                throw std::invalid_argument("Invalid or duplicate activity ID: " + item.id);
    }
    const bool restore = !same_content && p.focused && belongs_to(p.context->GetFocusElement(), p.activity_element);
    const auto previous = restore ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!same_content) {
        if (restore) clear_focus();
        if (belongs_to(p.hover, p.activity_element)) p.hover = nullptr;
        p.activity_buttons = render_activity(p.activity_element, items, p.options);
    }
    p.activities = items;
    p.activity_supplied = true;
    p.sync_activity(p.frame.blocked);
    p.context->Update();
    if (restore && !p.restore_button(previous, keyboard)) focus_section(Section::Activity);
}

void Workbench::place_rail(float x, float y, float height) {
    place_rail({x, y, 0, height});
}

void Workbench::place_rail(const Rect& bounds) {
    auto& p = *impl_;
    const auto scale = p.frame.framebuffer_scale;
    if (same_rect(p.rail, bounds) && p.rail_placed_scale == scale) return;
    p.rail = bounds;
    if (bounds.width <= 0.f && bounds.height <= 0.f) {
        p.rail_visible = false;
        p.rail_element->SetProperty("display", "none");
        p.rail_element->RemoveProperty("width");
        p.rail_element->RemoveProperty("height");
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
}

float Workbench::place_toolbar(float x, float y, float width, std::string_view title, std::string_view overflow_label,
        bool overflow_actions) {
    set_toolbar_visible(true);
    auto& p = *impl_;
    if (p.toolbar.width != width || p.toolbar_caption != title || p.toolbar_more_label != overflow_label ||
            p.toolbar_extra_actions != overflow_actions) {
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

Rect Workbench::place_command_center(const Rect& slot, const CommandCenterLabels& labels,
        bool quick_open_enabled, bool palette_enabled) {
    auto& p = *impl_;
    if (!std::isfinite(slot.x) || !std::isfinite(slot.y) || !std::isfinite(slot.width) ||
            !std::isfinite(slot.height) || slot.width < 0 || slot.height < 0)
        throw std::invalid_argument("Invalid command center slot");
    p.top_bar_bottom = std::clamp(slot.y + slot.height, 0.f, static_cast<float>(p.frame.height));
    const auto scale = p.frame.scale;
    const float height = design_metric(*p.document, "--size-control") * scale;
    if (slot.width < command_center_min_width * scale || slot.height < height) {
        hide_view_header(command_center_mount);
        return {};
    }
    const float width = std::min(slot.width, std::max(command_center_min_width * scale,
        std::min(p.frame.width * command_center_share, command_center_max_dp * scale)));
    const bool compact = width < command_center_compact_dp * scale;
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
        search->SetInnerRML(label_markup("$(search)") + escaped(label));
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
    const auto text = [&](const char* source) { return translate ? translate(source) : std::string(source); };
    const bool custom = p.title_frame && p.title_frame->active();
    const bool maximized = custom && p.title_frame->maximized();
    if (bar.app_glyph != content.app_icon) {
        bar.app_glyph = content.app_icon;
        bar.show_app_icon();
    }
    const auto same_menu = [](const MenuBarMenu& a, const MenuBarMenu& b) {
        return a.id == b.id && a.title == b.title && a.surface == b.surface;
    };
    auto application_label = text("Application Menu");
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
            if (!session->id.empty() && found == bar.menus.end()) close_quick_pick();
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
    bar.set_labels({text("Minimize"), text(maximized ? "Restore" : "Maximize"), text("Close")});
    bar.maximize->SetClass("hover", custom && p.title_frame->maximize_hovered());
    if (!bar.visible) {
        bar.root->RemoveProperty("display");
        bar.visible = true;
    }
    bar.width = static_cast<float>(p.frame.width);
    set_px(bar.root, "width", bar.width * p.frame.framebuffer_scale);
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
        const bool collapse = right - (titles.x + bar.expanded_width) < command_center_min_width * p.frame.scale;
        if (collapse != bar.collapsed) {
            const auto focused_menu = p.focused_menu();
            bar.show_collapsed(collapse);
            p.context->Update();
            if (focused_menu) p.focus_button(bar.shown_title(*focused_menu < bar.menus.size() ? *focused_menu : 0));
        }
    }
    const auto app = p.element_bounds(bar.app_icon);
    const auto titles = p.element_bounds(bar.menubar);
    const float left = titles.width > 0 ? titles.x + titles.width : app.width > 0 ? app.x + app.width : 0.f;
    const auto center = place_command_center({left, 0, std::max(0.f, right - left), height}, content.labels,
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

std::optional<MenuBarRequest> Workbench::take_menu_bar_request() {
    auto& p = *impl_;
    auto pending = std::exchange(p.menu_request, std::nullopt);
    if (!pending) return {};
    return std::move(pending->second);
}

bool Workbench::open_menu_bar_menu(const MenuBarRequest& request, QuickPickPrompt prompt) {
    auto& p = *impl_;
    const auto& bar = p.title_bar;
    const auto index = [&]() -> std::optional<std::size_t> {
        if (!bar.visible || bar.menus.empty() || p.frame.blocked) return {};
        if (request.menu.empty()) {
            if (request.surface != menu_bar_surface) return {};
            return bar.menus.size();
        }
        const auto found = std::find_if(bar.menus.begin(), bar.menus.end(),
            [&](const auto& menu) { return menu.id == request.menu; });
        if (found == bar.menus.end() || found->surface != request.surface) return {};
        return static_cast<std::size_t>(found - bar.menus.begin());
    }();
    if (!index || p.button_bounds(bar.shown_title(*index)).width <= 0) {
        // A menu that cannot open ends the session it was handed.
        if (std::exchange(p.menu_handoff, std::nullopt) && !p.active_menu()) p.leave_menu_bar();
        return false;
    }
    p.menu_handoff.reset();
    prompt.presentation = QuickPickPresentation::Menu;
    p.open_picker(prompt, request.keyboard);
    p.menu_session = Impl::MenuSession{*index, p.picker_session, request.menu, request.surface};
    p.title_bar.set_open(index);
    return true;
}

bool Workbench::focus_menu_bar() {
    auto& p = *impl_;
    if (quick_pick_open() || !p.title_bar.visible || p.title_bar.menus.empty()) return false;
    const bool entering = !p.focused_menu();
    Impl::MenuReturn saved{p.focused ? std::string(focused_control()) : std::string(), p.keyboard_navigation};
    if (!p.focus_button(p.title_bar.shown_title(0))) return false;
    if (entering) {
        p.menu_return = std::move(saved);
        p.menu_bar_return = false;
    }
    return true;
}

bool Workbench::menu_bar_focused() const { return impl_->focused_menu().has_value(); }

bool Workbench::take_menu_bar_return() { return std::exchange(impl_->menu_bar_return, false); }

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
    const auto previous = changing && status_bar_focused() ? std::string(focused_control()) : std::string{};
    const bool keyboard = p.keyboard_navigation;
    if (!previous.empty()) clear_focus();
    if (changing && p.status.owns(p.hover)) p.hover = nullptr;
    p.status.present(snapshot, slot, p.frame);
    if (!previous.empty()) p.restore_button(previous, keyboard);
}

std::vector<StatusInvocation> Workbench::take_status_actions() { return impl_->status.take_actions(); }

bool Workbench::focus_status_bar() { return impl_->focus_button(impl_->status.first_action()); }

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
    const auto same_content = header.items.size() == items.size() &&
        std::equal(header.items.begin(), header.items.end(), items.begin(), [](const auto& previous, const auto& next) {
            return previous.id == next.id && previous.title == next.title && previous.row == next.row &&
                previous.glyph == next.glyph;
        });
    const auto same_state = same_content &&
        std::equal(header.items.begin(), header.items.end(), items.begin(), [](const auto& previous, const auto& next) {
            return previous.enabled == next.enabled && previous.selected == next.selected &&
                previous.draggable == next.draggable && previous.expanded == next.expanded &&
                previous.editor == next.editor && previous.pinned == next.pinned &&
                previous.dirty == next.dirty && previous.disabled_reason == next.disabled_reason &&
                previous.first_section == next.first_section && previous.single_view() == next.single_view();
        });
    const float scale = p.frame.scale * p.frame.framebuffer_scale;
    const bool fit = !same_state || header.compact != compact || header.box.width != width ||
        header.maximum_height != maximum_height || header.measured_scale != scale || !header.visible;
    if (same_state && !fit && header.visible && header.box.x == x && header.box.y == y &&
            header.placed_scale == p.frame.framebuffer_scale) {
        p.sync_view_menu(*this, mount);
        return header.cached_height;
    }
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
    header.position(p.frame.framebuffer_scale);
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
        if (!p.restore_button(overflow, keyboard)) focus_view_header(mount);
    }
    header.placed_scale = p.frame.framebuffer_scale;
    header.cached_height = p.element_bounds(header.root).height;
    p.sync_view_menu(*this, mount);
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
    if (elements.empty()) p.sashes.erase(at);
    p.context->Update();
}

void Workbench::set_view_sash_state(std::string_view mount, std::optional<std::size_t> hovered,
        std::optional<std::size_t> active) {
    const auto at = impl_->sashes.find(mount);
    if (at == impl_->sashes.end()) return;
    bool changed = false;
    for (std::size_t i = 0; i < at->second.size(); ++i) {
        auto* element = at->second[i];
        if (element->IsClassSet("hovered") == (hovered == i) && element->IsClassSet("active") == (active == i)) continue;
        element->SetClass("hovered", hovered == i);
        element->SetClass("active", active == i);
        changed = true;
    }
    if (changed) impl_->context->Update();
}

void Workbench::set_view_drop_zones(std::vector<ViewDropZone> zones) {
    impl_->view_drop_zones = std::move(zones);
}

void Workbench::set_container_drop_zones(std::vector<ContainerDropZone> zones) {
    impl_->container_drop_zones = std::move(zones);
}

void Workbench::set_editor_drop_zones(std::vector<EditorDropZone> zones) {
    impl_->editor_drop_zones = std::move(zones);
}

bool Workbench::view_drag_active() const {
    return impl_->view_drag.has_value() || impl_->container_drag.has_value();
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
    if (!same) {
        if (belongs_to(p.hover, bc.root)) p.hover = nullptr;
        bc.items = items;
        bc.rebuild(mount, p.frame.blocked);
    }
    if (!bc.visible) {
        bc.root->RemoveProperty("display");
        bc.visible = true;
    }
    bc.box = slot;
    place(bc.root, slot, p.frame.framebuffer_scale);
    p.context->Update();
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
        ov.spec.severity == spec.severity && ov.spec.dismissible == spec.dismissible && same_actions;
    if (same && ov.visible && same_rect(ov.viewport, viewport) && ov.spec.anchor == spec.anchor &&
        same_rect(ov.spec.explicit_rect, spec.explicit_rect) &&
        ov.placed_scale == p.frame.framebuffer_scale && ov.last_blocked == p.frame.blocked)
        return ov.cached_bounds;
    if (!same) {
        if (belongs_to(p.hover, ov.root)) p.hover = nullptr;
        ov.spec = spec;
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
    ov.placed_scale = p.frame.framebuffer_scale;
    ov.last_blocked = p.frame.blocked;
    ov.cached_bounds = p.element_bounds(ov.root);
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

float Workbench::place_action_bar(std::string_view mount, const Rect& slot, const std::vector<ActionBarItem>& items) {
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
        std::equal(bar.items.begin(), bar.items.end(), items.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.label == b.label && a.glyph == b.glyph &&
                a.disabled_reason == b.disabled_reason && a.enabled == b.enabled && a.selected == b.selected;
        });
    if (same && bar.visible && same_rect(bar.box, slot) &&
        bar.placed_scale == p.frame.framebuffer_scale && bar.last_blocked == p.frame.blocked)
        return bar.cached_height;
    if (!same) {
        if (belongs_to(p.hover, bar.root)) p.hover = nullptr;
        bar.items = items;
        bar.rebuild(mount, p.frame.blocked);
    }
    if (!bar.visible) {
        bar.root->RemoveProperty("display");
        bar.visible = true;
    }
    bar.box = slot;
    place(bar.root, slot, p.frame.framebuffer_scale);
    p.context->Update();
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
    auto& p = *impl_;
    for (const bool section : {true, false}) for (const auto& [mount, header] : p.headers) if (header.visible) {
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            if (item.view_tab() == view && item.stack_section() == section && (section || item.selected) &&
                    p.focus_button(header.buttons[i])) return true;
        }
    }
    // A view without a tab of its own focuses the selected container tab that stands for it.
    for (const auto& [mount, header] : p.headers) if (header.visible)
        for (std::size_t i = 0; i < header.items.size(); ++i)
            if (header.items[i].selected && header.items[i].single_view() == view && p.focus_button(header.buttons[i]))
                return true;
    return false;
}

void Workbench::hide_view_header(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible) return;
    auto& header = at->second;
    if (view_header_focused(mount)) clear_focus();
    if (belongs_to(p.hover, header.root)) p.hover = nullptr;
    if (p.view_menu && p.view_menu->mount == mount) {
        if (p.view_menu_live()) close_quick_pick();
        p.view_menu.reset();
    }
    header.menu.clear();
    header.menu_refused = false;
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

std::vector<std::string> Workbench::take_view_commands(std::string_view mount) {
    auto& p = *impl_;
    const auto at = p.headers.find(mount);
    if (at == p.headers.end()) return {};
    auto& header = at->second;
    // The view menu's choice arrives as its entry's ID, and a dismissal as its Menu item's ID, which closes the menu.
    if (p.view_menu && p.view_menu->mount == mount && p.view_menu_live())
        if (auto result = p.quick_pick->take_result()) {
            close_quick_pick();
            const bool overflow = std::exchange(p.view_menu, std::nullopt)->overflow;
            const auto anchor = std::find_if(header.items.begin(), header.items.end(),
                [](const auto& item) { return item.is_menu() && !item.is_overflow() && item.selected; });
            if (!result->dismissed()) header.commands.push_back(result->id);
            else if (!overflow && anchor != header.items.end()) header.commands.push_back(anchor->id);
            if (!overflow) header.menu_refused = true;
        }
    return std::exchange(header.commands, {});
}

bool Workbench::open_view_header_overflow(std::string_view mount) {
    auto& p = *impl_;
    p.release_stale_view_menu();
    const auto at = p.headers.find(mount);
    if (at == p.headers.end() || !at->second.visible || p.frame.blocked || quick_pick_open() || p.view_menu)
        return false;
    const auto& header = at->second;
    const auto more = std::find_if(header.items.begin(), header.items.end(),
        [](const auto& item) { return item.is_overflow(); });
    if (more == header.items.end()) return false;
    const auto box = p.button_bounds(header.buttons[static_cast<std::size_t>(more - header.items.begin())]);
    const auto entries = overflow_entries(header);
    if (box.width <= 0 || box.height <= 0 || entries.empty()) return false;
    open_quick_pick({more->title, {}, QuickPickPresentation::Menu});
    if (!quick_pick_open()) return false;
    p.view_menu = Impl::ViewMenu{std::string(mount), p.picker_session, true};
    p.place_choices(entries, {0, 0, static_cast<float>(p.frame.width), static_cast<float>(p.frame.height)}, box);
    return true;
}

std::vector<EditorTabGesture> Workbench::take_editor_tab_gestures() {
    return std::exchange(impl_->editor_gestures, {});
}

bool Workbench::focus_view_header(std::string_view mount) {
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
            if (!item.is_title() && wanted && p.focus_button(header.buttons[i])) return true;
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

std::optional<std::string> Workbench::take_collection_activation(std::string_view mount) {
    auto interaction = take_collection_interaction(mount);
    if (!interaction || interaction->action != CollectionAction::Select) return {};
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
    auto& p = *impl_;
    const auto at = p.collections.find(mount);
    if (at == p.collections.end() || !at->second.focus_current(true)) return false;
    p.focused = true;
    p.show_keyboard_navigation(true);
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

void Workbench::open_quick_pick(QuickPickPrompt prompt) {
    auto& p = *impl_;
    if (std::exchange(p.menu_handoff, std::nullopt) && !p.active_menu()) p.leave_menu_bar();
    p.open_picker(prompt, false);
}

bool Workbench::quick_pick_open() const { return impl_->quick_pick && impl_->quick_pick->is_open(); }

std::uint64_t Workbench::quick_pick_session() const { return impl_->picker_session; }

void Workbench::update_quick_pick(QuickPickPrompt prompt, const QuickPickHeader& header,
        std::optional<std::string_view> query) {
    if (quick_pick_open()) impl_->quick_pick->update(prompt, header, query);
}

std::string_view Workbench::quick_pick_query() const {
    return quick_pick_open() ? impl_->quick_pick->query() : std::string_view{};
}

void Workbench::close_quick_pick() {
    auto& p = *impl_;
    if (!quick_pick_open()) return;
    const auto* menu = p.active_menu();
    const auto session = menu ? std::optional{*menu} : std::nullopt;
    p.quick_pick->close();
    p.picker_requests.clear();
    p.document->SetClass("keyboard-navigation", p.keyboard_navigation);
    p.sync_list_focus();
    if (!session) return;
    // Escape returns to the menu's title, as VS Code's menu bar does. Anything else leaves the bar.
    p.menu_session.reset();
    p.title_bar.set_open({});
    if (session->escape) p.focus_button(p.title_bar.shown_title(session->menu));
    else if (!p.menu_handoff) p.leave_menu_bar();
}

// A view header's menu holds the Quick Pick until it closes, so a host's placement does not replace its entries.
float Workbench::place_quick_pick(const std::vector<CommandContribution>& items, const Rect& limits) {
    if (impl_->view_menu_live()) return 0;
    return impl_->place_choices(items, limits).height;
}

Rect Workbench::place_view_menu(const std::vector<CommandContribution>& items, const Rect& anchor, const Rect& limits) {
    if (impl_->view_menu_live()) return {};
    return impl_->place_choices(items, limits, anchor);
}

void Workbench::input_quick_pick(const QuickPickInput& input) {
    if (!quick_pick_open()) return;
    auto& p = *impl_;
    if (auto* menu = p.active_menu()) {
        // A menu bar menu gives way to the menu whose title the pointer moves onto or Left and Right reach.
        const auto& bar = p.title_bar;
        const std::pair point{input.pointer.x, input.pointer.y};
        const bool moved = menu->pointer && *menu->pointer != point;
        menu->pointer = point;
        std::optional<std::pair<std::size_t, bool>> next;
        for (std::size_t i = 0; moved && !bar.collapsed && i < bar.menu_titles.size(); ++i)
            if (i != menu->menu && point_in(p.button_bounds(bar.menu_titles[i]), point.first, point.second))
                next.emplace(i, false);
        const auto count = bar.menus.size();
        for (const auto key : input.keys) {
            if (key == QuickPickKey::Dismiss) {
                menu->escape = true;
                break;
            }
            if ((key == QuickPickKey::Left || key == QuickPickKey::Right) && menu->menu < count)
                next.emplace((menu->menu + (key == QuickPickKey::Right ? 1 : count - 1)) % count, true);
        }
        if (next && next->first != menu->menu) {
            p.request_menu(next->first, next->second);
            p.menu_handoff = p.frames;
            QuickPickInput dismiss;
            dismiss.pointer = Input{input.pointer.x, input.pointer.y};
            dismiss.keys = {QuickPickKey::Dismiss};
            p.quick_pick->input(dismiss);
            return;
        }
    }
    p.quick_pick->input(input);
}

std::optional<QuickPickResult> Workbench::take_quick_pick_result(bool keep_open) {
    auto& p = *impl_;
    if (!quick_pick_open() || p.view_menu_live()) return {};
    auto result = p.quick_pick->take_result();
    // A menu chosen in the collapsed menu goes on with the session.
    const auto* menu = p.active_menu();
    const auto& menus = p.title_bar.menus;
    if (result && menu && menu->menu == menus.size() && std::any_of(menus.begin(), menus.end(),
            [&](const auto& item) { return item.id == result->id; }))
        p.menu_handoff = p.frames;
    if (result && (!keep_open || result->dismissed())) close_quick_pick();
    return result;
}

Rect Workbench::quick_pick_bounds(std::string_view id, QuickPickPart part) const {
    return quick_pick_open() ? impl_->quick_pick->bounds(id, part) : Rect{};
}

std::optional<Rect> Workbench::quick_pick_caret() const {
    const auto& p = *impl_;
    if (!quick_pick_open() || !p.system.caret) return {};
    const auto caret = *p.system.caret;
    const auto ratio = p.frame.framebuffer_scale;
    return Rect{caret.x / ratio, caret.y / ratio, 0, caret.height / ratio};
}

void Workbench::render_quick_pick(int width, int height) {
    if (!quick_pick_open()) return;
    auto& p = *impl_;
    p.quick_pick->update_context();
    render_frame(*p.backend, width, height, [&] { p.quick_pick->render(); });
}


} // namespace rmlui_visual
