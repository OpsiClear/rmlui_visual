#include <rmlui_visual/widget_manager.hpp>

#include <rmlui_visual/editor_tabs.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

std::string_view panel_position_str(PanelPosition pos) {
    switch (pos) {
    case PanelPosition::Bottom: return "bottom";
    case PanelPosition::Left: return "left";
    case PanelPosition::Right: return "right";
    }
    return "bottom";
}

std::string_view panel_alignment_str(PanelAlignment align) {
    switch (align) {
    case PanelAlignment::FullWidth: return "full";
    case PanelAlignment::EditorWidth: return "editor";
    case PanelAlignment::Left: return "left";
    case PanelAlignment::Right: return "right";
    }
    return "full";
}

std::string_view activity_position_str(ActivityBarPosition pos) {
    switch (pos) {
    case ActivityBarPosition::Side: return "side";
    case ActivityBarPosition::Top: return "top";
    case ActivityBarPosition::Hidden: return "hidden";
    }
    return "side";
}

std::string_view sidebar_position_str(SideBarPosition pos) {
    return pos == SideBarPosition::Right ? "right" : "left";
}

constexpr auto editor_sash_mount = "workbench.editors";
constexpr auto editor_sash_prefix = std::string_view("editor-grid");
constexpr float tab_menu_margin = 8;  // dp

std::string editor_mount(std::size_t group) {
    return "workbench.editors." + std::to_string(group);
}

std::string editor_tab_control(std::size_t group, std::string_view view) {
    return view_mount_control_id(editor_mount(group), view_header_id(ViewHeaderAction::View, view));
}

std::vector<std::string> open_editors(const EditorGroups<std::string>& editors) {
    std::vector<std::string> out;
    for (std::size_t group = 0; group < editors.group_count(); ++group)
        for (const auto& tab : editors.group(group).tabs) out.push_back(tab);
    return out;
}

}

WorkbenchController::WorkbenchController(ViewLayout& layout, ActionRegistry& actions,
        ContextKeyService& context, Extensions* extensions, std::string panel_actions_surface)
    : layout_(layout), actions_(actions), context_(context), extensions_(extensions),
      activity_(layout, {}),
      primary_header_(layout, ViewArea::PrimarySideBar, &actions, {},
          [this](auto view) { return extensions_ ? extensions_->action_context(view) : ActionContext{}; }),
      secondary_header_(layout, ViewArea::SecondarySideBar, &actions, {},
          [this](auto view) { return extensions_ ? extensions_->action_context(view) : ActionContext{}; }),
      panel_header_(layout, ViewArea::Panel, &actions, std::move(panel_actions_surface),
          [this](auto view) { return extensions_ ? extensions_->action_context(view) : ActionContext{}; }) {
    // With the activity bar on top or hidden, the primary side bar's title row shows each container's activity glyph.
    primary_header_.use_container_glyphs([this](std::string_view container) {
        const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
        for (const auto& item : activity_.present(contributed)) if (item.id == container) return item.glyph;
        return std::string{};
    });
}

void WorkbenchController::register_container(ContainerDescriptor container) {
    if (container.id.empty()) throw std::invalid_argument("Container ID cannot be empty");
    if (!layout_.container_area(container.id)) {
        layout_.add_container(container.id, container.default_area, container.title,
            container.policy, container.stacked);
    }
    if (container.show_in_activity_bar) {
        const auto existing = activity_.present();
        const bool already = std::any_of(existing.begin(), existing.end(),
            [&](const auto& item) { return item.id == container.id; });
        if (!already) {
            try { activity_.add_destination({container.id, container.activity_glyph}); }
            catch (const std::invalid_argument&) {}
        }
    }
    containers_.push_back(std::move(container));
}

void WorkbenchController::register_view(ViewPaneDescriptor view) {
    if (view.id.empty()) throw std::invalid_argument("View ID cannot be empty");
    std::optional<WhenClause> when_clause;
    if (!view.when.empty()) {
        when_clause = WhenClause::parse(view.when);
        if (!when_clause) throw std::invalid_argument("Invalid view when clause: " + view.id);
    }
    if (view.default_area == ViewArea::Editor) {
        const std::string id = view.id;
        const bool open = view.open_by_default;
        views_.insert_or_assign(id, RegisteredView{std::move(view), std::move(when_clause), false, ++next_registration_});
        if (open && !editors_.location(id)) editors_.open(id);
        return;
    }
    std::string target_container = view.container.empty() ? view.id : view.container;
    if (!view.container.empty() && !layout_.container_area(target_container)) {
        layout_.add_container(target_container, view.default_area, view.title);
    }
    if (!layout_.has_view(view.id)) {
        ViewContribution contrib{view.id, view.default_area, view.open_by_default,
            view.title, view.move_targets, view.fixed_container};
        if (view.container.empty()) {
            // Loose view needs its own container if not yet registered.
            if (!layout_.container_area(view.id))
                layout_.add_container(view.id, view.default_area, view.title);
            layout_.add_view(std::move(contrib), view.id);
        } else {
            layout_.add_view(std::move(contrib), target_container);
        }
    }
    const std::string id = view.id;
    views_.insert_or_assign(id, RegisteredView{std::move(view), std::move(when_clause), false, ++next_registration_});
}

bool WorkbenchController::unregister_view(std::string_view id) {
    const auto it = views_.find(id);
    if (it == views_.end()) return false;
    // The entry leaves the map before its callbacks run, so they may register or unregister views.
    const auto entry = std::move(it->second);
    views_.erase(it);
    editors_.close(entry.descriptor.id);
    if (entry.last_visible && entry.descriptor.on_visibility_changed) entry.descriptor.on_visibility_changed(false);
    return true;
}

void WorkbenchController::register_layout_actions(std::string_view layout_menu_surface,
        std::string_view palette_surface, const std::function<bool()>& is_blocked) {
    if (layout_actions_registered_) return;
    layout_actions_registered_ = true;

    const auto make_placements = [&](int group, int order) {
        std::vector<ActionPlacement> p;
        if (!layout_menu_surface.empty()) p.push_back({std::string(layout_menu_surface), group, order});
        if (!palette_surface.empty()) p.push_back({std::string(palette_surface), group, order});
        return p;
    };
    const auto status_fn = [is_blocked](bool checked) -> ActionStatus {
        const bool blk = is_blocked && is_blocked();
        return {true, !blk, checked, blk ? "Finish the current dialog first." : ""};
    };

    auto add_panel_pos = [&](std::string id, std::string title, PanelPosition pos, int order) {
        if (actions_.describe(id)) return;
        actions_.add({std::move(id), std::move(title), "View", {}, {}, make_placements(3, order)},
            [this, pos] {
                layout_.set_panel_position(pos);
                context_.set(std::string(ctx_panel_position), std::string(panel_position_str(pos)));
            },
            [this, pos, status_fn] { return status_fn(layout_.panel_position() == pos); });
    };
    add_panel_pos("workbench.panel.position.bottom", "Move Panel to Bottom", PanelPosition::Bottom, 0);
    add_panel_pos("workbench.panel.position.left", "Move Panel to Left", PanelPosition::Left, 1);
    add_panel_pos("workbench.panel.position.right", "Move Panel to Right", PanelPosition::Right, 2);

    auto add_panel_align = [&](std::string id, std::string title, PanelAlignment align, int order) {
        if (actions_.describe(id)) return;
        actions_.add({std::move(id), std::move(title), "View", {}, {}, make_placements(3, order),
                "panelPosition == 'bottom'"},
            [this, align] {
                layout_.set_panel_alignment(align);
                context_.set(std::string(ctx_panel_alignment), std::string(panel_alignment_str(align)));
            },
            [this, align, status_fn] { return status_fn(layout_.panel_alignment() == align); });
    };
    add_panel_align("workbench.panel.align.left", "Align Panel Left", PanelAlignment::Left, 3);
    add_panel_align("workbench.panel.align.right", "Align Panel Right", PanelAlignment::Right, 4);

    auto add_act_pos = [&](std::string id, std::string title, ActivityBarPosition pos, int order) {
        if (actions_.describe(id)) return;
        actions_.add({std::move(id), std::move(title), "View", {}, {}, make_placements(4, order)},
            [this, pos] {
                layout_.set_activity_bar_position(pos);
                context_.set(std::string(ctx_activity_bar_position), std::string(activity_position_str(pos)));
            },
            [this, pos, status_fn] { return status_fn(layout_.activity_bar_position() == pos); });
    };
    add_act_pos("workbench.activityBar.side", "Activity Bar on Side", ActivityBarPosition::Side, 0);
    add_act_pos("workbench.activityBar.top", "Activity Bar on Top", ActivityBarPosition::Top, 1);
    add_act_pos("workbench.activityBar.hidden", "Hide Activity Bar", ActivityBarPosition::Hidden, 2);

    auto add_sb_pos = [&](std::string id, std::string title, SideBarPosition pos, int order) {
        if (actions_.describe(id)) return;
        actions_.add({std::move(id), std::move(title), "View", {}, {}, make_placements(5, order)},
            [this, pos] {
                layout_.set_sidebar_position(pos);
                context_.set(std::string(ctx_sidebar_position), std::string(sidebar_position_str(pos)));
            },
            [this, pos, status_fn] { return status_fn(layout_.sidebar_position() == pos); });
    };
    add_sb_pos("workbench.sideBar.position.left", "Primary Side Bar on Left", SideBarPosition::Left, 0);
    add_sb_pos("workbench.sideBar.position.right", "Primary Side Bar on Right", SideBarPosition::Right, 1);
}

ViewHeader& WorkbenchController::header(ViewArea area) {
    switch (area) {
    case ViewArea::SecondarySideBar: return secondary_header_;
    case ViewArea::Panel: return panel_header_;
    default: return primary_header_;
    }
}

const ViewHeader& WorkbenchController::header(ViewArea area) const {
    switch (area) {
    case ViewArea::SecondarySideBar: return secondary_header_;
    case ViewArea::Panel: return panel_header_;
    default: return primary_header_;
    }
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
    for (auto& [id, stack] : stacks_) {
        if ((!blocked || stack->resizing()) && stack->input(workbench, input, keyboard_resize)) return true;
    }
    return false;
}

void WorkbenchController::dispatch_stacks(Workbench& workbench) {
    for (auto& [id, stack] : stacks_) stack->dispatch(workbench);
}

bool WorkbenchController::stack_resizing() const {
    for (const auto& [id, stack] : stacks_)
        if (stack->resizing()) return true;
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
    for (const auto& [id, stack] : stacks_)
        if (stack->focus(workbench, view)) return true;
    return false;
}

void WorkbenchController::sync_context_keys(const Workbench* workbench, std::string_view focused_view,
        std::size_t editor_group_count, bool editor_has_document, bool modal_open) {
    last_editor_group_count_ = editor_group_count;
    last_editor_has_document_ = editor_has_document;
    context_.set(ctx_sidebar_visible, !layout_.selected(ViewArea::PrimarySideBar).empty());
    context_.set(ctx_auxiliary_visible, !layout_.selected(ViewArea::SecondarySideBar).empty());
    context_.set(ctx_panel_visible, !layout_.selected(ViewArea::Panel).empty());
    context_.set(ctx_panel_maximized, layout_.extent(ViewArea::Panel).maximized);
    context_.set_string(ctx_panel_position, panel_position_str(layout_.panel_position()));
    context_.set_string(ctx_panel_alignment, panel_alignment_str(layout_.panel_alignment()));
    context_.set_string(ctx_activity_bar_position, activity_position_str(layout_.activity_bar_position()));
    context_.set_string(ctx_sidebar_position, sidebar_position_str(layout_.sidebar_position()));
    context_.set_string(ctx_active_viewlet, layout_.selected_container(ViewArea::PrimarySideBar));
    context_.set_string(ctx_active_auxiliary, layout_.selected_container(ViewArea::SecondarySideBar));
    context_.set_string(ctx_active_panel, layout_.selected_container(ViewArea::Panel));
    context_.set_string(ctx_focused_view, focused_view);
    context_.set(ctx_editor_group_count, static_cast<double>(editor_group_count));
    context_.set(ctx_multiple_editor_groups, editor_group_count > 1);
    context_.set(ctx_editor_has_document, editor_has_document);
    context_.set(ctx_in_quick_open, workbench ? workbench->quick_pick_open() : false);
    context_.set(ctx_modal_open, modal_open);
}

void WorkbenchController::notify_visibility() {
    for (auto& [id, entry] : views_) {
        if (entry.descriptor.default_area == ViewArea::Editor) continue;
        if (!layout_.has_view(id)) {
            if (entry.last_visible) {
                entry.last_visible = false;
                if (entry.descriptor.on_visibility_changed) entry.descriptor.on_visibility_changed(false);
            }
            continue;
        }
        const auto area = layout_.area(id);
        const bool in_selected_container = !layout_.collapsed(area) &&
            layout_.selected_container(area) == layout_.container(id);
        const bool when_ok = !entry.when_clause || entry.when_clause->evaluate(context_);
        const bool visible = when_ok && layout_.visible(id) &&
            (in_selected_container && (layout_.stacked(layout_.container(id)) ? !layout_.view_collapsed(id) :
                layout_.selected(area) == id));
        if (visible != entry.last_visible) {
            entry.last_visible = visible;
            if (entry.descriptor.on_visibility_changed) entry.descriptor.on_visibility_changed(visible);
        }
    }
}

WorkbenchLayout WorkbenchController::present(Workbench& workbench, const Frame& frame, WorkbenchInsets insets,
        const ViewHeader::Translate& translate, bool show_sidebars, bool finish_collections) {
    blocked_ = frame.blocked;
    last_scale_ = frame.scale;
    translate_ = translate;
    viewport_ = {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)};
    sync_context_keys(&workbench, focused_view(workbench),
        last_editor_group_count_, last_editor_has_document_, frame.blocked);

    const Rect viewport{0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)};
    workbench.set_activity_position(layout_.activity_bar_position(), layout_.sidebar_position());
    // Only a side activity bar has a rail. On top, the containers show in the primary side bar's title row.
    if (show_sidebars && layout_.activity_bar_position() == ActivityBarPosition::Side) {
        const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
        workbench.set_activity(activity_.present(contributed));
        insets.activity_width = workbench.rail_width();
    } else {
        workbench.set_activity({});
        insets.activity_width = 0.f;
    }

    auto geometry = WorkbenchLayout::compose(viewport, insets, layout_, frame.scale,
        show_sidebars, show_sidebars, true);
    last_layout_ = geometry;

    if (show_sidebars && layout_.activity_bar_position() == ActivityBarPosition::Side)
        workbench.place_rail(geometry.activity_bar);
    else
        workbench.place_rail({geometry.activity_bar.x, geometry.activity_bar.y, 0.f, 0.f});

    struct RegionTarget { ViewArea area; ViewHeader& hdr; Rect box; std::string_view mount; };
    std::array regions{
        RegionTarget{ViewArea::PrimarySideBar, primary_header_,
            show_sidebars ? geometry.primary_sidebar : Rect{}, primary_mount_},
        RegionTarget{ViewArea::SecondarySideBar, secondary_header_,
            show_sidebars ? geometry.secondary_sidebar : Rect{}, secondary_mount_},
        RegionTarget{ViewArea::Panel, panel_header_, geometry.panel, panel_mount_}
    };

    std::vector<ViewDropZone> view_drops;
    std::vector<ContainerDropZone> container_drops;
    std::set<std::string_view> presented_stacks;

    for (auto& region : regions) {
        if (region.box.width > 0.f && region.box.height > 0.f) {
            const auto& items = region.hdr.present(translate, frame.blocked);
            const float body_min = region.hdr.content_view().empty() ? 0.f : std::min(region.box.height / 3.f, 24.f * frame.scale);
            const float h = workbench.place_view_header(items, region.box.x, region.box.y,
                region.box.width, std::min(region.box.height - body_min, frame.height * .6f), region.mount, true,
                region.area);
            region.box = workbench_view_body(region.box, h);
        } else {
            region.hdr.present(translate, frame.blocked);
            workbench.hide_view_header(region.mount);
        }

        if (!show_sidebars && region.area != ViewArea::Panel) continue;
        auto container = layout_.selected_container(region.area);
        if (container.empty()) {
            const auto available = layout_.containers(region.area);
            if (!available.empty()) container = available.front();
        }
        const auto zone = geometry.view_drop_area(region.area, layout_.panel_alignment(), frame.scale);
        if (zone.width > 0.f && zone.height > 0.f) {
            container_drops.push_back({region.area, zone});
            if (!container.empty()) view_drops.push_back({std::string(container), zone, region.area});
        }
    }

    workbench.set_view_drop_zones(std::move(view_drops));
    workbench.set_container_drop_zones(std::move(container_drops));
    workbench.place_sashes("workbench-regions", geometry.sashes(layout_, frame.scale));

    auto mount_view = [&](std::string_view view, const Rect& box, ViewArea area) {
        if (box.width <= 0.f || box.height <= 0.f) return;
        const auto it = views_.find(view);
        if (it != views_.end()) {
            if (it->second.when_clause && !it->second.when_clause->evaluate(context_)) return;
            if (it->second.descriptor.collection) {
                if (auto snap = it->second.descriptor.collection())
                    workbench.place_collection(std::move(snap), box, view, area);
            }
            if (it->second.descriptor.on_layout) it->second.descriptor.on_layout(box);
            return;
        }
        if (extensions_) {
            if (auto snap = extensions_->collection_snapshot(view))
                workbench.place_collection(std::move(snap), box, view, area);
        }
    };

    for (const auto& region : regions) {
        if (region.box.width <= 0.f || region.box.height <= 0.f) continue;
        const auto group = layout_.selected_container(region.area);
        if (layout_.stacked(group)) {
            presented_stacks.insert(group);
            auto& stack = stack_for(group);
            for (const auto& section : stack.present(workbench, region.box, frame.scale, translate, frame.blocked))
                mount_view(section.view, section.body, region.area);
        } else if (const auto view = region.hdr.content_view(); !view.empty()) {
            mount_view(view, region.box, region.area);
        }
    }

    hide_unused_stacks(workbench, presented_stacks);
    if (finish_collections) workbench.finish_collections();
    notify_visibility();
    flush_pending_focus(workbench);
    return geometry;
}

bool WorkbenchController::input(Workbench& workbench, const Input& input, int stack_resize) {
    if (input_stacks(workbench, input, stack_resize, blocked_ || workbench.view_drag_active() || workbench.sash_active()))
        return true;
    workbench.input(input, &layout_);
    return false;
}

void WorkbenchController::dispatch(Workbench& workbench) {
    for (const auto& delta : workbench.take_sash_deltas()) {
        if (delta.id.rfind(editor_sash_prefix, 0) == 0) {
            if (!editors_placed_) continue;
            if (delta.reset) editors_.reset_sash(delta.id);
            else editors_.resize_sash(delta.id, delta.delta, editor_area_, last_scale_);
        } else if (delta.reset) {
            if (delta.id == "sash.primary") layout_.extent(ViewArea::PrimarySideBar).fraction = .25f;
            else if (delta.id == "sash.secondary") layout_.extent(ViewArea::SecondarySideBar).fraction = .25f;
            else if (delta.id == "sash.panel") layout_.extent(ViewArea::Panel).fraction = .3f;
        } else {
            last_layout_.apply_sash_delta(layout_, delta.id, delta.delta, last_scale_);
        }
    }
    if (const auto moved_container = workbench.take_container_placement()) {
        if (layout_.place_container(*moved_container)) {
            const auto view = layout_.selected(moved_container->area);
            if (!view.empty()) pending_focus_view_ = view;
        }
    }
    dispatch_editors(workbench);
    dispatch_stacks(workbench);
    if (const auto move = workbench.take_view_placement(); move && layout_.place_view(*move)) {
        pending_focus_view_ = move->view;
    }

    const auto contributed = extensions_ ? extensions_->activity_destinations() : std::vector<ActivityDestination>{};
    for (const auto& command : workbench.take_commands()) {
        if (actions_.invoke(command)) continue;
        const auto view = activity_.activate(command, contributed);
        if (!view.empty()) pending_focus_view_ = view;
    }

    auto dispatch_hdr = [&](ViewHeader& hdr, ViewArea area, std::string_view mount) {
        for (const auto& command : workbench.take_view_commands(mount)) {
            const std::string view(layout_.selected(area)), container(layout_.container(view));
            if (hdr.invoke(command) && !view.empty() && layout_.container(view) != container)
                pending_focus_view_ = view;
        }
    };
    dispatch_hdr(primary_header_, ViewArea::PrimarySideBar, primary_mount_);
    dispatch_hdr(secondary_header_, ViewArea::SecondarySideBar, secondary_mount_);
    dispatch_hdr(panel_header_, ViewArea::Panel, panel_mount_);

    for (auto& [id, entry] : views_) {
        if (!entry.descriptor.on_interaction) continue;
        if (const auto interaction = workbench.take_collection_interaction(id))
            entry.descriptor.on_interaction(*interaction);
    }
}

void WorkbenchController::flush_pending_focus(Workbench& workbench) {
    // An editor view's tab may not exist until place_editors() runs, which then takes the focus request.
    if (pending_focus_view_.empty() || workbench.quick_pick_open() || editor_view(pending_focus_view_)) return;
    const auto view = std::exchange(pending_focus_view_, {});
    if (focus_stack_view(workbench, view)) return;
    const auto it = views_.find(view);
    if (it != views_.end() && it->second.descriptor.on_focus && it->second.descriptor.on_focus()) return;
    if (workbench.focus_view_tab(view)) return;
    if (!layout_.has_view(view)) return;
    // A lone view has no tab of its own, so its region's header takes the focus.
    switch (layout_.area(view)) {
    case ViewArea::PrimarySideBar: workbench.focus_view_header(primary_mount_); break;
    case ViewArea::SecondarySideBar: workbench.focus_view_header(secondary_mount_); break;
    case ViewArea::Panel: workbench.focus_view_header(panel_mount_); break;
    default: break;
    }
}

WorkbenchRegion WorkbenchController::focus_region(const Workbench& workbench,
        const std::function<WorkbenchRegion()>& host_fallback) const {
    if (workbench.status_bar_focused()) return WorkbenchRegion::StatusBar;
    if (workbench.view_header_focused(command_center_mount)) return WorkbenchRegion::CommandBar;
    if (workbench.toolbar_focused()) return WorkbenchRegion::EditorToolbar;
    if (const auto view = focused_stack_view(workbench); !view.empty()) {
        switch (layout_.area(view)) {
        case ViewArea::PrimarySideBar: return WorkbenchRegion::PrimarySideBar;
        case ViewArea::SecondarySideBar: return WorkbenchRegion::SecondarySideBar;
        case ViewArea::Panel: return WorkbenchRegion::Panel;
        default: break;
        }
    }
    const std::array region_mounts{
        std::pair{ViewArea::PrimarySideBar, primary_mount_},
        std::pair{ViewArea::SecondarySideBar, secondary_mount_},
        std::pair{ViewArea::Panel, panel_mount_}};
    for (const auto& [area, mount] : region_mounts) {
        const auto view = layout_.selected(area);
        if (!view.empty() && (workbench.view_header_focused(mount) || workbench.collection_focused(view))) {
            switch (area) {
            case ViewArea::PrimarySideBar: return WorkbenchRegion::PrimarySideBar;
            case ViewArea::SecondarySideBar: return WorkbenchRegion::SecondarySideBar;
            case ViewArea::Panel: return WorkbenchRegion::Panel;
            default: break;
            }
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
    const std::array region_mounts{
        std::pair{ViewArea::PrimarySideBar, primary_mount_},
        std::pair{ViewArea::SecondarySideBar, secondary_mount_},
        std::pair{ViewArea::Panel, panel_mount_}};
    for (const auto& [area, mount] : region_mounts) {
        const auto view = layout_.selected(area);
        if (!view.empty() && (workbench.view_header_focused(mount) || workbench.collection_focused(view)))
            return view;
    }
    return {};
}

bool WorkbenchController::cycle_focus(Workbench& workbench, int step,
        const std::function<bool(WorkbenchRegion)>& host_focus) {
    if (!step || workbench.quick_pick_open()) return false;
    return cycle_workbench_focus(focus_region(workbench), step, [&](WorkbenchRegion region) {
        if (host_focus && host_focus(region)) return true;
        if (region == WorkbenchRegion::ActivityBar) return workbench.focus_section(Section::Activity);
        if (region == WorkbenchRegion::EditorToolbar) return workbench.focus_section(Section::Toolbar);
        if (region == WorkbenchRegion::StatusBar) return workbench.focus_status_bar();
        if (region == WorkbenchRegion::CommandBar) return workbench.focus_view_header(command_center_mount);
        ViewArea area = ViewArea::PrimarySideBar;
        std::string_view mount = primary_mount_;
        if (region == WorkbenchRegion::SecondarySideBar) { area = ViewArea::SecondarySideBar; mount = secondary_mount_; }
        else if (region == WorkbenchRegion::Panel) { area = ViewArea::Panel; mount = panel_mount_; }
        else if (region != WorkbenchRegion::PrimarySideBar) return false;
        const auto view = layout_.selected(area);
        if (view.empty()) return false;
        if (focus_stack_view(workbench, view)) return true;
        return workbench.focus_view_header(mount) || workbench.focus_collection(view);
    });
}

bool WorkbenchController::editor_view(std::string_view id) const {
    const auto it = views_.find(id);
    return it != views_.end() && it->second.descriptor.default_area == ViewArea::Editor;
}

// Tells the views of the tabs that closed since before. A callback may unregister its view, so each one looks the
// view up again.
void WorkbenchController::closed_editors(const std::vector<std::string>& before) {
    for (const auto& id : before) {
        if (editors_.location(id)) continue;
        auto it = views_.find(id);
        if (it == views_.end()) continue;
        const auto registration = it->second.registration;
        if (std::exchange(it->second.last_visible, false) && it->second.descriptor.on_visibility_changed) {
            const auto changed = it->second.descriptor.on_visibility_changed;
            changed(false);
            it = views_.find(id);
            if (it == views_.end() || it->second.registration != registration) continue;
        }
        if (const auto on_close = it->second.descriptor.on_close) on_close();
    }
}

bool WorkbenchController::open_editor(std::string_view view) {
    return editor_view(view) && editors_.open(std::string(view));
}

bool WorkbenchController::close_editor(std::string_view view) {
    const std::string id(view);
    if (!editors_.close(id)) return false;
    closed_editors({id});
    return true;
}

bool WorkbenchController::split_editor(std::string_view view, SplitDirection direction) {
    const std::string id(view);
    const auto source = editors_.location(id);
    if (!source) return false;
    if (editors_.group(*source).tabs.size() > 1) return editors_.split_with_tab(id, *source, direction);
    // EditorGroups holds a view once and cannot split a lone tab, so the view's copy moves out instead.
    const auto it = views_.find(id);
    if (it == views_.end() || !it->second.descriptor.duplicate) return false;
    const auto duplicate = it->second.descriptor.duplicate;
    editors_.focus(*source);
    const auto copy = duplicate();
    if (!copy || *copy == id || !editor_view(*copy) || editors_.location(id) != source) return false;
    if (const auto at = editors_.location(*copy); !at) {
        editors_.focus(*source);
        editors_.open(*copy);
    } else if (*at != *source) {
        editors_.move_tab(*copy, *source);
    }
    if (editors_.split_with_tab(*copy, *source, direction)) return true;
    close_editor(*copy);
    return false;
}

void WorkbenchController::place_editors(Workbench& workbench, const Rect& area) {
    editors_placed_ = true;
    editor_area_ = area;
    const auto text = [this](std::string_view label) { return translate_ ? translate_(label) : std::string(label); };
    const auto more = text("More Editors"), close = text("Close");
    std::vector<SashDescriptor> sashes;
    editor_groups_ = editors_.layout_groups(area, last_scale_, &sashes);
    std::vector<EditorDropZone> drops;
    std::vector<std::pair<std::string, Rect>> bodies;
    std::set<std::size_t> placed;
    for (const auto& [group, box] : editor_groups_) {
        placed.insert(group);
        editor_mounts_ = std::max(editor_mounts_, group + 1);
        const auto mount = editor_mount(group);
        drops.push_back({mount, box, true});
        const auto& tabs = editors_.group(group);
        std::vector<EditorTab> strip;
        for (const auto& id : tabs.tabs) {
            const auto it = views_.find(id);
            if (it != views_.end())
                strip.push_back({id, it->second.descriptor.title, id == tabs.selected, editors_.pinned(id), true});
        }
        float height = 0;
        if (strip.empty() || box.width <= 0 || box.height <= 0) workbench.hide_view_header(mount);
        else height = workbench.place_view_header(editor_tab_header(strip, more, close, blocked_),
            box.x, box.y, box.width, 0, mount, true);
        const auto body = workbench_view_body(box, height);
        if (!tabs.selected.empty() && body.width > 0 && body.height > 0) bodies.emplace_back(tabs.selected, body);
    }
    for (std::size_t group = 0; group < editor_mounts_; ++group)
        if (!placed.count(group)) workbench.hide_view_header(editor_mount(group));
    workbench.set_editor_drop_zones(std::move(drops));
    workbench.place_sashes(editor_sash_mount, sashes);
    place_tab_menu(workbench);
    flush_editor_focus(workbench);

    for (const auto& [view, body] : bodies) {
        const auto it = views_.find(view);
        if (it == views_.end() || !it->second.descriptor.on_layout) continue;
        const auto on_layout = it->second.descriptor.on_layout;
        on_layout(body);
    }
    std::vector<std::pair<std::string, bool>> changes;
    for (auto& [id, entry] : views_) {
        if (entry.descriptor.default_area != ViewArea::Editor) continue;
        const bool visible = std::any_of(bodies.begin(), bodies.end(),
            [&](const auto& shown) { return shown.first == id; });
        if (visible != entry.last_visible) {
            entry.last_visible = visible;
            changes.emplace_back(id, visible);
        }
    }
    for (const auto& [id, visible] : changes) {
        const auto it = views_.find(id);
        if (it == views_.end() || !it->second.descriptor.on_visibility_changed) continue;
        const auto changed = it->second.descriptor.on_visibility_changed;
        changed(visible);
    }
}

void WorkbenchController::flush_editor_focus(Workbench& workbench) {
    if (!editor_view(pending_focus_view_) || workbench.quick_pick_open()) return;
    const auto view = std::exchange(pending_focus_view_, {});
    // A view whose tab is closed shows nowhere, so it takes no focus and the workbench keeps its own.
    const auto group = editors_.location(view);
    if (!group) return;
    const auto it = views_.find(view);
    if (it != views_.end() && it->second.descriptor.on_focus) {
        const auto on_focus = it->second.descriptor.on_focus;
        // A view that took focus has it in the host's content, so the workbench lets go of the tab the click focused.
        if (on_focus()) {
            workbench.clear_focus();
            return;
        }
    }
    workbench.focus_control(editor_tab_control(*group, view));
}

bool WorkbenchController::editor_menu_open() const {
    return tab_menu_ && tab_menu_->workbench->quick_pick_open() &&
        tab_menu_->workbench->quick_pick_session() == tab_menu_->session;
}

// Places the open tab menu under its tab. A lone tab whose view can be copied offers the splits that
// editor_tab_menu() leaves out. A menu whose Quick Pick closed or another picker replaced is forgotten untouched.
void WorkbenchController::place_tab_menu(Workbench& workbench) {
    if (!tab_menu_) return;
    if (!editor_menu_open()) {
        tab_menu_.reset();
        return;
    }
    const auto group = tab_menu_->group;
    const auto tab = tab_menu_->tab;
    if (editors_.location(tab) != group) {
        workbench.close_quick_pick();
        tab_menu_.reset();
        return;
    }
    auto rows = editor_tab_menu(editors_, tab);
    const auto it = views_.find(tab);
    const bool splits = std::any_of(rows.begin(), rows.end(), [](const auto& row) { return row.id == "split-right"; });
    if (!splits && it != views_.end() && it->second.descriptor.duplicate) {
        const auto focus = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.id == "focus"; });
        const auto at = rows.insert(focus, CommandContribution{"split-right", "Split Right", {}, {}, true, {}, {}, {}});
        rows.insert(std::next(at), CommandContribution{"split-down", "Split Down", {}, {}, true, {}, {}, {}});
    }
    std::vector<std::string> titles;
    titles.reserve(rows.size());
    for (auto& row : rows) {
        titles.push_back(translate_ ? translate_(row.title) : std::string(row.title));
        row.title = titles.back();
    }
    const auto margin = tab_menu_margin * last_scale_;
    workbench.place_view_menu(rows, workbench.bounds(editor_tab_control(group, tab)),
        {viewport_.x + margin, viewport_.y + margin, std::max(1.f, viewport_.width - 2 * margin),
            std::max(1.f, viewport_.height - 2 * margin)});
}

// Runs only on frames where place_editors() ran, so a host that draws its own editors keeps their tab strips'
// commands and gestures.
void WorkbenchController::dispatch_editors(Workbench& workbench) {
    if (!std::exchange(editors_placed_, false)) {
        if (editor_menu_open()) workbench.close_quick_pick();
        tab_menu_.reset();
        return;
    }
    if (tab_menu_ && !editor_menu_open()) tab_menu_.reset();
    if (tab_menu_) {
        if (const auto picked = workbench.take_quick_pick_result()) {
            const auto menu = *std::exchange(tab_menu_, std::nullopt);
            if (!picked->dismissed() && editors_.location(menu.tab) == menu.group) {
                if (picked->id == "split-right") split_editor(menu.tab, SplitDirection::Right);
                else if (picked->id == "split-down") split_editor(menu.tab, SplitDirection::Down);
                else {
                    const auto before = open_editors(editors_);
                    if (apply_editor_tab_action(editors_, menu.tab, menu.group, picked->id)) closed_editors(before);
                }
            }
            if (const auto& active = editors_.active(); !active.empty()) pending_focus_view_ = active;
        }
    }
    const auto overflow = view_header_id(ViewHeaderAction::Overflow, {});
    for (std::size_t group = 0; group < editor_mounts_; ++group) {
        const auto mount = editor_mount(group);
        for (const auto& command : workbench.take_view_commands(mount)) {
            if (command == overflow) {
                workbench.open_view_header_overflow(mount);
                continue;
            }
            if (group >= editors_.group_count()) continue;
            const auto tabs = editors_.group(group).tabs;
            for (const auto& id : tabs) {
                if (command == view_header_id(ViewHeaderAction::EditorClose, id)) {
                    close_editor(id);
                    break;
                }
                if (command == view_header_id(ViewHeaderAction::View, id)) {
                    editors_.open(id);
                    pending_focus_view_ = id;
                    break;
                }
            }
        }
    }
    for (const auto& gesture : workbench.take_editor_tab_gestures()) {
        std::optional<std::size_t> source, target;
        for (std::size_t group = 0; group < editor_mounts_; ++group) {
            const auto mount = editor_mount(group);
            if (mount == gesture.mount) source = group;
            if (mount == gesture.target_mount) target = group;
        }
        if (!source || editors_.location(gesture.tab) != *source) continue;
        if (gesture.anchor.empty() && gesture.target_mount.empty()) {
            if (blocked_ || workbench.quick_pick_open()) continue;
            workbench.focus_control(editor_tab_control(*source, gesture.tab));
            const auto title = translate_ ? translate_("Tab Actions") : std::string("Tab Actions");
            const auto empty = translate_ ? translate_("No available tab actions.") :
                std::string("No available tab actions.");
            workbench.open_quick_pick({title, empty, QuickPickPresentation::Menu});
            if (!workbench.quick_pick_open()) continue;
            tab_menu_ = TabMenu{*source, gesture.tab, workbench.quick_pick_session(), &workbench};
            place_tab_menu(workbench);
        } else if (gesture.split_direction && target) {
            // A lone tab dropped on its own group's edge splits through its copy, as VS Code copies the editor.
            if (*target == *source) split_editor(gesture.tab, *gesture.split_direction);
            else editors_.split_with_tab(gesture.tab, *target, *gesture.split_direction);
        } else if (target && *target != *source) {
            editors_.move_tab(gesture.tab, *target, gesture.anchor, gesture.after);
        } else if (!gesture.anchor.empty()) {
            editors_.reorder(gesture.tab, gesture.anchor, gesture.after);
        }
    }
}

}
