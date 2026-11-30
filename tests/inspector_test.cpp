#include <rmlui_visual/inspector.hpp>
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

    Fixture() { scene.attach(context); }
    ~Fixture() { scene.detach(context); }

    Transform transform(std::string_view object) const {
        return std::get<Transform>(*document.get(object, object_transform_property));
    }
    std::string name(std::string_view object) const {
        return std::get<std::string>(*document.get(object, object_name_property));
    }
};

const PropertyField* find_field(const std::vector<PropertyField>& fields, std::string_view id) {
    for (const auto& candidate : fields)
        if (candidate.id == id) return &candidate;
    return nullptr;
}

void outliner_lists_objects_in_creation_order() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    f.operators.run(add_object_operator);
    f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("Box")}});
    const auto snapshot = outliner_snapshot(f.document);
    check(snapshot.id == outliner_view && snapshot.state == CollectionState::Ready, "outliner is not ready");
    check(snapshot.rows.size() == 2, "outliner does not have two rows");
    check(snapshot.rows[0].id == "cube-2" && snapshot.rows[0].title == "Cube 2" && snapshot.rows[0].detail == "cube",
        "first row is wrong");
    check(snapshot.rows[1].id == "cube-1" && snapshot.rows[1].title == "Box" && snapshot.rows[1].detail == "cube",
        "second row is wrong");
}

void outliner_offers_add_cube_when_empty() {
    Fixture f;
    const auto snapshot = outliner_snapshot(f.document);
    check(snapshot.state == CollectionState::Empty && snapshot.message == "No objects yet.", "empty state is wrong");
    check(snapshot.empty_action && snapshot.empty_action->id == add_object_operator &&
            snapshot.empty_action->label == "Add Cube" && snapshot.empty_action->enabled,
        "empty action is wrong");
}

void fields_show_the_object_transform() {
    Fixture f;
    f.operators.run(add_object_operator);
    Transform moved;
    moved.translation = {1.5, 0, -2};
    moved.rotation_degrees = {0, 90, 0};
    moved.scale = {2, 2, 2};
    f.operators.run(set_transform_operator, {{"object", std::string("cube-1")}, {"transform", moved}});
    const auto fields = property_fields(f.document, "cube-1");
    check(fields.size() == 10, "form does not have ten fields");
    check(fields[0].id == "inspector-name" && fields[0].label == "Name" && fields[0].kind == PropertyKind::Text &&
            fields[0].draft == "Cube 1",
        "name field is wrong");
    const auto* x = find_field(fields, "inspector-location-x");
    const auto* y = find_field(fields, "inspector-rotation-y");
    const auto* z = find_field(fields, "inspector-scale-z");
    check(x && x->draft == "1.5" && x->label == "Location X" && x->kind == PropertyKind::Real, "location x is wrong");
    check(y && y->draft == "90" && y->label == "Rotation Y", "rotation y is wrong");
    check(z && z->draft == "2" && z->label == "Scale Z", "scale z is wrong");
    const auto* range = std::get_if<SettingRange>(&z->range);
    check(range && range->minimum == 0.001 && range->maximum == 1000, "scale range is wrong");
    check(std::holds_alternative<std::monostate>(x->range), "location has a range");
}

void fields_for_a_missing_object_are_empty() {
    Fixture f;
    check(property_fields(f.document, "cube-9").empty(), "A missing object produced fields");
}

void commit_renames_and_moves() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(set_transform_operator,
        {{"object", std::string("cube-1")}, {"transform", Transform{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}}});
    check(commit_property(f.operators, f.document, "cube-1", "inspector-name", "Box"), "rename failed");
    check(f.name("cube-1") == "Box", "name did not change");
    check(commit_property(f.operators, f.document, "cube-1", "inspector-location-x", "2.5"), "move failed");
    const auto moved = f.transform("cube-1");
    check(moved.translation == Vec3{2.5, 2, 3} && moved.rotation_degrees == Vec3{4, 5, 6} &&
            moved.scale == Vec3{7, 8, 9},
        "move changed other components");
    check(f.undo.undo() && f.transform("cube-1").translation.x == 1, "move was not one undo step");
    check(f.undo.undo() && f.name("cube-1") == "Cube 1", "rename was not one undo step");
}

void commit_rejects_invalid_drafts() {
    Fixture f;
    f.operators.run(add_object_operator);
    const auto before = f.transform("cube-1");
    check(!commit_property(f.operators, f.document, "cube-1", "inspector-location-x", "abc"), "abc was accepted");
    check(!commit_property(f.operators, f.document, "cube-1", "inspector-scale-x", "0"), "zero scale was accepted");
    check(!commit_property(f.operators, f.document, "cube-1", "inspector-unknown", "1"), "unknown field was accepted");
    check(!commit_property(f.operators, f.document, "cube-9", "inspector-location-x", "1"), "missing object accepted");
    check(f.transform("cube-1") == before && f.name("cube-1") == "Cube 1", "document changed");
}

void attach_without_content_contributes_only_the_outliner() {
    Fixture f;
    InspectorModule inspector;
    inspector.attach(f.context);
    check(f.layout.has_view(outliner_view) && !f.layout.has_view(properties_view), "wrong views after attach");
    inspector.detach(f.context);
    check(!f.layout.has_view(outliner_view) && !f.layout.has_view(properties_view), "views remain after detach");
    inspector.attach(f.context);
    check(f.layout.has_view(outliner_view), "second attach failed");
    inspector.detach(f.context);
}

}

int main() {
    return run_cases("inspector_test.cpp", {
        {"outliner_lists_objects_in_creation_order", outliner_lists_objects_in_creation_order},
        {"outliner_offers_add_cube_when_empty", outliner_offers_add_cube_when_empty},
        {"fields_show_the_object_transform", fields_show_the_object_transform},
        {"fields_for_a_missing_object_are_empty", fields_for_a_missing_object_are_empty},
        {"commit_renames_and_moves", commit_renames_and_moves},
        {"commit_rejects_invalid_drafts", commit_rejects_invalid_drafts},
        {"attach_without_content_contributes_only_the_outliner", attach_without_content_contributes_only_the_outliner},
    });
}
