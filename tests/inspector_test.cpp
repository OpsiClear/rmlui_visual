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
    check(f.selection.objects == Objects({"cube-1", "cube-2", "cube-3"}) && f.selection.primary == "cube-3" &&
        anchor == "cube-1", "Shift+click on cube-3 did not select cube-1 to cube-3");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects == Objects({"cube-1", "cube-2", "cube-3", "cube-4"}) &&
        f.selection.primary == "cube-4" && anchor == "cube-1", "Shift+click on cube-4 did not extend from cube-1");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-2", false, true));
    check(f.selection.objects == Objects({"cube-1", "cube-2"}) && f.selection.primary == "cube-2" &&
        anchor == "cube-1", "Shift+click on cube-2 did not shrink the range to cube-1 and cube-2");
}

void shift_click_toward_an_earlier_row() {
    Fixture f;
    add_four(f);
    std::string anchor;
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-3"));
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-1", false, true));
    check(f.selection.objects == Objects({"cube-3", "cube-2", "cube-1"}) && f.selection.primary == "cube-1" &&
        anchor == "cube-3", "Shift+click toward cube-1 did not select cube-3 to cube-1 with cube-1 as the primary");
}

void ctrl_click_removes_a_row_and_moves_the_anchor() {
    Fixture f;
    add_four(f);
    std::string anchor;
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-1"));
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-3", false, true));
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-2", true));
    check(f.selection.objects == Objects({"cube-1", "cube-3"}) && f.selection.primary == "cube-3" &&
        anchor == "cube-2", "Ctrl+click did not remove cube-2 and make it the anchor");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects == Objects({"cube-2", "cube-3", "cube-4"}) && f.selection.primary == "cube-4" &&
        anchor == "cube-2", "Shift+click after a Ctrl+click did not extend from cube-2");
}

void shift_click_without_an_anchor_is_a_plain_click() {
    Fixture f;
    add_four(f);
    std::string anchor;
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-2", false, true));
    check(f.selection.objects == Objects({"cube-2"}) && f.selection.primary == "cube-2" && anchor == "cube-2",
        "Shift+click without an anchor did not select cube-2 alone");
    f.operators.run(delete_object_operator, {{"object", std::string("cube-2")}});
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects == Objects({"cube-4"}) && anchor == "cube-4",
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
    explicit Outliner(const Document& document) { tree.replace(outliner_rows(document)); }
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
    check(f.selection.objects == Objects({"cube-1", "cube-3", "cube-4"}) && f.selection.primary == "cube-4",
        "Shift+click selected a row hidden inside the collapsed cube-1");
    select_outliner_row(f.selection, anchor, outliner_snapshot(f.document), row_click("cube-4", false, true));
    check(f.selection.objects == Objects({"cube-1", "cube-2", "cube-3", "cube-4"}),
        "Shift+click over the expanded cube-1 did not select its child");
    // A hidden anchor acts as no anchor, and a hidden row changes nothing.
    std::string hidden = "cube-2";
    select_outliner_row(f.selection, hidden, collapsed, row_click("cube-4", false, true));
    check(f.selection.objects == Objects({"cube-4"}) && hidden == "cube-4", "Shift+click ranged from a hidden anchor");
    select_outliner_row(f.selection, hidden, collapsed, row_click("cube-2"));
    check(f.selection.objects == Objects({"cube-4"}) && hidden == "cube-4", "a click on a hidden row selected it");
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
        {"shift_click_extends_from_a_fixed_anchor", shift_click_extends_from_a_fixed_anchor},
        {"shift_click_toward_an_earlier_row", shift_click_toward_an_earlier_row},
        {"ctrl_click_removes_a_row_and_moves_the_anchor", ctrl_click_removes_a_row_and_moves_the_anchor},
        {"shift_click_without_an_anchor_is_a_plain_click", shift_click_without_an_anchor_is_a_plain_click},
        {"outliner_shows_the_tree", outliner_shows_the_tree},
        {"outliner_hides_the_children_of_a_collapsed_row", outliner_hides_the_children_of_a_collapsed_row},
        {"shift_range_covers_only_visible_rows", shift_range_covers_only_visible_rows},
        {"collapse_state_drops_with_the_branch", collapse_state_drops_with_the_branch},
    });
}
