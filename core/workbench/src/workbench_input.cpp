#include "workbench_impl.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

bool Workbench::contains(float x, float y) const {
    const auto& p = *impl_;
    const auto hit = [=](const Rect& box) { return point_in(box, x, y); };
    for (std::size_t i = 0; i < p.buttons.size(); ++i) {
        if (p.visible(i) && hit(p.button_bounds(p.buttons[i]))) return true;
    }
    if (p.activity_supplied && hit(p.element_bounds(p.activity_element))) return true;
    if (hit(p.button_bounds(p.toolbar_title)) || hit(p.button_bounds(p.toolbar_more))) return true;
    if (p.title_bar.visible && hit(p.element_bounds(p.title_bar.root))) return true;
    if (hit(p.status.bounds(p.frame.framebuffer_scale))) return true;
    for (const auto& [mount, header] : p.headers)
        if (header.visible && hit(p.element_bounds(header.root))) return true;
    for (const auto& [mount, bc] : p.breadcrumbs)
        if (bc.visible && hit(p.element_bounds(bc.root))) return true;
    for (const auto& [oid, ov] : p.overlays)
        if (ov.visible && hit(p.element_bounds(ov.root))) return true;
    for (const auto& [mount, bar] : p.action_bars)
        if (bar.visible && hit(p.element_bounds(bar.root))) return true;
    for (const auto& [mount, list] : p.sash_controller.mounts())
        for (const auto& sash : list)
            if (sash.enabled && hit(sash.hit_rect)) return true;
    return std::any_of(p.collections.begin(), p.collections.end(), [&](const auto& entry) {
        return hit(entry.second.bounds(p.frame.framebuffer_scale));
    });
}

bool Workbench::keyboard_active() const {
    return impl_->focused && !impl_->frame.blocked && !quick_pick_open();
}

bool Workbench::focus_section(Section section) {
    auto& p = *impl_;
    for (const bool prefer_selected : {true, false}) {
        if (section == Section::Activity) for (std::size_t i = 0; i < p.activities.size(); ++i) {
            if ((!prefer_selected || p.activities[i].selected) && p.focus_button(p.activity_buttons[i])) return true;
        }
        for (std::size_t i = 0; i != p.options.controls.size(); ++i) {
            if (p.options.controls[i].section == section && (!prefer_selected || p.states[i].selected) && p.focus_button(p.buttons[i]))
                return true;
        }
    }
    return section == Section::Toolbar && p.focus_button(p.toolbar_more);
}

bool Workbench::focus_control(std::string_view id) {
    return impl_->restore_button(id, true);
}

bool Workbench::toolbar_focused() const {
    const auto& p = *impl_;
    return p.focused && belongs_to(p.context->GetFocusElement(), p.toolbar_element);
}

std::string_view Workbench::focused_control() const {
    const auto& p = *impl_;
    if (!p.focused) return {};
    const auto element = p.context->GetFocusElement();
    if (!element) return {};
    if (!element->GetId().empty() && p.find_button(element->GetId()) == element) return element->GetId();
    for (const auto& [mount, collection] : p.collections) {
        const auto id = collection.focused_id(element);
        if (!id.empty()) return id;
    }
    return {};
}

void Workbench::clear_focus() {
    auto& p = *impl_;
    p.menu_return.reset();
    for (auto& [mount, collection] : p.collections) collection.release_pointer();
    auto* element = p.context->GetFocusElement();
    if (p.focused && belongs_to(element, p.document)) element->Blur();
    p.focused = false;
    p.show_keyboard_navigation(false);
}

bool Workbench::accessibility_observed() const { return impl_->accessibility.observed(); }

void Workbench::publish_accessibility(AccessibilityFrame host) {
    auto& p = *impl_;
    if (!p.accessibility.observed()) return;
    if (host.modal) {
        p.accessibility.publish(std::move(host), p.frame.width, p.frame.height);
        return;
    }
    if (quick_pick_open()) {
        AccessibilityFrame picker;
        p.quick_pick->describe_accessibility(picker);
        p.accessibility.publish(std::move(picker), p.frame.width, p.frame.height);
        return;
    }
    const auto* focus = p.focused && !p.frame.blocked ? p.context->GetFocusElement() : nullptr;
    const auto describe = [&](Rml::Element* element, const std::string& parent, std::optional<bool> selected = {},
            std::optional<bool> expanded = {}, std::optional<AccessibleRole> as = {}) {
        const auto bounds = p.button_bounds(element);
        if (bounds.width <= 0 || bounds.height <= 0) return;
        const auto role = as ? *as : selected.has_value() ? AccessibleRole::Tab : AccessibleRole::Button;
        auto& node = host.controls.emplace_back("control/" + element->GetId(), parent,
            element->GetAttribute<Rml::String>("aria-label", ""), role, bounds);
        node.enabled = node.focusable = !p.frame.blocked && !element->HasAttribute("disabled");
        node.invokable = true;
        node.selected = selected;
        node.expanded = expanded;
        if (focus == element) host.focused = node.id;
    };
    if (p.rail.width > 0 && p.rail.height > 0) {
        host.controls.emplace_back("activity", "", "Activity Bar", AccessibleRole::TabList, p.rail);
        for (std::size_t i = 0; i < p.activities.size(); ++i)
            describe(p.activity_buttons[i], "activity", p.activities[i].selected);
    }
    if (p.toolbar_visible && p.toolbar.height > 0) {
        host.controls.emplace_back("toolbar", "", p.toolbar_caption, AccessibleRole::Toolbar, p.toolbar);
        describe(p.toolbar_more, "toolbar");
    }
    if (p.title_bar.visible) {
        host.controls.emplace_back("titlebar", "", "", AccessibleRole::Group, p.element_bounds(p.title_bar.root));
        if (!p.title_bar.menus.empty()) {
            host.controls.emplace_back("titlebar/menubar", "titlebar", "", AccessibleRole::MenuBar,
                p.element_bounds(p.title_bar.menubar));
            for (std::size_t i = 0; i <= p.title_bar.menu_titles.size(); ++i)
                describe(p.title_bar.menu_title(i), "titlebar/menubar", {}, false, AccessibleRole::MenuItem);
        }
        for (auto* button : p.title_bar.layout_buttons) describe(button, "titlebar");
        for (auto* button : {p.title_bar.minimize, p.title_bar.maximize, p.title_bar.close})
            describe(button, "titlebar");
    }
    for (std::size_t i = 0; i < p.options.controls.size(); ++i) {
        if (!p.visible(i)) continue;
        const auto section = p.options.controls[i].section;
        describe(p.buttons[i], section == Section::Toolbar ? "toolbar" : "activity");
    }
    for (const auto& [mount, header] : p.headers) {
        if (!header.visible) continue;
        const auto group = "header/" + mount;
        const auto bounds = p.element_bounds(header.root);
        host.controls.emplace_back(group, "", "", AccessibleRole::Group, bounds);
        std::optional<unsigned> row;
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            if (item.is_title()) {
                const auto box = p.button_bounds(header.buttons[i]);
                if (box.width > 0 && box.height > 0)
                    host.controls.emplace_back("control/" + header.buttons[i]->GetId(), group, item.title,
                        AccessibleRole::Text, box);
                continue;
            }
            if (item.stack_section()) {
                describe(header.buttons[i], group, {}, item.expanded);
                continue;
            }
            if (item.view_tab().empty() && item.container_tab().empty()) {
                describe(header.buttons[i], group);
                continue;
            }
            const auto tablist = group + "/tabs/" + std::to_string(item.row);
            if (row != item.row) {
                host.controls.emplace_back(tablist, group, "", AccessibleRole::TabList, bounds);
                row = item.row;
            }
            describe(header.buttons[i], tablist, item.selected);
        }
    }
    for (const auto& [mount, collection] : p.collections)
        collection.describe_accessibility(host, p.frame.framebuffer_scale, focus);
    for (const auto& [mount, bc] : p.breadcrumbs) {
        if (!bc.visible) continue;
        const auto group = "breadcrumbs/" + mount;
        host.controls.emplace_back(group, "", "Breadcrumbs", AccessibleRole::Group, p.element_bounds(bc.root));
        for (auto* button : bc.buttons) describe(button, group);
    }
    for (const auto& [oid, ov] : p.overlays) {
        if (!ov.visible) continue;
        const auto group = "overlay/" + oid;
        host.controls.emplace_back(group, "", ov.spec.title, AccessibleRole::Group, p.element_bounds(ov.root));
        for (auto* button : ov.buttons) describe(button, group);
    }
    for (const auto& [mount, bar] : p.action_bars) {
        if (!bar.visible) continue;
        const auto group = "actionbar/" + mount;
        host.controls.emplace_back(group, "", "", AccessibleRole::Toolbar, p.element_bounds(bar.root));
        for (std::size_t i = 0; i < bar.buttons.size() && i < bar.items.size(); ++i)
            describe(bar.buttons[i], group, bar.items[i].selected);
    }
    p.status.describe(host, p.frame.framebuffer_scale, focus);
    p.accessibility.publish(std::move(host), p.frame.width, p.frame.height);
}

std::vector<AccessibilityRequest> Workbench::take_accessibility_requests() {
    auto& p = *impl_;
    if (!p.accessibility.observed()) return {};
    std::vector<AccessibilityRequest> host;
    for (auto& request : p.accessibility.take_requests()) {
        const std::string_view id = request.id;
        if (auto* button = p.status.accessible_button(id)) {
            if (!quick_pick_open() && !p.frame.blocked && !button->HasAttribute("disabled")) {
                if (request.action == AccessibleAction::Focus) p.focus_button(button);
                if (request.action == AccessibleAction::Invoke) button->DispatchEvent("click", {});
            }
            continue;
        }
        if (id.substr(0, 5) == "host/") {
            host.push_back(std::move(request));
            continue;
        }
        if (quick_pick_open()) {
            if (id.substr(0, 7) == "picker/") p.picker_requests.push_back(std::move(request));
            continue;
        }
        if (p.frame.blocked) continue;
        if (id.substr(0, 11) == "collection/") p.collection_requests.push_back(std::move(request));
        else if (id.substr(0, 8) == "control/") {
            auto* button = p.find_button(id.substr(8));
            if (!button || p.button_bounds(button).width <= 0 || button->HasAttribute("disabled")) continue;
            if (request.action == AccessibleAction::Focus) p.focus_button(button);
            else if (request.action == AccessibleAction::Invoke || request.action == AccessibleAction::Select)
                button->DispatchEvent("click", {});
            else if ((request.action == AccessibleAction::Expand || request.action == AccessibleAction::Collapse) &&
                    button->HasAttribute("aria-expanded") && button->GetAttribute<bool>("aria-expanded", false) !=
                    (request.action == AccessibleAction::Expand))
                button->DispatchEvent("click", {});
        }
    }
    return host;
}

void Workbench::input(const Input& input, const ViewLayout* views) {
    if (quick_pick_open()) return;
    auto& p = *impl_;
    const int mods = (input.ctrl ? Rml::Input::KM_CTRL : 0) | (input.shift ? Rml::Input::KM_SHIFT : 0);
    // An outside pointer can arrive as a nonfinite value or a float sentinel.
    const bool inside = std::isfinite(input.x) && std::isfinite(input.y) &&
        input.x >= 0 && input.y >= 0 && input.x <= p.frame.width && input.y <= p.frame.height;
    const auto ratio = p.frame.framebuffer_scale;
    const auto pointer = inside ? std::pair{input.x, input.y} : std::pair{-10000.f, -10000.f};
    const bool moved = pointer != std::exchange(p.sash_pointer, pointer);
    const bool sash_pointer_visible = inside && (p.sash_controller.active() || !overlay_contains(input.x, input.y));
    const float sash_x = sash_pointer_visible ? input.x : std::numeric_limits<float>::quiet_NaN();
    const float sash_y = sash_pointer_visible ? input.y : std::numeric_limits<float>::quiet_NaN();
    const bool sash_consumed = p.sash_controller.handle_pointer(
        sash_x, sash_y, input.down, input.up, input.cancel_view_drag, p.frame.blocked);
    const bool sash_changed = p.sync_sash_classes();
    if (sash_consumed) {
        const bool clear_drag = p.view_drag || p.container_drag;
        if (clear_drag) {
            p.indicate_drop({});
            p.view_drag.reset();
            p.container_drag.reset();
        }
        if (moved || sash_changed || clear_drag) p.context->Update();
        return;
    }
    const bool hit = inside && contains(input.x, input.y);
    p.context->ProcessMouseMove(inside ? int(input.x * ratio) : -10000,
        inside ? int(input.y * ratio) : -10000, mods);
    if (input.down && !p.frame.blocked) {
        if (p.view_drag || p.container_drag) p.indicate_drop({});
        p.view_drag.reset();
        p.container_drag.reset();
        if (hit) {
            const auto header = p.header_at(input.x, input.y);
            if (header.item && header.item->draggable && !header.item->editor_tab().empty()) {
                p.view_drag = Impl::ViewDrag{std::string(header.item->editor_tab()), std::string(header.mount),
                    input.x, input.y, false, false, true, header.item->pinned};
            } else if (const auto single = header.item ? header.item->single_view() : std::string_view{};
                    views && !single.empty() && header.item->draggable && views->visible(single) &&
                    views->container(single) == header.item->container_tab()) {
                // A single-view container's tab stands for its view, so dragging it moves the view.
                p.view_drag = Impl::ViewDrag{std::string(single), std::string(views->container(single)), input.x, input.y};
            } else if (views && header.item && header.item->draggable && !header.item->container_tab().empty()) {
                p.container_drag = Impl::ContainerDrag{std::string(header.item->container_tab()), input.x, input.y};
            } else if (views && header.item && header.item->draggable && views->visible(header.item->view_tab())) {
                const auto view = header.item->view_tab();
                p.view_drag = Impl::ViewDrag{std::string(view), std::string(views->container(view)), input.x, input.y};
            } else if (views) {
                if (const auto activity_id = p.activity_at(input.x, input.y); !activity_id.empty())
                    p.container_drag = Impl::ContainerDrag{std::string(activity_id), input.x, input.y};
            }
            p.focused = true;
            p.show_keyboard_navigation(false);
            p.context->ProcessMouseButtonDown(0, mods);
        } else clear_focus();
    }
    std::optional<Impl::ViewDrop> drop;
    std::optional<Impl::ContainerDrop> container_drop;
    std::optional<EditorTabGesture> tab_drop;
    Rect marker;
    if (p.container_drag) {
        auto& drag = *p.container_drag;
        drag.cancelled |= p.frame.blocked || input.cancel_view_drag || !views || !views->container_area(drag.container);
        const float dx = input.x - drag.x, dy = input.y - drag.y, threshold = 6 * p.frame.scale;
        if (!drag.cancelled && inside) {
            drag.moved |= dx * dx + dy * dy >= threshold * threshold;
            if (drag.moved) container_drop = p.container_drop_at(*views, input.x, input.y);
        }
        p.indicate_drop(input.up ? Rect{} : container_drop ? container_drop->marker : Rect{});
    }
    if (p.view_drag) {
        auto& drag = *p.view_drag;
        drag.cancelled |= p.frame.blocked || input.cancel_view_drag ||
            (drag.editor ? !p.editor_drag_valid(drag) :
                !views || !views->visible(drag.view) || views->container(drag.view) != drag.container);
        const float dx = input.x - drag.x, dy = input.y - drag.y, threshold = 6 * p.frame.scale;
        if (!drag.cancelled && inside) {
            drag.moved |= dx * dx + dy * dy >= threshold * threshold;
            if (drag.moved && drag.editor) {
                const auto hit_tab = p.header_at(input.x, input.y);
                const auto anchor = hit_tab.item ? hit_tab.item->editor_tab() : std::string_view{};
                if (!anchor.empty()) {
                    const bool same_mount = hit_tab.mount == drag.container;
                    if ((!same_mount || (anchor != drag.view && hit_tab.item->pinned == drag.pinned))) {
                        marker = hit_tab.bounds;
                        const bool after = input.x >= marker.x + marker.width / 2;
                        if (after) marker.x += marker.width;
                        marker.width = std::max(2.f, 2 * p.frame.scale);
                        tab_drop = EditorTabGesture{drag.container, drag.view, std::string(anchor), after,
                            std::string(hit_tab.mount), std::nullopt};
                    }
                } else {
                    bool dropped_on_header = false;
                    for (const auto& [mount, hdr] : p.headers) {
                        if (!hdr.visible || mount == drag.container) continue;
                        const bool is_editor_hdr = std::any_of(hdr.items.begin(), hdr.items.end(),
                            [](const auto& item) { return item.editor; });
                        if (!is_editor_hdr) continue;
                        const auto hbox = p.element_bounds(hdr.root);
                        if (point_in(hbox, input.x, input.y)) {
                            marker = hbox;
                            marker.x += marker.width - std::max(2.f, 2 * p.frame.scale);
                            marker.width = std::max(2.f, 2 * p.frame.scale);
                            tab_drop = EditorTabGesture{drag.container, drag.view, {}, false, mount, std::nullopt};
                            dropped_on_header = true;
                            break;
                        }
                    }
                    if (!dropped_on_header) {
                        for (const auto& zone : p.editor_drop_zones) {
                            if (!point_in(zone.bounds, input.x, input.y)) continue;
                            const auto target = workbench_editor_drop_target(zone.bounds, input.x, input.y, zone.allow_split);
                            if (target.center && zone.mount == drag.container) continue;
                            marker = target.preview;
                            tab_drop = EditorTabGesture{drag.container, drag.view, {}, false, zone.mount,
                                target.center ? std::nullopt : std::optional{target.direction}};
                            break;
                        }
                    }
                }
            } else if (drag.moved) drop = p.drop_at(*views, input.x, input.y);
        }
        if (!p.container_drag)
            p.indicate_drop(input.up ? Rect{} : drop ? drop->marker : marker);
    }
    if (input.up) {
        p.context->ProcessMouseButtonUp(0, mods);
        p.status.release_pointer();
        for (auto& [mount, collection] : p.collections) collection.release_pointer();
        if (drop) p.pending_placement = std::move(drop->placement);
        if (container_drop) p.pending_container_placement = std::move(container_drop->placement);
        if (tab_drop && p.editor_gestures.size() < 32) p.editor_gestures.push_back(std::move(*tab_drop));
        p.view_drag.reset();
        p.container_drag.reset();
    }
    if (input.middle_down) {
        p.middle_tab_press.reset();
        if (!p.frame.blocked && hit) {
            const auto header = p.header_at(input.x, input.y);
            if (header.item && !header.item->editor_tab().empty())
                p.middle_tab_press = std::pair{std::string(header.mount), std::string(header.item->editor_tab())};
        }
    }
    if (input.middle_up) {
        const auto pressed = std::exchange(p.middle_tab_press, std::nullopt);
        if (!p.frame.blocked && hit && pressed) {
            const auto header = p.header_at(input.x, input.y);
            if (header.item && header.mount == pressed->first && header.item->editor_tab() == pressed->second) {
                if (const auto hdr = p.headers.find(pressed->first);
                    hdr != p.headers.end() && hdr->second.commands.size() < 32)
                    hdr->second.commands.push_back(view_header_id(ViewHeaderAction::EditorClose, pressed->second));
            }
        }
    }
    if (hit && !p.frame.blocked && input.wheel != 0) p.context->ProcessMouseWheel(-input.wheel, mods);
    if (!p.frame.blocked && ((input.context_click && hit) || (input.context_key && keyboard_active()))) {
        const auto* target = input.context_key ? p.context->GetFocusElement() : p.context->GetHoverElement();
        const auto header = p.header_at(target);
        const auto tab = header.item ? header.item->editor_tab() : std::string_view{};
        if (!tab.empty() && p.editor_gestures.size() < 32)
            p.editor_gestures.push_back({std::string(header.mount), std::string(tab), {}});
        else for (auto& [mount, collection] : p.collections)
            if (collection.show_actions(target)) break;
    }
    if (keyboard_active() && !p.menu_bar_key(input)) {
        if (status_bar_focused())
            p.focus_button(p.status.adjacent_action(p.context->GetFocusElement(), input.collection_navigation));
        else if (input.collection_navigation != CollectionNavigation::None)
            for (auto& [mount, collection] : p.collections)
                if (collection.navigate(input.collection_navigation, p.context->GetFocusElement())) {
                    p.show_keyboard_navigation(true);
                    break;
                }
        if (input.tab || input.enter || input.space) p.show_keyboard_navigation(true);
        auto key = [&](bool pressed, Rml::Input::KeyIdentifier code) {
            if (pressed) {
                p.context->ProcessKeyDown(code, mods);
                p.context->ProcessKeyUp(code, mods);
            }
        };
        key(input.tab, Rml::Input::KI_TAB);
        key(input.enter, Rml::Input::KI_RETURN);
        key(input.space, Rml::Input::KI_SPACE);
    }
    // Focus that left the bar some other way, such as Tab, ends its return.
    if (p.menu_return && !p.focused_menu() && !p.active_menu()) p.menu_return.reset();
    p.update_tooltip();
    p.context->Update();
    p.sync_collection_rows();
}

std::vector<std::string> Workbench::take_commands() {
    std::vector<std::string> pending;
    pending.swap(impl_->commands);
    return pending;
}


} // namespace rmlui_visual
