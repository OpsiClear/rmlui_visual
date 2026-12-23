#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/ui_config_contract.hpp>
#include <rmlui_visual/widget_manager.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

WorkbenchController::WorkbenchController(ViewLayout& layout, ActionRegistry& actions,
        ContextKeyService& context, Extensions* extensions, std::string panel_actions_surface)
    : layout_(layout), actions_(actions), context_(context), extensions_(extensions),
      activity_(layout, {}),
      regions_{
          PaneRegionPart{layout, ViewArea::PrimarySideBar, "primary", &actions, {},
              [this](auto view) { return extensions_ ? extensions_->action_context(view) : ActionContext{}; }},
          PaneRegionPart{layout, ViewArea::SecondarySideBar, "secondary", &actions, {},
              [this](auto view) { return extensions_ ? extensions_->action_context(view) : ActionContext{}; }},
          PaneRegionPart{layout, ViewArea::Panel, "", &actions, std::move(panel_actions_surface),
              [this](auto view) { return extensions_ ? extensions_->action_context(view) : ActionContext{}; }}},
      layout_state_(layout.activity_bar_position()) {
    // Without a separate strip the primary header offers the activity destinations.
    region(ViewArea::PrimarySideBar).header().use_container_glyphs([this](std::string_view container) {
        const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
        for (const auto& item : activity_.present(contributed)) if (item.id == container) return item.glyph;
        return std::string{};
    });
    activity_.set_fallback_glyph("$(view_sidebar)");
    tracker_.reconcile(layout_, false);
}

void WorkbenchController::register_container(ContainerDescriptor container) {
    if (container.id.empty()) throw std::invalid_argument("Container ID cannot be empty");
    if (!layout_.container_area(container.id)) {
        layout_.add_container(container.id, container.default_area, container.title,
            container.policy, container.stacked);
    }
    if (container.show_in_activity_bar || !container.activity_glyph.empty()) {
        if (container.activity_glyph.empty()) container.activity_glyph = "$(view_sidebar)";
        activity_.set_destination({container.id, std::move(container.activity_glyph), std::move(container.badge),
            std::move(container.activity_group)});
    }
    location_keys_.push_back("viewContainer." + container.id + ".location");
    containers_.push_back(std::move(container));
}

void WorkbenchController::register_layout_actions(std::string_view layout_menu_surface,
        std::string_view palette_surface, const std::function<bool()>& is_blocked) {
    register_layout_actions(layout_menu_surface, palette_surface, is_blocked, "workbench.", {});
}

void WorkbenchController::register_layout_actions(std::string_view layout_menu_surface,
        std::string_view palette_surface, const std::function<bool()>& is_blocked,
        std::string_view id_prefix, std::string_view customize_surface) {
    if (layout_actions_registered_) return;
    layout_actions_registered_ = true;

    const auto make_placements = [&](int group, int order) {
        std::vector<ActionPlacement> p;
        if (!layout_menu_surface.empty()) p.push_back({std::string(layout_menu_surface), group, order});
        if (!palette_surface.empty()) p.push_back({std::string(palette_surface), group, order});
        if (!customize_surface.empty()) p.push_back({std::string(customize_surface), group, order});
        return p;
    };
    const auto status_fn = [this, is_blocked](bool checked) -> ActionStatus {
        if (zen_mode()) return {true, false, checked, message("Exit Zen Mode first.")};
        const bool blk = is_blocked && is_blocked();
        return {true, !blk, checked, blk ? message("Finish the current dialog first.") : ""};
    };

    const auto choice = [&](const char* suffix, const char* title, int group, int order, auto value,
                            auto setter, auto getter, std::string_view key, auto name) {
        auto id = std::string(id_prefix) + suffix;
        if (actions_.describe(id)) return;
        actions_.add({std::move(id), title, message("View"), {}, {}, make_placements(group, order)},
            [this, setter, value, key, name] {
                (layout_.*setter)(value);
                context_.set_string(key, name(value));
            },
            [this, getter, value, key, status_fn] {
                auto status = status_fn((layout_.*getter)() == value);
                if (key == ctx_panel_position || key == ctx_panel_alignment) {
                    if (!tracker_.panel_actions_allowed(layout_, chrome_suppressed()) ||
                            (key == ctx_panel_alignment && !horizontal_panel(layout_.panel_position())))
                        status.visible = status.enabled = false;
                }
                return status;
            });
    };
    const auto panel = [&](const char* id, const char* title, PanelPosition position, int order) {
        choice(id, title, 3, order, position, &ViewLayout::set_panel_position, &ViewLayout::panel_position,
            ctx_panel_position, panel_position_name);
    };
    panel("panel.position.bottom", message("Move Panel to Bottom"), PanelPosition::Bottom, 0);
    panel("panel.position.left", message("Move Panel to Left"), PanelPosition::Left, 1);
    panel("panel.position.right", message("Move Panel to Right"), PanelPosition::Right, 2);
    panel("panel.position.top", message("Move Panel to Top"), PanelPosition::Top, 3);

    const auto align = [&](const char* id, const char* title, PanelAlignment alignment, int order) {
        choice(id, title, 3, order, alignment, &ViewLayout::set_panel_alignment, &ViewLayout::panel_alignment,
            ctx_panel_alignment, panel_alignment_name);
    };
    align("panel.align.left", message("Align Panel Left"), PanelAlignment::Left, 4);
    align("panel.align.right", message("Align Panel Right"), PanelAlignment::Right, 5);
    align("panel.align.full", message("Align Panel to Full Width"), PanelAlignment::FullWidth, 6);
    align("panel.align.editor", message("Align Panel to Editor Width"), PanelAlignment::EditorWidth, 7);

    const auto activity = [&](const char* id, const char* title, ActivityBarPosition position, int order) {
        auto action_id = std::string(id_prefix) + id;
        if (actions_.describe(action_id)) return;
        actions_.add({std::move(action_id), title, message("View"), {}, {}, make_placements(4, order)},
            [this, position] {
                layout_state_.set_activity_bar_position(layout_, position);
                context_.set_string(ctx_activity_bar_position, activity_bar_position_name(position));
            },
            [this, position, status_fn] {
                return status_fn(layout_.activity_bar_position() == position);
            });
    };
    activity("activityBar.side", message("Activity Bar on Side"), ActivityBarPosition::Side, 0);
    activity("activityBar.top", message("Activity Bar on Top"), ActivityBarPosition::Top, 1);
    activity("activityBar.bottom", message("Activity Bar on Bottom"), ActivityBarPosition::Bottom, 2);
    activity("activityBar.hidden", message("Hide Activity Bar"), ActivityBarPosition::Hidden, 3);

    const auto sidebar = [&](const char* id, const char* title, SideBarPosition position, int order) {
        choice(id, title, 5, order, position, &ViewLayout::set_sidebar_position, &ViewLayout::sidebar_position,
            ctx_sidebar_position, sidebar_position_name);
    };
    sidebar("sideBar.position.left", message("Primary Side Bar on Left"), SideBarPosition::Left, 0);
    sidebar("sideBar.position.right", message("Primary Side Bar on Right"), SideBarPosition::Right, 1);
}

PaneRegionPart& WorkbenchController::region(ViewArea area) {
    const std::size_t idx = dock_area_index(area);
    return regions_[idx < dock_area_count ? idx : 0];
}

const PaneRegionPart& WorkbenchController::region(ViewArea area) const {
    const std::size_t idx = dock_area_index(area);
    return regions_[idx < dock_area_count ? idx : 0];
}

ViewHeader& WorkbenchController::header(ViewArea area) {
    return region(area).header();
}

const ViewHeader& WorkbenchController::header(ViewArea area) const {
    return region(area).header();
}

ViewStack& WorkbenchController::stack_for(std::string_view container_id) {
    const auto it = stacks_.find(container_id);
    if (it != stacks_.end()) return *it->second;
    const std::string key(container_id);
    auto [inserted, _] = stacks_.emplace(key, std::make_unique<ViewStack>(layout_, key));
    return *inserted->second;
}

void WorkbenchController::hide_unused_stacks(Workbench& workbench, const std::set<std::string_view>& presented) {
    for (auto& [id, stack] : stacks_) {
        if (presented.find(id) == presented.end()) stack->hide(workbench);
    }
}

bool WorkbenchController::input_stacks(Workbench& workbench, const Input& input, int keyboard_resize, bool blocked) {
    if (zen_mode()) return false;
    for (auto& [id, stack] : stacks_) {
        if ((!blocked || stack->resizing()) && stack->input(workbench, input, keyboard_resize)) return true;
    }
    return false;
}

void WorkbenchController::dispatch_stacks(Workbench& workbench) {
    for (auto& [id, stack] : stacks_) {
        if (zen_mode()) {
            for (const auto& section : stack->sections()) workbench.take_view_commands(section.mount);
        } else {
            stack->dispatch(workbench);
        }
    }
}

bool WorkbenchController::stack_resizing() const {
    for (const auto& [id, stack] : stacks_)
        if (stack->resizing()) return true;
    return false;
}

bool WorkbenchController::stack_sash_contains(float x, float y) const {
    if (stack_resizing()) return true;
    for (const auto& [id, stack] : stacks_) {
        for (const auto& section : stack->sections()) {
            const auto& sash = section.sash;
            if (sash.width > 0.f && sash.height > 0.f &&
                x >= sash.x && y >= sash.y && x < sash.x + sash.width && y < sash.y + sash.height)
                return true;
        }
    }
    return false;
}

std::string_view WorkbenchController::focused_stack_view(const Workbench& workbench) const {
    for (const auto& [id, stack] : stacks_)
        if (const auto view = stack->focused_view(workbench); !view.empty()) return view;
    return {};
}

std::string_view WorkbenchController::stack_tab_to_body(const Workbench& workbench) const {
    for (const auto& [id, stack] : stacks_)
        if (const auto view = stack->tab_to_body(workbench); !view.empty()) return view;
    return {};
}

bool WorkbenchController::focus_stack_view(Workbench& workbench, std::string_view view) const {
    return focus_stack_view(workbench, view, FocusOrigin::Keyboard);
}

bool WorkbenchController::focus_stack_view(Workbench& workbench, std::string_view view, FocusOrigin origin) const {
    for (const auto& [id, stack] : stacks_)
        if (stack->focus(workbench, view, origin)) return true;
    return false;
}

void WorkbenchController::sync_context_keys(const Workbench* workbench, std::string_view focused_view,
        std::optional<std::size_t> editor_group_count, std::optional<bool> editor_has_document, bool modal_open) {
    if (editor_group_count) host_editor_group_count_ = editor_group_count;
    if (editor_has_document) host_editor_has_document_ = editor_has_document;
    const auto groups = host_editor_group_count_.value_or(editors_.grid().leaf_count());
    const bool suppressed = chrome_suppressed();
    const bool primary = !suppressed && !tracker_.occupancy(ViewArea::PrimarySideBar).constrained;
    const bool secondary = !suppressed && !tracker_.occupancy(ViewArea::SecondarySideBar).constrained;
    context_.set(ctx_sidebar_visible, primary && !layout_.selected(ViewArea::PrimarySideBar).empty());
    context_.set(ctx_auxiliary_visible, secondary && !layout_.selected(ViewArea::SecondarySideBar).empty());
    context_.set(ctx_panel_visible, !suppressed && !layout_.selected(ViewArea::Panel).empty());
    context_.set(ctx_panel_maximized, layout_.extent(ViewArea::Panel).maximized);
    context_.set(ctx_zen_mode, zen_mode());
    for (std::size_t i = 0; i < containers_.size(); ++i) {
        const auto& id = containers_[i].id;
        const auto area = layout_.container_available(id) ? layout_.container_area(id) : std::nullopt;
        context_.set_string(location_keys_[i],
            area ? contract::view_areas[static_cast<std::size_t>(*area)] : std::string_view{});
    }
    context_.set_string(ctx_panel_position, panel_position_name(layout_.panel_position()));
    context_.set_string(ctx_panel_alignment, panel_alignment_name(layout_.panel_alignment()));
    context_.set_string(ctx_activity_bar_position, activity_bar_position_name(layout_.activity_bar_position()));
    context_.set_string(ctx_sidebar_position, sidebar_position_name(layout_.sidebar_position()));
    context_.set_string(ctx_active_viewlet, primary ? layout_.selected_container(ViewArea::PrimarySideBar) : "");
    context_.set_string(ctx_active_auxiliary, secondary ? layout_.selected_container(ViewArea::SecondarySideBar) : "");
    context_.set_string(ctx_active_panel, suppressed ? "" : layout_.selected_container(ViewArea::Panel));
    context_.set_string(ctx_focused_view, focused_view);
    context_.set(ctx_editor_group_count, static_cast<double>(groups));
    context_.set(ctx_multiple_editor_groups, groups > 1);
    context_.set(ctx_editor_has_document, host_editor_has_document_.value_or(!editors_.active().empty()));
    context_.set(ctx_in_quick_open, workbench ? workbench->quick_pick_open() : false);
    sync_modal_key(workbench, modal_open);
}

void WorkbenchController::sync_modal_key(const Workbench* workbench, bool modal_open) {
    context_.set(ctx_modal_open, modal_open || (workbench && workbench->modal_open() && !workbench->quick_pick_open()));
}

std::string_view WorkbenchController::notify_visibility(const Workbench& workbench) {
    const bool suppressed = chrome_suppressed();
    std::string_view silenced;
    for (auto& [id, entry] : views_) {
        if (entry.descriptor.default_area == ViewArea::Editor) continue;
        bool visible = false;
        if (!suppressed && layout_.has_view(id) && entry.matches(context_) && layout_.visible(id)) {
            const auto area = layout_.area(id);
            const auto container = layout_.container(id);
            visible = !tracker_.occupancy(area).constrained && !layout_.collapsed(area) &&
                layout_.selected_container(area) == container &&
                (layout_.stacked(container) ? !layout_.view_collapsed(id) : layout_.selected(area) == id);
        }
        if (visible != entry.last_visible) {
            entry.last_visible = visible;
            const bool had_keyboard = !visible && workbench.holds_keyboard();
            if (entry.descriptor.on_visibility_changed) entry.descriptor.on_visibility_changed(visible);
            if (had_keyboard && !workbench.holds_keyboard()) silenced = id;
        }
    }
    return silenced;
}

WorkbenchLayout WorkbenchController::present(Workbench& workbench, const Frame& frame, WorkbenchInsets insets,
        const ViewHeader::Translate& translate, bool show_sidebars, bool finish_collections) {
    blocked_ = frame.blocked;
    last_scale_ = frame.scale;
    translate_ = translate;
    // The workbench still shows the last frame.
    const bool had_keyboard = workbench.holds_keyboard();
    const bool enters_zen = zen_mode() && !zen_presented_, leaves_zen = !zen_mode() && zen_presented_;
    zen_presented_ = zen_mode();
    if (enters_zen) zen_control_ = workbench.focused_control();
    bool closing = enters_zen;
    // A view that a command has moved to another part takes along the keyboard that its header had.
    for (std::size_t i = 0; i < dock_area_count; ++i) {
        if (!workbench.view_header_focused(regions_[i].mount()) || !pending_focus_view_.empty()) continue;
        const auto tab = workbench.focused_view_tab();
        const auto view = tab.empty() ? std::string_view(presented_views_[i]) : tab;
        if (layout_.visible(view) && layout_.area(view) != regions_[i].area()) request_focus(view);
    }
    viewport_ = {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)};
    layout_state_.sync_from(layout_);
    const bool suppressed = chrome_suppressed();
    tracker_.reconcile(layout_, suppressed);
    show_sidebars = show_sidebars && !suppressed;
    const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
    const auto& plan = tracker_.plan_activity_bar(layout_, activity_, layout_state_,
        horizontal_bar_mode_, show_sidebars, contributed);

    workbench.set_activity_position(plan.effective_position, layout_.sidebar_position());
    const bool external_bar = plan.show_external_rail || plan.show_horizontal_strip;
    insets.activity_width = plan.show_external_rail ? workbench.rail_width() : 0.f;
    insets.activity_height = plan.show_horizontal_strip ? workbench.rail_height() : 0.f;

    // Resize from the saved split, not the rounded content width, so subpixel drags accumulate.
    last_layout_ = WorkbenchLayout::compose(viewport_, insets, layout_, frame.scale,
        show_sidebars, show_sidebars, !suppressed, design::editor_minimum,
        frame.appearance.compact, frame.appearance.text_size, layout_state_.sidebar_preference());
    auto geometry = last_layout_;
    const auto sashes = workbench.snap_docks(geometry, layout_);
    tracker_.present_sidebars(geometry.primary_sidebar.width > 0, geometry.secondary_sidebar.width > 0);
    sync_context_keys(&workbench, focused_view(workbench), {}, {}, frame.blocked);
    region(ViewArea::PrimarySideBar).set_bar_presentation(external_bar, plan.show_inline_bar);
    // The header translator can include live view context. Destinations keep their registered container names.
    const bool translated = std::any_of(plan.items.begin(), plan.items.end(),
        [](const auto& item) { return localize(item.title) != item.title; });
    if (container_badges_.empty() && !translated) {
        workbench.set_activity(plan.items);
    } else {
        auto activities = plan.items;
        for (auto& item : activities) {
            item.title = localize(item.title);
            const auto badge_it = container_badges_.find(item.id);
            if (badge_it != container_badges_.end()) {
                item.badge = badge_it->second.text;
                item.badge_alert = badge_it->second.alert;
            }
        }
        workbench.set_activity(activities);
    }
    workbench.place_rail(external_bar ? geometry.activity_bar : Rect{});

    const auto area_rect = [&](ViewArea area) -> Rect {
        switch (area) {
        case ViewArea::PrimarySideBar: return show_sidebars ? geometry.primary_sidebar : Rect{};
        case ViewArea::SecondarySideBar: return show_sidebars ? geometry.secondary_sidebar : Rect{};
        case ViewArea::Panel: return suppressed ? Rect{} : geometry.panel;
        default: return Rect{};
        }
    };

    std::array<Rect, dock_area_count> body_boxes{};
    std::vector<ViewDropZone> view_drops;
    std::vector<ContainerDropZone> container_drops;
    std::set<std::string_view> presented_stacks;
    std::set<std::string, std::less<>> active_collections;

    for (std::size_t i = 0; i < dock_area_count; ++i) {
        auto& part = regions_[i];
        Rect box = area_rect(part.area());
        const auto& items = part.header().present(translate, frame.blocked || zen_mode());
        if (box.width > 0.f && box.height > 0.f) {
            const float body_min = part.header().content_view().empty() ? 0.f :
                std::min(box.height / 3.f, static_cast<float>(design::pointer_target) * frame.scale);
            const float h = workbench.place_view_header(items, box.x, box.y,
                box.width, std::min(box.height - body_min, frame.height * .6f), part.mount(), true,
                part.area());
            box = workbench.snap_bounds(workbench_view_body(box, h));
        } else {
            closing |= workbench.view_header_bounds(part.mount()).width > 0.f;
            workbench.hide_view_header(part.mount());
        }
        body_boxes[i] = box;
        presented_views_[i] = layout_.selected(part.area());

        if (suppressed || (!show_sidebars && part.area() != ViewArea::Panel)) continue;
        auto container = layout_.selected_container(part.area());
        if (container.empty()) {
            const auto available = layout_.containers(part.area());
            if (!available.empty()) container = available.front();
        }
        const auto zone = geometry.view_drop_area(part.area(), layout_.panel_alignment(), frame.scale);
        if (zone.width > 0.f && zone.height > 0.f) {
            container_drops.push_back({part.area(), zone});
            if (!container.empty()) view_drops.push_back({std::string(container), zone, part.area()});
        }
    }

    workbench.set_view_drop_zones(std::move(view_drops));
    workbench.set_container_drop_zones(std::move(container_drops));
    workbench.place_sashes("workbench-regions", sashes);

    auto mount_view = [&](std::string_view view, const Rect& box, ViewArea area) {
        if (box.width <= 0.f || box.height <= 0.f) return;
        const auto it = views_.find(view);
        if (it != views_.end()) {
            if (!it->second.matches(context_)) return;
            if (it->second.descriptor.collection) {
                if (auto snap = it->second.descriptor.collection()) {
                    active_collections.insert(std::string(view));
                    workbench.place_collection(std::move(snap), box, view, area);
                }
            }
            if (it->second.descriptor.on_layout) it->second.descriptor.on_layout(box);
            return;
        }
        if (extensions_) {
            if (auto snap = extensions_->collection_snapshot(view)) {
                active_collections.insert(std::string(view));
                workbench.place_collection(std::move(snap), box, view, area);
            }
        }
    };

    for (std::size_t i = 0; i < dock_area_count; ++i) {
        const auto& part = regions_[i];
        const Rect& box = body_boxes[i];
        if (box.width <= 0.f || box.height <= 0.f) continue;
        const auto group = layout_.selected_container(part.area());
        if (layout_.stacked(group)) {
            presented_stacks.insert(group);
            auto& stack = stack_for(group);
            for (const auto& section : stack.present(workbench, box, frame.scale, translate, frame.blocked))
                mount_view(section.view, section.body, part.area());
        } else if (const auto view = part.content_view(); !view.empty()) {
            mount_view(view, box, part.area());
        }
    }

    hide_unused_stacks(workbench, presented_stacks);
    for (const auto& id : mounted_collections_) {
        if (active_collections.find(id) == active_collections.end())
            workbench.hide_collection(id);
    }
    for (const auto& [id, entry] : views_) {
        if (entry.descriptor.default_area != ViewArea::Editor && entry.descriptor.collection &&
                active_collections.find(id) == active_collections.end())
            workbench.hide_collection(id);
    }
    mounted_collections_ = std::move(active_collections);
    if (finish_collections) workbench.finish_collections();
    const auto silenced = notify_visibility(workbench);
    if (closing && had_keyboard && !workbench.holds_keyboard()) {
        if (enters_zen && zen_control_.empty()) zen_view_ = silenced;
        // As in VS Code, the active editor takes the keyboard of a part that closes, or the panel that covers it.
        const auto panel = layout_.selected(ViewArea::Panel);
        const bool covered = !suppressed && !panel.empty() && layout_.extent(ViewArea::Panel).maximized;
        if (pending_focus_view_.empty()) request_focus(covered ? panel : editors_.active());
    } else if (enters_zen) {
        zen_control_.clear();
    }
    if (leaves_zen) {
        if (zen_control_.empty()) {
            if (!zen_view_.empty()) request_focus(zen_view_);
        } else workbench.focus_control(zen_control_, workbench.focus_origin());
        zen_control_.clear();
        zen_view_.clear();
    }
    flush_pending_focus(workbench);
    return geometry;
}

bool WorkbenchController::input(Workbench& workbench, const Input& input, int stack_resize) {
    if (input_stacks(workbench, input, stack_resize, blocked_ || workbench.view_drag_active() || workbench.sash_active()))
        return true;
    workbench.input(input, zen_mode() ? nullptr : &layout_);
    return false;
}

void WorkbenchController::dispatch(Workbench& workbench) {
    // A gesture can be queued before Zen begins. Drain those events, even if a
    // command exits Zen during this dispatch, without blocking editor input.
    const auto dock_blocked = [this, zen = zen_mode()] { return zen || zen_mode(); };
    const auto sidebar_area = [](std::string_view id) -> std::optional<ViewArea> {
        if (id == "sash.primary") return ViewArea::PrimarySideBar;
        if (id == "sash.secondary") return ViewArea::SecondarySideBar;
        if (id == "sash.panel") return ViewArea::Panel;
        return std::nullopt;
    };
    for (const auto& delta : workbench.take_sash_deltas()) {
        if (delta.id.rfind("editor-grid", 0) == 0) {
            if (!editors_placed_) continue;
            if (delta.cancel && sash_rollback_ && sash_rollback_->id == delta.id && sash_rollback_->grid) {
                editors_.restore_sizes(*sash_rollback_->grid);
                sash_rollback_.reset();
            } else if (delta.cancel) {
                editors_.resize_sash(delta.id, delta.delta, editor_area_, last_scale_);
                sash_rollback_.reset();
            } else if (delta.reset) {
                editors_.reset_sash(delta.id);
                sash_rollback_.reset();
            } else {
                if (!sash_rollback_ || sash_rollback_->id != delta.id)
                    sash_rollback_ = SashRollback{delta.id, 0.f, editors_.grid()};
                editors_.resize_sash(delta.id, delta.delta, editor_area_, last_scale_);
            }
        } else if (dock_blocked()) {
            continue;
        } else if (const auto area = sidebar_area(delta.id); delta.cancel && area &&
                sash_rollback_ && sash_rollback_->id == delta.id) {
            layout_.extent(*area).fraction = sash_rollback_->fraction;
            sash_rollback_.reset();
        } else if (delta.reset) {
            if (area) layout_.extent(*area).fraction = *area == ViewArea::Panel ? PanelSize{}.fraction : .25f;
            sash_rollback_.reset();
        } else {
            if (!delta.cancel && area && (!sash_rollback_ || sash_rollback_->id != delta.id))
                sash_rollback_ = SashRollback{delta.id, layout_.extent(*area).fraction, std::nullopt};
            last_layout_.apply_sash_delta(layout_, delta.id, delta.delta, last_scale_);
            if (delta.cancel) sash_rollback_.reset();
        }
    }
    if (!workbench.sash_active()) sash_rollback_.reset();
    if (const auto moved = workbench.take_container_placement(); moved && !dock_blocked() && layout_.place_container(*moved)) {
        tracker_.reconcile(layout_, chrome_suppressed());
        const auto view = layout_.selected(moved->area);
        if (!view.empty()) request_focus(view);
    }
    dispatch_editors(workbench);
    dispatch_stacks(workbench);
    if (const auto move = workbench.take_view_placement(); move && !dock_blocked() && layout_.place_view(*move)) {
        tracker_.reconcile(layout_, chrome_suppressed());
        request_focus(move->view);
    }

    if (const auto commands = workbench.take_commands(); !commands.empty()) {
        const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
        const auto activity_items = activity_.present(contributed);
        for (const auto& command : commands) {
            if (actions_.invoke(command, {}, ActionTrigger::Click)) continue;
            const bool is_activity = std::any_of(activity_items.begin(), activity_items.end(),
                [&](const auto& item) { return item.id == command; });
            if (is_activity) {
                if (dock_blocked()) continue;
                activate_activity(command, contributed);
            } else if (unhandled_commands_.size() < 64) {
                unhandled_commands_.push_back(command);
            }
        }
    }

    for (auto& part : regions_) {
        for (const auto& command : workbench.take_view_commands(part.mount())) {
            if (dock_blocked()) continue;
            const std::string view(layout_.selected(part.area())), container(layout_.container(view));
            std::string_view destination;
            if (part.inline_bar_visible())
                for (const auto& item : part.header().items())
                    if (item.id == command && item.enabled) destination = item.container_tab();
            bool ran = false;
            report_activity(destination, [&] { ran = part.header().invoke(command); });
            if (!ran) continue;
            if (!view.empty() && layout_.container(view) != container) {
                request_focus(view);
            } else if (!destination.empty() && destination != container) {
                request_focus(layout_.selected(part.area()));
                pending_content_focus_ = true;
            }
        }
    }

    // Callbacks may unregister their view. Drain just this dispatch's events
    // and never deliver the rest of a selection to a replacement registration.
    struct Delivery {
        std::string id;
        std::uint64_t registration;
        CollectionInteraction interaction;
    };
    std::vector<Delivery> deliveries;
    for (const auto& [id, entry] : views_) {
        if (!entry.descriptor.on_interaction) continue;
        while (auto interaction = workbench.take_collection_interaction(id))
            deliveries.push_back({id, entry.registration, std::move(*interaction)});
    }
    for (const auto& event : deliveries) {
        const auto at = views_.find(event.id);
        if (at == views_.end() || at->second.registration != event.registration) continue;
        if (dock_blocked() && at->second.descriptor.default_area != ViewArea::Editor) continue;
        if (event.interaction.ctrl && (workbench.modal_open() || workbench.collection_bounds(event.id).width <= 0 ||
                (at->second.descriptor.collection && !at->second.last_visible))) continue;
        at->second.descriptor.on_interaction(event.interaction);
    }
}

void WorkbenchController::set_container_badge(std::string_view container_id, std::string badge, bool alert) {
    if (container_id.empty()) return;
    if (badge.empty()) {
        container_badges_.erase(std::string(container_id));
    } else {
        container_badges_.insert_or_assign(std::string(container_id), ContainerBadge{std::move(badge), alert});
    }
}

void WorkbenchController::activate_activity(std::string_view id, const std::vector<ActivityDestination>& contributed) {
    report_activity(id, [&] {
        constexpr auto primary = ViewArea::PrimarySideBar;
        const bool selected = id == layout_.selected_container(primary);
        // Clicking a selected but displaced destination reveals it, not a collapse.
        const auto view = selected && tracker_.occupancy(primary).constrained
            ? layout_.selected(primary) : activity_.activate(id, contributed);
        if (!view.empty()) {
            request_focus(view);
            pending_content_focus_ = true;
        } else if (selected && layout_.collapsed(primary)) {
            layout_state_.set_sidebar_preference(SideBarPreference::Neither);
        }
    });
}

bool WorkbenchController::can_dock_container(std::string_view id, ViewArea area) const {
    return !zen_mode() && layout_.can_dock_container(id, area);
}

bool WorkbenchController::dock_container(std::string_view id, ViewArea area) {
    if (!can_dock_container(id, area) || !layout_.move_container(id, area)) return false;
    // The preflight guarantees a revealable member. Preserve open sections and
    // their collapse preferences; only reopen a view when all members are closed.
    layout_.set_container_available(id, true);
    if (!layout_.select_container(area, id)) layout_.reveal_container(id);
    layout_state_.prefer_sidebar(area);
    return true;
}

bool WorkbenchController::can_close_container(std::string_view id) const {
    return !zen_mode() && layout_.can_close_container(id);
}

bool WorkbenchController::close_container(std::string_view id) {
    return can_close_container(id) && layout_.set_container_available(id, false);
}

bool WorkbenchController::show_area(ViewArea area) {
    if (!area_status(area).enabled) return false;
    layout_state_.prefer_sidebar(area);
    layout_.set_collapsed(area, false);
    if (!layout_.selected(area).empty()) return true;
    for (const auto container : layout_.containers(area)) {
        if (!layout_.reveal_container(container).empty()) return true;
    }
    return !layout_.selected(area).empty();
}

bool WorkbenchController::toggle_area(ViewArea area) {
    const auto status = area_status(area);
    if (!status.enabled) return false;
    if (!status.checked) return show_area(area);
    layout_.set_collapsed(area, true);
    if (area != ViewArea::Panel) layout_state_.set_sidebar_preference(SideBarPreference::Neither);
    return true;
}

ActionStatus WorkbenchController::area_status(ViewArea area, bool blocked) const {
    if (zen_mode()) return {true, false, false, message("Exit Zen Mode first.")};
    const bool suppressed = chrome_suppressed();
    if (!layout_.preferred(area).empty()) {
        return {true, !blocked, !suppressed && !layout_.collapsed(area) && !tracker_.occupancy(area).constrained,
            blocked ? message("Finish the current dialog first.") : ""};
    }
    if (tracker_.has_views(layout_, area)) {
        return {true, !blocked, false, blocked ? message("Finish the current dialog first.") : ""};
    }
    return {true, false, false, area == ViewArea::Panel ? message("No views are available in the Panel.") :
        area == ViewArea::PrimarySideBar ? message("No views are available in the Primary Side Bar.") :
            message("No views are available in the Secondary Side Bar.")};
}

ActivityBarPosition WorkbenchController::toggle_activity_bar_visibility() {
    if (zen_mode()) return layout_.activity_bar_position();
    const ActivityBarPosition next = layout_state_.toggle_activity_bar_visibility(layout_);
    context_.set_string(ctx_activity_bar_position, activity_bar_position_name(next));
    return next;
}

bool WorkbenchController::should_show_external_rail() const {
    const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
    const auto plan = tracker_.compute_activity_bar_plan(
        layout_, activity_, layout_state_, horizontal_bar_mode_, true, contributed);
    return plan.show_external_rail || plan.show_horizontal_strip;
}

bool WorkbenchController::should_show_inline_bar() const {
    if (tracker_.occupancy(ViewArea::PrimarySideBar).constrained) return false;
    const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
    const auto plan = tracker_.compute_activity_bar_plan(
        layout_, activity_, layout_state_, horizontal_bar_mode_, true, contributed);
    return plan.show_inline_bar;
}

std::vector<std::string> WorkbenchController::take_unhandled_commands() {
    std::vector<std::string> out;
    out.swap(unhandled_commands_);
    return out;
}

void WorkbenchController::flush_pending_focus(Workbench& workbench) {
    // An editor view's tab may not exist until place_editors() runs, which then takes the focus request.
    if (pending_focus_view_.empty() || editor_view(pending_focus_view_)) return;
    if (zen_mode()) {
        pending_focus_view_.clear();
        return;
    }
    if (workbench.modal_open()) return;
    const auto view = std::exchange(pending_focus_view_, {});
    if (layout_.has_view(view) && tracker_.occupancy(layout_.area(view)).constrained) return;
    const auto origin = workbench.focus_origin();
    // An Activity Bar icon leads to what its view shows, such as a list's current row, before any header.
    const bool content = std::exchange(pending_content_focus_, false) && !layout_.view_collapsed(view);
    if (content ? workbench.focus_collection(view, origin) : focus_stack_view(workbench, view, origin)) return;
    const auto it = views_.find(view);
    if (it != views_.end() && it->second.descriptor.on_focus && it->second.descriptor.on_focus()) {
        workbench.clear_focus();
        return;
    }
    if (content && focus_stack_view(workbench, view, origin)) return;
    if (workbench.focus_view_tab(view, origin)) return;
    if (!layout_.has_view(view)) return;
    // A lone view has no tab of its own, so its region's header takes the focus.
    const ViewArea area = layout_.area(view);
    if (dock_area_index(area) < dock_area_count) {
        workbench.focus_view_header(region(area).mount(), origin);
    }
}

WorkbenchRegion WorkbenchController::focus_region(const Workbench& workbench,
        const std::function<WorkbenchRegion()>& host_fallback) const {
    if (workbench.status_bar_focused()) return WorkbenchRegion::StatusBar;
    if (workbench.activity_focused()) return WorkbenchRegion::ActivityBar;
    if (workbench.view_header_focused(command_center_mount)) return WorkbenchRegion::CommandBar;
    if (workbench.toolbar_focused()) return WorkbenchRegion::EditorToolbar;
    if (workbench.editor_header_focused()) return WorkbenchRegion::Editor;
    if (const auto view = focused_view(workbench); !view.empty()) {
        switch (layout_.area(view)) {
        case ViewArea::PrimarySideBar: return WorkbenchRegion::PrimarySideBar;
        case ViewArea::SecondarySideBar: return WorkbenchRegion::SecondarySideBar;
        case ViewArea::Panel: return WorkbenchRegion::Panel;
        default: break;
        }
    }
    if (host_fallback) {
        const auto r = host_fallback();
        if (r != WorkbenchRegion::None) return r;
    }
    return workbench.keyboard_active() ? WorkbenchRegion::ActivityBar : WorkbenchRegion::None;
}

std::string_view WorkbenchController::focused_view(const Workbench& workbench) const {
    if (const auto view = focused_stack_view(workbench); !view.empty()) return view;
    for (const auto& part : regions_) {
        const auto view = layout_.selected(part.area());
        if (workbench.view_header_focused(part.mount())) {
            const auto tab = workbench.focused_view_tab();
            if (!workbench.view_drag_active() && layout_.visible(tab) && layout_.area(tab) == part.area()) return tab;
            return view;
        }
        if (!view.empty() && workbench.collection_focused(view)) return view;
    }
    return {};
}

std::optional<std::uint64_t> WorkbenchController::available_view_registration(std::string_view id) const {
    const auto it = views_.find(id);
    if (it == views_.end() || it->second.descriptor.default_area == ViewArea::Editor ||
            !it->second.matches(context_) || !layout_.view_available(id)) return {};
    const auto area = layout_.area(id);
    if (area == ViewArea::Editor || area == ViewArea::Floating) return {};
    return it->second.registration;
}

bool WorkbenchController::cycle_focus(Workbench& workbench, int step,
        const std::function<bool(WorkbenchRegion)>& host_focus) {
    if (!step || workbench.modal_open()) return false;
    return cycle_workbench_focus(focus_region(workbench), step, [&](WorkbenchRegion target_region) {
        if (host_focus && host_focus(target_region)) return true;
        if (target_region == WorkbenchRegion::ActivityBar) return workbench.focus_section(Section::Activity);
        if (target_region == WorkbenchRegion::EditorToolbar) return workbench.focus_section(Section::Toolbar);
        if (target_region == WorkbenchRegion::Editor) return workbench.focus_editor_header();
        if (target_region == WorkbenchRegion::StatusBar) return workbench.focus_status_bar();
        if (target_region == WorkbenchRegion::CommandBar) return workbench.focus_view_header(command_center_mount);
        ViewArea area = ViewArea::PrimarySideBar;
        if (target_region == WorkbenchRegion::SecondarySideBar) area = ViewArea::SecondarySideBar;
        else if (target_region == WorkbenchRegion::Panel) area = ViewArea::Panel;
        else if (target_region != WorkbenchRegion::PrimarySideBar) return false;
        const auto view = layout_.selected(area);
        if (view.empty()) return false;
        if (focus_stack_view(workbench, view)) return true;
        return workbench.focus_view_header(region(area).mount()) || workbench.focus_collection(view);
    });
}

} // namespace rmlui_visual
