#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>

#include "check.hpp"

#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

using namespace rmlui_visual;

namespace {

Transform moved(double x) {
    Transform transform;
    transform.translation.x = x;
    return transform;
}

const Transform* transform_of(const Document& document) {
    const auto* value = document.get("cube", "transform");
    return value ? std::get_if<Transform>(value) : nullptr;
}

Change add_change() {
    Change change;
    change.create("cube", "mesh", {{"name", std::string("Cube")}, {"transform", moved(1)}});
    return change;
}

void add_cube(Document& document) { document.apply(add_change()); }

Change move_to(double x) {
    Change change;
    change.set("cube", "transform", moved(x));
    return change;
}

Change move_to_new_cube(double x) {
    Change change;
    change.create("cube", "mesh", {{"name", std::string("Cube")}, {"transform", moved(x)}});
    return change;
}

void apply_returns_inverse() {
    Document document;
    Change create;
    create.create("cube", "mesh", {{"name", std::string("Cube")}});
    document.apply(create);
    check(document.contains("cube") && document.type("cube") == "mesh", "created");
    check(document.get("cube", "transform") == nullptr, "absent property is null");
    const auto inverse = document.apply(move_to(5));
    check(*transform_of(document) == moved(5), "set");
    document.apply(inverse);
    check(document.get("cube", "transform") == nullptr, "inverse removes the new property");
    const auto inverse2 = document.apply(move_to(2));
    document.apply(move_to(3));
    document.apply(inverse2);
    check(document.get("cube", "transform") == nullptr, "inverse of the first set");
    bool threw = false;
    try { document.type("missing"); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "type of an unknown id throws");
}

void apply_is_all_or_none() {
    Document document;
    add_cube(document);
    Change change;
    change.set("cube", "transform", moved(9)).set("missing", "transform", moved(9));
    bool threw = false;
    try { document.apply(change); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "invalid edit throws");
    check(*transform_of(document) == moved(1), "cube unchanged");
    Change duplicate;
    duplicate.create("other", "mesh").create("cube", "mesh");
    threw = false;
    try { document.apply(duplicate); } catch (const std::invalid_argument&) { threw = true; }
    check(threw && !document.contains("other"), "failed create leaves nothing behind");
}

void listeners_get_ids_and_properties() {
    Document document;
    add_cube(document);
    int calls = 0;
    DocumentChange seen;
    const auto token = document.subscribe([&](const DocumentChange& change) {
        ++calls;
        seen = change;
    });
    document.apply(move_to(4));
    check(calls == 1, "notified once");
    check(seen.objects == std::vector<std::string>{"cube"}, "object ids");
    check(seen.properties == std::vector<std::string>{"transform"}, "property names");
    document.unsubscribe(token);
    document.apply(move_to(5));
    check(calls == 1, "unsubscribed");
}

void undo_restores_removed_object() {
    Document document;
    UndoStack undo(document);
    Change create;
    create.create("cube", "mesh", {{"name", std::string("Cube")}, {"transform", moved(3)}, {"visible", true}});
    undo.commit("Create", create);
    Change remove;
    remove.remove("cube");
    undo.commit("Delete", remove);
    check(!document.contains("cube"), "removed");
    check(undo.undo(), "undo");
    check(document.contains("cube") && document.type("cube") == "mesh", "object back");
    check(std::get<std::string>(*document.get("cube", "name")) == "Cube", "name back");
    check(*transform_of(document) == moved(3), "transform back");
    check(std::get<bool>(*document.get("cube", "visible")), "visible back");
    check(undo.redo(), "redo");
    check(!document.contains("cube"), "removed again");
}

void undo_restores_creation_order() {
    Document document;
    UndoStack undo(document);
    Change create;
    create.create("a", "mesh").create("b", "mesh").create("c", "mesh");
    undo.commit("Create", create);
    const std::vector<std::string> original{"a", "b", "c"};
    check(document.objects() == original, "created in order");
    Change remove;
    remove.remove("a").remove("c");
    undo.commit("Delete", remove);
    check(document.objects() == std::vector<std::string>{"b"}, "removed");
    for (int cycle = 0; cycle < 2; ++cycle) {
        check(undo.undo() && document.objects() == original, "order restored by undo");
        check(undo.redo() && document.objects() == std::vector<std::string>{"b"}, "redo removes again");
    }
    check(undo.undo() && document.objects() == original, "order restored after cycles");
}

void drag_merges_into_one_step() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Move", move_to(2), "drag:cube");
    undo.commit("Move", move_to(3), "drag:cube");
    undo.commit("Move", move_to(4), "drag:cube");
    check(*transform_of(document) == moved(4), "applied");
    check(undo.undo(), "undo");
    check(*transform_of(document) == moved(1), "back to the value before the first commit");
    check(!undo.can_undo(), "one step");
    check(undo.redo(), "redo");
    check(*transform_of(document) == moved(4), "redo applies every merged change");
}

void merge_undoes_later_properties() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Edit", move_to(2), "drag:cube");
    Change color;
    color.set("cube", "color", std::string("red")).create("extra", "mesh");
    undo.commit("Edit", color, "drag:cube");
    check(undo.undo(), "undo");
    check(*transform_of(document) == moved(1), "transform reverted");
    check(document.get("cube", "color") == nullptr, "later property reverted");
    check(!document.contains("extra"), "later object reverted");
    check(!undo.can_undo(), "one step");
    check(undo.redo() && document.contains("extra") && document.get("cube", "color"), "redo applies both");
}

void group_is_one_step() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.begin_group("Nudge");
    undo.begin_group("Inner");
    undo.commit("A", move_to(2));
    undo.end_group();
    undo.commit("B", move_to(3));
    undo.end_group();
    check(undo.undo_label() == "Nudge", "outermost label");
    check(undo.undo(), "undo");
    check(*transform_of(document) == moved(1), "both reverted");
    check(!undo.can_undo(), "one step");
    bool threw = false;
    try { undo.end_group(); } catch (const std::logic_error&) { threw = true; }
    check(threw, "end_group without begin throws");
}

void empty_group_adds_nothing() {
    Document document;
    UndoStack undo(document);
    undo.begin_group("Nothing");
    undo.end_group();
    check(!undo.can_undo(), "no step");
}

void undo_inside_open_group_throws() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Move", move_to(2));
    undo.begin_group("Open");
    bool threw = false;
    try { undo.undo(); } catch (const std::logic_error&) { threw = true; }
    check(threw, "undo throws");
    threw = false;
    try { undo.redo(); } catch (const std::logic_error&) { threw = true; }
    check(threw, "redo throws");
}

void limit_drops_oldest() {
    Document document;
    add_cube(document);
    UndoStack undo(document, 2);
    undo.commit("A", move_to(2));
    undo.commit("B", move_to(3));
    undo.commit("C", move_to(4));
    check(undo.undo() && undo.undo(), "two steps");
    check(!undo.can_undo(), "oldest dropped");
    check(*transform_of(document) == moved(2), "state after the dropped step");
}

void operator_registers_action() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    add_cube(document);
    operators.add({"scene.rename", "Rename", "Scene"}, [](const Document&, const OperatorParams&, const ActionContext&) {
        Change change;
        change.set("cube", "name", std::string("Renamed"));
        return change;
    });
    check(actions.invoke("scene.rename"), "invoked");
    check(std::get<std::string>(*document.get("cube", "name")) == "Renamed", "executed");
    check(undo.undo_label() == "Rename", "label is the title");
    check(!operators.run("scene.unknown"), "unknown operator");
    bool threw = false;
    try { operators.add({"scene.rename", "Again", "Scene"}, {}); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "operator needs an execute function");
}

void poll_disables_run_and_action() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    add_cube(document);
    int executed = 0;
    operators.add({"scene.move", "Move", "Scene"}, [&](const Document&, const OperatorParams&, const ActionContext&) {
        ++executed;
        return move_to(7);
    }, [](const Document&, const OperatorParams&, const ActionContext&) {
        ActionStatus status;
        status.enabled = false;
        status.disabled_reason = "Nothing selected.";
        return status;
    });
    check(!operators.run("scene.move"), "run refused");
    check(executed == 0 && !undo.can_undo(), "nothing executed");
    check(!actions.status("scene.move").enabled, "action disabled");
}

void throwing_operator_changes_nothing() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    add_cube(document);
    operators.add({"scene.fail", "Fail", "Scene"}, [](const Document&, const OperatorParams&, const ActionContext&) -> Change {
        throw std::runtime_error("boom");
    });
    bool threw = false;
    try { operators.run("scene.fail"); } catch (const std::runtime_error&) { threw = true; }
    check(threw, "exception reaches the caller");
    check(*transform_of(document) == moved(1), "document unchanged");
    check(!undo.can_undo(), "no undo step");
}

void undo_redo_actions() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    add_cube(document);
    check(actions.status("edit.undo").disabled_reason == "Nothing to undo.", "undo reason");
    check(actions.status("edit.redo").disabled_reason == "Nothing to redo.", "redo reason");
    const auto described = actions.describe("edit.undo");
    check(described && described->definition.title == "Undo" && described->definition.category == "Edit" &&
        described->definition.shortcut == "Ctrl+Z", "undo definition");
    check(actions.describe("edit.redo")->definition.shortcut == "Ctrl+Shift+Z", "redo shortcut");
    operators.add({"scene.move", "Move", "Scene"}, [](const Document&, const OperatorParams&, const ActionContext&) {
        return move_to(8);
    });
    check(operators.run("scene.move"), "run");
    check(*transform_of(document) == moved(8), "moved");
    check(actions.status("edit.undo").enabled, "undo enabled");
    check(actions.invoke("edit.undo"), "invoke undo");
    check(*transform_of(document) == moved(1), "reverted");
    check(actions.invoke("edit.redo"), "invoke redo");
    check(*transform_of(document) == moved(8), "redone");
}

void undo_and_redo_join_the_palette_and_edit_menu() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    operators.add({"scene.add", "Add", "Scene"}, [](const Document&, const OperatorParams&, const ActionContext&) {
        Change change;
        change.create("cube", "mesh", {});
        return change;
    });
    bool undo_listed = false, redo_listed = false;
    for (const auto& entry : actions.actions_at("palette")) {
        undo_listed = undo_listed || entry.definition.id == "edit.undo";
        redo_listed = redo_listed || entry.definition.id == "edit.redo";
    }
    check(undo_listed && redo_listed, "undo and redo are in the palette");
    const auto edit_menu = actions.actions_at("menubar.edit");
    check(edit_menu.size() == 2 && edit_menu[0].definition.id == "edit.undo" &&
        edit_menu[1].definition.id == "edit.redo", "undo and redo are not the Edit menu's first group");
    check(!actions.status("edit.undo").enabled, "undo enabled before any commit");
    check(operators.run("scene.add"), "operator ran");
    check(actions.status("edit.undo").enabled, "undo disabled after a commit");
}

void save_then_edit_stays_modified() {
    Document document;
    UndoStack undo(document);
    undo.commit("Add", add_change());
    const auto saved = undo.state();
    undo.commit("Move", move_to(2));          // an edit while the save job runs
    undo.mark_saved(saved);
    check(undo.modified(), "a later edit was marked saved");
    undo.undo();
    check(!undo.modified(), "undo back to the saved state still modified");
}

void merge_into_saved_step_is_modified() {
    Document document;
    UndoStack undo(document);
    undo.commit("Move", move_to_new_cube(1), "drag:1");
    undo.mark_saved(undo.state());
    undo.commit("Move", move_to(2), "drag:1");
    check(undo.modified(), "a merge into the saved step looked saved");
}

void saved_marker_follows_the_cursor() {
    Document document;
    UndoStack undo(document);
    check(!undo.modified(), "a fresh stack is modified");
    const auto fresh = undo.state();
    undo.commit("Add", add_change());
    check(undo.modified() && undo.state() != fresh, "a commit kept the state");
    check(undo.undo() && !undo.modified() && undo.state() == fresh, "undo to the base");
    check(undo.redo() && undo.modified(), "redo");
    undo.clear();
    check(!undo.modified() && undo.state() != fresh, "clear starts a new saved base");
}

void open_group_has_its_own_state() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    const auto before = undo.state();
    undo.begin_group("Nudge");
    check(undo.state() != before, "an open group kept the state before it");
    undo.commit("A", move_to(2));
    undo.mark_saved(undo.state());
    undo.commit("B", move_to(3));
    undo.end_group();
    check(undo.modified(), "a commit after the save inside the group looked saved");
    undo.begin_group("Empty");
    undo.end_group();
    undo.mark_saved(undo.state());
    check(!undo.modified(), "an empty group changed the state");
}

void clear_discards_an_open_group() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.begin_group("Nudge");
    undo.commit("A", move_to(2));
    undo.clear();
    undo.end_group();
    check(!undo.can_undo() && !undo.modified(), "the discarded group became a step");
    check(!undo.undo() && *transform_of(document) == moved(2), "undo reverted the cleared state");
    bool threw = false;
    try { undo.end_group(); } catch (const std::logic_error&) { threw = true; }
    check(threw, "an unmatched end_group after the discarded one was accepted");
    undo.begin_group("Outer");
    undo.clear();
    undo.begin_group("Inner");
    undo.commit("B", move_to(3));
    undo.end_group();
    undo.end_group();
    check(undo.undo_label() == "Inner" && undo.undo() && !undo.can_undo(), "the group after clear");
}

void noop_commits_record_nothing() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    const auto fresh = undo.state();
    undo.commit("Same", move_to(1));
    Change absent;
    absent.unset("cube", "color");
    undo.commit("Absent", absent);
    check(!undo.can_undo() && undo.state() == fresh, "a no-op commit recorded a step");
    undo.begin_group("Nothing");
    undo.commit("Same", move_to(1));
    undo.end_group();
    check(!undo.can_undo() && !undo.modified(), "a group of no-ops recorded a step");
    undo.commit("Move", move_to(2), "drag:cube");
    undo.mark_saved(undo.state());
    undo.commit("Move", move_to(2), "drag:cube");
    check(!undo.modified(), "a no-op merge renewed the saved step");
    operators.add({"scene.same", "Same", "Scene"}, [](const Document&, const OperatorParams&, const ActionContext&) {
        return move_to(2);
    });
    check(operators.run("scene.same") && undo.undo_label() == "Move" && !undo.modified(), "a no-op operator");
    check(undo.undo() && !undo.can_undo(), "one step");
}

void trimmed_base_keeps_the_saved_state() {
    Document document;
    add_cube(document);
    UndoStack undo(document, 2);
    undo.commit("A", move_to(2));
    undo.mark_saved(undo.state());
    undo.commit("B", move_to(3));
    undo.commit("C", move_to(4));
    check(undo.undo() && undo.undo() && !undo.can_undo(), "two steps");
    check(!undo.modified(), "the base after trimming is not the trimmed step's state");
}

void replace_clears_undo_and_marks_saved() {
    Document document;
    UndoStack undo(document);
    undo.commit("Add", add_change());
    document.replace(Document());
    check(!undo.can_undo() && !undo.modified(), "undo survived a replace");
    undo.commit("Add", add_change());
    document.replace(std::move(document));
    check(!undo.can_undo() && !undo.modified() && document.contains("cube"), "replacing with itself");
}

void replace_discards_an_open_group() {
    Document document;
    UndoStack undo(document);
    undo.begin_group("Turn");
    undo.commit("Add", add_change());
    document.replace(Document());
    undo.commit("Add", add_change());
    bool threw = false;
    try { undo.end_group(); } catch (const std::logic_error&) { threw = true; }
    check(!threw && undo.undo_label() == "Add", "the pending end_group threw or recorded a step");
    check(undo.can_undo() && undo.undo() && !undo.can_undo(), "the group stayed open after replace");
}

void destroyed_stack_has_unsubscribed() {
    Document document;
    {
        UndoStack undo(document);
        check(document.listener_count() == 1, "the stack did not subscribe");
        undo.commit("Add", add_change());
    }
    check(document.listener_count() == 0, "the destroyed stack is still subscribed");
    int calls = 0;
    document.subscribe([&](const DocumentChange& change) { calls += change.replaced; });
    document.replace(Document());
    check(calls == 1 && document.listener_count() == 1 && document.size() == 0, "replace after the stack");
}

void throwing_listener_does_not_skip_the_replace() {
    Document document;
    bool fail = false;
    int later = 0;
    document.subscribe([&](const DocumentChange&) {
        if (fail) throw std::runtime_error("first");
    });
    UndoStack undo(document);
    document.subscribe([&](const DocumentChange&) { ++later; });
    document.subscribe([&](const DocumentChange&) {
        if (fail) throw std::logic_error("second");
    });
    undo.commit("Add", add_change());
    fail = true;
    std::string message;
    try { document.replace(Document()); } catch (const std::runtime_error& error) { message = error.what(); }
    check(message == "first", "the first listener's exception did not reach the caller");
    check(later == 2 && !undo.can_undo() && document.size() == 0, "a throwing listener skipped the later ones");
}

void throwing_listener_leaves_the_edit_modified() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Move", move_to(2));
    undo.mark_saved(undo.state());
    bool fail = true;
    document.subscribe([&](const DocumentChange&) {
        if (fail) throw std::runtime_error("listener");
    });
    const auto throws = [](const std::function<void()>& run) {
        try { run(); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    check(throws([&] { undo.commit("Move", move_to(3)); }) && *transform_of(document) == moved(3), "commit");
    check(undo.modified() && !undo.can_undo() && !undo.can_redo(), "a commit whose listener threw looked saved");
    undo.begin_group("Nudge");
    check(throws([&] { undo.commit("Move", move_to(4)); }), "commit in a group");
    undo.end_group();
    check(undo.modified() && !undo.can_undo(), "a group whose listener threw looked saved or recorded a step");
    fail = false;
    undo.commit("Move", move_to(5));
    undo.mark_saved(undo.state());
    fail = true;
    check(throws([&] { undo.undo(); }) && *transform_of(document) == moved(4), "undo");
    check(undo.modified() && !undo.can_undo() && !undo.can_redo(), "an undo whose listener threw looked saved");
    fail = false;
    undo.commit("Move", move_to(6));
    undo.undo();
    undo.mark_saved(undo.state());
    fail = true;
    check(throws([&] { undo.redo(); }) && *transform_of(document) == moved(6), "redo");
    check(undo.modified() && !undo.can_undo() && !undo.can_redo(), "a redo whose listener threw looked saved");
}

void clear_during_apply_records_nothing() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    bool clear = true;
    const auto token = document.subscribe([&](const DocumentChange&) {
        if (clear) undo.clear();
    });
    undo.commit("Move", move_to(2));
    check(!undo.can_undo() && !undo.modified(), "a commit recorded its step on the stack cleared during it");
    undo.begin_group("Nudge");
    undo.commit("Move", move_to(3));
    undo.end_group();
    check(!undo.can_undo() && !undo.modified(), "a group recorded a step on the stack cleared during it");
    clear = false;
    undo.commit("Move", move_to(4));
    undo.commit("Move", move_to(5));
    check(undo.undo(), "undo");
    clear = true;
    check(undo.redo() && !undo.can_undo() && !undo.can_redo() && !undo.modified(), "redo kept the cleared steps");
    clear = false;
    undo.commit("Move", move_to(6));
    clear = true;
    check(undo.undo() && !undo.can_undo() && !undo.can_redo() && !undo.modified(), "undo kept the cleared steps");
    document.unsubscribe(token);
    check(*transform_of(document) == moved(5), "the cleared undo did not apply");
}

void destructor_removes_actions() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    {
        OperatorRegistry operators(document, undo, actions);
        operators.add({"scene.noop", "Noop", "Scene"}, [](const Document&, const OperatorParams&, const ActionContext&) {
            return Change();
        });
        check(actions.describe("edit.undo").has_value(), "registered");
        check(operators.run("scene.noop") && !undo.can_undo(), "empty change records no step");
    }
    check(!actions.describe("edit.undo").has_value(), "edit.undo removed");
    check(!actions.describe("edit.redo").has_value(), "edit.redo removed");
    check(!actions.describe("scene.noop").has_value(), "operator action removed");
}

}

int main() {
    return run_cases("operators_test.cpp", {
        {"apply_returns_inverse", apply_returns_inverse},
        {"apply_is_all_or_none", apply_is_all_or_none},
        {"listeners_get_ids_and_properties", listeners_get_ids_and_properties},
        {"undo_restores_removed_object", undo_restores_removed_object},
        {"drag_merges_into_one_step", drag_merges_into_one_step},
        {"merge_undoes_later_properties", merge_undoes_later_properties},
        {"undo_restores_creation_order", undo_restores_creation_order},
        {"group_is_one_step", group_is_one_step},
        {"empty_group_adds_nothing", empty_group_adds_nothing},
        {"undo_inside_open_group_throws", undo_inside_open_group_throws},
        {"limit_drops_oldest", limit_drops_oldest},
        {"operator_registers_action", operator_registers_action},
        {"poll_disables_run_and_action", poll_disables_run_and_action},
        {"throwing_operator_changes_nothing", throwing_operator_changes_nothing},
        {"undo_redo_actions", undo_redo_actions},
        {"undo_and_redo_join_the_palette_and_edit_menu", undo_and_redo_join_the_palette_and_edit_menu},
        {"destructor_removes_actions", destructor_removes_actions},
        {"save_then_edit_stays_modified", save_then_edit_stays_modified},
        {"merge_into_saved_step_is_modified", merge_into_saved_step_is_modified},
        {"saved_marker_follows_the_cursor", saved_marker_follows_the_cursor},
        {"open_group_has_its_own_state", open_group_has_its_own_state},
        {"trimmed_base_keeps_the_saved_state", trimmed_base_keeps_the_saved_state},
        {"clear_discards_an_open_group", clear_discards_an_open_group},
        {"noop_commits_record_nothing", noop_commits_record_nothing},
        {"replace_clears_undo_and_marks_saved", replace_clears_undo_and_marks_saved},
        {"replace_discards_an_open_group", replace_discards_an_open_group},
        {"clear_during_apply_records_nothing", clear_during_apply_records_nothing},
        {"destroyed_stack_has_unsubscribed", destroyed_stack_has_unsubscribed},
        {"throwing_listener_does_not_skip_the_replace", throwing_listener_does_not_skip_the_replace},
        {"throwing_listener_leaves_the_edit_modified", throwing_listener_leaves_the_edit_modified},
    });
}
