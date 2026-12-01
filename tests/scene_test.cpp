#include <rmlui_visual/scene.hpp>

#include "check.hpp"

using namespace rmlui_visual;

namespace {

struct Fixture {
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;

    // With services, the module gets the action registry and the context keys, which the registry evaluates.
    explicit Fixture(bool services = false) {
        if (services) {
            context.actions = &actions;
            context.keys = &keys;
            actions.use_context_keys(&keys);
        }
        scene.attach(context);
    }
    ~Fixture() { scene.detach(context); }

    std::string name(std::string_view object) const {
        const auto* value = document.get(object, object_name_property);
        return value ? std::get<std::string>(*value) : std::string();
    }
    Transform transform(std::string_view object) const {
        const auto* value = document.get(object, object_transform_property);
        return value ? std::get<Transform>(*value) : Transform{};
    }
    bool move(std::string_view object, double x, std::int64_t gesture = 0) {
        Transform moved;
        moved.translation.x = x;
        OperatorParams params{{"object", std::string(object)}, {"transform", moved}};
        if (gesture) params["gesture"] = gesture;
        return bool(operators.run(set_transform_operator, params));
    }
};

using Objects = std::vector<std::string>;

void add_creates_numbered_cubes() {
    Fixture f;
    check(f.operators.run(add_object_operator) && f.operators.run(add_object_operator), "add did not run");
    check(f.document.objects() == Objects({"cube-1", "cube-2"}), "objects are not cube-1 and cube-2");
    check(f.document.type("cube-1") == cube_object_type && f.document.type("cube-2") == cube_object_type,
        "objects are not cubes");
    check(f.name("cube-1") == "Cube 1" && f.name("cube-2") == "Cube 2", "cubes are misnamed");
    check(f.transform("cube-1") == Transform{} && f.transform("cube-2") == Transform{}, "transform is not identity");
    check(f.undo.undo() && f.document.objects() == Objects({"cube-1"}), "undo did not leave only cube-1");
}

void add_reuses_the_smallest_free_number() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    f.operators.run(add_object_operator);
    check(f.document.contains("cube-1") && f.document.objects().back() == "cube-1", "newest is not cube-1");
}

void delete_uses_the_context_item() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.move("cube-1", 4);
    f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("Box")}});
    ActionContext item;
    item.item = "cube-1";
    check(f.actions.invoke(delete_object_operator, item) && !f.document.contains("cube-1"), "delete did not remove");
    check(f.undo.undo() && f.document.contains("cube-1"), "undo did not restore");
    check(f.name("cube-1") == "Box" && f.transform("cube-1").translation.x == 4, "undo lost name or transform");
}

void delete_without_a_target_is_disabled() {
    Fixture f;
    const auto status = f.actions.status(delete_object_operator);
    check(!status.enabled && status.disabled_reason == "Select an object to delete.", "delete is not disabled");
}

void delete_is_disabled_without_a_target_among_objects() {
    Fixture f;
    f.operators.run(add_object_operator);
    const auto status = f.actions.status(delete_object_operator);
    check(!status.enabled && status.disabled_reason == "Select an object to delete.", "delete is enabled");
    check(f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}}, ActionContext{}) &&
        !f.document.contains("cube-1"), "delete by parameter did not run");
}

void one_gesture_is_one_undo_step() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.undo.clear();
    f.move("cube-1", 1, 1);
    f.move("cube-1", 2, 1);
    f.move("cube-1", 3, 1);
    check(f.undo.undo() && f.transform("cube-1") == Transform{}, "gesture 1 was more than one step");
    check(!f.undo.can_undo(), "gesture 1 left extra steps");
    f.move("cube-1", 1, 2);
    f.move("cube-1", 2, 3);
    check(f.undo.undo() && f.transform("cube-1").translation.x == 1, "gesture 3 merged with gesture 2");
    check(f.undo.undo() && f.transform("cube-1") == Transform{}, "gesture 2 did not undo");
}

void set_transform_needs_a_transform() {
    Fixture f;
    f.operators.run(add_object_operator);
    ActionContext item;
    item.item = "cube-1";
    const auto status = f.actions.status(set_transform_operator, item);
    check(!status.enabled && status.disabled_reason == "Set Transform needs a transform.",
        "set_transform is enabled without a transform");
    check(!f.operators.run(set_transform_operator, {{"object", std::string("cube-1")}}),
        "set_transform ran without a transform");
    check(!f.undo.can_redo() && f.undo.undo_label() == "Add Cube", "set_transform without a transform changed undo");
}

void an_unchanged_transform_keeps_the_redo_step() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.move("cube-1", 2);
    check(f.undo.undo() && f.undo.can_redo(), "undo left nothing to redo");
    check(f.move("cube-1", 0) && f.undo.can_redo() && f.undo.undo_label() == "Add Cube",
        "an unchanged transform added an undo step");
}

void rename_trims_and_ignores_empty_names() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.undo.clear();
    f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("  Box  ")}});
    check(f.name("cube-1") == "Box", "name was not trimmed");
    f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("   ")}});
    check(f.name("cube-1") == "Box", "empty name changed the object");
    check(f.undo.undo() && f.name("cube-1") == "Cube 1", "undo did not restore the name");
}

void an_unchanged_name_keeps_the_redo_step() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("Box")}});
    check(f.undo.undo() && f.undo.can_redo(), "undo left nothing to redo");
    const OperatorParams same{{"object", std::string("cube-1")}, {"name", std::string(" Cube 1 ")}};
    check(f.operators.run(rename_object_operator, same) && f.undo.can_redo() && f.undo.undo_label() == "Add Cube",
        "an unchanged name added an undo step");
}

void deleting_the_selection_clears_it() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    f.selection.select("cube-1");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-2")}});
    check(f.selection.objects == Objects({"cube-1"}) && f.selection.primary == "cube-1",
        "unrelated delete cleared the selection");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    check(f.selection.empty() && f.selection.primary.empty(), "selection was not cleared");
}

void deleting_a_selected_object_prunes_it() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    f.selection.select("cube-2");
    f.selection.add("cube-1");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    check(f.selection.objects == Objects({"cube-2"}) && f.selection.primary == "cube-2",
        "the selection is not cube-2 alone with cube-2 as its primary");
}

void one_drag_moves_every_selected_object_in_one_step() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    f.undo.clear();
    f.move("cube-1", 1, 1);
    f.move("cube-2", 1, 1);
    f.move("cube-1", 2, 1);
    f.move("cube-2", 2, 1);
    check(f.transform("cube-1").translation.x == 2 && f.transform("cube-2").translation.x == 2,
        "the drag did not move both objects");
    check(f.undo.undo() && f.transform("cube-1") == Transform{} && f.transform("cube-2") == Transform{},
        "one undo did not restore both objects");
    check(!f.undo.can_undo(), "the drag was more than one undo step");
}

bool has_palette_placement(const ActionPresentation& action) {
    for (const auto& placement : action.definition.placements)
        if (placement.surface == "palette") return true;
    return false;
}

void select_all_and_clear_are_actions() {
    Fixture f(true);
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    for (const auto id : {select_all_action, clear_selection_action}) {
        const auto action = f.actions.describe(id);
        check(action && action->definition.category == "Selection" && has_palette_placement(*action),
            "a selection action is missing, outside the Selection category or off the palette");
    }
    check(f.actions.describe(select_all_action)->definition.title == "Select All" &&
        f.actions.describe(clear_selection_action)->definition.title == "Clear Selection",
        "the selection actions are misnamed");
    check(f.actions.invoke(select_all_action) && f.selection.objects == Objects({"cube-1", "cube-2"}) &&
        f.selection.primary == "cube-2", "Select All did not select cube-1 and cube-2 with cube-2 as the primary");
    check(!f.scene.tick(f.context), "the scene tick asked for another frame");
    check(f.keys.get(selection_count_key) == ContextValue{2.0}, "the selection count key is not 2 after a tick");
    check(f.actions.status(clear_selection_action).enabled && f.actions.invoke(clear_selection_action) &&
        f.selection.empty(), "Clear Selection did not clear the selection");
    f.scene.tick(f.context);
    check(f.keys.get(selection_count_key) == ContextValue{0.0}, "the selection count key is not 0 after a clear");
    f.scene.detach(f.context);
    check(!f.actions.describe(select_all_action) && !f.actions.describe(clear_selection_action) &&
        !f.keys.get(selection_count_key), "detach left the selection actions or the count key");
}

void clear_selection_is_disabled_when_empty() {
    Fixture f(true);
    f.operators.run(add_object_operator);
    f.selection.select("cube-1");
    f.scene.tick(f.context);
    check(f.actions.status(clear_selection_action).enabled, "Clear Selection is disabled with cube-1 selected");
    f.selection.clear();
    f.scene.tick(f.context);
    check(!f.actions.status(clear_selection_action).enabled, "Clear Selection is enabled with an empty selection");
    check(f.actions.status(select_all_action).enabled, "Select All is disabled");
}

void no_actions_without_a_registry() {
    Fixture f;
    check(!f.actions.describe(select_all_action) && !f.actions.describe(clear_selection_action),
        "attach registered selection actions without a registry");
    f.selection.select("cube-1");
    check(!f.scene.tick(f.context) && !f.keys.get(selection_count_key), "a tick without keys wrote a key");
}

void detach_removes_the_operators() {
    Fixture f;
    f.scene.detach(f.context);
    check(!f.actions.describe(add_object_operator) && !f.operators.run(add_object_operator), "detach left operators");
    f.scene.attach(f.context);
    check(f.actions.describe(add_object_operator) && f.operators.run(add_object_operator), "second attach failed");
}

}

int main() {
    return run_cases("scene_test.cpp", {
        {"add_creates_numbered_cubes", add_creates_numbered_cubes},
        {"add_reuses_the_smallest_free_number", add_reuses_the_smallest_free_number},
        {"delete_uses_the_context_item", delete_uses_the_context_item},
        {"delete_without_a_target_is_disabled", delete_without_a_target_is_disabled},
        {"delete_is_disabled_without_a_target_among_objects", delete_is_disabled_without_a_target_among_objects},
        {"one_gesture_is_one_undo_step", one_gesture_is_one_undo_step},
        {"set_transform_needs_a_transform", set_transform_needs_a_transform},
        {"an_unchanged_transform_keeps_the_redo_step", an_unchanged_transform_keeps_the_redo_step},
        {"rename_trims_and_ignores_empty_names", rename_trims_and_ignores_empty_names},
        {"an_unchanged_name_keeps_the_redo_step", an_unchanged_name_keeps_the_redo_step},
        {"deleting_the_selection_clears_it", deleting_the_selection_clears_it},
        {"deleting_a_selected_object_prunes_it", deleting_a_selected_object_prunes_it},
        {"one_drag_moves_every_selected_object_in_one_step", one_drag_moves_every_selected_object_in_one_step},
        {"detach_removes_the_operators", detach_removes_the_operators},
        {"select_all_and_clear_are_actions", select_all_and_clear_are_actions},
        {"clear_selection_is_disabled_when_empty", clear_selection_is_disabled_when_empty},
        {"no_actions_without_a_registry", no_actions_without_a_registry},
    });
}
