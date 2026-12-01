#include <rmlui_visual/scene.hpp>

#include "check.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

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
    // A lent registry must outlive the fixture, which detaches the scene last.
    explicit Fixture(bool services = false, const Translate* translate = nullptr, bool attach = true,
            ObjectTypes* types = nullptr) {
        if (services) {
            context.actions = &actions;
            context.keys = &keys;
            actions.use_context_keys(&keys);
        }
        context.translate = translate;
        context.types = types;
        if (attach) scene.attach(context);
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
    DocumentColor color(std::string_view object) const {
        const auto* value = document.get(object, object_color_property);
        return value ? std::get<DocumentColor>(*value) : DocumentColor{};
    }
    OperatorResult paint(const DocumentColor& color, std::string_view object = {}) {
        OperatorParams params{{"color", color}};
        if (!object.empty()) params["object"] = std::string(object);
        return operators.run(set_color_operator, params);
    }
    OperatorResult parent(std::string_view object, std::string_view parent) {
        return operators.run(set_parent_operator, {{"object", std::string(object)}, {"parent", std::string(parent)}});
    }
    // cube-1 to cube-N as roots, with no undo steps.
    void add(int count) {
        for (int i = 0; i < count; ++i) operators.run(add_object_operator);
        undo.clear();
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
    check(f.selection.objects() == Objects({"cube-1"}) && f.selection.primary() == "cube-1",
        "unrelated delete cleared the selection");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    check(f.selection.empty() && f.selection.primary().empty(), "selection was not cleared");
}

void deleting_a_selected_object_prunes_it() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    f.selection.select("cube-2");
    f.selection.add("cube-1");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    check(f.selection.objects() == Objects({"cube-2"}) && f.selection.primary() == "cube-2",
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
    check(f.actions.invoke(select_all_action) && f.selection.objects() == Objects({"cube-1", "cube-2"}) &&
        f.selection.primary() == "cube-2", "Select All did not select cube-1 and cube-2 with cube-2 as the primary");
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
    // Without the services the module still keeps the selection in step with the document.
    f.operators.run(add_object_operator);
    f.selection.select("cube-1");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    check(f.selection.empty(), "a delete without services did not prune the selection");
}

void clear_selection_without_keys_is_enabled() {
    Fixture f;
    // The host evaluates clauses against its keys but lends the module none, so nothing publishes the count.
    f.scene.detach(f.context);
    f.context.actions = &f.actions;
    f.actions.use_context_keys(&f.keys);
    f.scene.attach(f.context);
    f.operators.run(add_object_operator);
    f.selection.select("cube-1");
    check(f.actions.status(clear_selection_action).enabled, "Clear Selection is disabled without context keys");
    check(f.actions.invoke(clear_selection_action) && f.selection.empty(), "Clear Selection did not clear");
}

void a_failed_attach_registers_nothing() {
    Fixture f(true, nullptr, false);
    f.actions.add({select_all_action, "Taken", "Other"}, [] {});
    bool threw = false;
    try {
        f.scene.attach(f.context);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw, "attach did not throw for a taken action ID");
    check(!f.operators.describe(add_object_operator) && !f.operators.describe(clear_parent_operator) &&
        !f.actions.describe(clear_selection_action), "the failed attach left operators or actions");
    check(f.actions.describe(select_all_action)->definition.title == "Taken",
        "the failed attach removed the host's action");
    // No subscription remains, so a document change does not prune the selection.
    f.selection.select("ghost");
    f.document.apply(Change().create("box", cube_object_type));
    check(f.selection.contains("ghost"), "the failed attach left its document subscription");
    f.actions.remove(select_all_action);
    f.scene.attach(f.context);
    check(f.operators.describe(add_object_operator) && f.actions.describe(select_all_action),
        "attach after a failed attach did not register the module");
}

void labels_use_the_translate_callback() {
    const Translate translate = [](std::string_view english) { return "x:" + std::string(english); };
    Fixture f(true, &translate);
    const auto title = [&](std::string_view id) { return f.actions.describe(id)->definition.title; };
    check(title(select_all_action) == "x:Select All" && title(clear_selection_action) == "x:Clear Selection" &&
        f.actions.describe(select_all_action)->definition.category == "x:Selection",
        "the selection actions do not use the Translate callback");
    check(title(set_parent_operator) == "x:Set Parent" && title(clear_parent_operator) == "x:Clear Parent" &&
        title(add_object_operator) == "x:Add Cube" && title(set_color_operator) == "x:Set Color" &&
        f.actions.describe(add_object_operator)->definition.category == "x:Object",
        "the operators do not use the Translate callback");
    check(f.actions.status(set_parent_operator).disabled_reason == "x:Select the children, then the parent last." &&
        f.actions.status(clear_parent_operator).disabled_reason == "x:Select an object that has a parent." &&
        f.actions.status(delete_object_operator).disabled_reason == "x:Select an object to delete.",
        "the disabled reasons do not use the Translate callback");
    f.operators.run(add_object_operator);
    check(f.undo.undo_label() == "x:Add Cube", "the undo label does not use the Translate callback");
}

void set_parent_moves_under_the_primary_and_undoes() {
    Fixture f;
    f.add(3);
    f.move("cube-2", 2);
    f.undo.clear();
    // The children first, then the parent last, which becomes the primary.
    f.selection.select("cube-3");
    f.selection.add("cube-2");
    f.selection.add("cube-1");
    check(f.actions.status(set_parent_operator).enabled && f.actions.invoke(set_parent_operator),
        "Set Parent did not run without parameters");
    check(f.document.roots() == Objects({"cube-1"}) && f.document.children("cube-1") == Objects({"cube-2", "cube-3"}),
        "Set Parent did not move cube-2 and cube-3 under cube-1 in document order");
    check(f.transform("cube-2").translation.x == 2, "Set Parent changed the local transform");
    check(f.undo.undo_label() == "Set Parent", "the undo step is not Set Parent");
    // The objects that already are the primary's descendants are skipped, so a second run would change nothing.
    const auto again = f.operators.run(set_parent_operator);
    check(!again && again.reason == "The objects are already under the parent.",
        "a second Set Parent is not refused with its reason");
    check(f.undo.undo() && !f.undo.can_undo(), "a refused Set Parent added an undo step");
    check(f.document.roots() == Objects({"cube-1", "cube-2", "cube-3"}) && f.document.children("cube-1").empty(),
        "one undo did not restore the roots");
    // With parameters, the object moves to the end of the parent's children.
    check(f.parent("cube-1", "cube-3") && f.parent("cube-2", "cube-3") &&
        f.document.children("cube-3") == Objects({"cube-1", "cube-2"}), "Set Parent by parameters did not append");
    check(f.parent("cube-1", "cube-3") && f.document.children("cube-3") == Objects({"cube-2", "cube-1"}),
        "Set Parent by parameters did not move the object to the end");
    f.undo.clear();
    check(f.parent("cube-1", "cube-3").reason == "The objects are already under the parent." && !f.undo.can_undo(),
        "moving the last child to the end was not refused with its reason");
}

// A selected object whose ancestor moves too is carried by it, so it keeps its parent.
void parenting_carries_selected_descendants() {
    Fixture f;
    f.add(4);
    f.parent("cube-2", "cube-1");
    f.undo.clear();
    f.selection.select("cube-1");
    f.selection.add("cube-2");
    f.selection.add("cube-3");
    check(f.actions.invoke(set_parent_operator) && f.document.children("cube-3") == Objects({"cube-1"}) &&
        f.document.parent("cube-2") == "cube-1", "Set Parent did not carry cube-2 under cube-1");
    f.parent("cube-4", "cube-2");
    f.undo.clear();
    // cube-3 > cube-1 > cube-2 > cube-4: clearing cube-1 and cube-4 carries cube-4 with cube-1.
    f.selection.select("cube-4");
    f.selection.add("cube-1");
    check(f.actions.invoke(clear_parent_operator) && f.document.roots() == Objects({"cube-3", "cube-1"}) &&
        f.document.parent("cube-4") == "cube-2", "Clear Parent did not carry cube-4 with cube-1");
    check(f.undo.undo() && !f.undo.can_undo() && f.document.parent("cube-1") == "cube-3",
        "Clear Parent was not one undo step");
}

void unknown_ids_are_refused_with_reasons() {
    Fixture f;
    f.add(2);
    const OperatorParams ghost{{"object", std::string("cube-9")}};
    for (const auto id : {delete_object_operator, clear_parent_operator, set_parent_operator})
        check(f.operators.run(id, ghost).reason == "The object does not exist.",
            "an unknown object is not refused with its reason");
    check(f.operators.run(rename_object_operator, {{"object", std::string("cube-9")}, {"name", std::string("A")}})
        .reason == "The object does not exist.", "rename of an unknown object is not refused with its reason");
    check(f.operators.run(set_transform_operator, {{"object", std::string("cube-9")}, {"transform", Transform{}}})
        .reason == "The object does not exist.", "a transform of an unknown object is not refused with its reason");
    check(f.parent("cube-1", "cube-9").reason == "The parent does not exist.",
        "an unknown parent is not refused with its reason");
    // An object without a parent parameter needs a selected parent other than itself.
    const OperatorParams alone{{"object", std::string("cube-1")}};
    check(f.operators.run(set_parent_operator, alone).reason == "Set Parent needs a parent.",
        "Set Parent without any parent is not refused with its reason");
    f.selection.select("cube-1");
    check(f.operators.run(set_parent_operator, alone).reason == "Set Parent needs a parent.",
        "Set Parent with the object as the only selected parent is not refused with its reason");
    f.selection.select("cube-2");
    check(f.operators.run(set_parent_operator, alone) && f.document.parent("cube-1") == "cube-2",
        "Set Parent of an object under the selected primary did not run");
}

double point_x(const Matrix4& m, const Vec3& p) { return m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12]; }
double point_y(const Matrix4& m, const Vec3& p) { return m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13]; }
double point_z(const Matrix4& m, const Vec3& p) { return m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]; }

bool maps(const Matrix4& m, const Vec3& from, const Vec3& to) {
    constexpr double tolerance = 1e-9;
    return std::abs(point_x(m, from) - to.x) < tolerance && std::abs(point_y(m, from) - to.y) < tolerance &&
        std::abs(point_z(m, from) - to.z) < tolerance;
}

void world_matrices_compose_the_ancestors() {
    Fixture f;
    f.add(3);
    Transform a, b, c;
    a.translation = {1, 0, 0};
    b.translation = {0, 1, 0};
    b.rotation_degrees = {0, 0, 90};
    c.translation = {1, 0, 0};
    c.scale = {2, 1, 1};
    const auto set = [&](const char* object, const Transform& transform) {
        const OperatorParams params{{"object", std::string(object)}, {"transform", transform}};
        check(bool(f.operators.run(set_transform_operator, params)),
            "object.set_transform did not run");
    };
    set("cube-1", a);
    set("cube-2", b);
    set("cube-3", c);
    // Column-major with the translation in elements 12 to 14.
    const auto local = transform_matrix(c);
    check(local[12] == 1 && local[13] == 0 && local[14] == 0 && local[0] == 2 && local[5] == 1 && local[15] == 1,
        "the transform matrix is not column-major with its translation in elements 12 to 14");
    // Rotation applies X, then Y, then Z: (0, 1, 0) turns to (0, 0, 1) about X and stays there about Z.
    Transform turned;
    turned.rotation_degrees = {90, 0, 90};
    check(maps(transform_matrix(turned), {0, 1, 0}, {0, 0, 1}), "the rotation is not Rz * Ry * Rx");
    const EvaluatedView view(f.document);
    check(maps(object_world_matrix(view, "cube-3"), {0, 0, 0}, {1, 0, 0}) &&
        parent_world_matrix(view, "cube-3") == identity_matrix, "a root's world matrix is not its own");
    f.parent("cube-2", "cube-1");
    f.parent("cube-3", "cube-2");
    // cube-1 > cube-2 > cube-3, with a non-uniform scale on cube-3 and a turn on cube-2.
    const auto world = object_world_matrix(view, "cube-3");
    check(maps(world, {0, 0, 0}, {1, 2, 0}) && maps(world, {1, 0, 0}, {1, 4, 0}) && maps(world, {0, 1, 0}, {0, 2, 0}),
        "cube-3's world matrix does not compose three levels");
    check(maps(parent_world_matrix(view, "cube-3"), {1, 0, 0}, {1, 2, 0}) &&
        parent_world_matrix(view, "cube-3") == object_world_matrix(view, "cube-2"),
        "cube-3's parent world matrix is not cube-2's world matrix");
    check(object_world_matrix(view, "cube-9") == identity_matrix &&
        parent_world_matrix(view, "cube-1") == identity_matrix, "an unknown object or a root is not identity");
    const WorldMatrices worlds(view);
    check(worlds.world("cube-3") == world && worlds.parent_world("cube-3") == parent_world_matrix(view, "cube-3") &&
        worlds.world("cube-9") == identity_matrix && worlds.parent_world("cube-1") == identity_matrix,
        "the cached world matrices are not the computed ones");
}

// cube-1 holds cube-2. The provider moves cube-1 to x = 3 plus the time in flicks, and counts the view's questions
// about its revision, which the view asks on every read.
void world_matrices_read_the_view() {
    Fixture f;
    f.add(2);
    f.parent("cube-2", "cube-1");
    int asked = 0;
    EvaluatedView view(f.document);
    EvaluationProvider provider;
    provider.id = "move";
    provider.evaluate = [](const Document&, Time time, OverrideSink& sink) {
        Transform moved;
        moved.translation.x = 3 + static_cast<double>(time.flicks);
        sink.set("cube-1", object_transform_property, moved);
    };
    provider.revision = [&asked] {
        ++asked;
        return std::uint64_t(1);
    };
    view.add_provider(std::move(provider));
    check(object_world_matrix(view, "cube-2")[12] == 3 && parent_world_matrix(view, "cube-2")[12] == 3,
        "cube-2's world matrix did not read cube-1's override");
    check(object_world_matrix(EvaluatedView(f.document), "cube-2")[12] == 0,
        "a view without the provider read its override");
    WorldMatrices worlds(view);
    auto before = asked;
    const auto first = worlds.world("cube-2");
    const auto computed = asked - before;
    before = asked;
    check(worlds.world("cube-2") == first && asked - before < computed,
        "an unchanged revision did not reuse the world matrix");
    check(first == object_world_matrix(view, "cube-2"), "the cached world matrix is not the view's");
    view.set_time(Time{4});
    check(worlds.world("cube-2")[12] == 7 && worlds.parent_world("cube-2")[12] == 7,
        "a time change left the cached world matrices stale");
    check(f.move("cube-2", 1) && worlds.world("cube-2")[12] == 8, "a document change left the world matrix stale");
    check(f.transform("cube-1").translation.x == 0, "reading the view wrote the override to the document");
}

// The scene's polls and writes read stored values, so the memo keys need no evaluated revision. A value shown by a
// provider is stored when an operator writes it, and a stored value adds no step.
void scene_operators_read_stored_values() {
    Fixture f(true);
    f.add(2);
    EvaluatedView view(f.document);
    EvaluationProvider provider;
    provider.id = "drive";
    provider.evaluate = [](const Document&, Time time, OverrideSink& sink) {
        const auto t = static_cast<double>(time.flicks);
        Transform moved;
        moved.translation.x = 3 + t;
        sink.set("cube-1", object_transform_property, moved);
        sink.set("cube-1", object_color_property, DocumentColor{0.5, 0.5, t / 10, 1});
        sink.set("cube-1", object_name_property, "Driven " + std::to_string(time.flicks));
    };
    view.add_provider(std::move(provider));
    f.context.evaluated = &view;
    // Each call reselects the same objects, so the selection's revision changes and every memoized poll recomputes:
    // a poll that read driven values would answer differently at another time.
    const auto statuses = [&] {
        f.selection.clear();
        f.selection.replace({"cube-1", "cube-2"}, "cube-2");
        std::vector<std::string> found;
        for (const auto id : {add_object_operator, delete_object_operator, set_transform_operator,
                 rename_object_operator, set_parent_operator, clear_parent_operator, set_color_operator}) {
            const auto status = f.actions.status(id);
            found.push_back((status.enabled ? "on " : "off ") + status.disabled_reason);
        }
        return found;
    };
    const auto at_zero = statuses();
    view.set_time(Time{5});
    check(statuses() == at_zero, "a poll changed with the evaluated time");
    f.context.evaluated = nullptr;
    check(statuses() == at_zero, "a poll changed without the evaluated view");
    f.context.evaluated = &view;
    const auto shown = [&](std::string_view property) { return *view.get("cube-1", property); };
    const auto transform = std::get<Transform>(shown(object_transform_property));
    const auto color = std::get<DocumentColor>(shown(object_color_property));
    const auto name = std::get<std::string>(shown(object_name_property));
    const OperatorParams object{{"object", std::string("cube-1")}};
    auto with = [&](const char* parameter, DocumentValue value) {
        auto params = object;
        params[parameter] = std::move(value);
        return params;
    };
    check(f.operators.run(set_transform_operator, with("transform", Transform{})) && !f.undo.can_undo(),
        "the stored transform added a step");
    check(f.operators.run(set_transform_operator, with("transform", transform)) && f.transform("cube-1") == transform,
        "the shown transform was not stored");
    check(f.operators.run(set_color_operator, with("color", color)) && f.color("cube-1") == color,
        "the shown color was not stored");
    check(f.operators.run(rename_object_operator, with("name", name)) && f.name("cube-1") == name,
        "the shown name was not stored");
    check(f.undo.undo() && f.undo.undo() && f.undo.undo() && !f.undo.can_undo(), "the writes were not three steps");
}

void parent_cycle_is_disabled_with_a_reason() {
    Fixture f;
    f.add(2);
    f.selection.select("cube-1");
    const auto alone = f.actions.status(set_parent_operator);
    check(!alone.enabled && alone.disabled_reason == "Select the children, then the parent last.",
        "Set Parent with one selected object is not disabled with its reason");
    check(bool(f.parent("cube-2", "cube-1")), "cube-2 did not move under cube-1");
    f.undo.clear();
    // cube-1 is the selected child and cube-2, its own child, the parent.
    f.selection.add("cube-2");
    const auto cycle = f.actions.status(set_parent_operator);
    check(!cycle.enabled && cycle.disabled_reason == "An object cannot become a child of its own descendant.",
        "Set Parent onto a descendant is not disabled with its reason");
    const auto refused = f.operators.run(set_parent_operator);
    check(!refused && refused.reason == "An object cannot become a child of its own descendant.",
        "Set Parent onto a descendant ran");
    check(!f.parent("cube-1", "cube-2") && !f.parent("cube-1", "cube-1"), "a cycle by parameters ran");
    check(f.document.parent("cube-2") == "cube-1" && f.document.roots() == Objects({"cube-1"}) && !f.undo.can_undo(),
        "a refused Set Parent changed the document");
}

void delete_skips_selected_descendants() {
    Fixture f;
    f.add(3);
    f.move("cube-2", 2);
    f.parent("cube-2", "cube-1");
    f.undo.clear();
    f.selection.select("cube-1");
    f.selection.add("cube-2");
    // The palette's context names the primary as its item.
    ActionContext palette;
    palette.item = std::string(f.selection.primary());
    const auto result = f.operators.run(delete_object_operator, {}, palette);
    check(result.done && f.document.objects() == Objects({"cube-3"}), "delete did not remove cube-1 and its child");
    check(f.undo.undo() && !f.undo.can_undo(), "the delete was not one undo step");
    check(f.document.roots() == Objects({"cube-1", "cube-3"}) && f.document.children("cube-1") == Objects({"cube-2"}),
        "undo did not restore cube-2 under cube-1");
    check(f.transform("cube-2").translation.x == 2, "undo did not restore cube-2's transform");
    // An item outside the selection is deleted alone, as VS Code's lists act on an unselected row.
    f.selection.select("cube-3");
    ActionContext other;
    other.item = "cube-2";
    check(f.actions.invoke(delete_object_operator, other) && !f.document.contains("cube-2") &&
        f.document.contains("cube-3"), "delete of an unselected item touched the selection");
}

void clear_parent_moves_to_the_roots() {
    Fixture f;
    f.add(4);
    f.parent("cube-2", "cube-1");
    f.parent("cube-3", "cube-1");
    f.undo.clear();
    f.selection.select("cube-1");
    const auto none = f.actions.status(clear_parent_operator);
    check(!none.enabled && none.disabled_reason == "Select an object that has a parent.",
        "Clear Parent without a parented object is not disabled with its reason");
    f.selection.select("cube-3");
    f.selection.add("cube-2");
    f.selection.add("cube-4");
    check(f.actions.invoke(clear_parent_operator) &&
        f.document.roots() == Objects({"cube-1", "cube-4", "cube-2", "cube-3"}) &&
        f.document.children("cube-1").empty(), "Clear Parent did not move cube-2 and cube-3 to the end of the roots");
    check(f.undo.undo() && !f.undo.can_undo() && f.document.children("cube-1") == Objects({"cube-2", "cube-3"}),
        "Clear Parent was not one undo step");
    check(f.operators.run(clear_parent_operator, {{"object", std::string("cube-2")}}) &&
        f.document.roots().back() == "cube-2" && f.document.children("cube-1") == Objects({"cube-3"}),
        "Clear Parent by parameter did not move cube-2 to the roots");
}

std::size_t depth_of(const Document& document, std::string_view object) {
    std::size_t depth = 1;
    for (auto at = document.parent(object); !at.empty(); at = document.parent(at)) ++depth;
    return depth;
}

// A move that would nest an object past document_max_depth is refused through the poll and the run, counting the
// moved subtree's height, so Document::apply never throws from a palette or menu run.
void set_parent_stops_at_the_depth_cap() {
    Fixture f;
    f.add(3);
    f.parent("cube-3", "cube-2");
    const auto link = [](std::size_t depth) { return "link-" + std::to_string(depth); };
    // link-1 > link-2 > ... > link-255, one level short of the cap.
    Change chain;
    chain.create(link(1), cube_object_type);
    for (std::size_t depth = 2; depth < document_max_depth; ++depth)
        chain.create_child(link(depth - 1), link(depth), cube_object_type);
    f.document.apply(chain);
    f.undo.clear();
    const auto deepest = link(document_max_depth - 1);
    const auto reason = "The hierarchy cannot be deeper than " + std::to_string(document_max_depth) + " levels.";
    const auto revision = f.document.revision();
    // cube-2 itself would land at the cap, but its child cube-3 one past it.
    const auto refused = f.parent("cube-2", deepest);
    check(!refused && refused.reason == reason, "a move past the depth cap is not refused with its reason");
    check(f.document.revision() == revision && f.document.parent("cube-2").empty() && !f.undo.can_undo(),
        "a refused move past the depth cap changed the document or recorded an undo step");
    // Without parameters: cube-2 first, then the deepest link as the primary.
    f.selection.select("cube-2");
    f.selection.add(deepest);
    const auto status = f.actions.status(set_parent_operator);
    check(!status.enabled && status.disabled_reason == reason,
        "Set Parent past the depth cap is not disabled with its reason");
    check(!f.actions.invoke(set_parent_operator) && f.document.revision() == revision && !f.undo.can_undo(),
        "Set Parent past the depth cap ran from the palette");
    // Exactly at the cap succeeds: cube-1 under the deepest link, and cube-3 at the cap under cube-2.
    check(f.parent("cube-1", deepest) && depth_of(f.document, "cube-1") == document_max_depth,
        "a move to exactly the depth cap was refused");
    check(f.parent("cube-2", link(document_max_depth - 2)) && depth_of(f.document, "cube-3") == document_max_depth,
        "a subtree that reaches exactly the depth cap was refused");
    check(f.undo.undo_label() == "Set Parent", "a move to the depth cap is not a Set Parent step");
    // Nothing goes below an object at the cap.
    f.undo.clear();
    const auto below = f.parent("cube-3", "cube-1");
    check(!below && below.reason == reason && f.document.parent("cube-3") == "cube-2" && !f.undo.can_undo(),
        "a move under an object at the depth cap is not refused with its reason");
}

constexpr DocumentColor red{1, 0, 0, 1};

// Color is not inherited, so a selected object whose ancestor is selected too is colored as well.
void set_color_on_the_selection_is_one_step() {
    Fixture f;
    f.add(3);
    f.parent("cube-2", "cube-1");
    f.undo.clear();
    check(f.color("cube-1") == default_object_color && f.color("cube-2") == default_object_color &&
        f.color("cube-3") == default_object_color, "a new cube does not have the default object color");
    f.selection.select("cube-2");
    f.selection.add("cube-1");
    const auto status = f.actions.status(set_color_operator);
    check(!status.enabled && status.disabled_reason == "The parameter color is required.",
        "Set Color without a color is not disabled with its reason");
    // Set Color and Rename Object are on the palette, where a prompt asks for the color or the name.
    check(has_palette_placement(*f.actions.describe(set_color_operator)) &&
        has_palette_placement(*f.actions.describe(rename_object_operator)),
        "Set Color or Rename Object is not on the palette");
    check(bool(f.paint(red)) && f.color("cube-1") == red && f.color("cube-2") == red &&
        f.color("cube-3") == default_object_color, "Set Color did not color the selected parent and child alone");
    check(f.undo.undo_label() == "Set Color", "the undo step is not Set Color");
    check(f.undo.undo() && !f.undo.can_undo() && f.color("cube-1") == default_object_color &&
        f.color("cube-2") == default_object_color, "one undo did not restore both colors");
    // An "object" parameter colors that object alone.
    check(f.paint(red, "cube-3") && f.color("cube-3") == red && f.color("cube-1") == default_object_color,
        "Set Color with an object parameter did not color that object alone");
    check(f.paint(red, "cube-9").reason == "The object does not exist.",
        "Set Color of an unknown object is not refused with its reason");
    f.selection.clear();
    const auto none = f.paint(red);
    check(!none && none.reason == "Select an object.", "Set Color without a target is not refused with its reason");
}

void equal_color_adds_no_step() {
    Fixture f;
    f.add(2);
    check(f.paint(red, "cube-1") && f.undo.undo() && f.undo.can_redo(), "undo left nothing to redo");
    const auto revision = f.document.revision();
    check(f.paint(default_object_color, "cube-1") && f.undo.can_redo() && !f.undo.can_undo() &&
        f.document.revision() == revision, "an equal color added an undo step");
    f.selection.select("cube-1");
    f.selection.add("cube-2");
    check(f.paint(default_object_color) && f.undo.can_redo() && !f.undo.can_undo() &&
        f.document.revision() == revision, "an equal color on the selection added an undo step");
    // Only the objects whose color differs change.
    check(f.paint(red, "cube-2") && f.paint(red) && f.undo.undo() && f.color("cube-1") == default_object_color &&
        f.color("cube-2") == red, "a selection with one equal color did not change the other alone");
}

// A document holding a non-finite number cannot be saved, so the polls of Set Color and Set Transform refuse one
// with a reason, which the run result carries.
void non_finite_numbers_are_refused() {
    Fixture f;
    f.add(1);
    const auto revision = f.document.revision();
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    for (const auto& color : {DocumentColor{nan, 0, 0, 1}, DocumentColor{0, inf, 0, 1}, DocumentColor{0, 0, -inf, 1},
             DocumentColor{0, 0, 0, nan}}) {
        const auto result = f.paint(color, "cube-1");
        check(!result && result.reason == "A color must hold finite numbers.",
            "a non-finite color is not refused with its reason");
    }
    f.selection.select("cube-1");
    check(f.paint({nan, 0, 0, 1}).reason == "A color must hold finite numbers.",
        "a non-finite color on the selection is not refused");
    for (int component = 0; component < 9; ++component) {
        Transform transform;
        Vec3* groups[] = {&transform.translation, &transform.rotation_degrees, &transform.scale};
        auto& group = *groups[component / 3];
        (component % 3 == 0 ? group.x : component % 3 == 1 ? group.y : group.z) = component % 2 ? inf : nan;
        const OperatorParams params{{"object", std::string("cube-1")}, {"transform", transform}};
        const auto result = f.operators.run(set_transform_operator, params);
        check(!result && result.reason == "A transform must hold finite numbers.",
            "a non-finite transform is not refused with its reason");
    }
    check(f.document.revision() == revision && !f.undo.can_undo() && f.color("cube-1") == default_object_color &&
        f.transform("cube-1") == Transform{}, "a refused non-finite number changed the document");
}

struct Declared {
    std::string name;
    ParameterType type;
    bool required;
};

void operators_are_described() {
    Fixture f;
    const std::vector<std::pair<const char*, std::vector<Declared>>> expected{
        {add_object_operator, {{"name", ParameterType::String, false}}},
        {delete_object_operator, {{"object", ParameterType::String, false}}},
        {set_transform_operator, {{"object", ParameterType::String, false},
            {"transform", ParameterType::Transform, true}, {"gesture", ParameterType::Integer, false}}},
        {rename_object_operator, {{"object", ParameterType::String, false}, {"name", ParameterType::String, true}}},
        {set_parent_operator, {{"object", ParameterType::String, false}, {"parent", ParameterType::String, false}}},
        {clear_parent_operator, {{"object", ParameterType::String, false}}},
        {set_color_operator, {{"object", ParameterType::String, false}, {"color", ParameterType::Color, true}}},
    };
    for (const auto& [id, parameters] : expected) {
        const auto described = f.operators.describe(id);
        check(described && described->declared, "a scene operator is not declared");
        check(described->description.size() > 1 && described->description.back() == '.',
            "a scene operator's description is not a sentence");
        check(described->parameters.size() == parameters.size(), "a scene operator declares other parameters");
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            const auto& parameter = described->parameters[i];
            check(parameter.name == parameters[i].name && parameter.type == parameters[i].type &&
                parameter.required == parameters[i].required && !parameter.initial && parameter.choices.empty(),
                "a scene operator parameter has the wrong name, type or required flag");
            check(parameter.description.size() > 1 && parameter.description.back() == '.',
                "a scene operator parameter's description is not a sentence");
        }
    }
    const auto rename = f.operators.describe("object.rename");
    check(rename->parameters[1].name == "name" && rename->parameters[1].required &&
        !rename->parameters[1].description.empty(), "object.rename does not declare name as required");
    check(!f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"title", std::string("A")}}),
        "object.rename accepted an undeclared parameter");
}

void detach_removes_the_operators() {
    Fixture f;
    f.scene.detach(f.context);
    check(!f.actions.describe(add_object_operator) && !f.operators.run(add_object_operator), "detach left operators");
    f.scene.attach(f.context);
    check(f.actions.describe(add_object_operator) && f.operators.run(add_object_operator), "second attach failed");
}

// A poll without parameters is remembered, so a change of the selection, the document or the context item must each
// give a new answer.
void remembered_polls_follow_the_selection_document_and_item() {
    Fixture f(true);
    f.add(3);
    const auto enabled = [&](std::string_view id, const ActionContext& context = {}) {
        return f.actions.status(id, context).enabled;
    };
    // Set Color's action needs a prompt for its color to be enabled, and a palette polls it without one.
    f.operators.set_prompt([](std::string_view, const ActionContext&) {});
    const auto colorable = [&](const ActionContext& context = {}) { return enabled(set_color_operator, context); };
    check(!enabled(delete_object_operator) && !enabled(set_parent_operator) && !enabled(clear_parent_operator) &&
        !colorable(), "the polls were enabled without a selection");
    f.selection.replace({"cube-1", "cube-2"});
    check(enabled(delete_object_operator) && enabled(set_parent_operator) && !enabled(clear_parent_operator) &&
        colorable(), "the polls missed the selection");
    check(bool(f.operators.run(set_parent_operator)), "Set Parent did not run");
    check(!enabled(set_parent_operator) && enabled(clear_parent_operator), "the polls missed the parenting");
    check(f.undo.undo() && enabled(set_parent_operator) && !enabled(clear_parent_operator),
        "the polls missed the undo");
    ActionContext third;
    third.item = "cube-3";
    f.selection.clear();
    check(enabled(delete_object_operator, third) && !enabled(delete_object_operator),
        "Delete's poll missed the context item");
    check(colorable(third) && !colorable(),
        "Set Color's poll missed the context item");
    check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-3")}})) &&
        !enabled(delete_object_operator, third), "Delete's poll missed the removal of its item");
    check(!colorable(third), "Set Color's poll missed the removal of its item");
    ActionContext first;
    first.item = "cube-1";
    check(enabled(delete_object_operator, first) && colorable(first),
        "Delete or Set Color was disabled for cube-1");
    f.document.replace(Document());
    check(!enabled(delete_object_operator, first), "Delete's poll missed the replace");
    check(!colorable(first), "Set Color's poll missed the replace");
}

// cube-1, then seq-1 holding track-1, which holds cube-2, with sequences shown and tracks hidden.
void add_a_sequence(Fixture& f, ObjectTypes& types) {
    Change change;
    change.create("cube-1", cube_object_type).create("seq-1", "sequence").create_child("seq-1", "track-1", "track")
        .create_child("track-1", "cube-2", cube_object_type);
    f.document.apply(change);
    types.add("sequence", {"Sequence", true});
    types.add("track", {"Track", false});
}

void select_all_selects_shown_objects() {
    ObjectTypes types;
    Fixture f(true, nullptr, true, &types);
    add_a_sequence(f, types);
    check(f.actions.invoke(select_all_action) && f.selection.objects() == Objects({"cube-1", "seq-1"}) &&
        f.selection.primary() == "seq-1", "Select All did not select only cube-1 and seq-1");
    types.remove("track");
    check(f.actions.invoke(select_all_action) &&
        f.selection.objects() == Objects({"cube-1", "seq-1", "track-1", "cube-2"}),
        "Select All did not follow the registry");
}

void the_scene_registers_cubes_while_attached() {
    ObjectTypes types;
    Fixture f(true, nullptr, true, &types);
    const auto* cube = types.find(cube_object_type);
    check(cube && cube->label == "Cube" && cube->outliner, "attach did not register the shown Cube type");
    f.scene.detach(f.context);
    check(!types.find(cube_object_type), "detach left the cube type");
    // A taken type is a contract violation, and the failed attach leaves the host's registration alone.
    types.add(cube_object_type, {"Box", false});
    bool threw = false;
    try {
        f.scene.attach(f.context);
    } catch (const std::invalid_argument& error) {
        threw = std::string(error.what()) == "Duplicate object type: cube";
    }
    check(threw && !f.operators.describe(add_object_operator) && !f.actions.describe(select_all_action),
        "attach over a taken cube type did not throw, or it left operators or actions");
    check(types.find(cube_object_type)->label == "Box", "the failed attach changed the host's cube type");
    types.remove(cube_object_type);
    f.scene.attach(f.context);
    check(types.find(cube_object_type)->label == "Cube", "attach after a failed attach did not register cubes");
}

// A hidden type filters only what the Outliner lists, what Select All selects and which parents Set Parent takes. The
// operators act on hidden objects, so a change of the registry that keeps every type spatial leaves Delete's and
// Clear Parent's answers as they were.
void operators_act_on_hidden_objects() {
    ObjectTypes types;
    Fixture f(true, nullptr, true, &types);
    add_a_sequence(f, types);
    f.selection.select("track-1");
    check(f.actions.status(delete_object_operator).enabled && f.actions.status(clear_parent_operator).enabled,
        "the polls refused the hidden track-1");
    types.remove("track");
    types.add("key", {"Key", false});
    check(f.actions.status(delete_object_operator).enabled && f.actions.status(clear_parent_operator).enabled,
        "a registry change altered the polls");
    // Delete carries the hidden descendants with their shown parent, and one undo brings them all back.
    types.add("track", {"Track", false});
    f.selection.select("seq-1");
    check(f.actions.invoke(delete_object_operator) && f.document.objects() == Objects({"cube-1"}) &&
        f.selection.empty(), "Delete did not remove seq-1 with its hidden descendants");
    check(f.undo.undo() && f.document.objects() == Objects({"cube-1", "seq-1", "track-1", "cube-2"}),
        "undo did not restore seq-1 and its hidden descendants");
}

void deleting_an_animated_cube_undoes_whole() {
    Fixture f;
    f.add(1);
    f.document.apply(Change().create("seq", "sequence").create_child("seq", "chan", "channel",
        {{"target", Ref{"cube-1"}}}));                // setup outside undo, as Fixture::add clears undo
    f.selection.select("cube-1");
    check(bool(f.operators.run(delete_object_operator)), "Delete refused an animated cube");
    check(!f.document.contains("chan"), "the channel outlived its cube");
    check(f.undo.undo() && f.document.referrers("cube-1").size() == 1, "undo");
    check(f.undo.redo() && f.undo.undo() && f.document.contains("chan"), "redo then undo");
}

// A hidden referrer of a hidden descendant goes with the deleted parent in one step, wherever it sits, and a selected
// referrer leaves the selection.
void delete_takes_the_referrers_of_hidden_descendants() {
    ObjectTypes types;
    Fixture f(true, nullptr, true, &types);
    types.add("key", {"Key", false});
    types.add("channel", {"Channel", false});
    f.add(2);
    f.document.apply(Change().create_child("cube-1", "key-1", "key").create("seq", "sequence")
        .create_child("seq", "chan", "channel", {{"target", Ref{"key-1"}}})
        .create_child("cube-2", "pin", "key", {{"on", Ref{"chan"}}}));
    f.selection.select("pin");
    const OperatorParams cube{{"object", std::string("cube-1")}};
    check(f.operators.poll(delete_object_operator, cube) && f.operators.run(delete_object_operator, cube),
        "Delete refused cube-1");
    check(f.document.objects() == Objects({"cube-2", "seq"}) && f.selection.empty(),
        "Delete did not take the channel and the key that refers to it");
    check(f.undo.undo() && !f.undo.can_undo() &&
        f.document.objects() == Objects({"cube-1", "key-1", "cube-2", "pin", "seq", "chan"}),
        "one undo did not restore everything");
}

// A scene object under a hidden parent would leave the Outliner, so Set Parent refuses a parent whose type or any
// ancestor's type the registry hides, and its remembered poll follows the registry.
void set_parent_refuses_a_hidden_parent() {
    const Translate translate = [](std::string_view english) { return "x:" + std::string(english); };
    ObjectTypes types;
    Fixture f(true, &translate, true, &types);
    add_a_sequence(f, types);
    f.document.apply(Change().create("cube-3", cube_object_type));
    const std::string hidden = "x:An object cannot go under a parent that the Outliner hides.";
    for (const char* parent : {"track-1", "cube-2"}) {
        check(f.operators.poll(set_parent_operator, {{"object", std::string("cube-1")},
            {"parent", std::string(parent)}}).reason == hidden, "the poll took a hidden parent");
        const auto refused = f.parent("cube-1", parent);
        check(!refused && refused.reason == hidden, "Set Parent moved an object under a hidden parent");
    }
    check(f.document.roots() == Objects({"cube-1", "seq-1", "cube-3"}) && !f.undo.can_undo(),
        "a refused Set Parent changed the document");
    f.selection.replace({"cube-1", "cube-2"}, "cube-2");
    const auto status = f.actions.status(set_parent_operator);
    check(!status.enabled && status.disabled_reason == hidden, "Set Parent under a hidden primary is enabled");
    types.remove("track");
    check(f.actions.status(set_parent_operator).enabled, "the remembered poll missed the registry's change");
    types.remove("sequence");
    types.add("sequence", {"Sequence", false});
    check(f.actions.status(set_parent_operator).disabled_reason == hidden,
        "the remembered poll missed a hidden ancestor");
    types.remove("sequence");
    check(f.actions.invoke(set_parent_operator) && f.document.parent("cube-1") == "cube-2",
        "Set Parent did not move cube-1 under the shown cube-2");
    check(bool(f.parent("cube-3", "seq-1")), "Set Parent refused a shown parent");
}

// Set Parent reads ModuleContext::types when it polls and runs, as Select All does, so a registry the host lends after
// attach hides parents too.
void set_parent_reads_a_registry_lent_after_attach() {
    ObjectTypes types;
    Fixture f(true);
    f.context.types = &types;
    add_a_sequence(f, types);
    const std::string hidden = "An object cannot go under a parent that the Outliner hides.";
    const auto refused = f.parent("cube-1", "track-1");
    check(!refused && refused.reason == hidden, "Set Parent took a hidden parent of a registry lent after attach");
    f.selection.replace({"cube-1", "cube-2"}, "cube-2");
    check(f.actions.status(set_parent_operator).disabled_reason == hidden,
        "the remembered poll missed a registry lent after attach");
    check(f.actions.invoke(select_all_action) && f.selection.objects() == Objects({"cube-1", "seq-1"}),
        "Select All did not read the registry lent after attach");
    f.context.types = nullptr;
    check(bool(f.parent("cube-1", "track-1")), "Set Parent kept reading a registry the host took back");
}

// A type registered non-spatial has no transform, color or parent in the scene: the spatial operators skip it in the
// selection and refuse it by name, while Delete and Rename act on it.
void spatial_operators_skip_or_refuse_other_types() {
    ObjectTypes types;
    types.add("sequence", {"Sequence", true, false});
    Fixture f(true, nullptr, true, &types);
    f.add(1);
    f.document.apply(Change().create("sequence-1", "sequence"));
    f.selection.replace({"cube-1", "sequence-1"});
    check(bool(f.operators.run(set_color_operator, {{"color", DocumentColor{1, 0, 0, 1}}})), "Set Color refused");
    check(!f.document.get("sequence-1", object_color_property), "the sequence got a color");
    check(f.color("cube-1") == DocumentColor{1, 0, 0, 1} && f.undo.undo() && !f.undo.can_undo() &&
        f.color("cube-1") == default_object_color, "Set Color on the rest was not one undo step");
    check(f.operators.run(set_transform_operator, {{"object", std::string("sequence-1")},
        {"transform", Transform{}}}).reason == "The object has no transform.", "transform");
    check(f.operators.run(set_color_operator, {{"object", std::string("sequence-1")},
        {"color", DocumentColor{}}}).reason == "The object has no color.", "color");
    check(f.operators.run(set_parent_operator, {{"object", std::string("cube-1")},
        {"parent", std::string("sequence-1")}}).reason == "Only scene objects can be parents.", "parent");
    check(f.operators.run(set_parent_operator, {{"object", std::string("sequence-1")},
        {"parent", std::string("cube-1")}}).reason == "Only scene objects can be parented.", "child");
    check(!f.undo.can_undo() && f.document.roots() == Objects({"cube-1", "sequence-1"}),
        "a refused run changed the document");
    // The context item alone is skipped the same way.
    ActionContext item;
    item.item = "sequence-1";
    check(f.operators.poll(set_transform_operator, {{"transform", Transform{}}}, item).reason == "Select an object.",
        "Set Transform took a non-spatial context item");
    item.item = "cube-1";
    check(bool(f.operators.poll(set_transform_operator, {{"transform", Transform{}}}, item)),
        "Set Transform refused a spatial context item");
    // The registry refuses a poll without the required color, so the poll passes one. The action's status polls
    // without parameters through the remembered answer and shows its refusal; only an enabled status needs a prompt.
    f.selection.select("sequence-1");
    check(f.operators.poll(set_color_operator, {{"color", DocumentColor{1, 0, 0, 1}}}).reason == "Select an object.",
        "a lone sequence");
    check(f.actions.status(set_color_operator).disabled_reason == "Select an object.", "a lone sequence's status");
    check(f.actions.invoke(select_all_action) && f.selection.objects() == Objects({"cube-1", "sequence-1"}),
        "Select All did not select the shown sequence");
    check(bool(f.operators.run(rename_object_operator, {{"object", std::string("sequence-1")},
        {"name", std::string("Shot")}})) && f.name("sequence-1") == "Shot", "Rename refused the sequence");
    f.selection.select("sequence-1");
    check(bool(f.operators.run(delete_object_operator)) && !f.document.contains("sequence-1"), "Delete");
}

// Set Parent's selection runs skip non-spatial children, refuse a selection whose every child is non-spatial and refuse
// a non-spatial primary, and Clear Parent skips non-spatial members and refuses a non-spatial "object".
void parenting_skips_or_refuses_other_types() {
    ObjectTypes types;
    types.add("sequence", {"Sequence", true, false});
    Fixture f(true, nullptr, true, &types);
    f.add(2);
    f.document.apply(Change().create("sequence-1", "sequence").create_child("cube-2", "sequence-2", "sequence"));
    f.selection.replace({"cube-1", "sequence-1"}, "sequence-1");
    check(f.actions.status(set_parent_operator).disabled_reason == "Only scene objects can be parents.",
        "Set Parent took a non-spatial primary");
    check(f.operators.run(set_parent_operator, {{"object", std::string("cube-1")}}).reason ==
        "Only scene objects can be parents.", "Set Parent with an object took a non-spatial primary");
    f.selection.replace({"sequence-1", "cube-2"}, "cube-2");
    check(f.actions.status(set_parent_operator).disabled_reason == "Only scene objects can be parented.",
        "Set Parent took a non-spatial child");
    f.selection.select("cube-2");
    check(f.actions.status(set_parent_operator).disabled_reason == "Select the children, then the parent last.",
        "Set Parent without children did not ask for them");
    f.selection.replace({"sequence-1", "cube-1", "cube-2"}, "cube-2");
    check(f.actions.invoke(set_parent_operator) && f.document.parent("cube-1") == "cube-2" &&
        f.document.parent("sequence-1").empty(), "Set Parent did not move only the spatial child");
    f.selection.replace({"sequence-2", "cube-1"});
    check(f.actions.invoke(clear_parent_operator) && f.document.parent("cube-1").empty() &&
        f.document.parent("sequence-2") == "cube-2", "Clear Parent did not move only the spatial member");
    f.selection.select("sequence-2");
    check(f.actions.status(clear_parent_operator).disabled_reason == "Select an object that has a parent.",
        "Clear Parent took a non-spatial member");
    const auto named = f.operators.run(clear_parent_operator, {{"object", std::string("sequence-2")}});
    check(!named && named.reason == "Only scene objects can be parented." &&
        f.document.parent("sequence-2") == "cube-2", "Clear Parent took a non-spatial object by name");
}

// The timeline registers its tracks hidden and non-spatial. A track is refused as a parent for being non-spatial,
// before its hiddenness is asked; a spatial parent under a hidden track is refused for being hidden.
void set_parent_refuses_a_non_spatial_parent_before_a_hidden_one() {
    ObjectTypes types;
    types.add("track", {"Track", false, false});
    Fixture f(true, nullptr, true, &types);
    f.add(1);
    f.document.apply(Change().create("seq-1", "sequence").create_child("seq-1", "track-1", "track")
        .create_child("track-1", "cube-2", cube_object_type));
    check(f.parent("cube-1", "track-1").reason == "Only scene objects can be parents.",
        "a hidden non-spatial track was not refused as a non-spatial parent");
    check(f.parent("cube-1", "cube-2").reason == "An object cannot go under a parent that the Outliner hides.",
        "a spatial parent under a hidden track was not refused as hidden");
    check(f.document.parent("cube-1").empty() && !f.undo.can_undo(), "a refused Set Parent changed the document");
}

// A document may already hold a scene object under a non-spatial one. The carry rule counts spatial members only, so
// a selected non-spatial ancestor carries nothing: the spatial operators act on the object itself, and Delete, which
// acts on every type, still removes it with its ancestor.
void a_non_spatial_ancestor_carries_nothing() {
    ObjectTypes types;
    types.add("sequence", {"Sequence", true, false});
    Fixture f(true, nullptr, true, &types);
    f.add(1);
    f.document.apply(Change().create_child("cube-1", "sequence-1", "sequence")
        .create_child("sequence-1", "cube-2", cube_object_type).create("cube-3", cube_object_type));
    f.selection.replace({"sequence-1", "cube-2"});
    check(f.actions.invoke(clear_parent_operator) && f.document.parent("cube-2").empty() &&
        f.document.parent("sequence-1") == "cube-1", "Clear Parent did not move the cube alone out of the sequence");
    check(f.undo.undo() && f.document.parent("cube-2") == "sequence-1", "undo");
    check(bool(f.paint({0, 1, 0, 1})) && f.color("cube-2") == DocumentColor{0, 1, 0, 1} &&
        !f.document.get("sequence-1", object_color_property), "Set Color skipped the cube under the sequence");
    f.selection.replace({"sequence-1", "cube-2", "cube-3"});
    check(f.actions.invoke(set_parent_operator) && f.document.parent("cube-2") == "cube-3" &&
        f.document.parent("sequence-1") == "cube-1", "Set Parent did not move the cube alone out of the sequence");
    check(f.undo.undo() && f.move("cube-2", 5) && f.transform("cube-2").translation.x == 5,
        "Set Transform refused a cube under a sequence");
    f.selection.replace({"sequence-1", "cube-2"});
    check(f.actions.invoke(delete_object_operator) && f.document.objects() == Objects({"cube-1", "cube-3"}),
        "Delete did not carry the cube with its sequence");
}

// The polls that skip non-spatial objects remember their answer with the registry's revision, so a registration that
// makes a selected type non-spatial changes their status while the document and the selection stay the same.
void remembered_polls_follow_the_spatial_types() {
    ObjectTypes types;
    Fixture f(true, nullptr, true, &types);
    // Set Color's action needs a prompt for its color to be enabled, and a palette polls it without one.
    f.operators.set_prompt([](std::string_view, const ActionContext&) {});
    f.add(1);
    f.document.apply(Change().create_child("cube-1", "sequence-1", "sequence").create("sequence-2", "sequence"));
    const auto status = [&](std::string_view id) { return f.actions.status(id); };
    f.selection.replace({"sequence-1", "sequence-2"});
    check(status(set_color_operator).enabled && status(clear_parent_operator).enabled,
        "Set Color or Clear Parent refused spatial sequences");
    const auto document = f.document.revision();
    const auto selection = f.selection.revision();
    types.add("sequence", {"Sequence", true, false});
    check(status(set_color_operator).disabled_reason == "Select an object.",
        "Set Color's remembered poll missed the registry");
    check(status(clear_parent_operator).disabled_reason == "Select an object that has a parent.",
        "Clear Parent's remembered poll missed the registry");
    types.remove("sequence");
    check(status(set_color_operator).enabled && status(clear_parent_operator).enabled,
        "Set Color or Clear Parent missed the registry's removal");
    f.selection.replace({"sequence-2", "cube-1"});
    check(status(set_parent_operator).enabled, "Set Parent refused a spatial sequence");
    types.add("sequence", {"Sequence", true, false});
    check(status(set_parent_operator).disabled_reason == "Only scene objects can be parented.",
        "Set Parent's remembered poll missed the registry");
    ActionContext item;
    item.item = "sequence-2";
    const OperatorParams transform{{"transform", Transform{}}};
    check(f.operators.poll(set_transform_operator, transform, item).reason == "Select an object.",
        "Set Transform's poll missed the registry");
    types.remove("sequence");
    check(bool(f.operators.poll(set_transform_operator, transform, item)), "Set Transform missed the removal");
    check(f.document.revision() == document && f.selection.revision() != selection,
        "the setup changed the document");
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
        {"clear_selection_without_keys_is_enabled", clear_selection_without_keys_is_enabled},
        {"a_failed_attach_registers_nothing", a_failed_attach_registers_nothing},
        {"labels_use_the_translate_callback", labels_use_the_translate_callback},
        {"set_parent_moves_under_the_primary_and_undoes", set_parent_moves_under_the_primary_and_undoes},
        {"parent_cycle_is_disabled_with_a_reason", parent_cycle_is_disabled_with_a_reason},
        {"delete_skips_selected_descendants", delete_skips_selected_descendants},
        {"clear_parent_moves_to_the_roots", clear_parent_moves_to_the_roots},
        {"operators_are_described", operators_are_described},
        {"parenting_carries_selected_descendants", parenting_carries_selected_descendants},
        {"unknown_ids_are_refused_with_reasons", unknown_ids_are_refused_with_reasons},
        {"world_matrices_compose_the_ancestors", world_matrices_compose_the_ancestors},
        {"world_matrices_read_the_view", world_matrices_read_the_view},
        {"scene_operators_read_stored_values", scene_operators_read_stored_values},
        {"set_parent_stops_at_the_depth_cap", set_parent_stops_at_the_depth_cap},
        {"set_color_on_the_selection_is_one_step", set_color_on_the_selection_is_one_step},
        {"equal_color_adds_no_step", equal_color_adds_no_step},
        {"non_finite_numbers_are_refused", non_finite_numbers_are_refused},
        {"remembered_polls_follow_the_selection_document_and_item",
            remembered_polls_follow_the_selection_document_and_item},
        {"select_all_selects_shown_objects", select_all_selects_shown_objects},
        {"the_scene_registers_cubes_while_attached", the_scene_registers_cubes_while_attached},
        {"operators_act_on_hidden_objects", operators_act_on_hidden_objects},
        {"deleting_an_animated_cube_undoes_whole", deleting_an_animated_cube_undoes_whole},
        {"delete_takes_the_referrers_of_hidden_descendants", delete_takes_the_referrers_of_hidden_descendants},
        {"set_parent_refuses_a_hidden_parent", set_parent_refuses_a_hidden_parent},
        {"set_parent_reads_a_registry_lent_after_attach", set_parent_reads_a_registry_lent_after_attach},
        {"spatial_operators_skip_or_refuse_other_types", spatial_operators_skip_or_refuse_other_types},
        {"parenting_skips_or_refuses_other_types", parenting_skips_or_refuses_other_types},
        {"set_parent_refuses_a_non_spatial_parent_before_a_hidden_one",
            set_parent_refuses_a_non_spatial_parent_before_a_hidden_one},
        {"a_non_spatial_ancestor_carries_nothing", a_non_spatial_ancestor_carries_nothing},
        {"remembered_polls_follow_the_spatial_types", remembered_polls_follow_the_spatial_types},
    });
}
