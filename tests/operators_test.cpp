#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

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
    add_cube(document);
    UndoStack undo(document);
    undo.begin_group("Nothing");
    undo.end_group();
    check(!undo.can_undo(), "no step");

    undo.commit("Move", move_to(2), "drag:cube");
    undo.begin_group("Read summary");
    undo.end_group();
    undo.commit("Move", move_to(3), "drag:cube");
    check(undo.undo() && *transform_of(document) == moved(1) && !undo.can_undo(),
        "an empty group split the drag into two steps");
    check(undo.redo() && *transform_of(document) == moved(3), "redo restored only part of the drag");
}

// A gesture whose every move is a group with the gesture's key, and whose moves edit through different operators,
// stays one step. Another key, an undo between or a commit between starts a new one.
void groups_with_one_merge_key_are_one_step() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    const auto other = [&document] {
        const auto* value = document.get("cube", "other");
        return value ? std::get<double>(*value) : 0.0;
    };
    for (int i = 2; i <= 4; ++i) {
        undo.begin_group("Drag", "drag:1");
        undo.commit("Move", move_to(i), "move:1");
        undo.commit("Key", Change().set("cube", "other", double(i)));
        undo.end_group();
    }
    check(undo.undo_label() == "Drag" && *transform_of(document) == moved(4) && other() == 4, "the moves");
    const auto state = undo.state();
    undo.begin_group("Drag", "drag:1");
    undo.end_group();
    check(undo.state() == state, "an empty group with the key changed the state");
    check(undo.undo() && *transform_of(document) == moved(1) && other() == 0 && !undo.can_undo(),
        "the groups with one key were not one step");
    check(undo.redo() && *transform_of(document) == moved(4) && other() == 4, "redo");
    undo.begin_group("Drag", "drag:2");
    undo.commit("Move", move_to(5));
    undo.end_group();
    undo.begin_group("Drag", "drag:3");
    undo.commit("Move", move_to(6));
    undo.end_group();
    check(undo.undo() && *transform_of(document) == moved(5), "a group with another key merged");
    undo.begin_group("Drag", "drag:2");
    undo.commit("Move", move_to(7));
    undo.end_group();
    check(undo.undo() && *transform_of(document) == moved(5), "a group after an undo merged");
    undo.commit("Move", move_to(8));
    undo.begin_group("Drag", "drag:2");
    undo.commit("Move", move_to(9));
    undo.end_group();
    check(undo.undo() && *transform_of(document) == moved(8), "a group after a plain commit merged");
    check(undo.undo() && *transform_of(document) == moved(5), "the plain commit");
}

// discard() takes back a gesture's step and drops it, so redo cannot bring it back, but only the last step, made under
// that key, with nothing after it; the saved marker follows the state it returns to.
void discard_takes_back_a_gesture_without_a_trace() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Move", move_to(2));
    undo.mark_saved(undo.state());
    for (int i = 3; i <= 5; ++i) {
        undo.begin_group("Drag", "drag:1");
        undo.commit("Move", move_to(i), "move:1");
        undo.end_group();
    }
    check(undo.modified() && !undo.discard("drag:2") && !undo.discard("") && *transform_of(document) == moved(5),
        "another key or an empty one discarded the step");
    check(undo.discard("drag:1") && *transform_of(document) == moved(2) && undo.undo_label() == "Move" &&
        !undo.can_redo() && !undo.modified(), "the gesture's step was not taken back without a trace");
    check(!undo.discard("drag:1") && *transform_of(document) == moved(2), "a second discard changed something");
    // A step after the gesture's, or one undone, keeps it.
    undo.begin_group("Drag", "drag:3");
    undo.commit("Move", move_to(6));
    undo.end_group();
    undo.commit("Move", move_to(7));
    check(!undo.discard("drag:3") && *transform_of(document) == moved(7), "a step behind a later one was discarded");
    check(undo.undo() && !undo.discard("drag:3") && *transform_of(document) == moved(6),
        "a step with redo after it was discarded");
    undo.begin_group("Drag", "drag:4");
    bool threw = false;
    try {
        undo.discard("drag:4");
    } catch (const std::logic_error&) {
        threw = true;
    }
    undo.end_group();
    check(threw, "a discard inside an open group did not throw");
}

// Every object of a document with its type, parent and properties, in pre-order, to compare documents whole.
std::vector<std::tuple<std::string, std::string, std::string, Properties>> snapshot(const Document& document) {
    std::vector<std::tuple<std::string, std::string, std::string, Properties>> objects;
    for (const auto& id : document.objects())
        objects.emplace_back(id, std::string(document.type(id)), std::string(document.parent(id)),
            document.properties(id));
    return objects;
}

// A discarded gesture leaves the history as it was: the redo steps that its first commit dropped come back after the
// cursor, with their labels, states and saved marker, and only while the gesture's step is on top. Merges into that
// step keep them; any other commit, undo, redo or clear lets them go.
void discard_restores_the_redo_history() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Move", move_to(2));
    undo.commit("Add", Change().create("lid", "mesh", {{"name", std::string("Lid")}}));
    undo.commit("Rename", Change().set("lid", "name", std::string("Top")));
    const auto renamed = snapshot(document);
    const auto renamed_state = undo.state();
    check(undo.undo() && undo.undo() && undo.can_redo() && undo.redo_label() == "Add", "two undos");
    const auto moved_state = undo.state();
    undo.mark_saved(moved_state);
    const auto at_move = snapshot(document);
    // A gesture of several merged commits and groups, discarded: the two redo steps come back.
    undo.commit("Move", move_to(3), "drag:1");
    undo.commit("Move", move_to(4), "drag:1");
    undo.begin_group("Drag", "drag:1");
    undo.commit("Move", move_to(5));
    undo.end_group();
    check(!undo.can_redo() && undo.modified(), "the gesture kept the redo steps in reach");
    check(undo.discard("drag:1") && snapshot(document) == at_move && undo.state() == moved_state &&
        !undo.modified() && undo.can_redo() && undo.redo_label() == "Add",
        "the discard did not put the redo steps back with the saved state");
    check(undo.redo() && undo.redo() && snapshot(document) == renamed && undo.state() == renamed_state &&
        undo.modified() && !undo.can_redo(), "redo after the discard did not give the renamed document");
    check(undo.undo() && undo.undo(), "two undos again");
    // A gesture in groups alone keeps them too.
    undo.begin_group("Drag", "drag:2");
    undo.commit("Move", move_to(6));
    undo.end_group();
    undo.begin_group("Drag", "drag:2");
    undo.commit("Move", move_to(7));
    undo.end_group();
    check(undo.discard("drag:2") && snapshot(document) == at_move && undo.redo_label() == "Add",
        "a discarded group gesture did not put the redo steps back");
    // A gesture that is kept and followed by any commit frees them: a later discard brings nothing back.
    undo.commit("Move", move_to(8), "drag:3");
    undo.commit("Move", move_to(9));
    undo.commit("Move", move_to(10), "drag:4");
    check(undo.discard("drag:4") && *transform_of(document) == moved(9) && !undo.can_redo(),
        "a later gesture resurrected a tail that an earlier gesture dropped");
    // A plain commit after the gesture, then an undo of it, leaves nothing to restore either.
    check(undo.undo() && undo.can_redo(), "undo of the plain move");
    undo.commit("Move", move_to(11), "drag:5");
    undo.commit("Move", move_to(12));
    check(undo.undo() && !undo.discard("drag:5") && *transform_of(document) == moved(11),
        "a gesture with a step after it was discarded");
    // Undo, redo and clear free the kept steps.
    check(undo.undo() && *transform_of(document) == moved(8) && undo.can_redo(), "undo of the gesture");
    undo.commit("Move", move_to(13), "drag:6");
    check(undo.undo() && undo.redo() && undo.discard("drag:6") && *transform_of(document) == moved(8) &&
        !undo.can_redo(), "a discard after an undo and a redo of the gesture brought redo steps back");
    check(undo.undo() && *transform_of(document) == moved(2) && undo.can_redo(), "undo before the cleared gesture");
    undo.commit("Move", move_to(14), "drag:7");
    undo.clear();
    check(!undo.discard("drag:7") && !undo.can_redo() && *transform_of(document) == moved(14),
        "clear kept the gesture or its redo steps");
}

// A keyed group that continues the saved step changes the saved state only when it commits.
void a_keyed_group_continuing_a_saved_step_keeps_the_saved_marker() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.begin_group("Drag", "drag:1");
    undo.commit("Move", move_to(2));
    undo.end_group();
    undo.mark_saved(undo.state());
    undo.begin_group("Drag", "drag:1");
    undo.end_group();
    check(!undo.modified(), "an empty keyed group continuing the saved step left the document modified");
    undo.begin_group("Drag", "drag:1");
    undo.commit("Move", move_to(3));
    check(undo.modified(), "a commit in a keyed group continuing the saved step left the document saved");
    undo.end_group();
    check(undo.modified(), "the keyed group's end marked the document saved");
    check(undo.undo() && *transform_of(document) == moved(1) && !undo.can_undo(), "the moves were not one step");
}

// A plain commit with a keyed group's key merges into the group's step, as consecutive commits with one key do.
void a_commit_with_a_keyed_group_s_key_merges_into_it() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.begin_group("Drag", "drag:1");
    undo.commit("Move", move_to(2));
    undo.end_group();
    undo.commit("Move", move_to(3), "drag:1");
    check(undo.undo_label() == "Drag" && undo.undo() && *transform_of(document) == moved(1) && !undo.can_undo(),
        "the commit with the group's key did not merge into the group's step");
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
    check(bool(operators.run("scene.move")), "run");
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
    check(bool(operators.run("scene.add")), "operator ran");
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
    check(undo.modified() && !undo.can_redo() && undo.state() != fresh, "clear marked the unsaved change saved");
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
    check(!undo.can_undo() && undo.modified(), "the discarded group became a step or looked saved");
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
    // The listener clears the stack after the change was made, so no step holds the change, and the document reads
    // modified until the next save, as after a listener throws.
    undo.commit("Move", move_to(2));
    check(!undo.can_undo() && undo.modified(), "a commit recorded its step on the cleared stack or looked saved");
    undo.mark_saved(undo.state());
    undo.begin_group("Nudge");
    undo.commit("Move", move_to(3));
    undo.end_group();
    check(!undo.can_undo() && undo.modified(), "a group recorded a step on the stack cleared during it");
    clear = false;
    undo.commit("Move", move_to(4));
    undo.commit("Move", move_to(5));
    check(undo.undo(), "undo");
    clear = true;
    check(undo.redo() && !undo.can_undo() && !undo.can_redo() && undo.modified(), "redo kept the cleared steps");
    clear = false;
    undo.commit("Move", move_to(6));
    clear = true;
    check(undo.undo() && !undo.can_undo() && !undo.can_redo() && undo.modified(), "undo kept the cleared steps");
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

struct Fixture {
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
};

Change create_named(const OperatorParams& params) {
    Change change;
    change.create(std::get<std::string>(params.at("name")), "cube");
    return change;
}

void schema_validates_and_fills_initial_values() {
    Fixture f;   // Document, UndoStack, ActionRegistry, OperatorRegistry
    OperatorParameter size{"size", "The edge length.", ParameterType::Real, false, DocumentValue(1.0)};
    OperatorParameter name{"name", "The object name.", ParameterType::String, true};
    double seen = 0;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.", {size, name}},
        [&](const Document&, const OperatorParams& params, const ActionContext&) {
            seen = std::get<double>(params.at("size"));
            Change change;
            change.create(std::get<std::string>(params.at("name")), "cube");
            return change;
        });
    const auto made = f.operators.run("test.make", {{"name", std::string("m")}});
    check(made && seen == 1.0 && made.created == std::vector<std::string>{"m"}, "initial and created");
    check(f.operators.run("test.make").reason == "The parameter name is required.", "missing");
    check(f.operators.run("test.make", {{"name", 3.0}}).reason == "The parameter name has the wrong type.",
        "type");
    check(f.operators.run("test.make", {{"name", std::string("n")}, {"nme", true}}).reason ==
        "The operator has no parameter named nme.", "unknown");
    check(f.operators.run("test.nothing").reason == "There is no operator test.nothing.", "unknown op");

    OperatorParameter shape{"shape", "The shape.", ParameterType::String, false, DocumentValue(std::string("cube")),
        {"cube", "sphere"}};
    std::string reason;
    double polled = 0;
    f.operators.add(OperatorDefinition{{"test.shape", "Shape", "Test"}, "Makes a shape.", {shape, size, name}},
        [](const Document&, const OperatorParams& params, const ActionContext&) { return create_named(params); },
        [&](const Document&, const OperatorParams& params, const ActionContext&) {
            polled = std::get<double>(params.at("size"));
            ActionStatus status;
            status.enabled = reason.empty();
            status.disabled_reason = reason == "-" ? std::string() : reason;
            return status;
        });
    check(f.operators.run("test.shape", {{"name", std::string("a")}, {"shape", std::string("cone")}}).reason ==
        "The value of shape is not one of its choices.", "choices");
    check(f.operators.run("test.shape", {{"name", 1.0}, {"extra", 1.0}}).reason ==
        "The operator has no parameter named extra.", "an unknown name before a wrong type");
    reason = "Nothing selected.";
    const auto refused = f.operators.run("test.shape", {{"name", std::string("a")}});
    check(!refused && refused.reason == "Nothing selected." && refused.created.empty() && polled == 1.0,
        "the poll's reason, with initial values filled");
    reason = "-";
    check(f.operators.run("test.shape", {{"name", std::string("a")}}).reason == "The operator is not available.",
        "the fallback reason");
    reason.clear();
    const auto sphere = f.operators.run("test.shape",
        {{"name", std::string("s")}, {"shape", std::string("sphere")}, {"size", 2.0}});
    check(sphere && sphere.reason.empty() && sphere.created == std::vector<std::string>{"s"} && polled == 2.0,
        "a valid run");

    f.operators.add({"test.net", "Net", "Test"}, [](const Document&, const OperatorParams&, const ActionContext&) {
        Change change;
        change.create("temp", "cube").create("kept", "cube").remove("temp");
        return change;
    });
    const auto net = f.operators.run("test.net", {{"anything", true}});
    check(net && net.created == std::vector<std::string>{"kept"}, "undeclared runs, and created lists what remains");
    f.operators.add({"test.noop", "Noop", "Test"}, [](const Document&, const OperatorParams&, const ActionContext&) {
        Change change;
        change.unset("kept", "color");
        return change;
    });
    const auto state = f.undo.state();
    const auto noop = f.operators.run("test.noop");
    check(noop && noop.reason.empty() && noop.created.empty() && f.undo.state() == state,
        "a change that alters nothing succeeds without a step");
}

void list_holds_only_declared_operators() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.",
        {{"size", "The edge length.", ParameterType::Real, false, DocumentValue(1.0)},
            {"name", "The object name.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams& params, const ActionContext&) { return create_named(params); });
    f.operators.add({"test.legacy", "Legacy", "Old"},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); });
    f.operators.add(OperatorDefinition{{"test.blank", "Blank", "Test"}, "Takes nothing."},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); });
    const auto listed = f.operators.list();
    check(listed.size() == 2 && listed[0].id == "test.blank" && listed[1].id == "test.make",
        "list() is not the declared operators sorted by ID");
    check(listed[1].declared && listed[1].title == "Make" && listed[1].category == "Test" &&
        listed[1].description == "Makes an object." && listed[1].parameters.size() == 2, "declared");
    check(listed[1].parameters[0].name == "size" && listed[1].parameters[1].name == "name" &&
        listed[1].parameters[1].required, "parameters in declaration order");
    const auto legacy = f.operators.describe("test.legacy");
    check(legacy && !legacy->declared && legacy->title == "Legacy" && legacy->category == "Old" &&
        legacy->parameters.empty() && legacy->description.empty(), "describe() of an undeclared operator");
    const auto described = f.operators.describe("test.make");
    check(described && described->parameters[0].initial == DocumentValue(1.0), "describe");
    check(!f.operators.describe("test.none"), "describe misses");
    check(f.operators.remove("test.make") && !f.operators.describe("test.make") && f.operators.list().size() == 1,
        "removed from the list");
}

void group_makes_one_undo_step() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.",
        {{"name", "The object name.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams& params, const ActionContext&) { return create_named(params); });
    f.operators.begin_group("Edit");
    check(bool(f.operators.run("test.make", {{"name", std::string("a")}})), "first run");
    check(bool(f.operators.run("test.make", {{"name", std::string("b")}})), "second run");
    f.operators.end_group();
    check(f.document.contains("a") && f.document.contains("b") && f.undo.undo_label() == "Edit", "one step");
    check(f.undo.undo() && !f.document.contains("a") && !f.document.contains("b") && !f.undo.can_undo(),
        "one undo removes both");
    f.operators.begin_group("Cleared");
    check(bool(f.operators.run("test.make", {{"name", std::string("c")}})), "run in a group");
    f.undo.clear();
    f.operators.end_group();
    check(!f.undo.can_undo() && f.document.contains("c"), "end_group after clear is a no-op");
}

void bad_definitions_throw() {
    Fixture f;
    const auto execute = [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); };
    const auto refused = [&](std::vector<OperatorParameter> parameters) {
        try {
            f.operators.add(OperatorDefinition{{"test.bad", "Bad", "Test"}, "Fails.", std::move(parameters)}, execute);
        } catch (const std::invalid_argument&) {
            return !f.operators.describe("test.bad") && !f.actions.describe("test.bad");
        }
        return false;
    };
    check(refused({{"size", "The size.", ParameterType::Real, false, {}, {"1", "2"}}}), "choices on Real");
    check(refused({{"name", "The name.", ParameterType::String, false, DocumentValue(1.0)}}), "initial type");
    check(refused({{"", "No name.", ParameterType::Bool}}), "empty name");
    check(refused({{"x", "One.", ParameterType::Bool}, {"x", "Two.", ParameterType::Bool}}), "duplicate name");
    check(refused({{"mode", "The mode.", ParameterType::String, false, DocumentValue(std::string("c")), {"a", "b"}}}),
        "initial outside its choices");
    check(refused({{"n", "N.", ParameterType::Real, true, DocumentValue(1.0)}}), "required with an initial value");
    f.operators.add(OperatorDefinition{{"test.good", "Good", "Test"}, "Works.",
        {{"color", "The color.", ParameterType::Color, false, DocumentValue(DocumentColor{1, 0, 0, 1})}}}, execute);
    check(f.operators.describe("test.good").has_value(), "a valid definition");
}

void validation_refusals_call_nothing() {
    Fixture f;
    int polls = 0, executions = 0;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.",
        {{"a_shape", "The shape.", ParameterType::String, false, {}, {"cube", "sphere"}},
            {"name", "The object name.", ParameterType::String, true},
            {"z_size", "The edge length.", ParameterType::Real}}},
        [&](const Document&, const OperatorParams& params, const ActionContext&) {
            ++executions;
            return create_named(params);
        },
        [&](const Document&, const OperatorParams&, const ActionContext&) {
            ++polls;
            return ActionStatus();
        });
    const auto state = f.undo.state();
    const auto revision = f.document.revision();
    check(f.operators.run("test.make", {{"a_shape", std::string("cone")}, {"name", std::string("n")},
        {"z_size", std::string("big")}}).reason == "The parameter z_size has the wrong type.", "type before choices");
    check(f.operators.run("test.make", {{"a_shape", std::string("cone")}}).reason ==
        "The value of a_shape is not one of its choices.", "choices before required");
    check(f.operators.run("test.make", {{"name", std::string("n")}, {"other", true}}).reason ==
        "The operator has no parameter named other.", "unknown");
    check(f.operators.run("test.make").reason == "The parameter name is required.", "required");
    check(polls == 0 && executions == 0, "a refused run called the poll or execute");
    check(f.undo.state() == state && !f.undo.can_undo() && f.document.revision() == revision,
        "a refused run recorded undo state");
    check(bool(f.operators.run("test.make", {{"name", std::string("n")}})) && polls == 1 && executions == 1,
        "a valid run calls each once");
}

// poll() answers as run() would, with initial values filled, and never executes or records a step.
void poll_answers_without_running() {
    Fixture f;
    int executions = 0;
    std::string seen_shape;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.",
        {{"shape", "The shape.", ParameterType::String, false, DocumentValue(std::string("cube"))},
            {"name", "The object name.", ParameterType::String, true}}},
        [&](const Document&, const OperatorParams& params, const ActionContext&) {
            ++executions;
            return create_named(params);
        },
        [&](const Document&, const OperatorParams& params, const ActionContext&) {
            seen_shape = std::get<std::string>(params.at("shape"));
            ActionStatus status;
            status.enabled = std::get<std::string>(params.at("name")) != "locked";
            status.disabled_reason = "The name is locked.";
            return status;
        });
    const auto state = f.undo.state();
    const auto revision = f.document.revision();
    const auto allowed = f.operators.poll("test.make", {{"name", std::string("n")}});
    check(allowed && allowed.reason.empty() && allowed.created.empty() && seen_shape == "cube",
        "an allowed poll is not done, or the initial value was not filled");
    check(f.operators.poll("test.make", {{"name", std::string("locked")}}).reason == "The name is locked.",
        "the poll's reason");
    check(f.operators.poll("test.make").reason == "The parameter name is required.", "a declaration fault");
    check(f.operators.poll("test.nothing").reason == "There is no operator test.nothing.", "an unknown operator");
    check(executions == 0 && f.undo.state() == state && f.document.revision() == revision && !f.document.contains("n"),
        "poll executed the operator or recorded a step");
}

void created_lists_children_and_recreated_ids() {
    Fixture f;
    f.document.apply(Change().create("old", "cube"));
    f.operators.add({"test.tree", "Tree", "Test"}, [](const Document&, const OperatorParams&, const ActionContext&) {
        Change change;
        change.create("parent", "group").create_child("parent", "child", "cube");
        return change;
    });
    f.operators.add({"test.recreate", "Recreate", "Test"},
        [](const Document&, const OperatorParams&, const ActionContext&) {
            Change change;
            change.remove("old").create("old", "sphere");
            return change;
        });
    const auto tree = f.operators.run("test.tree");
    check(tree && tree.created == std::vector<std::string>{"parent", "child"}, "a child counts as created");
    const auto recreated = f.operators.run("test.recreate");
    check(recreated && recreated.created == std::vector<std::string>{"old"} && f.document.type("old") == "sphere",
        "a removed and re-created ID counts as created");
}

void nested_and_empty_groups() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.",
        {{"name", "The object name.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams& params, const ActionContext&) { return create_named(params); });
    f.operators.begin_group("Empty");
    f.operators.end_group();
    check(!f.undo.can_undo(), "an empty group recorded a step");
    f.operators.begin_group("Outer");
    check(bool(f.operators.run("test.make", {{"name", std::string("a")}})), "outer run");
    f.operators.begin_group("Inner");
    check(bool(f.operators.run("test.make", {{"name", std::string("b")}})), "inner run");
    f.operators.end_group();
    check(!f.undo.can_undo(), "the inner end closed the outer group");
    check(bool(f.operators.run("test.make", {{"name", std::string("c")}})), "outer run after the inner group");
    f.operators.end_group();
    check(f.undo.undo_label() == "Outer" && f.undo.undo() && f.document.size() == 0 && !f.undo.can_undo(),
        "nested groups are one step");
}

void group_guard_ends_the_group_on_a_throw() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.",
        {{"name", "The object name.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams& params, const ActionContext&) { return create_named(params); });
    f.operators.add({"test.fail", "Fail", "Test"}, [](const Document&, const OperatorParams&, const ActionContext&)
            -> Change { throw std::runtime_error("boom"); });
    bool threw = false;
    try {
        OperatorGroup group(f.operators, "Edit");
        f.operators.run("test.make", {{"name", std::string("a")}});
        f.operators.run("test.make", {{"name", std::string("b")}});
        f.operators.run("test.fail");
    } catch (const std::runtime_error&) { threw = true; }
    check(threw && f.undo.can_undo() && f.undo.undo_label() == "Edit", "the guard left the group open");
    check(bool(f.operators.run("test.make", {{"name", std::string("c")}})) && f.undo.undo_label() == "Make",
        "a later run joined the group");
    check(f.undo.undo() && !f.document.contains("c") && f.document.contains("a"), "undo the later run");
    check(f.undo.undo() && f.document.size() == 0 && !f.undo.can_undo(), "the runs before the throw are one step");
    {
        OperatorGroup group(f.operators, "Cleared");
        f.operators.run("test.make", {{"name", std::string("d")}});
        f.undo.clear();
    }
    check(!f.undo.can_undo() && f.document.contains("d"), "a guard over a cleared group");
    bool ended = false;
    try { f.operators.end_group(); } catch (const std::logic_error&) { ended = true; }
    check(ended, "end_group without an open group throws");
}

void declared_operator_through_actions() {
    Fixture f;
    std::string seen;
    bool enabled = true;
    f.operators.add(OperatorDefinition{{"test.shape", "Shape", "Test"}, "Makes a shape.",
        {{"shape", "The shape.", ParameterType::String, false, DocumentValue(std::string("cube")),
            {"cube", "sphere"}}}},
        [&](const Document&, const OperatorParams& params, const ActionContext& context) {
            seen = std::get<std::string>(params.at("shape"));
            Change change;
            change.create(context.item, seen);
            return change;
        },
        [&](const Document&, const OperatorParams&, const ActionContext&) {
            ActionStatus status;
            status.enabled = enabled;
            if (!enabled) status.disabled_reason = "Busy.";
            return status;
        });
    ActionContext context;
    context.item = "made";
    check(f.actions.status("test.shape", context).enabled, "status enabled");
    check(f.actions.invoke("test.shape", context) && seen == "cube" && f.document.type("made") == "cube",
        "invoke runs with the initial values");
    check(f.undo.undo_label() == "Shape", "invoke records a step");
    enabled = false;
    const auto status = f.actions.status("test.shape", context);
    check(!status.enabled && status.disabled_reason == "Busy.", "status reports the poll");
    check(!f.actions.invoke("test.shape", context), "a disabled action does not run");
    f.operators.add(OperatorDefinition{{"test.named", "Named", "Test"}, "Needs a name.",
        {{"name", "The object name.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams& params, const ActionContext&) { return create_named(params); });
    const auto state = f.undo.state();
    f.actions.invoke("test.named");
    check(f.undo.state() == state && f.document.size() == 1, "invoke without a required parameter changed nothing");
}

Change create_item(const OperatorParams& params, const ActionContext& context) {
    Change change;
    change.create(context.item, std::get<std::string>(params.at("name")));
    return change;
}

void prompt_replaces_a_refusal_for_promptable_parameters() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.rename", "Rename", "Test"}, "Renames the item.",
        {{"name", "The new name.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams& params, const ActionContext& context) {
            return create_item(params, context);
        });
    ActionContext context;
    context.item = "a";
    const auto refused = f.actions.status("test.rename", context);
    check(!refused.enabled && refused.disabled_reason == "The parameter name is required.",
        "without a prompt, a missing required parameter does not disable the action with its reason");
    check(!f.actions.invoke("test.rename", context) && f.document.size() == 0, "without a prompt, invoke ran");
    std::vector<std::string> asked;
    f.operators.set_prompt([&](std::string_view id, const ActionContext& at) {
        asked.push_back(std::string(id) + "@" + at.item);
    });
    check(f.actions.status("test.rename", context).enabled, "with a prompt, the action is not enabled");
    check(f.actions.invoke("test.rename", context) && asked == std::vector<std::string>{"test.rename@a"},
        "invoke did not call the prompt with the context");
    check(f.document.size() == 0 && !f.undo.can_undo(), "invoke ran instead of prompting");
    check(bool(f.operators.run("test.rename", {{"name", std::string("cube")}}, context)) &&
        f.document.type("a") == "cube", "a run with the parameter did not run");
    // A poll that refuses keeps its reason, and the prompt is not called.
    f.operators.add(OperatorDefinition{{"test.busy", "Busy", "Test"}, "Never runs.",
        {{"name", "The new name.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams& params, const ActionContext& context) {
            return create_item(params, context);
        },
        [](const Document&, const OperatorParams&, const ActionContext&) {
            ActionStatus status;
            status.enabled = false;
            status.disabled_reason = "Busy.";
            return status;
        });
    const auto busy = f.actions.status("test.busy", context);
    check(!busy.enabled && busy.disabled_reason == "Busy." && !f.actions.invoke("test.busy", context) &&
        asked.size() == 1, "a refusing poll was overridden by the prompt");
    // An operator that needs nothing runs as before.
    f.operators.add({"test.plain", "Plain", "Test"},
        [](const Document&, const OperatorParams&, const ActionContext&) {
            Change change;
            change.create("plain", "cube");
            return change;
        });
    check(f.actions.invoke("test.plain") && f.document.contains("plain") && asked.size() == 1,
        "an operator without missing parameters prompted");
    f.operators.set_prompt({});
    check(!f.actions.status("test.rename", context).enabled, "clearing the prompt did not disable the action");
}

void non_promptable_parameters_stay_disabled() {
    Fixture f;
    int asked = 0;
    f.operators.set_prompt([&](std::string_view, const ActionContext&) { ++asked; });
    f.operators.add(OperatorDefinition{{"test.place", "Place", "Test"}, "Places the item.",
        {{"transform", "The transform.", ParameterType::Transform, true}}},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); },
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            ActionStatus status;
            if (params.count("transform")) return status;
            status.enabled = false;
            status.disabled_reason = "Place needs a transform.";
            return status;
        });
    const auto place = f.actions.status("test.place");
    check(!place.enabled && place.disabled_reason == "Place needs a transform.",
        "a required Transform did not keep its poll's reason");
    check(!f.actions.invoke("test.place") && asked == 0, "a required Transform prompted");
    // With a promptable and a non-promptable parameter missing, nothing is asked.
    f.operators.add(OperatorDefinition{{"test.mixed", "Mixed", "Test"}, "Needs both.",
        {{"name", "The name.", ParameterType::String, true},
            {"flag", "A flag.", ParameterType::Bool, true}}},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); });
    const auto mixed = f.actions.status("test.mixed");
    check(!mixed.enabled && mixed.disabled_reason == "The parameter flag is required.",
        "a required Bool did not disable the action with its reason");
    check(!f.actions.invoke("test.mixed") && asked == 0, "a partly promptable operator prompted");
    check(is_promptable(ParameterType::String) && is_promptable(ParameterType::Integer) &&
        is_promptable(ParameterType::Real) && is_promptable(ParameterType::Color) &&
        !is_promptable(ParameterType::Bool) && !is_promptable(ParameterType::Vec3) &&
        !is_promptable(ParameterType::Transform), "the promptable types are not String, Integer, Real and Color");
}

// The action's status polls with the initial values filled in, as run() does, so the palette agrees with a run.
void action_status_fills_initial_values() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.sized", "Sized", "Test"}, "Needs a size.",
        {{"size", "The size.", ParameterType::Real, false, DocumentValue(2.0)}}},
        [](const Document&, const OperatorParams&, const ActionContext&) {
            Change change;
            change.create("sized", "cube");
            return change;
        },
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            ActionStatus status;
            if (params.count("size")) return status;
            status.enabled = false;
            status.disabled_reason = "No size.";
            return status;
        });
    check(f.actions.status("test.sized").enabled && bool(f.operators.poll("test.sized")),
        "the action's status did not see the initial value that a run fills in");
    check(f.actions.invoke("test.sized") && f.document.contains("sized"), "the action did not run");
    check(&f.operators.document() == &f.document, "the registry does not lend its document");
}

// Everything observable about the document, in pre-order, so two states compare exactly.
using ObjectState = std::tuple<std::string, std::string, std::string, std::vector<std::string>, Properties>;
std::vector<ObjectState> state_of(const Document& document) {
    std::vector<ObjectState> state;
    for (const auto& id : document.objects())
        state.emplace_back(id, std::string(document.type(id)), std::string(document.parent(id)),
            document.children(id), document.properties(id));
    return state;
}

std::string numbered(int i) { return "o" + std::to_string(i); }

// m merged commits that each move all k objects, as a Ctrl+drag of k objects over m pointer events.
Seconds merged_drag(int k, int m) {
    Document document;
    Change create;
    for (int i = 0; i < k; ++i) create.create(numbered(i), "cube", {{"transform", moved(0)}});
    document.apply(create);
    UndoStack undo(document);
    const auto start = std::chrono::steady_clock::now();
    for (int step = 1; step <= m; ++step) {
        Change drag;
        for (int i = 0; i < k; ++i) drag.set(numbered(i), "transform", moved(step));
        undo.commit("Move", drag, "object.set_transform:drag");
    }
    return std::chrono::steady_clock::now() - start;
}

// One group of k commits, each setting one of k objects, as a Properties edit of k selected objects.
Seconds grouped_edit(int k) {
    Document document;
    Change create;
    for (int i = 0; i < k; ++i) create.create(numbered(i), "cube");
    document.apply(create);
    UndoStack undo(document);
    const auto start = std::chrono::steady_clock::now();
    undo.begin_group("Set");
    for (int i = 0; i < k; ++i) {
        Change set;
        set.set(numbered(i), "x", double(i));
        undo.commit("Set", set);
    }
    undo.end_group();
    return std::chrono::steady_clock::now() - start;
}

void merged_drag_cost_is_linear() {
    // m against 8m commits, where copying the accumulated inverse on each commit is quadratic.
    check(linear_cost([] { return merged_drag(4, 750); }, [] { return merged_drag(4, 6000); }),
        "merged commits copy the whole step on each commit");
}

void group_cost_is_linear() {
    check(linear_cost([] { return grouped_edit(1500); }, [] { return grouped_edit(12000); }),
        "grouped commits copy the whole group on each commit");
}

void merged_drag_of_several_objects_undoes_exactly() {
    Document document;
    Change create;
    create.create("a", "cube", {{"transform", moved(1)}, {"color", std::string("red")}}).create("b", "cube")
        .create("c", "cube", {{"transform", moved(3)}});
    document.apply(create);
    UndoStack undo(document);
    const auto before = state_of(document);
    for (int step = 1; step <= 5; ++step) {
        Change drag;
        // b has no transform before the drag, a's color goes and comes back, and c is set twice in one change.
        drag.set("a", "transform", moved(10 + step)).set("b", "transform", moved(20 + step))
            .set("c", "transform", moved(0)).set("c", "transform", moved(30 + step));
        if (step == 2) drag.unset("a", "color");
        if (step == 4) drag.set("a", "color", std::string("blue"));
        undo.commit("Move", drag, "object.set_transform:drag");
    }
    const auto after = state_of(document);
    check(undo.undo() && !undo.can_undo(), "the drag is not one step");
    check(state_of(document) == before, "undo did not restore the state before the drag");
    check(undo.redo() && state_of(document) == after, "redo did not restore the state after the drag");
    check(undo.undo() && state_of(document) == before, "a second undo is not exact");
}

void group_mixing_sets_and_structure_undoes_exactly() {
    Document document;
    Change create;
    create.create("a", "group", {{"x", 1.0}}).create_child("a", "b", "cube", {{"x", 2.0}}).create("c", "group")
        .create("d", "cube");
    document.apply(create);
    UndoStack undo(document);
    const auto before = state_of(document);
    undo.begin_group("Mixed");
    const auto commit = [&](const Change& change) { undo.commit("Edit", change); };
    commit(Change().set("a", "x", 5.0));
    commit(Change().set("b", "x", 6.0).set("a", "x", 7.0));
    commit(Change().create_child("c", "e", "cube", {{"x", 1.0}}));
    commit(Change().set("e", "x", 8.0).set("a", "y", 1.0));
    commit(Change().move("b", "c", 0));
    commit(Change().set("b", "x", 9.0).unset("a", "y"));
    commit(Change().remove("d"));
    commit(Change().set("a", "x", 10.0));
    commit(Change().remove("e"));
    commit(Change().create("d", "mesh", {{"x", 3.0}}).set("c", "x", 4.0));
    undo.end_group();
    const auto after = state_of(document);
    check(undo.undo() && !undo.can_undo(), "the group is not one step");
    check(state_of(document) == before, "undo did not restore the state before the group");
    check(undo.redo() && state_of(document) == after, "redo did not restore the state after the group");
    check(undo.undo() && state_of(document) == before, "a second undo is not exact");
}

void merged_steps_mixing_sets_and_structure_undo_exactly() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    const auto before = state_of(document);
    undo.commit("Edit", move_to(2), "edit");
    undo.commit("Edit", Change().create("extra", "mesh", {{"x", 1.0}}), "edit");
    undo.commit("Edit", Change().set("extra", "x", 2.0).set("cube", "transform", moved(3)), "edit");
    undo.commit("Edit", Change().remove("extra"), "edit");
    undo.commit("Edit", move_to(4), "edit");
    const auto after = state_of(document);
    check(undo.undo() && !undo.can_undo() && state_of(document) == before, "undo is not exact");
    check(undo.redo() && state_of(document) == after, "redo is not exact");
}

void no_merge_across_an_undo() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Move", move_to(2), "drag:cube");
    undo.commit("Color", Change().set("cube", "color", std::string("red")));
    check(undo.undo(), "undo");
    undo.commit("Move", move_to(3), "drag:cube");
    check(undo.undo() && *transform_of(document) == moved(2), "a commit after an undo merged into the older step");
    check(undo.undo() && *transform_of(document) == moved(1) && !undo.can_undo(), "the older step changed");
}

void merged_drag_keeps_the_saved_marker_rules() {
    Document document;
    Change create;
    create.create("a", "cube").create("b", "cube");
    document.apply(create);
    UndoStack undo(document);
    const auto drag = [&](double x) {
        undo.commit("Move", Change().set("a", "x", x).set("b", "x", x), "drag");
    };
    drag(1);
    undo.mark_saved(undo.state());
    drag(2);
    check(undo.modified(), "a merge into the saved step looked saved");
    undo.mark_saved(undo.state());
    check(undo.undo() && undo.modified(), "undo of the saved drag looked saved");
    check(undo.redo() && !undo.modified(), "redo to the saved drag looked modified");
    drag(2);
    check(undo.can_redo() == false && !undo.modified(), "a no-op commit after a redo renewed the state");
}

void clear_keeps_the_document_modified() {
    Document document;
    add_cube(document);
    UndoStack undo(document);
    undo.commit("Move", move_to(2));
    undo.clear();
    check(!undo.can_undo() && undo.modified(), "clear marked unsaved work as saved");
    undo.mark_saved(undo.state());
    check(!undo.modified(), "a save after clear did not mark it saved");
    undo.clear();
    check(!undo.modified(), "clear of a saved document made it modified");
    undo.commit("Move", move_to(3));
    document.replace(Document(document));
    check(!undo.modified(), "a replace did not mark the document saved");
}

void throwing_poll_disables_and_refuses() {
    Fixture f;
    bool executed = false;
    f.operators.add(OperatorDefinition{{"test.fragile", "Fragile", "Test"}, "Fails to poll."},
        [&](const Document&, const OperatorParams&, const ActionContext&) {
            executed = true;
            return Change().create("made", "cube");
        },
        [](const Document&, const OperatorParams&, const ActionContext& context) -> ActionStatus {
            if (context.item == "odd") throw 7;
            throw std::runtime_error("The poll failed");
        });
    const auto status = f.actions.status("test.fragile");
    check(!status.enabled && status.disabled_reason == "The operator is not available.",
        "a throwing poll did not disable the action with the reason");
    const auto polled = f.operators.poll("test.fragile");
    check(!polled && polled.reason == "The operator is not available." && polled.error == "The poll failed",
        "poll() did not refuse with the exception's message");
    const auto state = f.undo.state();
    const auto ran = f.operators.run("test.fragile");
    check(!ran && ran.reason == "The operator is not available." && ran.error == "The poll failed",
        "run() did not refuse with the exception's message");
    check(!f.actions.invoke("test.fragile"), "the disabled action ran");
    check(!executed && !f.document.contains("made") && f.undo.state() == state && !f.undo.can_undo(),
        "a refused run executed or recorded a step");
    ActionContext odd;
    odd.item = "odd";
    const auto other = f.operators.run("test.fragile", {}, odd);
    check(!other && other.error == "An exception that is not a std::exception" && !executed,
        "an exception that is not a std::exception was not refused");
}

}

int main() {
    return run_cases("operators_test.cpp", {
        {"apply_returns_inverse", apply_returns_inverse},
        {"apply_is_all_or_none", apply_is_all_or_none},
        {"discard_takes_back_a_gesture_without_a_trace", discard_takes_back_a_gesture_without_a_trace},
        {"discard_restores_the_redo_history", discard_restores_the_redo_history},
        {"listeners_get_ids_and_properties", listeners_get_ids_and_properties},
        {"undo_restores_removed_object", undo_restores_removed_object},
        {"drag_merges_into_one_step", drag_merges_into_one_step},
        {"merge_undoes_later_properties", merge_undoes_later_properties},
        {"undo_restores_creation_order", undo_restores_creation_order},
        {"group_is_one_step", group_is_one_step},
        {"empty_group_adds_nothing", empty_group_adds_nothing},
        {"groups_with_one_merge_key_are_one_step", groups_with_one_merge_key_are_one_step},
        {"a_keyed_group_continuing_a_saved_step_keeps_the_saved_marker",
            a_keyed_group_continuing_a_saved_step_keeps_the_saved_marker},
        {"a_commit_with_a_keyed_group_s_key_merges_into_it", a_commit_with_a_keyed_group_s_key_merges_into_it},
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
        {"schema_validates_and_fills_initial_values", schema_validates_and_fills_initial_values},
        {"list_holds_only_declared_operators", list_holds_only_declared_operators},
        {"group_makes_one_undo_step", group_makes_one_undo_step},
        {"bad_definitions_throw", bad_definitions_throw},
        {"validation_refusals_call_nothing", validation_refusals_call_nothing},
        {"poll_answers_without_running", poll_answers_without_running},
        {"created_lists_children_and_recreated_ids", created_lists_children_and_recreated_ids},
        {"nested_and_empty_groups", nested_and_empty_groups},
        {"group_guard_ends_the_group_on_a_throw", group_guard_ends_the_group_on_a_throw},
        {"declared_operator_through_actions", declared_operator_through_actions},
        {"prompt_replaces_a_refusal_for_promptable_parameters", prompt_replaces_a_refusal_for_promptable_parameters},
        {"non_promptable_parameters_stay_disabled", non_promptable_parameters_stay_disabled},
        {"action_status_fills_initial_values", action_status_fills_initial_values},
        {"replace_clears_undo_and_marks_saved", replace_clears_undo_and_marks_saved},
        {"replace_discards_an_open_group", replace_discards_an_open_group},
        {"clear_during_apply_records_nothing", clear_during_apply_records_nothing},
        {"destroyed_stack_has_unsubscribed", destroyed_stack_has_unsubscribed},
        {"throwing_listener_does_not_skip_the_replace", throwing_listener_does_not_skip_the_replace},
        {"throwing_listener_leaves_the_edit_modified", throwing_listener_leaves_the_edit_modified},
        {"merged_drag_cost_is_linear", merged_drag_cost_is_linear},
        {"group_cost_is_linear", group_cost_is_linear},
        {"merged_drag_of_several_objects_undoes_exactly", merged_drag_of_several_objects_undoes_exactly},
        {"group_mixing_sets_and_structure_undoes_exactly", group_mixing_sets_and_structure_undoes_exactly},
        {"merged_steps_mixing_sets_and_structure_undo_exactly", merged_steps_mixing_sets_and_structure_undo_exactly},
        {"no_merge_across_an_undo", no_merge_across_an_undo},
        {"merged_drag_keeps_the_saved_marker_rules", merged_drag_keeps_the_saved_marker_rules},
        {"clear_keeps_the_document_modified", clear_keeps_the_document_modified},
        {"throwing_poll_disables_and_refuses", throwing_poll_disables_and_refuses},
        {"ref_and_time_parameters_are_typed", [] {
            Fixture f;
            f.document.apply(Change().create("cube", "cube"));
            f.operators.add(OperatorDefinition({"check.at", "At", "Check"}, "Sets a time and a target.",
                    {{"at", "The time.", ParameterType::Time, true},
                        {"target", "The target.", ParameterType::Ref, true}}),
                [](const Document&, const OperatorParams& params, const ActionContext&) {
                    Change change;
                    change.set("cube", "at", params.at("at")).set("cube", "target", params.at("target"));
                    return change;
                });
            check(!f.operators.run("check.at", {{"at", std::int64_t(5)}, {"target", Ref{"cube"}}}),
                "an int passed as Time");
            check(!f.operators.run("check.at", {{"at", Time{5}}, {"target", std::string("cube")}}),
                "a string passed as Ref");
            check(bool(f.operators.run("check.at", {{"at", Time{5}}, {"target", Ref{"cube"}}})), "a Time was refused");
            check(std::get<Time>(*f.document.get("cube", "at")) == Time{5}, "time not stored");
            check(std::get<Ref>(*f.document.get("cube", "target")) == Ref{"cube"}, "reference not stored");
            check(!is_promptable(ParameterType::Time) && !is_promptable(ParameterType::Ref), "promptable");
            const auto described = f.operators.describe("check.at");
            check(described && described->parameters.size() == 2 &&
                described->parameters[0].type == ParameterType::Time &&
                described->parameters[1].type == ParameterType::Ref, "describe() lost the Time or Ref type");
            f.operators.add(OperatorDefinition({"check.to", "To", "Check"}, "Sets a target.",
                    {{"target", "The target.", ParameterType::Ref, true}}),
                [](const Document&, const OperatorParams& params, const ActionContext&) {
                    return Change().set("cube", "target", params.at("target"));
                });
            int asked = 0;
            f.operators.set_prompt([&](std::string_view, const ActionContext&) { ++asked; });
            const auto at = f.actions.status("check.at"), to = f.actions.status("check.to");
            check(!at.enabled && at.disabled_reason == "The parameter at is required.",
                "a required Time did not disable the action with its reason");
            check(!to.enabled && to.disabled_reason == "The parameter target is required.",
                "a required Ref did not disable the action with its reason");
            check(!f.actions.invoke("check.at") && !f.actions.invoke("check.to") && asked == 0,
                "a required Time or Ref prompted");
        }},
        {"blob_parameter_type_validates_and_shares_buffers", [] {
            Fixture f;
            f.document.apply(Change().create("mesh", "mesh"));
            f.operators.add(OperatorDefinition({"check.blob", "Blob", "Check"}, "Sets a binary blob.",
                    {{"positions", "Vertex positions.", ParameterType::Blob, true}}),
                [](const Document&, const OperatorParams& params, const ActionContext&) {
                    return Change().set("mesh", "positions", params.at("positions"));
                });
            const auto blob = Blob::from_bytes(std::vector<std::uint8_t>(12, 7), BlobDType::Float32, {1, 3});
            check(!f.operators.run("check.blob", {{"positions", std::string("not-a-blob")}}),
                "string passed as Blob");
            check(bool(f.operators.run("check.blob", {{"positions", blob}})), "Blob parameter refused");
            const auto* stored = std::get_if<Blob>(f.document.get("mesh", "positions"));
            check(stored && stored->data.get() == blob.data.get() && *stored == blob,
                "Blob parameter not stored or copied unnecessarily");
            check(!is_promptable(ParameterType::Blob), "Blob must not be promptable");
            check(f.undo.undo() && !f.document.get("mesh", "positions"), "undo removed blob");
            check(f.undo.redo() && std::get_if<Blob>(f.document.get("mesh", "positions"))->data.get() == blob.data.get(),
                "redo preserved shared blob buffer");
        }},
    });
}
