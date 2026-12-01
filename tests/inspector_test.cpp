#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/refusal_queue.hpp>
#include <rmlui_visual/scene.hpp>

#include "check.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

using namespace rmlui_visual;

namespace {

struct Fixture {
    Document document;
    UndoStack undo{document};
    EvaluatedView view{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;

    // A lent registry must outlive the fixture, which detaches the scene last.
    explicit Fixture(ObjectTypes* types = nullptr) {
        context.types = types;
        scene.attach(context);
    }
    ~Fixture() { scene.detach(context); }

    // Adds cube-1 to cube-<count> with object.add and leaves no undo step, as for a document just opened.
    void add(int count) {
        for (int i = 0; i < count; ++i) check(bool(operators.run(add_object_operator)), "object.add failed");
        undo.clear();
    }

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

Selection selected(std::vector<std::string> objects) {
    Selection selection;
    for (auto& object : objects) selection.add(std::move(object));
    return selection;
}

const PropertyComponent* find_component(const std::vector<PropertyField>& fields, std::string_view id,
        std::string_view suffix) {
    const auto* field = find_field(fields, id);
    if (!field) return nullptr;
    for (const auto& candidate : field->components)
        if (candidate.suffix == suffix) return &candidate;
    return nullptr;
}

void fields_show_the_object_transform() {
    Fixture f;
    f.operators.run(add_object_operator);
    Transform moved;
    moved.translation = {1.5, 0, -2};
    moved.rotation_degrees = {0, 90, 0};
    moved.scale = {2, 2, 2};
    f.operators.run(set_transform_operator, {{"object", std::string("cube-1")}, {"transform", moved}});
    const auto fields = property_fields(f.view, selected({"cube-1"}));
    check(fields.size() == 5, "form does not have five fields");
    check(fields[0].id == "inspector-name" && fields[0].label == "Name" && fields[0].kind == PropertyKind::Text &&
            fields[0].draft == "Cube 1" && fields[0].enabled,
        "name field is wrong");
    check(fields[1].id == "inspector-location" && fields[2].id == "inspector-rotation" &&
        fields[3].id == "inspector-scale" && fields[4].id == "inspector-color", "fields are not in form order");
    const auto* location = find_field(fields, "inspector-location");
    check(location->kind == PropertyKind::Vector && location->label == "Location" &&
        location->components.size() == 3, "location is not a vector with three components");
    const auto* x = find_component(fields, "inspector-location", "x");
    const auto* y = find_component(fields, "inspector-rotation", "y");
    const auto* z = find_component(fields, "inspector-scale", "z");
    check(x && x->draft == "1.5" && x->label == "X" && x->placeholder.empty(), "location x is wrong");
    check(y && y->draft == "90" && y->label == "Y", "rotation y is wrong");
    check(z && z->draft == "2" && z->label == "Z", "scale z is wrong");
    const auto* range = std::get_if<SettingRange>(&find_field(fields, "inspector-scale")->range);
    check(range && range->minimum == 0.001 && range->maximum == 1000, "scale range is wrong");
    check(std::holds_alternative<std::monostate>(location->range), "location has a range");
    const auto* color = find_field(fields, "inspector-color");
    check(color->kind == PropertyKind::Color && color->label == "Color" && color->draft == "#C7C7C7FF",
        "color field does not show the default color");
}

void fields_for_a_missing_object_are_empty() {
    Fixture f;
    check(property_fields(f.view, selected({"cube-9"})).empty(), "A missing object produced fields");
    check(property_fields(f.view, Selection()).empty(), "An empty selection produced fields");
}

void commit_renames_and_moves() {
    Fixture f;
    f.operators.run(add_object_operator);
    f.operators.run(set_transform_operator,
        {{"object", std::string("cube-1")}, {"transform", Transform{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}}});
    const auto one = selected({"cube-1"});
    check(bool(commit_property(f.operators, f.view, one, "inspector-name", "Box")), "rename failed");
    check(f.name("cube-1") == "Box", "name did not change");
    check(bool(commit_property(f.operators, f.view, one, "inspector-location-x", "2.5")), "move failed");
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
    const auto one = selected({"cube-1"});
    check(!commit_property(f.operators, f.view, one, "inspector-location-x", "abc"), "abc was accepted");
    check(!commit_property(f.operators, f.view, one, "inspector-scale-x", "0"), "zero scale was accepted");
    check(!commit_property(f.operators, f.view, one, "inspector-unknown", "1"), "unknown field was accepted");
    check(!commit_property(f.operators, f.view, one, "inspector-location", "1"), "a whole vector was accepted");
    check(!commit_property(f.operators, f.view, one, "inspector-color", "red"), "a color name was accepted");
    check(!commit_property(f.operators, f.view, one, "inspector-name", "  "), "a blank name was accepted");
    check(!commit_property(f.operators, f.view, selected({"cube-9"}), "inspector-location-x", "1"),
        "missing object accepted");
    check(!commit_property(f.operators, f.view, Selection(), "inspector-location-x", "1"),
        "empty selection accepted");
    check(f.transform("cube-1") == before && f.name("cube-1") == "Cube 1", "document changed");
}

// A refused commit says why in a full sentence: the field's validation, the operator's reason or the selection.
void refused_commits_give_their_reason() {
    Fixture f;
    f.operators.run(add_object_operator);
    const auto one = selected({"cube-1"});
    const auto reason = [&](const Selection& selection, std::string_view control, std::string_view draft) {
        const auto result = commit_property(f.operators, f.view, selection, control, draft);
        check(!result, "the commit was not refused");
        return result.reason;
    };
    check(reason(one, "inspector-location-x", "abc") == "Enter a finite number.", "abc gave another reason");
    check(reason(one, "inspector-color", "red") == "Enter a color as #RRGGBB or #RRGGBBAA.", "red gave another reason");
    check(reason(one, "inspector-name", "  ") == "Type a name.", "a blank name gave another reason");
    check(reason(Selection(), "inspector-location-x", "1") == "Select an object.", "no selection gave another reason");
    check(reason(one, "inspector-unknown", "1") == "The field does not exist.", "an unknown field gave another reason");
    check(reason(one, "inspector-scale-x", "0") == "Enter a number from 0.001 to 1000.",
        "a zero scale gave another reason");
    f.operators.remove(rename_object_operator);
    f.operators.add({rename_object_operator, "Rename Object", "Object"},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); },
        [](const Document&, const OperatorParams&, const ActionContext&) {
            ActionStatus status;
            status.enabled = false;
            status.disabled_reason = "The object is locked.";
            return status;
        });
    check(reason(one, "inspector-name", "Box") == "The object is locked.", "the operator's reason was dropped");
    const Translate translate = [](std::string_view english) { return "~" + std::string(english); };
    check(commit_property(f.operators, f.view, Selection(), "inspector-name", "Box", &translate).reason ==
        "~Select an object.", "the reason was not translated");
}

// Two cubes, cube-1 at x = 1 and cube-2 at x = 2, both selected with cube-2 as the primary.
void add_two_apart(Fixture& f) {
    f.operators.run(add_object_operator);
    f.operators.run(add_object_operator);
    f.operators.run(set_transform_operator,
        {{"object", std::string("cube-1")}, {"transform", Transform{{1, 0, 3}, {10, 0, 0}, {1, 1, 1}}}});
    f.operators.run(set_transform_operator,
        {{"object", std::string("cube-2")}, {"transform", Transform{{2, 0, 4}, {20, 0, 0}, {2, 2, 2}}}});
    f.selection = selected({"cube-1", "cube-2"});
}

void mixed_values_show_the_placeholder() {
    Fixture f;
    add_two_apart(f);
    const auto fields = property_fields(f.view, f.selection);
    const auto* x = find_component(fields, "inspector-location", "x");
    const auto* y = find_component(fields, "inspector-location", "y");
    check(x && x->draft.empty() && x->placeholder == "Mixed", "differing x values do not show Mixed");
    check(y && y->draft == "0" && y->placeholder.empty(), "a shared y value does not show 0");
    const auto* color = find_field(fields, "inspector-color");
    check(color && color->draft == "#C7C7C7FF" && color->placeholder.empty(), "a shared color is not shown");
    f.operators.run(set_color_operator, {{"object", std::string("cube-1")}, {"color", DocumentColor{1, 0, 0, 1}}});
    const auto recolored = property_fields(f.view, f.selection);
    const auto* mixed = find_field(recolored, "inspector-color");
    check(mixed && mixed->draft.empty() && mixed->placeholder == "Mixed", "differing colors do not show Mixed");
}

void one_commit_edits_every_selected_object_in_one_step() {
    Fixture f;
    add_two_apart(f);
    const auto first = f.transform("cube-1"), second = f.transform("cube-2");
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "5")), "commit failed");
    check(f.transform("cube-1") == Transform{{5, 0, 3}, {10, 0, 0}, {1, 1, 1}} &&
        f.transform("cube-2") == Transform{{5, 0, 4}, {20, 0, 0}, {2, 2, 2}},
        "the commit did not set x on both objects alone");
    check(f.undo.undo_label() == "Set Transform", "the step is not labelled Set Transform");
    // The same value again changes nothing and records no step.
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "5")), "a repeat failed");
    check(f.undo.undo() && f.transform("cube-1") == first && f.transform("cube-2") == second,
        "one undo did not restore both objects");
    check(f.undo.redo() && f.transform("cube-1").translation.x == 5 && f.transform("cube-2").translation.x == 5,
        "one redo did not move both objects again");
}

void commit_skips_a_removed_member() {
    Fixture f;
    add_two_apart(f);
    const auto stale = f.selection;
    check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-2")}})) &&
        !f.document.contains("cube-2"), "cube-2 was not deleted");
    check(bool(commit_property(f.operators, f.view, stale, "inspector-location-x", "5")),
        "the commit on a stale selection failed");
    check(f.transform("cube-1").translation.x == 5 && !f.document.contains("cube-2"),
        "the commit did not change cube-1 alone");
    check(property_fields(f.view, stale)[0].enabled, "a stale selection of one object disables the name");
    check(f.undo.undo() && f.transform("cube-1").translation.x == 1 && !f.document.contains("cube-2"),
        "undo did not restore cube-1 alone");
}

void name_is_disabled_for_several_objects() {
    Fixture f;
    add_two_apart(f);
    const auto fields = property_fields(f.view, f.selection);
    check(fields[0].id == "inspector-name" && !fields[0].enabled && fields[0].draft.empty() &&
        fields[0].placeholder == "Multiple objects", "the name is not disabled with Multiple objects");
    check(!commit_property(f.operators, f.view, f.selection, "inspector-name", "Box") &&
        f.name("cube-1") == "Cube 1" && f.name("cube-2") == "Cube 2", "the disabled name renamed an object");
    const auto one = property_fields(f.view, selected({"cube-2"}));
    check(one[0].enabled && one[0].draft == "Cube 2" && one[0].placeholder.empty(), "one object disables the name");
}

void color_commit_sets_every_selected_object() {
    Fixture f;
    add_two_apart(f);
    const auto color = [&](std::string_view object) {
        return std::get<DocumentColor>(*f.document.get(object, object_color_property));
    };
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-color", "#ff000080")), "commit failed");
    const DocumentColor expected{1, 0, 0, 128 / 255.0};
    check(color("cube-1") == expected && color("cube-2") == expected, "the color is not on both objects");
    check(find_field(property_fields(f.view, f.selection), "inspector-color")->draft == "#FF000080",
        "the field does not show the committed color");
    check(f.undo.undo_label() == "Set Color", "the step is not labelled Set Color");
    check(f.undo.undo() && color("cube-1") == default_object_color && color("cube-2") == default_object_color,
        "one undo did not restore both colors");
}

void parent(Fixture& f, std::string object, std::string parent);

DocumentColor stored_color(const Fixture& f, std::string_view object) {
    return std::get<DocumentColor>(*f.document.get(object, object_color_property));
}

// The default color (0.78) and #C7C7C7FF (199 / 255) differ as doubles but read the same, so the form shows that
// text and not Mixed.
void colors_that_read_the_same_are_not_mixed() {
    Fixture f;
    add_two_apart(f);
    check(bool(f.operators.run(set_color_operator,
        {{"object", std::string("cube-1")}, {"color", *parse_color("#C7C7C7FF")}})), "recolor failed");
    check(stored_color(f, "cube-1") != stored_color(f, "cube-2"), "the stored colors do not differ");
    const auto fields = property_fields(f.view, f.selection);
    const auto* color = find_field(fields, "inspector-color");
    check(color && color->draft == "#C7C7C7FF" && color->placeholder.empty(),
        "colors that read the same show Mixed");
}

// A member whose operator refuses makes the whole commit do nothing.
void a_refused_member_changes_nothing() {
    Fixture f;
    add_two_apart(f);
    check(f.operators.remove(set_color_operator), "object.set_color was not registered");
    f.operators.add({set_color_operator, "Set Color", "Object"},
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            Change change;
            change.set(std::get<std::string>(params.at("object")), object_color_property, params.at("color"));
            return change;
        },
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            ActionStatus status;
            status.enabled = std::get<std::string>(params.at("object")) != "cube-2";
            status.disabled_reason = "The object is locked.";
            return status;
        });
    const auto state = f.undo.state();
    check(!commit_property(f.operators, f.view, f.selection, "inspector-color", "#FF0000FF"),
        "a commit with a refusing member succeeded");
    check(stored_color(f, "cube-1") == default_object_color && stored_color(f, "cube-2") == default_object_color &&
        f.undo.state() == state, "a commit with a refusing member changed the document or the undo state");
}

void a_value_shared_with_one_member_changes_the_others() {
    Fixture f;
    add_two_apart(f);
    const auto state = f.undo.state();
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "1")), "commit failed");
    check(f.transform("cube-1").translation.x == 1 && f.transform("cube-2").translation == Vec3{1, 0, 4},
        "x = 1 did not reach cube-2");
    check(f.undo.undo() && f.undo.state() == state && f.transform("cube-2").translation.x == 2,
        "the commit was not one undo step");
}

void a_removed_primary_falls_back_to_the_last_remaining_object() {
    Fixture f;
    add_two_apart(f);
    f.operators.run(add_object_operator);
    // cube-3 differs from cube-1 in x.
    f.operators.run(set_transform_operator,
        {{"object", std::string("cube-3")}, {"transform", Transform{{7, 0, 5}, {30, 0, 0}, {3, 3, 3}}}});
    f.selection = selected({"cube-1", "cube-3", "cube-2"});
    const auto stale = f.selection;
    check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-2")}})), "delete failed");
    const auto fields = property_fields(f.view, stale);
    check(!fields.empty() && !fields[0].enabled && find_component(fields, "inspector-location", "x")->placeholder ==
        "Mixed", "the remaining two objects do not show their differing x");
    check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-3")}})), "delete failed");
    const auto one = property_fields(f.view, stale);
    check(one[0].enabled && one[0].draft == "Cube 1" && find_component(one, "inspector-location", "x")->draft == "1",
        "the form does not show cube-1, the last remaining object");
}

void a_parent_and_its_child_each_get_the_local_value() {
    Fixture f;
    add_two_apart(f);
    parent(f, "cube-2", "cube-1");
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "5")), "commit failed");
    check(f.transform("cube-1").translation.x == 5 && f.transform("cube-2").translation.x == 5 &&
        f.document.parent("cube-2") == "cube-1", "the parent and the child do not both hold the local x = 5");
    check(object_world_matrix(f.view, "cube-2")[12] == 10, "the child's world x is not its parent's plus its own");
}

void an_unchanged_color_commit_records_no_step() {
    Fixture f;
    add_two_apart(f);
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-color", "#FF0000FF")), "commit failed");
    const auto state = f.undo.state();
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-color", "#ff0000")), "a repeat failed");
    check(f.undo.state() == state, "an unchanged color recorded a step");
    check(f.undo.undo() && stored_color(f, "cube-1") == default_object_color &&
        stored_color(f, "cube-2") == default_object_color, "one undo did not restore both default colors");
}

void translate_reaches_the_new_labels() {
    Fixture f;
    add_two_apart(f);
    const Translate upper = [](std::string_view english) {
        std::string text(english);
        for (auto& c : text)
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        return text;
    };
    const auto fields = property_fields(f.view, f.selection, &upper);
    check(find_component(fields, "inspector-location", "x")->placeholder == "MIXED", "Mixed was not translated");
    check(fields[0].placeholder == "MULTIPLE OBJECTS" && fields[0].label == "NAME",
        "the name's labels were not translated");
    check(find_field(fields, "inspector-location")->label == "LOCATION" &&
        find_field(fields, "inspector-color")->label == "COLOR", "the field labels were not translated");
}

void driven_edits_refuse_at_any_time() {
    Fixture f;
    f.add(1);
    double x = 3;
    EvaluationProvider provider;
    provider.id = "drive";
    provider.evaluate = [&x](const Document&, Time, OverrideSink& sink) {
        Transform t;
        t.translation.x = x;
        sink.set("cube-1", object_transform_property, t);
    };
    f.view.add_provider(provider);
    f.selection.select("cube-1");
    check(property_fields(f.view, f.selection)[1].components[0].draft == "3",
        "the field does not show the evaluated value");
    for (const std::int64_t t : {0, 10, -10}) {
        f.view.set_time(Time{t});
        x = double(t);
        const auto result = commit_property(f.operators, f.view, f.selection, "inspector-location-x", "8");
        check(!result && result.reason == "The property is animated. Edit its keys instead.", "a driven edit ran");
    }
    check(!f.undo.can_undo(), "a refused edit left a step");
}

void an_undriven_commit_ignores_the_time() {
    Fixture f;
    f.add(1);
    f.selection.select("cube-1");
    const auto shown = property_fields(f.view, f.selection);
    f.view.set_time(Time{1000});                          // the time moves between showing and committing
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "2")), "refused");
    check(f.transform("cube-1").translation.x == 2 && f.transform("cube-1").scale == Vec3{1, 1, 1}, "value");
}

// Drives cube-1's location x to x and its location y to 9, building the transform from the stored one, as channels of
// two components do, and its color to red. Its commit operator for the transform is commit; it has none for the color.
EvaluationProvider driving_cube_1(const double& x, std::string commit = {}) {
    EvaluationProvider provider;
    provider.id = "drive";
    provider.evaluate = [&x](const Document& document, Time, OverrideSink& sink) {
        auto transform = std::get<Transform>(*document.get("cube-1", object_transform_property));
        transform.translation.x = x;
        transform.translation.y = 9;
        sink.set("cube-1", object_transform_property, transform);
        sink.set("cube-1", object_color_property, DocumentColor{1, 0, 0, 1});
    };
    if (!commit.empty()) {
        provider.commit_operator = [commit](std::string_view property) {
            return property == object_transform_property ? commit : std::string();
        };
    }
    return provider;
}

void fields_show_the_evaluated_values() {
    Fixture f;
    add_two_apart(f);
    double x = 2;
    f.view.add_provider(driving_cube_1(x));
    auto fields = property_fields(f.view, f.selection);
    check(find_component(fields, "inspector-location", "x")->draft == "2",
        "an x that the view shows equal on both objects is not shared");
    check(find_component(fields, "inspector-location", "y")->placeholder == "Mixed" &&
        find_field(fields, "inspector-color")->placeholder == "Mixed", "a driven y or color is not Mixed");
    x = 7;
    f.view.set_time(Time{1});
    fields = property_fields(f.view, f.selection);
    check(find_component(fields, "inspector-location", "x")->placeholder == "Mixed",
        "the fields did not follow the view to its new time");
    const auto one = property_fields(f.view, selected({"cube-1"}));
    check(find_component(one, "inspector-location", "x")->draft == "7" &&
        find_component(one, "inspector-location", "y")->draft == "9" &&
        find_component(one, "inspector-location", "z")->draft == "3" &&
        find_field(one, "inspector-color")->draft == "#FF0000FF", "cube-1 does not show its evaluated values");
    check(f.transform("cube-1").translation == Vec3{1, 0, 3}, "showing evaluated values changed the document");
}

// A driven property's edit goes to the driver's commit operator with the whole value the field shows, the typed
// component replaced, and the view's time; a stored property's edit sets the typed component of the stored value and
// keeps its other stored components. Both are one step.
void a_driven_commit_runs_the_drivers_commit_operator() {
    Fixture f;
    add_two_apart(f);
    double x = 5;
    f.view.add_provider(driving_cube_1(x, "check.key_transform"));
    f.view.set_time(Time{42});
    std::vector<OperatorParams> keyed;
    f.operators.add(OperatorDefinition({"check.key_transform", "Key Transform", "Object"}, "Keys a transform.",
            {{"object", "The object.", ParameterType::String, true},
                {"transform", "The transform.", ParameterType::Transform, true},
                {"time", "The time.", ParameterType::Time, true}}),
        [&keyed](const Document&, const OperatorParams& params, const ActionContext&) {
            keyed.push_back(params);
            Change change;
            change.set(std::get<std::string>(params.at("object")), object_transform_property, params.at("transform"));
            return change;
        });
    const auto state = f.undo.state();
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "8")), "the commit failed");
    check(keyed.size() == 1 && std::get<std::string>(keyed[0].at("object")) == "cube-1" &&
        std::get<Transform>(keyed[0].at("transform")) == Transform{{8, 9, 3}, {10, 0, 0}, {1, 1, 1}} &&
        std::get<Time>(keyed[0].at("time")) == Time{42},
        "the commit operator did not get the typed x, the shown y and z, and the time");
    check(f.transform("cube-2") == Transform{{8, 0, 4}, {20, 0, 0}, {2, 2, 2}},
        "the stored object did not keep its stored y and z");
    check(f.undo.undo() && f.undo.state() == state && f.transform("cube-1").translation == Vec3{1, 0, 3} &&
        f.transform("cube-2").translation == Vec3{2, 0, 4}, "the commit was not one undo step");
    const auto color = commit_property(f.operators, f.view, f.selection, "inspector-color", "#00FF00");
    check(!color && color.reason == "The property is animated. Edit its keys instead." && f.undo.state() == state &&
        stored_color(f, "cube-2") == default_object_color,
        "a color without a commit operator was not refused for every object");
}

// The driver's commit operator may throw. The exception reaches the caller, which guards it as the pane does, and
// nothing changes.
void a_throwing_commit_operator_changes_nothing() {
    Fixture f;
    f.add(1);
    f.selection.select("cube-1");
    double x = 0;
    auto provider = driving_cube_1(x);
    provider.commit_operator = [](std::string_view) -> std::string { throw std::runtime_error("No keys here"); };
    f.view.add_provider(std::move(provider));
    const auto state = f.undo.state();
    const auto result = run_guarded(f.operators,
        [&] { return commit_property(f.operators, f.view, f.selection, "inspector-location-x", "4"); });
    check(!result && result.error == "No keys here" && f.undo.state() == state &&
        f.transform("cube-1").translation.x == 0, "a throwing commit operator was not refused unchanged");
}

// cube-1 at x = 1 in red and sequence-1, named "Shot 1", of a type registered non-spatial, which the scene's operators
// read too. The fields and commits of a transform or a color cover the spatial objects alone.
void properties_show_spatial_fields_for_spatial_objects() {
    ObjectTypes types;
    types.add("sequence", {"Sequence", true, false});
    Fixture f(&types);
    f.add(1);
    f.operators.run(set_transform_operator, {{"object", std::string("cube-1")},
        {"transform", Transform{{1, 0, 0}, {0, 0, 0}, {1, 1, 1}}}});
    f.operators.run(set_color_operator, {{"object", std::string("cube-1")}, {"color", DocumentColor{1, 0, 0, 1}}});
    f.document.apply(Change().create("sequence-1", "sequence", {{object_name_property, std::string("Shot 1")}}));
    f.undo.clear();
    const auto sequence_only = selected({"sequence-1"});
    const auto both = selected({"cube-1", "sequence-1"});
    const auto alone = property_fields(f.view, sequence_only, nullptr, &types);
    check(alone.size() == 1, "a sequence shows transform fields");
    check(alone[0].id == "inspector-name" && alone[0].enabled && alone[0].draft == "Shot 1",
        "a sequence does not show its name");
    // The primary is the sequence, so the values come from the last spatial object.
    const auto fields = property_fields(f.view, both, nullptr, &types);
    check(fields.size() == 5 && !fields[0].enabled && fields[0].placeholder == "Multiple objects",
        "a cube and a sequence do not show the transform and color, or one name");
    check(find_component(fields, "inspector-location", "x")->draft == "1" &&
        find_component(fields, "inspector-scale", "x")->draft == "1" &&
        find_field(fields, "inspector-color")->draft == "#FF0000FF", "the fields did not show cube-1 alone");
    // Without a registry every object is spatial, as before.
    const auto untyped = property_fields(f.view, both);
    check(property_fields(f.view, sequence_only).size() == 5 &&
        find_component(untyped, "inspector-location", "x")->placeholder == "Mixed" &&
        find_field(untyped, "inspector-color")->placeholder == "Mixed",
        "without a registry the sequence did not count as spatial");
    const auto state = f.undo.state();
    check(bool(commit_property(f.operators, f.view, both, "inspector-location-x", "2", nullptr, &types)) &&
        !f.document.get("sequence-1", object_transform_property), "the commit wrote the sequence");
    check(f.transform("cube-1").translation.x == 2 && f.undo.undo() && f.undo.state() == state &&
        f.transform("cube-1").translation.x == 1, "the commit was not one undo step on cube-1");
    check(bool(commit_property(f.operators, f.view, both, "inspector-color", "#00FF00", nullptr, &types)) &&
        stored_color(f, "cube-1") == DocumentColor{0, 1, 0, 1} && !f.document.get("sequence-1", object_color_property),
        "the color commit did not color cube-1 alone");
    const auto missing = commit_property(f.operators, f.view, sequence_only, "inspector-location-x", "2", nullptr,
        &types);
    check(!missing && missing.reason == "The field does not exist.", "a sequence took a location commit");
    check(bool(commit_property(f.operators, f.view, sequence_only, "inspector-name", "Shot 2", nullptr, &types)) &&
        f.name("sequence-1") == "Shot 2", "the sequence was not renamed");
}

// A driver of a non-spatial object's transform or color never sees a commit, so it neither shows in the fields nor
// refuses the edit of the spatial objects beside it.
void driven_routing_covers_the_spatial_objects() {
    ObjectTypes types;
    types.add("sequence", {"Sequence", true, false});
    Fixture f(&types);
    f.add(1);
    const Transform stored;
    f.document.apply(Change().create("sequence-1", "sequence",
        {{object_transform_property, stored}, {object_color_property, default_object_color}}));
    EvaluationProvider provider;
    provider.id = "drive";
    provider.evaluate = [](const Document&, Time, OverrideSink& sink) {
        sink.set("sequence-1", object_transform_property, Transform{{7, 0, 0}, {0, 0, 0}, {1, 1, 1}});
        sink.set("sequence-1", object_color_property, DocumentColor{1, 0, 0, 1});
    };
    f.view.add_provider(provider);
    const auto both = selected({"cube-1", "sequence-1"});
    const auto fields = property_fields(f.view, both, nullptr, &types);
    check(find_component(fields, "inspector-location", "x")->draft == "0" &&
        find_field(fields, "inspector-color")->draft == "#C7C7C7FF", "the fields showed the driven sequence");
    check(bool(commit_property(f.operators, f.view, both, "inspector-location-x", "3", nullptr, &types)) &&
        bool(commit_property(f.operators, f.view, both, "inspector-color", "#0000FF", nullptr, &types)),
        "the driven sequence refused the commit");
    check(f.transform("cube-1").translation.x == 3 && stored_color(f, "cube-1") == DocumentColor{0, 0, 1, 1} &&
        f.transform("sequence-1") == stored && stored_color(f, "sequence-1") == default_object_color,
        "the commits did not reach cube-1 alone");
    const auto refused = commit_property(f.operators, f.view, both, "inspector-location-x", "4");
    check(!refused && refused.reason == "The property is animated. Edit its keys instead." &&
        f.transform("cube-1").translation.x == 3, "without a registry the driven sequence did not refuse the edit");
}

// Properties refreshes after every time change while the time plays, so a refresh costs what the selected objects
// hold, not the document: one selected cube among n and among 8n objects, constant against linear, a bound of 3. The
// sizes take turns, so both see the same machine; each keeps its fastest of five runs.
void fields_cost_what_the_selection_holds() {
    using Seconds = std::chrono::duration<double>;
    struct Setup {
        Fixture f;
        std::int64_t time = 0;
        explicit Setup(int n) {
            Change change;
            for (int i = 1; i <= n; ++i) {
                change.create("cube-" + std::to_string(i), "cube",
                    {{object_name_property, "Cube " + std::to_string(i)}, {object_transform_property, Transform()},
                        {object_color_property, default_object_color}});
            }
            f.document.apply(change);
            f.selection.select("cube-" + std::to_string(n / 2));
        }
        Seconds run(int refreshes) {
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < refreshes; ++i) {
                f.view.set_time(Time{++time});
                check(property_fields(f.view, f.selection).size() == 5, "the form lost a field");
            }
            return Seconds(std::chrono::steady_clock::now() - start);
        }
    };
    constexpr int n = 2000, refreshes = 5000;
    auto small = std::make_unique<Setup>(n), large = std::make_unique<Setup>(8 * n);
    auto fast_small = small->run(refreshes), fast_large = large->run(refreshes);
    for (int i = 0; i < 4; ++i) {
        fast_small = std::min(fast_small, small->run(refreshes));
        fast_large = std::min(fast_large, large->run(refreshes));
    }
    check(fast_small.count() >= 0.002, "the small run is too short to time");
    check(fast_large / fast_small < 3, "a refresh grows with the document");
}

using Objects = std::vector<std::string>;

CollectionInteraction row_click(std::string row, bool ctrl = false, bool shift = false) {
    CollectionInteraction interaction;
    interaction.row = std::move(row);
    interaction.ctrl = ctrl;
    interaction.shift = shift;
    return interaction;
}

// cube-1 to cube-4, in document order.
void add_four(Fixture& f) {
    for (int i = 0; i < 4; ++i) f.operators.run(add_object_operator);
}

void shift_click_extends_from_a_fixed_anchor() {
    Fixture f;
    add_four(f);
    std::string anchor;
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-1"));
    check(anchor == "cube-1", "a plain click did not set the anchor");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-3", false, true));
    check(f.selection.objects() == Objects({"cube-1", "cube-2", "cube-3"}) && f.selection.primary() == "cube-3" &&
        anchor == "cube-1", "Shift+click on cube-3 did not select cube-1 to cube-3");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects() == Objects({"cube-1", "cube-2", "cube-3", "cube-4"}) &&
        f.selection.primary() == "cube-4" && anchor == "cube-1", "Shift+click on cube-4 did not extend from cube-1");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-2", false, true));
    check(f.selection.objects() == Objects({"cube-1", "cube-2"}) && f.selection.primary() == "cube-2" &&
        anchor == "cube-1", "Shift+click on cube-2 did not shrink the range to cube-1 and cube-2");
}

void shift_click_toward_an_earlier_row() {
    Fixture f;
    add_four(f);
    std::string anchor;
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-3"));
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-1", false, true));
    check(f.selection.objects() == Objects({"cube-3", "cube-2", "cube-1"}) && f.selection.primary() == "cube-1" &&
        anchor == "cube-3", "Shift+click toward cube-1 did not select cube-3 to cube-1 with cube-1 as the primary");
}

void ctrl_click_removes_a_row_and_moves_the_anchor() {
    Fixture f;
    add_four(f);
    std::string anchor;
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-1"));
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-3", false, true));
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-2", true));
    check(f.selection.objects() == Objects({"cube-1", "cube-3"}) && f.selection.primary() == "cube-3" &&
        anchor == "cube-2", "Ctrl+click did not remove cube-2 and make it the anchor");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects() == Objects({"cube-2", "cube-3", "cube-4"}) && f.selection.primary() == "cube-4" &&
        anchor == "cube-2", "Shift+click after a Ctrl+click did not extend from cube-2");
}

void shift_click_without_an_anchor_is_a_plain_click() {
    Fixture f;
    add_four(f);
    std::string anchor;
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-2", false, true));
    check(f.selection.objects() == Objects({"cube-2"}) && f.selection.primary() == "cube-2" && anchor == "cube-2",
        "Shift+click without an anchor did not select cube-2 alone");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-2")}});
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects() == Objects({"cube-4"}) && anchor == "cube-4",
        "Shift+click from a removed anchor did not select cube-4 alone");
}

void parent(Fixture& f, std::string object, std::string parent) {
    check(bool(f.operators.run(set_parent_operator, {{"object", std::move(object)}, {"parent", std::move(parent)}})),
        "object.set_parent did not run");
}

void outliner_shows_the_tree() {
    Fixture f;
    for (int i = 0; i < 3; ++i) f.operators.run(add_object_operator);
    parent(f, "cube-2", "cube-1");
    const auto snapshot = outliner_snapshot(f.document);
    check(snapshot.tree && snapshot.multiple, "the Outliner is not a multi-select tree");
    check(snapshot.rows.size() == 3 && snapshot.rows[0].id == "cube-1" && snapshot.rows[1].id == "cube-2" &&
        snapshot.rows[2].id == "cube-3", "the rows are not in pre-order");
    const auto& root = snapshot.rows[0];
    const auto& child = snapshot.rows[1];
    const auto& leaf = snapshot.rows[2];
    check(child.parent == "cube-1" && child.depth == 1, "the child row lacks its parent ID or depth 1");
    check(root.parent.empty() && root.depth == 0 && root.expanded == true, "the parent row is not an expanded root");
    check(!child.expanded && !leaf.expanded && leaf.depth == 0 && leaf.parent.empty(),
        "a row without children has a disclosure state");
}

// The Outliner as the module projects it, through a CollectionTree that keeps the collapse state.
struct Outliner {
    CollectionTree tree{outliner_view};
    explicit Outliner(const Document& document, const ObjectTypes* types = nullptr) {
        tree.replace(outliner_rows(document, types));
    }
    CollectionSnapshot snapshot() { return *outliner_snapshot(tree); }
};

void outliner_hides_the_children_of_a_collapsed_row() {
    Fixture f;
    for (int i = 0; i < 4; ++i) f.operators.run(add_object_operator);
    parent(f, "cube-2", "cube-1");
    parent(f, "cube-3", "cube-2");
    Outliner outer(f.document);
    check(outer.tree.toggle("cube-1"), "cube-1 did not collapse");
    const auto snapshot = outer.snapshot();
    check(snapshot.rows.size() == 2 && snapshot.rows[0].id == "cube-1" && snapshot.rows[0].expanded == false &&
        snapshot.rows[1].id == "cube-4", "the collapsed cube-1 still shows its descendants");
    check(snapshot.tree && snapshot.multiple && snapshot.label == "Outliner", "the projected Outliner lost its kind");
    Outliner inner(f.document);
    inner.tree.toggle("cube-2");
    const auto shown = inner.snapshot();
    check(shown.rows.size() == 3 && shown.rows[1].id == "cube-2" && shown.rows[1].expanded == false &&
        shown.rows[2].id == "cube-4", "the collapsed cube-2 still shows cube-3");
}

// The collapse state follows the document: it goes with the object or with the object's last child.
void collapse_state_drops_with_the_branch() {
    Fixture f;
    for (int i = 0; i < 3; ++i) f.operators.run(add_object_operator);
    parent(f, "cube-2", "cube-1");
    Outliner outliner(f.document);
    outliner.tree.toggle("cube-1");
    f.operators.run(clear_parent_operator, {{"object", std::string("cube-2")}});
    outliner.tree.replace(outliner_rows(f.document));
    parent(f, "cube-2", "cube-1");
    outliner.tree.replace(outliner_rows(f.document));
    check(outliner.snapshot().rows.size() == 3 && outliner.snapshot().rows[0].expanded == true,
        "cube-1 stayed collapsed after losing its last child");
    outliner.tree.toggle("cube-1");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}});
    outliner.tree.replace(outliner_rows(f.document));
    f.undo.undo();
    outliner.tree.replace(outliner_rows(f.document));
    check(outliner.snapshot().rows.size() == 3 && outliner.snapshot().rows[0].expanded == true,
        "cube-1 stayed collapsed after it disappeared");
}

// As in VS Code, a Shift range covers the rows that show, in display order.
void shift_range_covers_only_visible_rows() {
    Fixture f;
    add_four(f);
    parent(f, "cube-2", "cube-1");
    Outliner outliner(f.document);
    outliner.tree.toggle("cube-1");
    const auto collapsed = outliner.snapshot();
    std::string anchor;
    select_outliner_row(f.selection, anchor, collapsed, row_click("cube-1"));
    select_outliner_row(f.selection, anchor, collapsed, row_click("cube-4", false, true));
    check(f.selection.objects() == Objects({"cube-1", "cube-3", "cube-4"}) && f.selection.primary() == "cube-4",
        "Shift+click selected a row hidden inside the collapsed cube-1");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects() == Objects({"cube-1", "cube-2", "cube-3", "cube-4"}),
        "Shift+click over the expanded cube-1 did not select its child");
    // A hidden anchor acts as no anchor, and a hidden row changes nothing.
    std::string hidden = "cube-2";
    select_outliner_row(f.selection, hidden, collapsed, row_click("cube-4", false, true));
    check(f.selection.objects() == Objects({"cube-4"}) && hidden == "cube-4",
        "Shift+click ranged from a hidden anchor");
    select_outliner_row(f.selection, hidden, collapsed, row_click("cube-2"));
    check(f.selection.objects() == Objects({"cube-4"}) && hidden == "cube-4", "a click on a hidden row selected it");
}

OperatorResult refusal(std::string reason, std::string error = {}) {
    OperatorResult result;
    result.reason = std::move(reason);
    result.error = std::move(error);
    return result;
}

void refusals_are_taken_one_at_a_time_in_order() {
    // The Outliner's Add Cube and the Properties commits keep their refusals in such a queue.
    RefusalQueue queue;
    check(!queue.take() && queue.empty(), "an empty queue gave a refusal");
    queue.push(refusal("First.", "first failed"));
    queue.push(refusal("Second."));
    queue.push(refusal("Third.", "third failed"));
    const auto first = queue.take(), second = queue.take(), third = queue.take();
    check(first && first->reason == "First." && first->error == "first failed" && second &&
        second->reason == "Second." && third && third->reason == "Third." && third->error == "third failed",
        "the refusals were not taken in the order they happened");
    check(!queue.take() && queue.empty(), "a taken refusal came back");
}

void an_applied_run_keeps_only_the_refusals_with_an_error() {
    RefusalQueue queue;
    queue.push(refusal("Enter a finite number."));
    queue.push(refusal("The listener failed. The change was made.", "The listener failed"));
    queue.push(refusal("Select an object."));
    queue.applied();
    const auto kept = queue.take();
    check(kept && kept->error == "The listener failed" && !queue.take(),
        "an applied run did not drop the outdated reasons and keep the error for the log");
    queue.push(refusal("Later."));
    queue.clear();
    check(queue.empty(), "clear() kept a refusal");
}

void a_detached_inspector_has_no_refusal() {
    Fixture f;
    InspectorModule inspector;
    inspector.attach(f.context);
    check(!inspector.take_refusal(), "an inspector without refusals gave one");
    inspector.detach(f.context);
    check(!inspector.take_refusal(), "a detached inspector gave a refusal");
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

// A change that only moves or recolors objects keeps the Outliner's snapshot, and one that changes its rows renews it.
void outliner_rebuilds_only_when_its_rows_change() {
    Fixture f;
    InspectorModule inspector;
    inspector.attach(f.context);
    for (int i = 0; i < 3; ++i) f.operators.run(add_object_operator);
    auto shown = inspector.outliner();
    const auto kept = [&](const char* failure) { check(inspector.outliner() == shown, failure); };
    const auto renewed = [&](const char* failure) {
        const auto next = inspector.outliner();
        check(next && next != shown, failure);
        shown = next;
    };
    Transform transform;
    transform.translation.x = 2;
    check(bool(f.operators.run(set_transform_operator, {{"object", std::string("cube-1")}, {"transform", transform}})),
        "object.set_transform did not run");
    kept("a transform change rebuilt the Outliner");
    check(bool(f.operators.run(set_color_operator,
        {{"object", std::string("cube-1")}, {"color", DocumentColor{1, 0, 0, 1}}})), "object.set_color did not run");
    kept("a color change rebuilt the Outliner");
    check(bool(f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("A")}})),
        "object.rename did not run");
    renewed("a rename kept the Outliner");
    f.operators.run(add_object_operator);
    renewed("an add kept the Outliner");
    parent(f, "cube-2", "cube-1");
    renewed("a reparent kept the Outliner");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-3")}});
    renewed("a delete kept the Outliner");
    f.document.replace(Document(f.document));
    renewed("a replace kept the Outliner");
    inspector.detach(f.context);
}

void hidden_types_and_their_subtrees_leave_the_outliner() {
    Document document;
    Change change;
    change.create("cube-1", "cube").create("seq-1", "sequence").create_child("seq-1", "track-1", "track")
        .create_child("track-1", "cube-2", "cube");
    document.apply(change);
    ObjectTypes types;
    types.add("sequence", {"Sequence", true});
    types.add("track", {"Track", false});
    std::vector<std::string> ids;
    for (const auto& row : outliner_rows(document, &types)) ids.push_back(row.id);
    check(ids == std::vector<std::string>{"cube-1", "seq-1"}, "a hidden type or its subtree was listed");
    check(outliner_rows(document).size() == 4, "no registry must list every object");
}

// The ids of the rows that the module's Outliner shows.
Objects shown_rows(InspectorModule& inspector) {
    Objects ids;
    for (const auto& row : inspector.outliner()->rows) ids.push_back(row.id);
    return ids;
}

// A change of the registry rebuilds the Outliner in the next tick, which asks for a frame to show it. Document changes
// and a replace rebuild it with the registry's current types.
void outliner_follows_the_object_types() {
    ObjectTypes types;
    Fixture f(&types);
    Change change;
    change.create("cube-1", cube_object_type).create("seq-1", "sequence").create_child("seq-1", "track-1", "track");
    f.document.apply(change);
    InspectorModule inspector;
    inspector.attach(f.context);
    check(!inspector.tick(f.context), "an unchanged registry asked for a frame");
    check(shown_rows(inspector) == Objects({"cube-1", "seq-1", "track-1"}), "an unregistered type was not listed");
    auto shown = inspector.outliner();
    types.add("track", {"Track", false});
    check(inspector.tick(f.context), "registering a hidden type did not ask for a frame");
    check(inspector.outliner() != shown && shown_rows(inspector) == Objects({"cube-1", "seq-1"}),
        "the Outliner kept the rows of a hidden type");
    check(!inspector.outliner()->rows[1].expanded, "seq-1 kept a disclosure for its hidden child");
    check(!inspector.tick(f.context), "the tick asked for a frame again without a change");
    f.document.apply(Change().create_child("seq-1", "track-2", "track").create("cube-2", cube_object_type));
    check(shown_rows(inspector) == Objects({"cube-1", "seq-1", "cube-2"}), "an added hidden object was listed");
    f.document.replace(Document(f.document));
    check(shown_rows(inspector) == Objects({"cube-1", "seq-1", "cube-2"}), "a replace listed the hidden objects");
    check(types.remove("track") && inspector.tick(f.context), "removing a type did not ask for a frame");
    check(shown_rows(inspector) == Objects({"cube-1", "seq-1", "track-1", "track-2", "cube-2"}),
        "the Outliner did not list the objects of a removed type");
    inspector.detach(f.context);
    types.add("sequence", {"Sequence", false});
    inspector.attach(f.context);
    check(!inspector.tick(f.context) && shown_rows(inspector) == Objects({"cube-1", "cube-2"}),
        "attach did not build the Outliner with the registry's types");
    inspector.detach(f.context);
}

// Shift ranges and the anchor use the rows that show, so a hidden object is never selected from the Outliner.
void shift_range_and_anchor_skip_hidden_types() {
    ObjectTypes types;
    Fixture f(&types);
    Change change;
    change.create("cube-1", cube_object_type).create("key-1", "key").create("cube-2", cube_object_type);
    f.document.apply(change);
    types.add("key", {"Key", false});
    const auto rows = Outliner(f.document, &types).snapshot();
    std::string anchor;
    select_outliner_row(f.selection, anchor, rows, row_click("cube-1"));
    select_outliner_row(f.selection, anchor, rows, row_click("cube-2", false, true));
    check(f.selection.objects() == Objects({"cube-1", "cube-2"}) && f.selection.primary() == "cube-2",
        "a Shift range selected the hidden key-1");
    select_outliner_row(f.selection, anchor, rows, row_click("key-1"));
    check(f.selection.objects() == Objects({"cube-1", "cube-2"}) && anchor == "cube-1",
        "a click on the hidden key-1 changed the selection or the anchor");
    std::string hidden = "key-1";
    select_outliner_row(f.selection, hidden, rows, row_click("cube-2", false, true));
    check(f.selection.objects() == Objects({"cube-2"}) && hidden == "cube-2",
        "a Shift+click ranged from the hidden anchor key-1");
}

// A row that a hidden type removes loses its collapse state, as a row whose object disappears does.
void collapse_state_drops_while_a_type_is_hidden() {
    ObjectTypes types;
    Fixture f(&types);
    Change change;
    change.create("group-1", "group").create_child("group-1", "cube-1", cube_object_type);
    f.document.apply(change);
    Outliner outliner(f.document, &types);
    check(outliner.tree.toggle("group-1") && outliner.snapshot().rows.size() == 1, "group-1 did not collapse");
    types.add("group", {"Group", false});
    outliner.tree.replace(outliner_rows(f.document, &types));
    check(outliner.snapshot().state == CollectionState::Empty, "the hidden group-1 or its child was listed");
    types.remove("group");
    outliner.tree.replace(outliner_rows(f.document, &types));
    check(outliner.snapshot().rows.size() == 2 && outliner.snapshot().rows[0].expanded,
        "group-1 stayed collapsed while its type was hidden");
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
        {"refused_commits_give_their_reason", refused_commits_give_their_reason},
        {"attach_without_content_contributes_only_the_outliner", attach_without_content_contributes_only_the_outliner},
        {"refusals_are_taken_one_at_a_time_in_order", refusals_are_taken_one_at_a_time_in_order},
        {"an_applied_run_keeps_only_the_refusals_with_an_error", an_applied_run_keeps_only_the_refusals_with_an_error},
        {"a_detached_inspector_has_no_refusal", a_detached_inspector_has_no_refusal},
        {"shift_click_extends_from_a_fixed_anchor", shift_click_extends_from_a_fixed_anchor},
        {"shift_click_toward_an_earlier_row", shift_click_toward_an_earlier_row},
        {"ctrl_click_removes_a_row_and_moves_the_anchor", ctrl_click_removes_a_row_and_moves_the_anchor},
        {"shift_click_without_an_anchor_is_a_plain_click", shift_click_without_an_anchor_is_a_plain_click},
        {"outliner_shows_the_tree", outliner_shows_the_tree},
        {"outliner_hides_the_children_of_a_collapsed_row", outliner_hides_the_children_of_a_collapsed_row},
        {"shift_range_covers_only_visible_rows", shift_range_covers_only_visible_rows},
        {"collapse_state_drops_with_the_branch", collapse_state_drops_with_the_branch},
        {"mixed_values_show_the_placeholder", mixed_values_show_the_placeholder},
        {"one_commit_edits_every_selected_object_in_one_step", one_commit_edits_every_selected_object_in_one_step},
        {"commit_skips_a_removed_member", commit_skips_a_removed_member},
        {"name_is_disabled_for_several_objects", name_is_disabled_for_several_objects},
        {"color_commit_sets_every_selected_object", color_commit_sets_every_selected_object},
        {"translate_reaches_the_new_labels", translate_reaches_the_new_labels},
        {"colors_that_read_the_same_are_not_mixed", colors_that_read_the_same_are_not_mixed},
        {"a_refused_member_changes_nothing", a_refused_member_changes_nothing},
        {"a_value_shared_with_one_member_changes_the_others", a_value_shared_with_one_member_changes_the_others},
        {"a_removed_primary_falls_back_to_the_last_remaining_object",
            a_removed_primary_falls_back_to_the_last_remaining_object},
        {"a_parent_and_its_child_each_get_the_local_value", a_parent_and_its_child_each_get_the_local_value},
        {"an_unchanged_color_commit_records_no_step", an_unchanged_color_commit_records_no_step},
        {"driven_edits_refuse_at_any_time", driven_edits_refuse_at_any_time},
        {"an_undriven_commit_ignores_the_time", an_undriven_commit_ignores_the_time},
        {"fields_show_the_evaluated_values", fields_show_the_evaluated_values},
        {"a_driven_commit_runs_the_drivers_commit_operator", a_driven_commit_runs_the_drivers_commit_operator},
        {"a_throwing_commit_operator_changes_nothing", a_throwing_commit_operator_changes_nothing},
        {"fields_cost_what_the_selection_holds", fields_cost_what_the_selection_holds},
        {"properties_show_spatial_fields_for_spatial_objects", properties_show_spatial_fields_for_spatial_objects},
        {"driven_routing_covers_the_spatial_objects", driven_routing_covers_the_spatial_objects},
        {"outliner_rebuilds_only_when_its_rows_change", outliner_rebuilds_only_when_its_rows_change},
        {"hidden_types_and_their_subtrees_leave_the_outliner", hidden_types_and_their_subtrees_leave_the_outliner},
        {"outliner_follows_the_object_types", outliner_follows_the_object_types},
        {"shift_range_and_anchor_skip_hidden_types", shift_range_and_anchor_skip_hidden_types},
        {"collapse_state_drops_while_a_type_is_hidden", collapse_state_drops_while_a_type_is_hidden},
    });
}
