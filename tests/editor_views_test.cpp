#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/editor_tabs.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>

#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string>

using namespace rmlui_visual;

namespace {

struct CheckedId {
    static std::set<const CheckedId*> live;
    std::string value;

    static const std::string& read(const CheckedId& id) {
        check(live.count(&id) != 0, "an ID was read after its owner was destroyed");
        return id.value;
    }
    CheckedId(std::string value = {}) : value(std::move(value)) { live.insert(this); }
    CheckedId(const CheckedId& other) : value(read(other)) { live.insert(this); }
    ~CheckedId() { live.erase(this); }
    CheckedId& operator=(const CheckedId& other) { value = read(other); return *this; }
    bool operator==(const CheckedId& other) const { return read(*this) == read(other); }
    bool operator!=(const CheckedId& other) const { return !(*this == other); }
    bool operator<(const CheckedId& other) const { return read(*this) < read(other); }
};

std::set<const CheckedId*> CheckedId::live;

struct Fixture {
    ViewLayout layout{{}};
    ActionRegistry actions;
    ContextKeyService keys;
    WorkbenchController views{layout, actions, keys};
};

ViewPaneDescriptor editor_view(std::string id, std::string title) {
    ViewPaneDescriptor view;
    view.id = std::move(id);
    view.title = std::move(title);
    view.default_area = ViewArea::Editor;
    return view;
}

bool holds(const EditorGroups<std::string>& editors, std::size_t group, const std::string& view) {
    const auto& tabs = editors.group(group).tabs;
    return std::find(tabs.begin(), tabs.end(), view) != tabs.end();
}

}

int main() {
    return run_cases("editor_views_test.cpp", {
        {"modified_pinned_tab_keeps_its_close_action", [] {
            const auto items = editor_tab_header({{"note", "Draft", true, true, true, true}}, "More", "Close", false);
            const auto& tab = items.at(0);
            const auto& close = items.at(1);
            check(tab.editor_tab() == "note" && tab.title == "Draft" && tab.pinned && tab.dirty,
                "pin or modified state was lost or altered the tab name");
            check(close.editor_close() == "note" && close.title == "Close Draft" && close.glyph == "$(close)" &&
                close.enabled && !close.pinned && !close.dirty, "the modified or pinned state replaced the close action");
        }},
        {"preview_replaces_only_the_receiving_groups_clean_preview", [] {
            EditorGroups<std::string> editors;
            std::string replaced;
            editors.open("A");
            check(editors.open_preview("B") && editors.preview("B") && editors.open_preview("C", &replaced) &&
                replaced == "B" && !editors.location("B") && editors.active() == "C" &&
                editors.group(0).tabs == std::vector<std::string>{"A", "C"}, "preview did not reuse the clean slot");
            check(editors.set_dirty("C", true) && !editors.preview("C") && editors.set_dirty("C", false) &&
                editors.open_preview("D") && editors.set_pinned("D", true) && editors.open_preview("E") &&
                editors.location("C") == 0 && editors.pinned("D") && !editors.preview("D") && editors.preview("E"),
                "saving or pinning made a permanent tab replaceable");
            check(editors.set_locked(0, true) && editors.open_preview("F") && editors.focused() != 0 &&
                editors.preview("E") && editors.preview("F"), "preview replaced a tab behind a group lock");
            check(editors.keep_open("F") && editors.open_preview("G") && !editors.preview("F") &&
                editors.location("F") == editors.location("G"), "Keep Open did not preserve a clean editor");
        }},
        {"range_shift_toggle_and_batch_commands_follow_tab_order", [] {
            EditorGroups<std::string> editors;
            for (const auto* id : {"D", "C", "B", "A", "Z"}) editors.open(id);
            editors.open("C");
            check(editors.select_tab("A", false, true) && editors.select_tab("B", false, true) &&
                editors.targets("B") == std::vector<std::string>{"C", "B"} && !editors.selected("A"),
                "contracting a range forgot its initial anchor");
            check(editors.select_tab("Z", true, false) && editors.select_tab("B", true, false) &&
                editors.targets("C") == std::vector<std::string>{"C", "Z"} && editors.active() == "Z",
                "toggle selected a contiguous range or changed the wrong primary");
            check(editors.pin_targets("C", true) && editors.group(0).tabs == std::vector<std::string>{"C", "Z", "D", "B", "A"} &&
                editors.select_tab("D", true, false) && editors.split_targets("D", 0, SplitDirection::Right) &&
                editors.group(1).tabs == std::vector<std::string>{"C", "Z", "D"} &&
                editors.pinned("C") && editors.pinned("Z") && editors.active() == "D" && editors.target_count("D") == 3,
                "batch pin/split lost the primary, a mixed tab selection or the visual order");
            check(editors.close_targets("C") && editors.grid().leaf_count() == 1 && editors.pins().empty() &&
                editors.group(0).tabs == std::vector<std::string>{"B", "A"} && editors.target_count("B") == 1,
                "closing the selected split left a stale pin or closed an unrelated editor");
        }},
        {"close_right_uses_the_rightmost_target_only_for_a_selected_anchor", [] {
            EditorGroups<std::string> groups;
            for (const auto* id : {"A", "B", "C", "D", "E", "F", "G"}) groups.open(id);
            groups.open("D");
            groups.select_tab("B", true, false);
            groups.set_dirty("F", true);
            check(groups.close_to_right(groups.active()) &&
                groups.group(0).tabs == std::vector<std::string>{"A", "B", "C", "D", "F"} &&
                groups.targets("B") == std::vector<std::string>{"B", "D"} && !groups.close_to_right("D"),
                "Close to the Right crossed the selected range, skipped a clean tab or closed unsaved changes");
            check(groups.close_to_right("C") && groups.group(0).tabs == std::vector<std::string>{"A", "B", "C", "F"} &&
                groups.active() == "B" && groups.target_count("B") == 1,
                "an unselected context tab used a different tab's range");
        }},
        {"group_closes_respect_live_documents_pins_and_host_vetoes", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& groups = controller.editors();
            bool allow = false;
            int closed = 0;
            for (const auto* id : {"pin", "keep", "one", "dirty", "fixed", "veto", "two", "shared", "other"}) {
                auto view = editor_view(id, id);
                view.fixed_container = view.id == "fixed";
                if (view.id == "veto") view.can_close = [&] { return allow; };
                view.on_close = [&] { ++closed; };
                controller.register_view(std::move(view));
            }
            controller.set_retained_editor_provider([](std::string_view id) {
                return id == "shared" ? RetainedEditor{"shared", true} : RetainedEditor{};
            });
            check(controller.pin_editor("pin", true) && controller.set_editor_dirty("dirty", true) &&
                controller.split_editor("other", SplitDirection::Down), "protected group setup failed");
            const auto original = groups.group(0).tabs;
            check(!controller.close_editor("fixed") && !controller.close_editor("veto") &&
                !controller.can_close_editors("missing", EditorClose::All) && !controller.close_selected_editors("missing"),
                "a fixed, vetoed or missing tab accepted a close");
            check(controller.close_editors("keep", EditorClose::Saved) && closed == 3 &&
                groups.group(0).tabs == std::vector<std::string>{"pin", "dirty", "fixed", "veto", "shared"} &&
                groups.group(1).tabs == std::vector<std::string>{"other"} && groups.focused() == 0 &&
                !controller.can_close_editors("shared", EditorClose::Saved),
                "Close Saved ignored a live modification, a host veto, the pin or the invoking group");
            check(controller.reopen_closed_editor() && groups.active() == "two" &&
                controller.reopen_closed_editor() && groups.active() == "one" &&
                controller.reopen_closed_editor() && groups.active() == "keep" && groups.group(0).tabs == original &&
                !controller.can_reopen_closed_editor() && controller.pending_focus() == "keep",
                "reopening noncontiguous saved tabs lost their order or keyboard target");
            check(controller.close_editors("keep", EditorClose::ToRight) && closed == 6 &&
                groups.group(0).tabs == std::vector<std::string>{"pin", "keep", "dirty", "fixed", "veto"} &&
                !controller.close_editors("keep", EditorClose::ToRight) &&
                controller.close_editors("keep", EditorClose::All) && closed == 7 &&
                groups.group(0).tabs == std::vector<std::string>{"pin", "dirty", "fixed", "veto"} &&
                !controller.can_close_editors("pin", EditorClose::All) && groups.location("other") == 1,
                "group close discarded changes, ignored a veto or closed a tab outside the group");
            allow = true;
            check(controller.close_editors("dirty", EditorClose::Others) && closed == 8 &&
                groups.active() == "dirty" && !groups.location("veto") && groups.pinned("pin") && groups.dirty("dirty"),
                "Close Others did not recheck host policy or preserve the invoking tab");
        }},
        {"reopening_restores_a_collapsed_split_without_old_navigation", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& groups = controller.editors();
            controller.register_view(editor_view("A", "Left"));
            controller.register_view(editor_view("B", "Drawing"));
            check(controller.split_editor("B", SplitDirection::Down) && controller.pin_editor("B", true) &&
                controller.set_editor_locked(1, true), "recovery split setup failed");
            const auto layout = groups.grid().serialize();
            check(controller.close_editor(groups.active()) && groups.grid().leaf_count() == 1 &&
                !controller.can_navigate_editor(-1) && !controller.can_navigate_editor(1) &&
                controller.recent_editors() == std::vector<std::string>{"A"}, "close retained a visit or an empty group");
            check(controller.reopen_closed_editor() && groups.active() == "B" && groups.focused() == 1 &&
                groups.locked(1) && groups.pinned("B") && groups.grid().serialize() == layout &&
                controller.editor_title("B") == "Drawing" && controller.pending_focus() == "B" &&
                controller.navigate_editor(-1) && groups.active() == "A" && !controller.can_navigate_editor(-1) &&
                controller.navigate_editor(1) && groups.active() == "B" && !controller.reopen_closed_editor(),
                "reopening lost the view, split, pin or lock, or reintroduced the old trail");
        }},
        {"only_explicit_closures_of_live_registrations_are_recoverable", [] {
            Fixture f;
            auto& controller = f.views;
            for (const auto* id : {"A", "B", "C"}) controller.register_view(editor_view(id, id));
            check(controller.close_editor("A") && controller.close_editor("B") && controller.close_editor("C") &&
                controller.open_editor("C"), "manual reopen setup failed");
            auto replacement = editor_view("B", "Replacement");
            replacement.open_by_default = false;
            controller.register_view(std::move(replacement));
            check(controller.reopen_closed_editor() && controller.editors().active() == "A" &&
                !controller.editors().location("B") && !controller.can_reopen_closed_editor(),
                "a manually opened or re-registered tab shadowed the last live closure");
            check(controller.close_editor("A") && controller.unregister_view("A") && controller.preview_editor("B") &&
                controller.close_editor("C") && controller.preview_editor("C") &&
                !controller.editors().location("B") && !controller.can_reopen_closed_editor(),
                "unregistration, a replacement preview or a manual preview entered recovery");
            check(controller.detach_editor("C") && !controller.reopen_closed_editor() && controller.dock_editor("C") &&
                controller.set_editor_dirty("C", true) && controller.close_editor("C") && !controller.reopen_closed_editor(),
                "detaching or discarding unretained changes left a recovery entry");
            check(controller.open_editor("B") && controller.close_editor("B"), "generation change setup failed");
            controller.clear_closed_editors();
            check(!controller.can_reopen_closed_editor() && !controller.reopen_closed_editor() &&
                !controller.close_editors({}, EditorClose::All) && controller.editors().active().empty(),
                "an empty group or replacement document reused a stale editor");
        }},
        {"bulk_callbacks_cannot_close_or_recover_a_replacement_registration", [] {
            Fixture f;
            int closed = 0;
            auto first = editor_view("A", "A");
            first.on_close = [&] {
                f.views.unregister_view("B");
                auto replacement = editor_view("B", "New");
                replacement.open_by_default = false;
                replacement.on_close = [&] { ++closed; };
                f.views.register_view(std::move(replacement));
            };
            f.views.register_view(std::move(first));
            f.views.register_view(editor_view("B", "Old"));
            check(f.views.close_editors("A", EditorClose::All) && closed == 0 &&
                f.views.reopen_closed_editor() && f.views.editors().active() == "A" &&
                !f.views.can_reopen_closed_editor() && f.views.editor_title("B") == "New",
                "a reentrant close notified or recovered a replacement view");
        }},
        {"recovery_recreates_disposable_copies_only_from_the_same_live_source", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& groups = controller.editors();
            int released = 0;
            auto source = editor_view("source", "Scene");
            source.duplicate = [&]() -> std::optional<std::string> {
                const std::string id = controller.editor_title("copy.2").empty() ? "copy.2" : "copy.3";
                auto copy = editor_view(id, "Scene");
                copy.on_close = [&, id] { ++released; controller.unregister_view(id); };
                controller.register_view(std::move(copy));
                return id;
            };
            controller.register_view(std::move(source));
            controller.set_retained_editor_provider([](std::string_view) { return RetainedEditor{"source", true}; });
            check(controller.duplicate_editor("source") && controller.discard_editor_copy(groups.active()) &&
                released == 1 && groups.active() == "source" && !controller.can_reopen_closed_editor(),
                "rolling back a copy left a view or recovery entry");
            check(controller.duplicate_editor("source") && controller.duplicate_editor("source") &&
                controller.close_editors("source", EditorClose::All) && groups.active().empty() && released == 3 &&
                controller.editor_title("copy.2").empty() && controller.editor_title("copy.3").empty(),
                "closing a batch kept a disposable view alive");
            check(controller.reopen_closed_editor() && groups.active() == "copy.2" && groups.dirty("copy.2") &&
                controller.reopen_closed_editor() && groups.active() == "copy.3" &&
                controller.reopen_closed_editor() && groups.active() == "source" && !controller.can_reopen_closed_editor() &&
                groups.group(0).tabs == std::vector<std::string>{"source", "copy.3", "copy.2"},
                "recycling the first free ID lost a copy or failed to restore the live document");
            check(controller.close_editor("copy.2") && controller.close_editor("copy.3") && released == 5,
                "the fresh copies did not release their registrations");
            auto other = editor_view("copy.3", "Unrelated");
            other.open_by_default = false;
            controller.register_view(std::move(other));
            check(controller.unregister_view("source") && !controller.reopen_closed_editor() &&
                !groups.location("copy.3"), "a reused ID or a removed duplicator was treated as the old editor");
        }},
        {"a_vetoed_preview_is_kept_when_a_new_preview_arrives", [] {
            Fixture f;
            auto first = editor_view("A", "A");
            first.open_by_default = false;
            bool allowed = true;
            first.can_close = [&] { return allowed; };
            auto second = editor_view("B", "B");
            second.open_by_default = false;
            f.views.register_view(std::move(first));
            f.views.register_view(std::move(second));
            check(f.views.preview_editor("A"), "preview setup failed");
            allowed = false;
            check(f.views.preview_editor("B") && f.views.editors().location("A") == 0 &&
                !f.views.editors().preview("A") && f.views.editors().preview("B") && !f.views.can_reopen_closed_editor(),
                "a new preview bypassed a live veto");
        }},
        {"recovery_keeps_only_a_bounded_recent_tail", [] {
            Fixture f;
            for (int i = 0; i < 100; ++i) {
                const auto id = std::to_string(i);
                f.views.register_view(editor_view(id, id));
                check(f.views.close_editor(id), "failed to close a history entry");
            }
            auto temporary = editor_view("temporary", "Temporary");
            temporary.on_close = [&] { f.views.unregister_view("temporary"); };
            f.views.register_view(std::move(temporary));
            check(f.views.close_editor("temporary"), "temporary view did not close");
            int restored = 0;
            while (f.views.reopen_closed_editor()) {
                check(f.views.editors().active() == std::to_string(99 - restored), "closed history order changed");
                ++restored;
            }
            check(restored == 20 && !f.views.editors().location("79"),
                "recovery did not keep the last twenty eligible closures");
        }},
        {"batch_drag_uses_borrowed_anchor_and_respects_pin_boundaries", [] {
            EditorGroups<CheckedId> editors;
            for (const auto* tab : {"A", "B", "C", "D", "E"}) editors.open(CheckedId{tab});
            editors.set_pinned(CheckedId{"A"}, true);
            editors.open(CheckedId{"B"});
            editors.select_tab(CheckedId{"C"}, false, true);
            check(!editors.move_targets(editors.active(), 0, editors.group(0).tabs.front(), false) &&
                editors.move_targets(editors.active(), 0, editors.group(0).tabs.back(), true), "drop ignored its pin class");
            const auto& tabs = editors.group(0).tabs;
            check(tabs[0].value == "A" && tabs[1].value == "D" && tabs[2].value == "E" &&
                tabs[3].value == "B" && tabs[4].value == "C" && editors.active().value == "C",
                "reordering around a borrowed anchor reversed the range or changed its primary");
            check(editors.select_all(0) && !editors.split_targets(editors.active(), 0, SplitDirection::Down) &&
                editors.grid().leaf_count() == 1, "splitting all the tabs left an empty group");
        }},
        {"split_in_group_owns_and_releases_the_duplicate_once", [] {
            Fixture f;
            int closed = 0;
            auto original = editor_view("A", "A");
            original.duplicate = [&]() -> std::optional<std::string> {
                auto copy = editor_view("B", "A");
                copy.on_close = [&] { ++closed; f.views.unregister_view("B"); };
                f.views.register_view(std::move(copy));
                return "B";
            };
            f.views.register_view(std::move(original));
            const auto& editors = f.views.editors();
            check(f.views.split_editor_in_group("A") && editors.companion("A") && *editors.companion("A") == "B" &&
                editors.active() == "A" && !editors.location("B") && !f.views.open_editor("B") &&
                !f.views.split_editor_in_group("A"), "a companion was registered as a second open tab");
            check(f.views.detach_editor("A") && f.views.editor_detached("B") && f.views.dock_editor("A") &&
                editors.companion("A") && !closed, "floating lost or closed a companion");
            check(f.views.join_editor_in_group("A") && !editors.companion("A") && closed == 1 &&
                !f.views.can_reopen_closed_editor() && f.views.split_editor_in_group("A") &&
                f.views.close_editor("A") && closed == 2 &&
                !f.views.open_editor("B"), "joining or closing leaked or double-closed the companion");
        }},
        {"empty_split_can_receive_focus", [] {
            EditorGroups<std::string> editors;
            editors.open("A");
            const auto created = editors.split_group(0, SplitDirection::Right);
            check(created != 0 && editors.active_groups().size() == 2, "empty split setup");
            const auto menu = editor_tab_menu(editors, std::string("A"));
            check(std::any_of(menu.begin(), menu.end(), [](const auto& row) { return row.id == "focus"; }),
                "the empty split has no focus action");
            check(apply_editor_tab_action(editors, std::string("A"), 0, "focus"), "empty split refused focus");
            check(editors.focused() == created && editors.open("B") && editors.location("B") == created,
                "a new document did not open in the empty split");
        }},
        {"refused_split_preserves_group_count", [] {
            EditorGroups<std::string> editors;
            editors.open("A");
            const auto grid = editors.grid().serialize();
            const auto count = editors.group_count();
            check(editors.is_canonical_two_column(), "canonical split setup");
            check(!editors.split_with_tab("A", 1, SplitDirection::Right), "split into an unused slot succeeded");
            check(editors.group_count() == count && editors.grid().serialize() == grid && editors.focused() == 0 &&
                editors.group(0).tabs == std::vector<std::string>{"A"} && editors.group(1).tabs.empty() &&
                editors.active() == "A" && editors.is_canonical_two_column(), "a refused split changed the editors");
        }},
        {"restore_rejects_aliases_of_group_ids", [] {
            EditorGroups<std::string> editors;
            editors.open("A");
            const auto before = editors.grid().serialize();
            Grid grid("0");
            check(grid.split("0", SplitDirection::Right, "00"), "alias grid setup");
            std::vector<EditorGroups<std::string>::Group> groups{{{"A"}, "A"}, {}};
            check(!editors.restore_grid(groups, 0, {}, grid.serialize()), "aliased group IDs were accepted");
            check(editors.grid().serialize() == before && editors.group_count() == 2 &&
                editors.focused() == 0 && editors.active() == "A" && editors.group(0).tabs == std::vector<std::string>{"A"},
                "a refused restore changed the editors");
        }},
        {"bulk_close_accepts_borrowed_ids", [] {
            for (const bool others : {false, true}) {
                EditorGroups<CheckedId> editors;
                editors.open(CheckedId{"A"});
                editors.open(CheckedId{"B"});
                const auto& borrowed = editors.group(0).tabs.front();
                check(others ? editors.close_others(borrowed) : editors.close_to_right(borrowed), "bulk close failed");
                check(editors.active().value == "A" && editors.group(0).tabs.size() == 1, "wrong survivor");
            }
        }},
        {"split_accepts_borrowed_ids", [] {
            for (const bool with_tab : {false, true}) {
                EditorGroups<CheckedId> editors;
                editors.open(CheckedId{"A"});
                editors.open(CheckedId{"B"});
                editors.split_group(0, SplitDirection::Right);
                const auto& borrowed = editors.active();
                if (with_tab) check(editors.split_with_tab(borrowed, 0, SplitDirection::Down), "split failed");
                else check(editors.split_group(0, SplitDirection::Down, borrowed) == 2, "split failed");
                check(editors.active().value == "B" && editors.location(CheckedId{"B"}) == 2, "wrong moved tab");
            }
        }},
        {"editor_views_open_in_groups_not_in_the_layout", [] {
            Fixture f;
            ViewPaneDescriptor view;
            view.id = "viewport";
            view.title = "Viewport";
            view.default_area = ViewArea::Editor;
            f.views.register_view(view);
            check(!f.layout.has_view("viewport") && f.views.editors().group(0).tabs.size() == 1,
                "editor view placement");
            check(f.views.editors().group(0).selected == "viewport", "the opened view is not selected");
            auto hidden = editor_view("notes", "Notes");
            hidden.open_by_default = false;
            f.views.register_view(hidden);
            check(f.views.editors().group(0).tabs.size() == 1, "a view without open_by_default opened");
            check(f.views.open_editor("notes") && f.views.editors().group(0).selected == "notes",
                "open_editor did not open and select the view");
            check(f.views.open_editor("viewport") && f.views.editors().group(0).tabs.size() == 2 &&
                f.views.editors().group(0).selected == "viewport", "open_editor did not select the open tab");
            check(!f.views.open_editor("missing"), "open_editor opened an unregistered view");
        }},
        {"mru_cycle_freezes_until_control_is_released", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& editors = controller.editors();
            for (const auto* id : {"A", "B", "C"}) controller.register_view(editor_view(id, id));
            check(controller.split_editor("C", SplitDirection::Down) && controller.cycle_editor(1) &&
                editors.active() == "B" && editors.focused() == 0 && controller.pending_focus() == "B",
                "Ctrl+Tab did not focus the most recent editor across a split");
            check(controller.cycle_editor(1) && editors.active() == "A" && controller.cycle_editor(-1) &&
                editors.active() == "B", "cycling reordered the list before Control was released");
            controller.end_editor_cycle();
            check(controller.cycle_editor(1) && editors.active() == "C" && editors.focused() == 1,
                "the next Ctrl+Tab did not switch back to the previous editor");
            controller.end_editor_cycle();
            check(controller.close_editor("B") && controller.cycle_editor(1) && editors.active() == "A",
                "recent editors still included a closed tab");
        }},
        {"history_is_chronological_and_only_visits_open_ids", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& editors = controller.editors();
            for (const auto* id : {"A", "B", "C"}) controller.register_view(editor_view(id, id));
            check(controller.split_editor("C", SplitDirection::Right), "history split failed");
            controller.register_view(editor_view("D", "D"));
            check(controller.close_editor("B") && controller.navigate_editor(-1) && editors.active() == "C" &&
                controller.navigate_editor(-1) && editors.active() == "A" && controller.pending_focus() == "A" &&
                editors.focused() == 0, "Back did not skip the closed target across groups");
            check(!controller.navigate_editor(-1) && editors.active() == "A" && editors.group(1).selected == "C",
                "Back without a live destination lost the current selection");
            check(controller.unregister_view("C") && controller.navigate_editor(1) && editors.active() == "D" &&
                editors.focused() == 1 && !controller.can_navigate_editor(1),
                "Forward tried to reopen an unregistered tab");
            check(controller.navigate_editor(-1) && editors.active() == "A", "Back after Forward was not reversible");
            controller.register_view(editor_view("B", "Reopened B"));
            check(!controller.navigate_editor(1) && editors.active() == "B",
                "a new visit after Back did not discard the old forward trail");
            check(controller.move_editor("B", 1, true) && controller.navigate_editor(-1) && editors.active() == "A" &&
                controller.navigate_editor(1) && editors.active() == "B" && editors.focused() == 1,
                "a moved editor's history entry resolved to the old group");
            check(controller.close_editor("A") && !controller.navigate_editor(-1) && editors.active() == "B",
                "a closed and reopened ID inherited a stale visit");
        }},
        {"implicit_opens_respect_locks_but_explicit_opens_do_not", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& editors = controller.editors();
            controller.register_view(editor_view("A", "A"));
            check(controller.set_editor_locked(0, true), "could not lock the first group");
            controller.register_view(editor_view("B", "B"));
            check(editors.location("B") == 1 && editors.group(0).selected == "A" && editors.locked(0),
                "an implicit open replaced the locked editor when no group was unlocked");
            check(controller.focus_editor_group(0), "could not explicitly focus a locked group");
            controller.register_view(editor_view("C", "C"));
            check(editors.location("C") == 1 && editors.grid().leaf_count() == 2 && editors.active() == "C",
                "an implicit open did not reuse the unlocked split");
            auto hidden = editor_view("D", "D");
            hidden.open_by_default = false;
            controller.register_view(std::move(hidden));
            check(controller.focus_editor_group(0) && controller.open_editor("D") && editors.location("D") == 0 &&
                editors.locked(0) && editors.active() == "D", "an explicit open did not target the locked group");
            check(controller.close_editor("A") && controller.close_editor("D") && !editors.locked(0) &&
                controller.split_editor("C", SplitDirection::Left) && !editors.locked(editors.focused()),
                "a reused group slot inherited the collapsed group's lock");
        }},
        {"directional_focus_stops_at_the_first_shared_edge", [] {
            Grid grid("left");
            check(grid.split("left", SplitDirection::Right, "near") &&
                grid.split("near", SplitDirection::Right, "far", .9f) &&
                grid.split("near", SplitDirection::Down, "below"), "asymmetric grid setup failed");
            check(grid.neighbor("left", SplitDirection::Right, {0, 0, 480, 1600}, 1) == "near",
                "directional focus jumped over an adjacent split to a more centered distant group");
        }},
        {"maximization_is_a_projection_of_the_resized_grid", [] {
            EditorGroups<std::string> editors;
            editors.open("A");
            editors.open("B");
            editors.open("C");
            check(editors.split_with_tab("B", 0, SplitDirection::Right) &&
                editors.split_with_tab("C", 1, SplitDirection::Down), "nested split setup failed");
            constexpr Rect bounds{13, 25, 960, 620};
            std::vector<SashDescriptor> sashes;
            editors.layout_groups(bounds, 1, &sashes);
            check(sashes.size() == 2 && editors.resize_sash(sashes.front().id, 85, bounds, 1),
                "could not resize the nested split");
            const auto before = editors.grid();
            const auto sash = sashes.front().id;
            check(editors.set_locked(2, true) && editors.set_maximized(true), "could not maximize a locked group");
            const auto visible = editors.layout_groups(bounds, 1, &sashes);
            check(visible.size() == 1 && visible.front().first == 2 && visible.front().second.width == bounds.width &&
                visible.front().second.height == bounds.height && sashes.empty() && !editors.reset_sash(sash),
                "maximized layout exposed another group or a live sash");
            check(editors.focus_direction(SplitDirection::Up, bounds, 1) && editors.active() == "B" &&
                editors.layout_groups(bounds, 1).front().first == 1 && editors.locked(2),
                "directional focus did not reach the hidden neighbor while maximized");
            check(!editors.focus_direction(SplitDirection::Right, bounds, 1) && editors.active() == "B",
                "directional focus moved past the outer edge");
            check(editors.set_maximized(false) && editors.grid().serialize() == before.serialize() && editors.locked(2),
                "restore changed split proportions or locks");
            editors.reset_sizes();
            const auto equal = editors.layout_groups(bounds, 1);
            check(std::abs(equal[0].second.width - equal[1].second.width) < 1 &&
                std::abs(equal[1].second.height - equal[2].second.height) < 1 &&
                editors.restore_sizes(before) && editors.grid().serialize() == before.serialize(),
                "size reset or restoration did not reach all nested branches");
            check(editors.close("C") && !editors.restore_sizes(before) && editors.grid().leaf_count() == 2,
                "size restoration recreated a closed group");
        }},
        {"detaching_preserves_tab_identity_and_split_placement", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& editors = controller.editors();
            int closed = 0;
            auto view = editor_view("A", "A");
            view.on_close = [&] { ++closed; };
            controller.register_view(std::move(view));
            controller.register_view(editor_view("B", "B"));
            controller.register_view(editor_view("C", "C"));
            check(controller.pin_editor("A", true) && controller.pin_editor("B", true) &&
                controller.detach_editor("A") && !controller.open_editor("A") && controller.editor_detached("A") &&
                controller.dock_editor("A") && editors.group(0).tabs == std::vector<std::string>{"A", "B", "C"} &&
                editors.pinned("A") && controller.pending_focus() == "A" && !closed,
                "a detached pinned editor was duplicated, closed, or returned to the wrong slot");
            check(controller.split_editor("A", SplitDirection::Down) && controller.set_editor_locked(1, true),
                "detached group setup failed");
            const auto before = editors.grid().serialize();
            check(controller.detach_editor("A") && editors.grid().leaf_count() == 1 &&
                controller.dock_editor("A") && editors.grid().serialize() == before && editors.focused() == 1 &&
                editors.locked(1) && editors.active() == "A" && !closed,
                "docking a sole editor failed to recover its split or invoked its close hook");
            check(controller.detach_editor("A") && controller.unregister_view("A") &&
                !controller.editor_detached("A") && !controller.dock_editor("A") && !closed,
                "a detached editor survived unregistration");
        }},
        {"explicit_placement_preserves_a_resized_group_and_its_live_tabs", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& groups = controller.editors();
            auto first = editor_view("A", "Canvas");
            first.fixed_container = true;
            controller.register_view(std::move(first));
            controller.register_view(editor_view("B", "Notes"));
            auto detail = editor_view("C", "Detail");
            detail.open_by_default = false;
            int closes = 0;
            detail.on_close = [&] { ++closes; };
            controller.register_view(std::move(detail));
            check(!controller.open_editor_beside("A", "A", SplitDirection::Right) &&
                !controller.open_editor_beside("B", "C", SplitDirection::Right) &&
                !controller.open_editor_beside("missing", "A", SplitDirection::Right) &&
                groups.active() == "B" && groups.grid().leaf_count() == 1, "an invalid placement changed the workspace");
            check(controller.open_editor_beside("C", "A", SplitDirection::Right) &&
                groups.group(0).selected == "A" && groups.active() == "C" && controller.pending_focus() == "C" &&
                controller.pin_editor("C", true) && controller.set_editor_dirty("C", true) &&
                controller.set_editor_locked(1, true), "a new split failed to reveal both requested editors");
            controller.register_view(editor_view("D", "Log"));
            check(controller.move_editor("D", 1, true) && groups.location("D") == 1, "could not add a background tab");
            Grid resized = groups.grid();
            constexpr Rect area{0, 0, 900, 600};
            check(resized.resize_sash("editor-grid:0", 100, area, 1) && controller.restore_editor_sizes(resized) &&
                controller.set_editor_maximized(true) && controller.open_editor_beside("C", "A", SplitDirection::Right) &&
                !groups.maximized() && groups.grid().serialize() == resized.serialize() && groups.active() == "C" &&
                groups.group(0).selected == "A", "repeating an explicit split replaced a tab or reset its sash");
            check(controller.open_editor_beside("C", "A", SplitDirection::Down) &&
                groups.neighbor_group(SplitDirection::Up, area, 1) == 0 && groups.grid().leaf_count() == 2 &&
                groups.group(1).tabs == std::vector<std::string>{"C", "D"} && groups.locked(1) &&
                groups.dirty("C") && groups.pinned("C") && !closes && !controller.can_reopen_closed_editor(),
                "rotating a group lost the original tabs, lock or live state");
            check(controller.open_editor_beside("C", "A", SplitDirection::Right) &&
                groups.grid().serialize() == resized.serialize() && controller.close_editor("C") &&
                closes == 1 && controller.pending_focus() == "D", "rotation lost the sash or close lost keyboard focus");
            check(controller.move_editor("D", -1, true) && controller.open_editor_beside("D", "A", SplitDirection::Down) &&
                groups.group(0).selected == "A" && groups.active() == "D" && groups.grid().leaf_count() == 2,
                "splitting a shared stack showed an unrelated neighbor instead of the anchor");
        }},
        {"context_keys_follow_the_open_groups_unless_the_host_draws_its_own", [] {
            Fixture f;
            auto& controller = f.views;
            const auto reports = [&](double groups, bool document) {
                controller.sync_context_keys();
                return f.keys.get(ctx_editor_group_count) == ContextValue{groups} &&
                    f.keys.truthy(ctx_multiple_editor_groups) == (groups > 1) &&
                    f.keys.truthy(ctx_editor_has_document) == document;
            };
            check(reports(1, false), "an empty workspace reported an editor");
            for (const auto* id : {"A", "B"}) controller.register_view(editor_view(id, id));
            check(reports(1, true), "two tabs in one group were reported as a split");
            check(controller.open_editor_beside("B", "A", SplitDirection::Right) && reports(2, true),
                "a split did not reach the context keys");
            check(controller.close_editor("B") && reports(1, true), "a closed split stayed in the context keys");
            controller.sync_context_keys(nullptr, {}, 3, false);
            check(reports(3, false), "the host's own editor groups were replaced");
        }},
        {"docking_does_not_replace_a_recycled_group_or_reopen_an_empty_split", [] {
            Fixture f;
            auto& controller = f.views;
            const auto& groups = controller.editors();
            for (const auto* id : {"A", "B", "C"}) controller.register_view(editor_view(id, id));
            check(controller.split_editor("C", SplitDirection::Right) && controller.detach_editor("C") &&
                !controller.open_editor_beside("C", "A", SplitDirection::Down) &&
                controller.split_editor("B", SplitDirection::Down) && controller.dock_editor("C") &&
                groups.grid().leaf_count() == 3 && groups.group(1).selected == "B" && groups.active() == "C",
                "docking commandeered a split created while the tab was floating");
            check(controller.close_editor("B") && controller.detach_editor("C") && controller.close_editor("A") &&
                controller.dock_editor("C") && groups.grid().leaf_count() == 1 && groups.active() == "C",
                "docking into an empty workspace restored a blank group");
            check(controller.open_editor_beside("A", "C", SplitDirection::Right) && controller.close_editor("A") &&
                controller.unregister_view("C") && controller.reopen_closed_editor() && groups.active() == "A" &&
                groups.grid().leaf_count() == 1, "reopening a tab restored a blank split");
        }},
        {"edge_drop_of_a_whole_stack_keeps_its_lock_and_neighbor_sizes", [] {
            EditorGroups<std::string> groups;
            for (const auto* id : {"A", "B", "C"}) groups.open(id);
            constexpr Rect area{0, 0, 960, 600};
            check(groups.split_with_tab("B", 0, SplitDirection::Right) &&
                groups.split_with_tab("C", 1, SplitDirection::Right) && groups.focus(1) &&
                groups.open("D") && groups.set_locked(1, true) && groups.select_all(1),
                "three-column stack setup failed");
            const float width = groups.layout_groups(area, 1).back().second.width;
            check(groups.split_targets("D", 0, SplitDirection::Down) &&
                groups.group(1).tabs == std::vector<std::string>{"B", "D"} && groups.locked(1) &&
                groups.target_count("D") == 2 && groups.neighbor_group(SplitDirection::Up, area, 1) == 0 &&
                std::abs(groups.layout_groups(area, 1).back().second.width - width) < 6,
                "rotating a selected stack discarded its lock, selection or an unrelated column's share");
        }},
        {"constrained_sashes_retain_their_ratio_and_accept_consecutive_drags", [] {
            Grid grid("a");
            check(grid.split("a", SplitDirection::Right, "b", .3f), "sash setup failed");
            const auto saved = grid.serialize();
            check(grid.resize_sash("grid:0", 50, {0, 0, 80, 200}, 1) && grid.serialize() == saved,
                "dragging an immovable divider overwrote the ratio used in a larger window");
            SashController sashes;
            sashes.set_sashes("tabs", {{"grid:0", Orientation::Vertical, {10, 0, 6, 100}, {13, 0, 1, 100}, true}});
            for (int i = 0; i < 2; ++i) {
                check(sashes.handle_pointer(12, 10, true, false, false, false) &&
                    sashes.handle_pointer(14, 10, false, true, false, false), "the second drag became a reset");
                const auto events = sashes.take_deltas();
                check(events.size() == 1 && !events.front().reset && events.front().delta == 2,
                    "a consecutive drag did not adjust the existing split");
            }
        }},
        {"a_single_tab_splits_through_its_duplicate", [] {
            Fixture f;
            int closed = 0;
            auto view = editor_view("viewport", "Viewport");
            view.duplicate = [&f, &closed]() -> std::optional<std::string> {
                auto copy = editor_view("viewport.2", "Viewport");
                copy.on_close = [&f, &closed] {
                    ++closed;
                    f.views.unregister_view("viewport.2");
                };
                f.views.register_view(std::move(copy));
                return std::string("viewport.2");
            };
            f.views.register_view(std::move(view));
            check(f.views.split_editor("viewport", SplitDirection::Right), "the split failed");
            const auto& editors = f.views.editors();
            const auto groups = editors.active_groups();
            check(groups.size() == 2, "the split did not give two groups");
            const auto original = editors.location("viewport"), copy = editors.location("viewport.2");
            check(original && copy && *original != *copy, "the original and its copy share a group");
            check(editors.group(*original).tabs.size() == 1 && editors.group(*copy).tabs.size() == 1,
                "a group holds more than its view");
            check(editors.focused() == *copy && editors.group(*copy).selected == "viewport.2",
                "the copy is not focused");
            check(f.views.close_editor("viewport.2") && closed == 1, "on_close did not run once");
            check(!editors.location("viewport.2") && editors.active_groups().size() == 1 &&
                holds(editors, *editors.location("viewport"), "viewport"), "closing the copy left its group");
            check(!f.views.close_editor("viewport.2") && closed == 1, "closing a closed view ran on_close");
        }},
        {"split_without_duplicate_fails", [] {
            Fixture f;
            f.views.register_view(editor_view("viewport", "Viewport"));
            check(!f.views.split_editor("viewport", SplitDirection::Down), "a lone tab split without a duplicate");
            check(f.views.editors().active_groups().size() == 1 && f.views.editors().group(0).tabs.size() == 1,
                "the failed split changed the groups");
            f.views.register_view(editor_view("notes", "Notes"));
            check(f.views.split_editor("viewport", SplitDirection::Down) &&
                f.views.editors().active_groups().size() == 2, "a group of two tabs did not split");
            check(!f.views.split_editor("missing", SplitDirection::Right), "an unknown view split");
        }},
        {"unregister_closes_the_tab", [] {
            Fixture f;
            int closed = 0;
            auto view = editor_view("viewport", "Viewport");
            view.on_close = [&closed] { ++closed; };
            f.views.register_view(std::move(view));
            f.views.register_view(editor_view("notes", "Notes"));
            check(f.views.unregister_view("viewport"), "unregister_view failed");
            check(!f.views.editors().location("viewport") && f.views.editors().group(0).tabs.size() == 1,
                "unregister_view left the tab open");
            check(closed == 0, "unregister_view ran on_close");
            check(!f.views.open_editor("viewport"), "an unregistered view opened");
        }},
    });
}
