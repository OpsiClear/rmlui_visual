#include <rmlui_visual/widget_manager.hpp>

#include <rmlui_visual/editor_tabs.hpp>
#include <rmlui_visual/translate.hpp>

#include <algorithm>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto editor_sash_mount = "workbench.editors";
constexpr float tab_menu_margin = 8;  // dp

std::string editor_mount(std::size_t group) {
    return "workbench.editors." + std::to_string(group);
}

std::string editor_tab_control(std::size_t group, std::string_view view) {
    return view_mount_control_id(editor_mount(group), view_header_id(ViewHeaderAction::View, view));
}

bool pin_action(std::string_view action) {
    return action == "pin" || action == "unpin" || action == "keep";
}

std::optional<EditorClose> close_action(std::string_view action) {
    if (action == "close") return EditorClose::Selected;
    for (const auto& item : editor_close_actions)
        if (action == item.id) return item.action;
    return {};
}

} // namespace

void WorkbenchController::set_editor_appearance(PinnedTabSizing sizing, bool pinned_row, bool dim_inactive) {
    pinned_sizing_ = sizing;
    pinned_row_ = pinned_row;
    dim_inactive_ = dim_inactive;
}

void WorkbenchController::activate_editor_at(float x, float y) {
    if (blocked_) return;
    for (const auto& [group, box] : editor_groups_) {
        if (x >= box.x && y >= box.y && x < box.x + box.width && y < box.y + box.height) {
            if (group != editors_.focused() && editors_.focus(group)) select_editor(false);
            break;
        }
    }
}

bool WorkbenchController::single_editor_tab_hidden() const {
    if (!hide_single_editor_tab_ || editors_.grid().leaf_count() != 1 || editors_.maximized() || editor_menu_open())
        return false;
    const auto group = editors_.focused();
    if (editors_.locked(group) || editors_.group(group).tabs.size() != 1) return false;
    const auto& id = editors_.active();
    const auto it = views_.find(id);
    if (it == views_.end()) return false;
    const auto& view = it->second.descriptor;
    // Without a host focus target the tab is the only keyboard entry point.
    return view.fixed_container && view.on_focus && !view.duplicate && !editors_.companion(id) &&
        !editors_.pinned(id) && !editors_.dirty(id) && !editors_.preview(id) &&
        !(float_editor_ && can_float_ && can_float_(id));
}

void WorkbenchController::place_editors(Workbench& workbench, const Rect& area) {
    editors_placed_ = true;
    editor_area_ = area;
    const auto text = [this](std::string_view label) { return translated(translate_, label); };
    const bool tabless = single_editor_tab_hidden();
    const auto more = tabless ? std::string{} : text(message("More Editors"));
    const auto close = tabless ? std::string{} : text(message("Close {name}"));
    std::vector<SashDescriptor> sashes;
    editor_groups_ = editors_.layout_groups(area, last_scale_, &sashes);
    std::vector<EditorDropZone> drops;
    std::vector<std::pair<std::string, Rect>> bodies;
    drops.reserve(editor_groups_.size());
    bodies.reserve(editor_groups_.size());
    std::vector<bool> placed(std::max(editor_mounts_, editors_.group_count()));
    const auto hide_header = [&](const std::string& mount) {
        if (tabless && pending_focus_view_.empty() && workbench.view_header_focused(mount))
            request_focus(editors_.active());
        workbench.hide_view_header(mount);
    };
    for (auto& [group, box] : editor_groups_) {
        box = workbench.snap_bounds(box);
        placed[group] = true;
        editor_mounts_ = std::max(editor_mounts_, group + 1);
        const auto mount = editor_mount(group);
        const auto& tabs = editors_.group(group);
        float height = 0;
        bool self_split = false;
        if (tabless || tabs.tabs.empty() || box.width <= 0 || box.height <= 0) {
            hide_header(mount);
        } else {
            std::vector<EditorTab> strip;
            strip.reserve(tabs.tabs.size());
            const bool split_rows = pinned_row_ && editors_.pinned(tabs.tabs.front()) && !editors_.pinned(tabs.tabs.back());
            for (const auto& id : tabs.tabs) {
                const auto it = views_.find(id);
                if (it == views_.end()) continue;
                const auto& view = it->second.descriptor;
                const bool pinned = editors_.pinned(id);
                const auto targets = editors_.target_count(id);
                if (id == tabs.selected) self_split = tabs.tabs.size() > targets || (targets == 1 && view.duplicate);
                strip.push_back({id, view.document_title ? view.title : std::string(localize(view.title)), id == tabs.selected, pinned, true, editors_.dirty(id),
                    pinned_sizing_, split_rows && !pinned ? 2u : 1u, editors_.preview(id), targets > 1,
                    editor_closable(id)});
            }
            std::vector<ViewHeaderItem> actions;
            if (editors_.locked(group))
                actions.emplace_back(ViewHeaderAction::Command, "unlock", text(message("Unlock Editor Group")), 1).glyph = "$(lock)";
            if (editors_.maximized())
                actions.emplace_back(ViewHeaderAction::Command, "restore", text(message("Restore Editor Group")), 1).glyph = "$(filter_none)";
            height = workbench.place_view_header(editor_tab_header(strip, more, close,
                blocked_, std::move(actions)), box.x, box.y, box.width, box.height, mount, true);
        }
        const auto body = workbench.snap_bounds(workbench_view_body(box, height));
        drops.push_back({mount, body, true, self_split});
        workbench.set_editor_presentation(mount, body, group == editors_.focused(), dim_inactive_);
        if (!tabs.selected.empty() && body.width > 0 && body.height > 0) {
            if (const auto* second = editors_.companion(tabs.selected)) {
                const auto pair = workbench_editor_columns(body, true, true, last_scale_);
                bodies.emplace_back(tabs.selected, workbench.snap_bounds(pair[0]));
                bodies.emplace_back(*second, workbench.snap_bounds(pair[1]));
            } else bodies.emplace_back(tabs.selected, body);
        }
    }
    for (std::size_t group = 0; group < editor_mounts_; ++group)
        if (!placed[group]) hide_header(editor_mount(group));
    workbench.set_editor_drop_zones(std::move(drops));
    workbench.place_sashes(editor_sash_mount, sashes);
    place_tab_menu(workbench);

    for (const auto& [view, body] : bodies) {
        const auto it = views_.find(view);
        if (it == views_.end() || !it->second.descriptor.on_layout) continue;
        const auto on_layout = it->second.descriptor.on_layout;
        on_layout(body);
    }
    std::vector<std::pair<std::string, bool>> changes;
    for (auto& [id, entry] : views_) {
        if (entry.descriptor.default_area != ViewArea::Editor || editor_detached(id)) continue;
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
    // A newly visible host editor may only acquire keyboard focus once its content has been mounted.
    flush_editor_focus(workbench, tabless);
}

void WorkbenchController::flush_editor_focus(Workbench& workbench, bool tabless) {
    if (!editor_view(pending_focus_view_) || workbench.modal_open()) return;
    const auto view = std::exchange(pending_focus_view_, {});
    const bool focus_tab = std::exchange(pending_tab_focus_, false);
    // A view whose tab is closed shows nowhere, so it takes no focus and the workbench keeps its own.
    const auto group = editors_.location(view);
    if (!group) return;
    const auto it = views_.find(view);
    if ((!focus_tab || tabless) && it != views_.end() && it->second.descriptor.on_focus) {
        const auto on_focus = it->second.descriptor.on_focus;
        // A view that took focus has it in the host's content, so the workbench lets go of the tab the click focused.
        if (on_focus()) {
            workbench.clear_focus();
            return;
        }
    }
    if (tabless) {
        workbench.focus_editor_header();
        return;
    }
    const auto origin = workbench.focus_origin();
    if (!workbench.focus_control(editor_tab_control(*group, view), origin))
        workbench.focus_view_header(editor_mount(*group), origin);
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
    const auto it = views_.find(tab);
    if (it == views_.end() || it->second.registration != tab_menu_->registration || editors_.location(tab) != group) {
        workbench.close_quick_pick();
        tab_menu_.reset();
        return;
    }
    auto rows = editor_tab_menu(editors_, tab, [&](auto& menu, const auto&, bool multi) {
        if (can_close_editors(tab, EditorClose::Selected))
            menu.push_back({"close", localize(multi ? message("Close Selected Tabs") : message("Close Tab")), "close", {},
                true});
        for (const auto& item : editor_close_actions)
            if (can_close_editors(tab, item.action)) menu.push_back({item.id, localize(item.title), "close", {}, true});
    });
    if (editors_.group(group).tabs.size() == 1 && it->second.descriptor.duplicate) {
        const auto focus = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.id == "focus"; });
        rows.insert(focus, {{"split-right", localize("Split Right"), {}, {}, true},
            {"split-down", localize("Split Down"), {}, {}, true}});
    }
    const bool duplicable = can_duplicate_editor(tab);
    if (const auto* second = editors_.companion(tab)) {
        if (editor_closable(*second)) rows.push_back({"join-in-group", localize("Join in Group"), {}, {}, true});
    } else if (duplicable) rows.push_back({"split-in-group", localize("Split in Group"), {}, {}, true});
    const auto group_start = rows.size();
    if (float_editor_ && can_float_ && can_float_(tab)) {
        const auto& tabs = editors_.group(group).tabs;
        append_editor_window_actions(rows, duplicable,
            tabs.size() > 1 && std::all_of(tabs.begin(), tabs.end(), can_float_));
    }
    const bool locked = editors_.locked(group);
    rows.push_back({locked ? "unlock" : "lock", localize(locked ? message("Unlock Editor Group") : message("Lock Editor Group")), {}, {}, true});
    if (editors_.grid().leaf_count() > 1) {
        const bool maximized = editors_.maximized();
        rows.push_back({maximized ? "restore" : "maximize",
            localize(maximized ? message("Restore Editor Group") : message("Maximize Editor Group")), {}, {}, true});
    }
    std::vector<std::string> titles;
    if (translate_) titles.reserve(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        auto& row = rows[i];
        if (i >= group_start) row.category = "group";
        else if (row.category.empty()) row.category = pin_action(row.id) ? "pin" : "move";
        if (translate_) row.title = titles.emplace_back(translate_(row.title));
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
    if (const auto picked = tab_menu_ ? workbench.take_quick_pick_result() : std::nullopt) {
        const auto menu = *std::exchange(tab_menu_, std::nullopt);
        const auto& action = picked->id;
        const auto target = views_.find(menu.tab);
        if (!picked->dismissed() && target != views_.end() && target->second.registration == menu.registration &&
                editors_.location(menu.tab) == menu.group) {
            if (action == "split-right") split_editor(menu.tab, SplitDirection::Right);
            else if (action == "split-down") split_editor(menu.tab, SplitDirection::Down);
            else if (action == "split-in-group") split_editor_in_group(menu.tab);
            else if (action == "join-in-group") join_editor_in_group(menu.tab);
            else if (const auto request = editor_window_action(action); request && float_editor_)
                float_editor_(menu.tab, *request);
            else if (action == "lock" || action == "unlock") set_editor_locked(menu.group, action == "lock");
            else if (action == "maximize" || action == "restore") {
                focus_editor_group(menu.group);
                set_editor_maximized(action == "maximize");
            } else if (const auto close = close_action(action)) close_editors(menu.tab, *close);
            else if (action == "earlier" || action == "later") move_editor(menu.tab, action == "earlier" ? -1 : 1, false);
            else if (apply_editor_tab_action(editors_, menu.tab, menu.group, action)) select_editor();
        }
        if ((picked->dismissed() || pin_action(action) || action == "select-all") && editors_.location(menu.tab)) {
            request_focus(menu.tab);
            pending_tab_focus_ = true;
        } else if (const auto& active = editors_.active(); !active.empty()) request_focus(active);
    }

    for (std::size_t group = 0; group < editor_mounts_; ++group) {
        const auto mount = editor_mount(group);
        for (const auto& command : workbench.take_view_commands(mount)) {
            static const auto overflow = view_header_id(ViewHeaderAction::Overflow, {});
            static const auto unlock = view_header_id(ViewHeaderAction::Command, "unlock");
            static const auto restore = view_header_id(ViewHeaderAction::Command, "restore");
            static const auto close = view_header_id(ViewHeaderAction::EditorClose, {});
            static const auto view = view_header_id(ViewHeaderAction::View, {});
            if (command == overflow) {
                workbench.open_view_header_overflow(mount);
                continue;
            }
            if (group >= editors_.group_count()) continue;
            if (command == unlock) set_editor_locked(group, false);
            else if (command == restore) set_editor_maximized(false);
            else {
                const bool closing = command.compare(0, close.size(), close) == 0;
                if (!closing && command.compare(0, view.size(), view) != 0) continue;
                const auto id = std::string_view(command).substr(closing ? close.size() : view.size());
                const auto& tabs = editors_.group(group).tabs;
                const auto tab = std::find(tabs.begin(), tabs.end(), id);
                if (tab == tabs.end()) continue;
                if (closing) close_selected_editors(*tab);
                else {
                    editors_.open(*tab);
                    select_editor();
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
            if (source && (target || gesture.target_mount.empty())) break;
        }
        if (!source || editors_.location(gesture.tab) != *source) continue;
        if (gesture.outside) {
            if (!blocked_ && !workbench.modal_open() && float_editor_ && can_float_ && can_float_(gesture.tab))
                float_editor_(gesture.tab, {gesture.extend, gesture.toggle, gesture.outside});
            continue;
        }
        if (gesture.anchor.empty() && gesture.target_mount.empty()) {
            if (blocked_ || workbench.modal_open()) continue;
            workbench.focus_control(editor_tab_control(*source, gesture.tab), workbench.focus_origin());
            const auto title = translated(translate_, message("Tab Actions"));
            const auto empty = translated(translate_, message("No available tab actions."));
            workbench.open_quick_pick({title, empty, QuickPickPresentation::Menu});
            if (!workbench.quick_pick_open()) continue;
            tab_menu_ = TabMenu{*source, gesture.tab, workbench.quick_pick_session(),
                views_.at(gesture.tab).registration, &workbench};
            place_tab_menu(workbench);
            continue;
        }
        if (gesture.select_only) {
            if (gesture.keep_open) editors_.keep_open(gesture.tab);
            else editors_.select_tab(gesture.tab, gesture.toggle, gesture.extend);
        } else if (gesture.split_direction && target) {
            // A lone tab dropped on its own group's edge splits through its copy.
            if (*target == *source) {
                if (split_editor(gesture.tab, *gesture.split_direction)) pending_tab_focus_ = true;
                continue;
            }
            if (!editors_.split_targets(gesture.tab, *target, *gesture.split_direction)) continue;
        } else {
            const auto destination = target.value_or(*source);
            if (!editors_.move_targets(gesture.tab, destination, gesture.anchor, gesture.after)) continue;
            if (destination == *source && editors_.target_count(gesture.tab) == 1) editors_.open(gesture.tab);
        }
        select_editor();
        pending_tab_focus_ = true;
    }
}

} // namespace rmlui_visual
