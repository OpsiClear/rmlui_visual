#include "check_harness.hpp"

namespace rmlui_visual::studio_check {

void check_animation(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged) {
    namespace fs = std::filesystem;
    auto& operators = studio.operators;
    auto& actions = studio.actions;
    const auto& evaluated = studio.evaluated;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& timeline = studio.timeline;
    const auto declared = operators.list();
    const auto logged_before = logged.size();
    TemporaryDirectory directory(studio);
    const auto& dir = directory.path;

    // An empty document with no undo steps rests on frame 1, and the timeline's types are registered: the sequence
    // shown, the rest hidden, none of them spatial.
    studio.document.replace(Document());
    studio.selection.clear();
    studio.alert.clear();
    check(!undo.can_undo() && timeline.sequence().empty() && timeline.transport().playhead() == frame_at_24(1) &&
        evaluated.time() == frame_at_24(1), "Animation: the empty document does not rest on frame 1");
    const auto* sequence_info = studio.types.find(sequence_type);
    check(sequence_info && sequence_info->outliner && !studio.types.spatial(sequence_type),
        "Animation: the studio does not show sequences, or counts them as spatial");
    for (const char* type : {track_type, clip_type, channel_type, key_type}) {
        const auto* info = studio.types.find(type);
        check(info && !info->outliner && !studio.types.spatial(type),
            "Animation: the studio does not hide tracks, clips, channels and keys, or counts them as spatial");
    }

    // cube-1, selected, drawn stored at x = 0, 2 and 4 for the references; each move is undone.
    check(actions.invoke(add_object_operator) && document.objects() == std::vector<std::string>{"cube-1"},
        "Animation: Add Cube did not add cube-1");
    const Document plain(document);
    studio.selection.select("cube-1");
    auto* view = studio.viewport.view();
    check(view && view->element(), "Animation: the viewport has no view");
    const auto camera = view->camera();
    // The camera backs off, so x = 4 stays in the view.
    view->camera().zoom(-6);
    draw(studio);
    std::map<int, std::array<double, 2>> stored_at;
    for (const int x : {0, 2, 4}) {
        if (x != 0)
            check(bool(operators.run(set_transform_operator, {{"object", std::string("cube-1")},
                {"transform", Transform{{double(x), 0, 0}}}})), "Animation: cube-1 did not move for a reference");
        draw(studio);
        const auto centroid = tint_centroid(studio, *view);
        check(centroid && inside(*view, project(*view, {double(x), 0, 0})),
            "Animation: the selected cube-1 is not drawn in the view");
        stored_at[x] = *centroid;
        if (x != 0) check(actions.invoke("edit.undo"), "Animation: the reference move was not undone");
    }
    draw(studio);
    const auto shows_at = [&](int x) {
        const auto centroid = tint_centroid(studio, *view);
        const auto& expected = stored_at.at(x);
        return centroid && std::abs((*centroid)[0] - expected[0]) <= 1 && std::abs((*centroid)[1] - expected[1]) <= 1;
    };

    // K is no key shortcut, and I keys nothing while a form field holds the keyboard.
    const auto steps = undo.state();
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_K);
    auto* name = field(studio, "inspector-name");
    check(name && name->Focus(), "Animation: the name field did not take focus");
    press_key(window, GLFW_KEY_I);
    name->Blur();
    check(undo.state() == steps && timeline.sequence().empty(),
        "Animation: K keyed, or I keyed while a field held the keyboard");
    check(studio.preferences.edit_shortcut(SettingScope::User, key_transform_action, "").empty(),
        "Animation: Key Transform could not be unbound");
    press_key(window, GLFW_KEY_I);
    check(undo.state() == steps && timeline.sequence().empty() &&
        studio.preferences.edit_shortcut(SettingScope::User, key_transform_action, {}).empty(),
        "Animation: removing I still inserted an animation key or could not be reset");
    // I keys every component of the transform at frame 1 in one step, and the key made the sequence, frames 1 to 250,
    // that the timeline follows.
    press_key(window, GLFW_KEY_I);
    const auto sequence = timeline.sequence();
    check(undo.undo_label() == "Key Property" && !sequence.empty() &&
        document.roots() == std::vector<std::string>{"cube-1", sequence} && document.type(sequence) == sequence_type,
        "Animation: I did not key cube-1 through Key Transform into a sequence the timeline follows");
    const auto* start = document.get(sequence, start_property);
    const auto* duration = document.get(sequence, duration_property);
    check(start && duration && std::get<Time>(*start) == frame_at_24(1) &&
        std::get<Time>(*duration) == frame_at_24(250), "Animation: the new sequence does not cover frames 1 to 250");
    // At frame 49 a Properties edit of the driven Location X keys it through the commit operator, and I keys the rest.
    go_to_frame(studio, 49);
    draw(studio);
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x != nullptr, "Animation: Properties shows no Location X");
    press_enter(*location_x, "4");
    check(undo.undo_label() == "Set Transform at Time" && shown_component(studio, "translation.x") == 4 &&
        evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed,
        "Animation: a driven Properties edit at frame 49 did not key Location X through the commit operator");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    check(undo.undo_label() == "Key Property" &&
        evaluated.state("cube-1", object_transform_property, "scale.z") == PropertyState::Keyed,
        "Animation: I at frame 49 did not key the transform");
    check(actions.invoke("edit.undo") && actions.invoke("edit.undo") && actions.invoke("edit.undo") &&
        undo.state() == steps && timeline.sequence().empty() && actions.invoke("edit.redo") &&
        actions.invoke("edit.redo") && actions.invoke("edit.redo") && timeline.sequence() == sequence,
        "Animation: the two keys and the edit were not three undo steps");
    const auto keyed_text = write_project(document);
    // Set Parent refuses the track as a parent, as a palette run would meet it, and changes nothing.
    const auto tracks = document.children(sequence);
    check(tracks.size() == 1 && document.type(tracks[0]) == track_type,
        "Animation: the sequence does not hold one track");
    const auto parented =
        operators.run(set_parent_operator, {{"object", std::string("cube-1")}, {"parent", tracks[0]}});
    check(!parented && parented.reason == "Only scene objects can be parents." &&
        undo.undo_label() == "Key Property" && write_project(document) == keyed_text,
        "Animation: Set Parent did not refuse the track with \"Only scene objects can be parents.\" unchanged");
    expect_settles(studio, "Animation: the studio did not idle with the animation attached");
    check(outliner_labels().size() == 2 && outliner_bounds(studio, "cube-1").height > 0 &&
        outliner_bounds(studio, sequence.c_str()).height > 0,
        "Animation: the Outliner does not list cube-1 and the sequence alone");

    // Each time asks for one frame, which draws the cube where the keys put it, and the studio then idles. The keys are
    // Bezier with flat handles, so the middle frame shows exactly the middle value.
    const std::pair<int, const char*> times[] = {{0, "Animation: the cube is not at x = 0 at frame 1"},
        {2, "Animation: the cube is not at x = 2 at frame 25"}, {4, "Animation: the cube is not at x = 4 at frame 49"}};
    for (const auto& [x, failure] : times) {
        go_to_frame(studio, 1 + x * 12);
        check(studio.frame_needed(), "Animation: a time change did not ask for a frame");
        draw(studio);
        check(shown_component(studio, "translation.x") == x && shows_at(x), failure);
        expect_idle(studio, "Animation: the frame after a time change left another frame to draw");
    }

    // A Properties edit of the driven Location Y at frame 25 keys it there through the commit operator, in one step.
    go_to_frame(studio, 25);
    draw(studio);
    auto* location_y = field(studio, "inspector-location-y");
    check(location_y && location_y->Focus(), "Animation: Location Y did not take focus");
    auto state = undo.state();
    press_enter(*location_y, "7");
    location_y->Blur();
    check(undo.undo_label() == "Set Transform at Time" && shown_component(studio, "translation.y") == 7 &&
        shown_component(studio, "translation.x") == 2 && studio.alert.empty(),
        "Animation: a driven Properties edit at frame 25 did not key Location Y through the commit operator");
    check(actions.invoke("edit.undo") && undo.state() == state && write_project(document) == keyed_text,
        "Animation: the driven Properties edit was not one undo step");
    draw(studio);
    // The undriven name still commits.
    name = field(studio, "inspector-name");
    check(name, "Animation: the Properties pane has no name field");
    press_enter(*name, "Animated");
    check(name_of(studio, "cube-1") == "Animated" && undo.undo_label() == "Rename Object" &&
        actions.invoke("edit.undo") && write_project(document) == keyed_text,
        "Animation: the undriven name did not commit");
    // A Ctrl+drag of the driven cube at frame 25 keys its new place there through the commit operator, in one step.
    draw(studio);
    expect_settles(studio, "Animation: the studio did not idle before the driven drag");
    state = undo.state();
    auto reports = studio.reports;
    ctrl_drag(*view->element(), composited(studio, project(*view, {2, 0, 0})), 60);
    draw(studio);
    expect_settles(studio, "Animation: the studio did not idle after the driven drag");
    check(studio.reports == reports && studio.alert.empty() && undo.undo_label() == "Set Transform at Time" &&
        shown_component(studio, "translation.x") > 2 &&
        evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed,
        "Animation: the driven Ctrl+drag did not key cube-1 at frame 25 through the commit operator");
    check(actions.invoke("edit.undo") && undo.state() == state && write_project(document) == keyed_text,
        "Animation: the driven Ctrl+drag was not one undo step");
    // An undriven cube-2 stores a Properties edit and a Ctrl+drag.
    check(actions.invoke(add_object_operator) && document.contains("cube-2"), "Animation: Add Cube did not add cube-2");
    studio.selection.select("cube-2");
    draw(studio);
    location_y = field(studio, "inspector-location-y");
    check(location_y, "Animation: cube-2 shows no Location Y");
    press_enter(*location_y, "2");
    check(transform_of(studio, "cube-2").translation.y == 2 && undo.undo_label() == "Set Transform",
        "Animation: an undriven object did not store a Properties edit");
    draw(studio);
    ctrl_drag(*view->element(), composited(studio, project(*view, {0, 2, 0})), 60);
    check(transform_of(studio, "cube-2").translation.x > 0 && undo.undo_label() == "Set Transform",
        "Animation: an undriven object did not move with a Ctrl+drag");
    for (int step = 0; step < 3; ++step) check(actions.invoke("edit.undo"), "Animation: undo did not run");
    check(write_project(document) == keyed_text, "Animation: undo did not take cube-2 away");
    studio.selection.select("cube-1");
    expect_settles(studio, "Animation: the studio did not idle after cube-2 went");

    // Undo reaches the empty document: the sequence goes and the timeline follows none. Redo brings the cube and the
    // keys back, and the timeline follows the sequence again.
    int undone = 0;
    while (undo.can_undo() && undone < 8 && actions.invoke("edit.undo")) ++undone;
    check(undone == 4 && document.objects().empty() && timeline.sequence().empty(),
        "Animation: undo did not reach the empty document in four steps");
    draw(studio);
    for (int step = 0; step < 4; ++step) check(actions.invoke("edit.redo"), "Animation: redo did not run");
    studio.selection.select("cube-1");
    go_to_frame(studio, 49);
    draw(studio);
    check(write_project(document) == keyed_text && timeline.sequence() == sequence && shows_at(4),
        "Animation: redo did not bring the keys back");
    expect_settles(studio, "Animation: the studio did not idle after the redo");

    // Save writes format 2 with references and times. Open rests on the first frame of the new document's sequence,
    // or on frame 1 without one: a document without animation shows the stored x, and the saved one shows the
    // animation again.
    const auto saved = dir / "animated.rvis-project";
    check(studio.save_as(saved), "Animation: save_as() did not start");
    finish_file_job(studio, "Animation: the save did not complete");
    std::ifstream stream(saved, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    stream.close();
    check(text.find("\"version\": 2") != std::string::npos && text.find("\"ref\"") != std::string::npos &&
        text.find("\"time\"") != std::string::npos, "Animation: the saved file does not hold format 2");
    const auto plain_file = dir / "plain.rvis-project";
    save_project(plain, plain_file);
    for (const auto& [file, x] : {std::make_pair(plain_file, 0), std::make_pair(saved, 2)}) {
        check(studio.open(file), "Animation: open() did not start");
        finish_file_job(studio, "Animation: the load did not complete");
        check(timeline.transport().playhead() == frame_at_24(1) && !timeline.transport().playing(),
            "Animation: an opened document does not rest on frame 1");
        if (x != 0) go_to_frame(studio, 25);
        studio.selection.select("cube-1");
        draw(studio);
        check(studio.path == file && !undo.modified() && timeline.sequence() == (x == 0 ? std::string() : sequence) &&
            shows_at(x), x == 0 ? "Animation: a document without animation showed the old document's animation" :
            "Animation: the opened file does not show the cube at x = 2 at frame 25");
        expect_settles(studio, "Animation: the studio did not idle after the load");
    }

    // Delete takes cube-1's channels in the same step, and undo brings them back with the animation.
    const auto channels = [&] {
        std::vector<std::string> found;
        for (const auto& id : document.objects())
            if (document.type(id) == channel_type) found.push_back(id);
        return found;
    };
    const auto channel = channels();
    check(channel.size() == 9, "Animation: the opened document does not hold a channel per transform component");
    state = undo.state();
    check(actions.invoke(delete_object_operator) && !document.contains("cube-1") && channels().empty() &&
        timeline.sequence() == sequence && undo.undo_label() == "Delete Object",
        "Animation: Delete did not take cube-1 and its channels in one step");
    check(actions.invoke("edit.undo") && undo.state() == state && channels() == channel &&
        write_project(document) == keyed_text, "Animation: undo did not bring cube-1 and its channels back");
    studio.selection.select("cube-1");
    go_to_frame(studio, 49);
    draw(studio);
    check(shows_at(4), "Animation: undo did not bring the animation back");

    // Two sequences: the first drives. Deleting it falls back to the next, which holds x at 4, and the timeline stays
    // on it when undo brings the first back, because a new root sequence never takes its place.
    Document two(document);
    two.apply(Change().create("sequence-9", sequence_type, {{start_property, Time{}},
        {duration_property, frame_at_24(240)}, {frame_rate_numerator_property, std::int64_t(24)},
        {frame_rate_denominator_property, std::int64_t(1)}}));
    const auto second = key_property(two, {"cube-1", object_transform_property, {"translation.x"},
        Transform{{4, 0, 0}}, frame_at_24(24), "sequence-9"});
    check(second.refusal.empty(), "Animation: the second sequence was not keyed");
    two.apply(second.change);
    const auto two_file = dir / "two.rvis-project";
    save_project(two, two_file);
    check(studio.open(two_file), "Animation: open() of two sequences did not start");
    finish_file_job(studio, "Animation: the load of two sequences did not complete");
    studio.selection.select("cube-1");
    go_to_frame(studio, 25);
    draw(studio);
    check(timeline.sequence() == sequence && shows_at(2), "Animation: the first of two sequences does not drive");
    click_row(studio, outliner_bounds(studio, sequence.c_str()));
    check(studio.selection.objects() == std::vector<std::string>{sequence} && actions.invoke(delete_object_operator) &&
        !document.contains(sequence) && timeline.sequence() == "sequence-9" &&
        timeline.transport().playhead() == frame_at_24(25),
        "Animation: deleting the first sequence did not fall back to the next on the same frame");
    studio.selection.select("cube-1");
    draw(studio);
    check(shows_at(4), "Animation: the next sequence does not drive after the first was deleted");
    check(actions.invoke("edit.undo") && document.contains(sequence) && timeline.sequence() == "sequence-9",
        "Animation: undo of the delete moved the timeline off the sequence it followed");
    draw(studio);
    check(shows_at(4), "Animation: the sequence the timeline follows does not drive after the undo");
    expect_settles(studio, "Animation: the studio did not idle with two sequences");

    // The step added no operator, and New leaves the timeline without a sequence on frame 1.
    const auto listed = operators.list();
    check(listed.size() == declared.size() && std::equal(listed.begin(), listed.end(), declared.begin(),
        [](const OperatorDescription& a, const OperatorDescription& b) { return a.id == b.id; }),
        "Animation: the operator list differs from the one before the step");
    view->camera() = camera;
    check(actions.invoke(new_action) && document.objects().empty() && studio.path.empty() &&
        timeline.sequence().empty() && evaluated.time() == frame_at_24(1),
        "Animation: New did not empty the document or left the timeline on a sequence");
    check(logged.size() == logged_before, "Animation: the step logged a message");
    expect_settles(studio, "Animation: the studio did not idle after the step");
}

// 15. Files. New, Open, Save and Save As, from Studio::open() and Studio::save_as(), the shortcuts, the palette, the
// File menu and their Quick Pick questions. Files go to a new temporary directory.
void check_key_buttons(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged) {
    auto& actions = studio.actions;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;
    const auto logged_before = logged.size();
    const auto keyed = [&](const char* property, const char* component) {
        return evaluated.state("cube-1", property, component) == PropertyState::Keyed;
    };
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Key buttons: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    expect_settles(studio, "Key buttons: the studio did not idle with cube-1 selected");

    // (a) Detached, the timeline keys nothing, so the form has no buttons. Attached again, it ticks after the scene and
    // before the viewport and the inspector, and the form has ten.
    studio.detach(studio.timeline);
    expect_settles(studio, "Key buttons: the studio did not idle with the timeline detached");
    check(key_buttons(studio).empty() && field(studio, "inspector-location-x"),
        "Key buttons: Properties shows key buttons without the timeline");
    studio.attach(studio.timeline);
    check(studio.attached ==
        std::vector<Module*>{&studio.scene, &studio.timeline, &studio.viewport, &studio.inspector},
        "Key buttons: the timeline attached again does not tick after the scene and before the viewport");
    expect_settles(studio, "Key buttons: the studio did not idle with the timeline attached again");
    check(key_buttons(studio).size() == 10 && content_element(studio, "inspector-location-x-key") &&
        content_element(studio, "inspector-color-key") && !content_element(studio, "inspector-name-key"),
        "Key buttons: Properties does not show ten key buttons, one per transform component and the color");

    // (b) I keys the transform at frame 1. Next Frame flips Location X's button from keyed to animated in place: the
    // same elements, one frame, then idle.
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    expect_settles(studio, "Key buttons: the studio did not idle after the key");
    auto* x_key = content_element(studio, "inspector-location-x-key");
    auto* x_field = text_field(studio, "inspector-location-x");
    check(x_key && x_field && x_key->IsClassSet("property-keyed") && !x_key->IsClassSet("property-animated") &&
        x_key->GetAttribute<Rml::String>("aria-pressed", "") == "true",
        "Key buttons: Location X's button is not keyed on the frame of its key");
    mark(*x_key);
    mark(*x_field);
    check(actions.invoke(next_frame_action) && studio.frame_needed(),
        "Key buttons: a time change did not ask for a frame");
    draw(studio);
    check(marked(content_element(studio, "inspector-location-x-key")) &&
        marked(text_field(studio, "inspector-location-x")) && x_key->IsClassSet("property-animated") &&
        !x_key->IsClassSet("property-keyed") && x_key->GetAttribute<Rml::String>("aria-pressed", "") == "false",
        "Key buttons: a time change did not update the button's state in place");
    expect_idle(studio, "Key buttons: the frame after the time change left another frame to draw");

    // (c) A half-typed Location X keeps its text, focus and caret through an in-place state change, and through the
    // rebuilds of a detach and an attach of the timeline.
    type_into(studio, *x_field, "12");
    check(x_field->GetValue() == "12" && selects(*x_field, 1, 1), "Key buttons: typing did not leave 12 and the caret");
    check(actions.invoke(previous_frame_action), "Key buttons: Previous Frame did not run");
    draw(studio);
    check(text_field(studio, "inspector-location-x") == x_field && marked(x_field) && focused(studio, x_field) &&
        x_field->GetValue() == "12" && selects(*x_field, 1, 1) && x_key->IsClassSet("property-keyed"),
        "Key buttons: an in-place state change touched the focused draft");
    const auto typed = undo.state();
    studio.detach(studio.timeline);
    draw(studio);
    auto* rebuilt = text_field(studio, "inspector-location-x");
    check(!content_element(studio, "inspector-location-x-key") && rebuilt && !marked(rebuilt) &&
        focused(studio, rebuilt) && rebuilt->GetValue() == "12" && selects(*rebuilt, 1, 1),
        "Key buttons: the rebuild of a detach did not keep the focused draft and its caret");
    studio.attach(studio.timeline);
    draw(studio);
    rebuilt = text_field(studio, "inspector-location-x");
    check(content_element(studio, "inspector-location-x-key") && rebuilt && focused(studio, rebuilt) &&
        rebuilt->GetValue() == "12" && selects(*rebuilt, 1, 1) && undo.state() == typed,
        "Key buttons: the rebuild of an attach did not keep the focused draft and its caret");
    // Leaving the field with the text it showed commits nothing.
    rebuilt->SetValue(draft_of(studio, "cube-1", "inspector-location-x"));
    rebuilt->Blur();
    check(undo.state() == typed, "Key buttons: leaving the field with its shown text committed");

    // (d) At frame 13, where nothing is keyed, a click on Location Y's button with a draft pending in Location Z
    // commits the draft first, keying Z, and then keys Y: two undo steps in that order.
    go_to_frame(studio, 13);
    draw_frames(studio, 2);
    auto* z_field = text_field(studio, "inspector-location-z");
    auto* y_key = content_element(studio, "inspector-location-y-key");
    check(z_field && y_key, "Key buttons: Properties shows no Location Z or no key button for Location Y");
    const auto before = undo.state();
    type_into(studio, *z_field, "44");
    content_click(studio, *y_key);
    check(focused(studio, y_key) && undo.undo_label() == "Key Property" &&
        keyed(object_transform_property, "translation.y") && shown_component(studio, "translation.z") == 44,
        "Key buttons: a click did not commit the pending draft and then key Location Y at the view's time");
    check(actions.invoke("edit.undo") && undo.undo_label() == "Set Transform at Time" &&
        !keyed(object_transform_property, "translation.y") && shown_component(studio, "translation.z") == 44 &&
        actions.invoke("edit.undo") && undo.state() == before && shown_component(studio, "translation.z") == 0,
        "Key buttons: the draft's commit and the key were not two undo steps in order");
    draw_frames(studio, 2);
    // A click on the glyph of the color's button keys all four color components.
    auto* color_key = content_element(studio, "inspector-color-key");
    check(color_key && color_key->GetNumChildren() > 0, "Key buttons: the color's button shows no glyph");
    color_key->ScrollIntoView(Rml::ScrollAlignment::Nearest);
    draw(studio);
    content_click(studio, *color_key->GetChild(0));
    check(undo.undo_label() == "Key Property" && keyed(object_color_property, "r") &&
        keyed(object_color_property, "g") && keyed(object_color_property, "b") && keyed(object_color_property, "a"),
        "Key buttons: a click on the color's glyph did not key the four color components");
    check(actions.invoke("edit.undo") && undo.state() == before, "Key buttons: undo did not take the color key back");
    draw_frames(studio, 2);

    // (e) Enter, and Space, on a focused button key through the window's keys: the studio maps neither.
    for (const int code : {GLFW_KEY_ENTER, GLFW_KEY_SPACE}) {
        auto* scale_key = content_element(studio, "inspector-scale-z-key");
        studio.workbench.clear_focus();
        check(scale_key && scale_key->Focus() && focused(studio, scale_key),
            "Key buttons: Scale Z's button did not take focus");
        press_key(window, code);
        check(undo.undo_label() == "Key Property" && undo.state() != before &&
            keyed(object_transform_property, "scale.z") && !studio.timeline.transport().playing(),
            "Key buttons: Enter or Space on a focused key button did not key Scale Z, or played");
        check(actions.invoke("edit.undo") && undo.state() == before, "Key buttons: undo did not take the key back");
        draw_frames(studio, 2);
    }

    // (f) A disabled field's button does nothing to a click, Enter or Space. The inspector disables only the name,
    // which has no button, so the field and its button are disabled here as property_field_markup() writes a field
    // that is not enabled.
    auto* rotation = field(studio, "inspector-rotation-y");
    auto* rotation_key = content_element(studio, "inspector-rotation-y-key");
    check(rotation && rotation_key, "Key buttons: Properties shows no Rotation Y or no button for it");
    rotation->SetAttribute("disabled", "disabled");
    rotation_key->SetAttribute("disabled", "disabled");
    const auto untouched = undo.state();
    content_click(studio, *rotation_key);
    rotation_key->Focus();
    press_key(window, GLFW_KEY_ENTER);
    press_key(window, GLFW_KEY_SPACE);
    check(undo.state() == untouched && !keyed(object_transform_property, "rotation.y") &&
        !studio.inspector.take_refusal() && !studio.timeline.transport().playing(),
        "Key buttons: a disabled field's button keyed or refused");
    rotation->RemoveAttribute("disabled");
    rotation_key->RemoveAttribute("disabled");
    draw_frames(studio, 2);

    // (g) Nothing logged.
    check(logged.size() == logged_before, "Key buttons: the step logged a message");
    studio.selection.clear();
    studio.document.replace(Document());
    expect_settles(studio, "Key buttons: the studio did not idle after the step");
}

// The Properties pane against a keyer the check controls, on a lent view. The provider "check.state" drives cube-1's
// Location X to 5, says it is keyed at time 7 and animated at other times, and keys through the check-only operator
// "check.record", which records each run, sets the object's "keyed" to the component it keys, "all" without one, and
// refuses an object named "Locked". A refused key reaches the status bar, and a disabled button does nothing.
void check_key_pane(Studio& studio, std::vector<std::string>& logged) {
    auto& actions = studio.actions;
    auto& operators = studio.operators;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto logged_before = logged.size();
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) &&
        document.objects() == std::vector<std::string>{"cube-1", "cube-2"}, "Key pane: Add Cube did not add two cubes");

    std::vector<OperatorParams> runs;
    operators.add(OperatorDefinition({"check.record", "Record Key", "Check"}, "Records a key request.",
            {{"object", "The object to key.", ParameterType::String, true},
                {"property", "The property to key.", ParameterType::String, true},
                {"time", "The time to key at.", ParameterType::Time, true},
                {"component", "The component to key.", ParameterType::String, false}}),
        [&runs](const Document&, const OperatorParams& params, const ActionContext&) {
            runs.push_back(params);
            const auto component = params.find("component");
            return Change().set(std::get<std::string>(params.at("object")), "keyed",
                component == params.end() ? std::string("all") : std::get<std::string>(component->second));
        },
        [](const Document& keyed, const OperatorParams& params, const ActionContext&) {
            ActionStatus status;
            const auto object = params.find("object");
            const auto* name = object == params.end() ? nullptr :
                keyed.get(std::get<std::string>(object->second), object_name_property);
            if (name && std::get<std::string>(*name) == "Locked") {
                status.enabled = false;
                status.disabled_reason = "The object is locked.";
            }
            return status;
        });
    EvaluationProvider keys;
    keys.id = "check.state";
    keys.order = 100;
    keys.evaluate = [](const Document& keyed, Time, OverrideSink& sink) {
        const auto* stored = keyed.get("cube-1", object_transform_property);
        auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
            Transform();
        transform.translation.x = 5;
        sink.set("cube-1", object_transform_property, transform);
    };
    keys.state = [](const Document&, Time time, std::string_view object, std::string_view property,
            std::string_view component) {
        if (object != "cube-1" || property != object_transform_property || component != "translation.x")
            return PropertyState::Stored;
        return time == Time{7} ? PropertyState::Keyed : PropertyState::Animated;
    };
    keys.key_operator = "check.record";
    EvaluatedView view(studio.document);
    const LentView lent(studio, view);
    const auto has_class = [&](const char* id, const char* name) {
        auto* element = content_element(studio, id);
        return element && element->IsClassSet(name);
    };

    // A. The buttons follow the key states.
    studio.selection.select("cube-1");
    draw_frames(studio, 2);
    check(key_buttons(studio).empty(), "Key pane: Properties shows key buttons without a keyer");
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Key pane: an idle frame without a keyer asked");
    }
    view.add_provider(keys);
    check(studio.frame_needed(), "Key pane: adding a keyer did not ask for a frame");
    draw(studio);
    check(key_buttons(studio).size() == 10 && has_class("inspector-location-x-key", "property-animated") &&
        !has_class("inspector-location-x-key", "property-keyed") &&
        !has_class("inspector-location-y-key", "property-animated") &&
        !has_class("inspector-location-y-key", "property-keyed") && content_element(studio, "inspector-color-key") &&
        !content_element(studio, "inspector-name-key"), "Key pane: the buttons do not show the keyer's states");
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Key pane: an idle frame with a keyer asked");
    }
    mark(*content_element(studio, "inspector-location-x"));
    mark(*content_element(studio, "inspector-location-x-key"));
    view.set_time(Time{7});
    check(studio.frame_needed(), "Key pane: a time change did not ask for a frame");
    draw(studio);
    check(marked(content_element(studio, "inspector-location-x")) &&
        marked(content_element(studio, "inspector-location-x-key")) &&
        has_class("inspector-location-x-key", "property-keyed") &&
        !has_class("inspector-location-x-key", "property-animated"),
        "Key pane: the time of a key did not make the button keyed in place");
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Key pane: an idle frame after the time asked");
    }
    view.set_time(Time{8});
    draw(studio);
    check(has_class("inspector-location-x-key", "property-animated") &&
        !has_class("inspector-location-x-key", "property-keyed") &&
        marked(content_element(studio, "inspector-location-x")),
        "Key pane: another time did not make the button animated in place");

    // Hover. A button built under a still pointer shows its hover fill in the frame that shows it, so the studio idles
    // on a frame that a fresh draw repeats.
    auto* hovered = content_element(studio, "inspector-location-x-key");
    check(hovered != nullptr, "Key pane: no button for Location X");
    const auto hover_offset = hovered->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto hover_size = hovered->GetBox().GetSize(Rml::BoxArea::Border);
    const Position hover_at{static_cast<int>(hover_offset.x + hover_size.x / 2), static_cast<int>(hover_offset.y + 2)};
    const auto hover_fill = over(theme_color(studio, "toolbar.hoverBackground"),
        over(theme_color(studio, "sideBar.background"), theme_color(studio, "editor.background")));
    studio.content->ProcessMouseMove(hover_at[0], static_cast<int>(hover_offset.y + hover_size.y / 2), 0);
    draw(studio);
    check(hovered->IsPseudoClassSet("hover") && shows(frame_pixel(studio, hover_at), hover_fill),
        "Key pane: the button under the pointer does not show its hover fill");
    check(view.remove_provider("check.state"), "Key pane: the keyer was not removed for the hover");
    draw(studio);
    check(!content_element(studio, "inspector-location-x-key"), "Key pane: the buttons stayed without the keyer");
    view.add_provider(keys);
    draw(studio);
    hovered = content_element(studio, "inspector-location-x-key");
    check(hovered && hovered->IsPseudoClassSet("hover") && shows(frame_pixel(studio, hover_at), hover_fill),
        "Key pane: a button built under the still pointer does not show its hover fill in the frame that shows it");
    expect_idle(studio, "Key pane: the frame that showed the hover left another frame to draw");
    studio.content->ProcessMouseMove(0, 0, 0);
    draw(studio);

    // B. A focused edit survives state changes and the rebuilds of a keyer that goes and comes back.
    studio.selection.select("cube-2");
    draw_frames(studio, 2);
    auto* y_field = text_field(studio, "inspector-location-y");
    check(y_field != nullptr, "Key pane: cube-2 shows no Location Y");
    type_into(studio, *y_field, "123");
    check(y_field->GetValue() == "123" && selects(*y_field, 1, 1), "Key pane: typing did not leave 123 and the caret");
    mark(*y_field);
    view.set_time(Time{7});
    draw(studio);
    check(marked(text_field(studio, "inspector-location-y")) && focused(studio, y_field) &&
        y_field->GetValue() == "123" && selects(*y_field, 1, 1) &&
        content_element(studio, "inspector-location-x-key") &&
        !has_class("inspector-location-x-key", "property-keyed"),
        "Key pane: a time change touched the focused draft, or keyed cube-2");
    check(view.remove_provider("check.state"), "Key pane: the keyer was not removed");
    draw(studio);
    y_field = text_field(studio, "inspector-location-y");
    check(!content_element(studio, "inspector-location-x-key") && y_field && !marked(y_field) &&
        focused(studio, y_field) && y_field->GetValue() == "123" && selects(*y_field, 1, 1),
        "Key pane: the rebuild without the keyer did not keep the focused draft and its caret");
    view.add_provider(keys);
    draw(studio);
    y_field = text_field(studio, "inspector-location-y");
    check(content_element(studio, "inspector-location-y-key") && y_field && focused(studio, y_field) &&
        y_field->GetValue() == "123" && selects(*y_field, 1, 1),
        "Key pane: the rebuild with the keyer did not keep the focused draft and its caret");
    studio.content->ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    check(transform_of(studio, "cube-2").translation.y == 123, "Key pane: Enter did not commit the kept draft");
    draw(studio);
    auto* z_field = text_field(studio, "inspector-location-z");
    check(z_field && z_field->Focus(), "Key pane: Location Z did not take focus");
    z_field->SetSelectionRange(0, 1);
    check(view.remove_provider("check.state"), "Key pane: the keyer was not removed again");
    draw(studio);
    z_field = text_field(studio, "inspector-location-z");
    check(z_field && focused(studio, z_field) && selects(*z_field, 0, 1),
        "Key pane: the rebuild did not keep an unedited field's focus and selected range");
    z_field->Blur();
    view.add_provider(keys);

    // C. A click keys after committing the draft, the glyph keys the color without a component, Enter and Space key,
    // a refusal reaches the status bar, a disabled button does nothing, and a view of another document is refused.
    view.set_time(Time{7});
    draw_frames(studio, 2);
    z_field = text_field(studio, "inspector-location-z");
    auto* x_key = content_element(studio, "inspector-location-x-key");
    check(z_field && x_key, "Key pane: cube-2 shows no Location Z or no button for Location X");
    runs.clear();
    type_into(studio, *z_field, "44");
    mark(*z_field);
    content_click(studio, *x_key);
    const auto* keyed_value = document.get("cube-2", "keyed");
    check(focused(studio, x_key) && transform_of(studio, "cube-2").translation.z == 44 && runs.size() == 1 &&
        keyed_value && std::get<std::string>(*keyed_value) == "translation.x" &&
        std::get<Time>(runs.front().at("time")) == Time{7} && undo.undo_label() == "Record Key",
        "Key pane: a click did not commit the draft and then key Location X at the view's time");
    check(actions.invoke("edit.undo") && !document.get("cube-2", "keyed") &&
        transform_of(studio, "cube-2").translation.z == 44 && actions.invoke("edit.undo") &&
        transform_of(studio, "cube-2").translation.z == 0 && actions.invoke("edit.redo") &&
        actions.invoke("edit.redo"), "Key pane: the commit and the key were not two undo steps in order");
    draw(studio);
    check(marked(text_field(studio, "inspector-location-z")), "Key pane: the key rebuilt the form");
    studio.selection.replace({"cube-1", "cube-2"}, "cube-1");
    draw_frames(studio, 2);
    runs.clear();
    auto* color_key = content_element(studio, "inspector-color-key");
    check(color_key && color_key->GetNumChildren() > 0, "Key pane: the color's button shows no glyph");
    color_key->ScrollIntoView(Rml::ScrollAlignment::Nearest);
    draw(studio);
    content_click(studio, *color_key->GetChild(0));
    keyed_value = document.get("cube-1", "keyed");
    check(runs.size() == 2 && keyed_value && std::get<std::string>(*keyed_value) == "all" &&
        runs.front().count("component") == 0, "Key pane: the color's glyph did not key both objects' colors whole");
    draw(studio);
    runs.clear();
    auto* scale_key = content_element(studio, "inspector-scale-z-key");
    studio.workbench.clear_focus();
    check(scale_key && scale_key->Focus() && focused(studio, scale_key), "Key pane: Scale Z's button took no focus");
    studio.content->ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    keyed_value = document.get("cube-2", "keyed");
    check(runs.size() == 2 && keyed_value && std::get<std::string>(*keyed_value) == "scale.z",
        "Key pane: Enter on a focused button did not key");
    studio.content->ProcessKeyDown(Rml::Input::KI_SPACE, 0);
    check(runs.size() == 4, "Key pane: Space on a focused button did not key");
    check(bool(operators.run(rename_object_operator, {{"object", std::string("cube-2")},
        {"name", std::string("Locked")}})), "Key pane: cube-2 was not renamed Locked");
    draw_frames(studio, 2);
    runs.clear();
    studio.alert.clear();
    const auto revision = document.revision();
    auto* rotation_key = content_element(studio, "inspector-rotation-y-key");
    check(rotation_key != nullptr, "Key pane: Properties shows no button for Rotation Y");
    content_click(studio, *rotation_key);
    draw_frames(studio, 2);
    check(runs.empty() && document.revision() == revision && shows_alert(studio, "The object is locked."),
        "Key pane: a refused key changed the document or did not reach the status bar");
    studio.alert.clear();
    draw(studio);
    rotation_key = content_element(studio, "inspector-rotation-y-key");
    check(rotation_key != nullptr, "Key pane: Properties lost the button for Rotation Y");
    rotation_key->SetAttribute("disabled", "disabled");
    check(bool(operators.run(rename_object_operator, {{"object", std::string("cube-2")},
        {"name", std::string("Cube 2")}})), "Key pane: cube-2 did not get its name back");
    content_click(studio, *rotation_key);
    check(runs.empty() && !studio.inspector.take_refusal(), "Key pane: a disabled button keyed or refused");
    Document stray;
    EvaluatedView elsewhere(stray);
    studio.context.evaluated = &elsewhere;
    auto* y_key = content_element(studio, "inspector-location-y-key");
    if (y_key) content_click(studio, *y_key);
    const auto refusal = studio.inspector.take_refusal();
    studio.context.evaluated = &view;
    check(y_key && refusal && !*refusal && !refusal->error.empty() && runs.empty(),
        "Key pane: a key through a view of another document was not refused with an error");
    draw_frames(studio, 2);

    // D. A field that a rebuild disables takes no draft: the name of two objects, one of which comes into being.
    studio.selection.replace({"cube-1", "cube-3"}, "cube-1");
    draw_frames(studio, 2);
    auto* name = text_field(studio, "inspector-name");
    check(name && !name->HasAttribute("disabled"), "Key pane: the name of one existing object is disabled");
    type_into(studio, *name, "Box");
    check(name->GetValue() == "Box", "Key pane: typing did not leave Box");
    check(actions.invoke(add_object_operator) && document.contains("cube-3"), "Key pane: Add Cube did not add cube-3");
    draw(studio);
    name = text_field(studio, "inspector-name");
    check(name && name->HasAttribute("disabled") && name->GetValue() != "Box" && !focused(studio, name),
        "Key pane: the disabled name took the draft or the focus");
    draw(studio);
    check(name_of(studio, "cube-1") == "Cube 1", "Key pane: the dropped draft renamed cube-1");

    check(view.remove_provider("check.state") && operators.remove("check.record"),
        "Key pane: the keyer or its operator was not removed");
    studio.selection.clear();
    studio.document.replace(Document());
    check(logged.size() == logged_before, "Key pane: the step logged a message");
}

// Timeline view. The timeline is the studio's panel view: Timeline in the View menu reveals the panel and focuses the
// rows. It draws a cube's clip, the playhead and the ruler's ticks in theme colors over the panel's background, idles
// while paused, selects on a click, zooms at the pointer, moves item focus with Ctrl and the arrows and selects with
// Enter, publishes its controls and takes their requests, loses keyboard focus to the workbench and gets it back,
// follows a theme switch in one frame, opens its context menu at the pointer through the studio at framebuffer scales 1
// and 2, and from the keyboard, and plays on the studio's clock, asking for frames only while it plays.
void check_timeline_view(Studio& studio, GLFWwindow* window, double& seconds) {
    auto& actions = studio.actions;
    auto& workbench = studio.workbench;
    auto& timeline = studio.timeline;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& published = studio.accessibility;
    const auto focus_key = [&] { return studio.keys.get(timeline_focus_key) == ContextValue{true}; };
    // Keep the panel background below the rows visible for sampling even with the Bezier handles open.
    const auto panel = studio.layout.extent(ViewArea::Panel);
    studio.layout.extent(ViewArea::Panel).resize(300, check_height);

    // cube-1 keyed at frames 1 and 49: a track with one clip, and the cube's rows below it.
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Timeline view: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 49);
    press_key(window, GLFW_KEY_I);
    const auto sequence = timeline.sequence();
    check(!sequence.empty() && document.children(sequence).size() == 1, "Timeline view: the keys made no one track");
    std::string clip;
    for (const auto& child : document.children(document.children(sequence).front()))
        if (document.type(child) == clip_type) clip = child;
    check(!clip.empty(), "Timeline view: the track holds no clip");
    const auto clip_item = "clip/" + clip;

    // Timeline, in the palette and the View menu, reveals the collapsed panel and focuses the rows.
    check(palette_lists(actions.actions_at("palette"), timeline_action) &&
        palette_lists(actions.actions_at("menubar.view"), timeline_action),
        "Timeline view: Timeline is not in the palette and the View menu");
    studio.layout.set_collapsed(ViewArea::Panel, true);
    expect_settles(studio, "Timeline view: the studio did not idle with the panel collapsed");
    check(!timeline.canvas() || !timeline.canvas()->element()->IsVisible(true),
        "Timeline view: the collapsed panel still shows the timeline");
    click(studio, workbench.bounds(menu_bar_title("view")));
    choose(studio, timeline_action);
    expect_settles(studio, "Timeline view: revealing the timeline left frames to draw");
    check(!studio.layout.collapsed(ViewArea::Panel) && timeline.canvas() &&
        timeline.canvas()->element()->IsVisible(true) && focused(studio, timeline.canvas()->element()) && focus_key(),
        "Timeline view: Timeline did not reveal the panel and focus the rows");
    auto& rows = *timeline.canvas();
    auto& ruler = *timeline.ruler();
    expect_no_device_errors(studio, "Timeline view: reveal");

    // An open, paused, unchanged timeline draws no frame.
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Timeline view: an open, paused, unchanged timeline asked for a frame");
    }

    // The clip, the playhead and a major tick of the ruler draw their theme colors over the panel's background.
    const auto ratio = [&] { return double(studio.frame.scale * studio.frame.framebuffer_scale); };
    const auto size_of = [&](Canvas& canvas) {
        const auto size = canvas.element()->GetBox().GetSize(Rml::BoxArea::Content);
        return CanvasPoint{size.x / ratio(), size.y / ratio()};
    };
    const auto clip_point = [&] {
        const auto bounds = rows.item_bounds(clip_item);
        check(bounds.has_value(), "Timeline view: the clip is not drawn");
        const double left = std::max<double>(bounds->x, 0), right = std::min<double>(bounds->x + bounds->width,
            size_of(rows).x);
        return CanvasPoint{left + (right - left) * 3 / 4, bounds->y + bounds->height / 2};
    };
    // Below the rows of the track, the cube and its transform.
    const auto empty_point = [&] {
        const auto size = size_of(rows);
        const double bottom = rows.view().to_view({0, timeline_track_height + 2 * timeline_row_height}).y;
        check(size.y > bottom + 8, "Timeline view: the rows canvas has no room below the rows");
        return CanvasPoint{size.x / 2 + 0.5, size.y - 3};
    };
    const auto major_tick = [&]() -> CanvasPoint {
        for (int number = 0; number <= 250; ++number) {
            const auto tick = ruler.item_bounds("ruler.tick/" + std::to_string(number));
            if (tick && tick->height >= timeline_ruler_height - 1 && tick->x > 4 && tick->x < size_of(ruler).x - 4)
                return {tick->x + tick->width / 2, 3};
        }
        check(false, "Timeline view: the ruler shows no major tick");
        return {};
    };
    const auto expect_colors = [&](const char* failure) {
        const auto base = theme_color(studio, "panel.background");
        const auto playhead = rows.item_bounds("playhead");
        check(playhead.has_value(), failure);
        const auto tick = major_tick();
        check(shows(frame_pixel(studio, canvas_pixel(studio, rows, empty_point())), base) &&
            shows(frame_pixel(studio, canvas_pixel(studio, rows, clip_point())),
                over(theme_color(studio, "charts.blue"), base)) &&
            shows(frame_pixel(studio, canvas_pixel(studio, rows, {playhead->x + playhead->width / 2,
                empty_point().y})), over(theme_color(studio, "focusBorder"), base)) &&
            shows(frame_pixel(studio, canvas_pixel(studio, ruler, tick)),
                over(theme_color(studio, "editorRuler.foreground"), base)), failure);
    };
    expect_colors("Timeline view: the panel, the clip, the playhead or a tick does not draw its theme color");
    // The pane paints panel.background, not the side bars' color, which the built-in themes happen to share.
    const auto side_bar = theme_color(studio, "sideBar.background");
    workbench.set_color_customizations({{"panel.background",
        ThemeColor{255 - side_bar.r, 255 - side_bar.g, 255 - side_bar.b, 1}}});
    draw(studio);
    expect_colors("Timeline view: the timeline does not paint a customized panel.background in one frame");
    workbench.set_color_customizations({});
    draw(studio);
    expect_colors("Timeline view: the timeline did not follow the customization's removal");

    // A click selects the clip, which draws the selected fill in that frame.
    canvas_click(studio, rows, clip_point());
    draw(studio);
    check(timeline.selection().objects() == std::vector<std::string>{clip} &&
        shows(frame_pixel(studio, canvas_pixel(studio, rows, clip_point())),
            over(theme_color(studio, "list.activeSelectionBackground"), theme_color(studio, "panel.background"))),
        "Timeline view: a click did not select the clip under it");
    expect_idle(studio, "Timeline view: the frame after a click left another frame to draw");

    // Ctrl+wheel zooms the frames and keeps the clip under the pointer within a pixel.
    const auto anchor = clip_point();
    const auto before = rows.view();
    const auto under = before.to_content(anchor);
    const auto hit = rows.hit(anchor);
    canvas_pointer(studio, rows, anchor);
    studio.content->ProcessMouseWheel(Rml::Vector2f(0, -2), Rml::Input::KM_CTRL);
    draw(studio);
    check(hit == clip_item && rows.view().scale_x > before.scale_x && rows.view().scale_y == before.scale_y &&
        rows.view().origin.y == before.origin.y && std::abs(rows.view().to_view(under).x - anchor.x) * ratio() < 1 &&
        rows.hit(anchor) == hit,
        "Timeline view: Ctrl+wheel did not zoom the frames about the pointer");
    expect_idle(studio, "Timeline view: the frame after a zoom left another frame to draw");
    studio.content->ProcessMouseWheel(Rml::Vector2f(0, 2), Rml::Input::KM_CTRL);
    draw(studio);
    expect_settles(studio, "Timeline view: the frame after the zoom back left another frame to draw");

    // The published frame holds the rows' list and the selected clip, in logical pixels.
    const auto offset = rows.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    const auto control = std::string("host/canvas/timeline/item/") + clip_item;
    check(!published.controls.empty() && published.controls.front().id == "host/canvas/timeline" &&
        published.controls.front().role == AccessibleRole::List &&
        std::abs(published.controls.front().bounds.x - offset.x / studio.frame.framebuffer_scale) < 1 &&
        std::any_of(published.controls.begin(), published.controls.end(), [&](const AccessibleControl& item) {
            return item.id == control && item.selected == true;
        }) && canvas_controls(published),
        "Timeline view: the published frame does not hold the focused rows and the selected clip");

    // Ctrl with Home and End moves item focus, and Enter selects the focused item.
    const auto key = [&](Rml::Input::KeyIdentifier code, int modifiers) {
        studio.content->ProcessKeyDown(code, modifiers);
        studio.content->ProcessKeyUp(code, modifiers);
        draw(studio);
    };
    key(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string last(rows.focused_item());
    key(Rml::Input::KI_RETURN, 0);
    const auto chosen = timeline.selection().objects();
    check(!last.empty() && last != clip_item && !chosen.empty() &&
        std::all_of(chosen.begin(), chosen.end(),
            [&](const std::string& id) { return document.type(id) == key_type; }) &&
        published.focused == "host/canvas/timeline/item/" + last,
        "Timeline view: Ctrl+End and Enter did not focus and select the last diamond");
    // A refused edit in the key strip reaches the status bar through the timeline's refusals and changes nothing.
    draw(studio);
    auto* value = field(studio, "timeline-key-value");
    check(value != nullptr, "Timeline view: the key strip shows no value for the selected key");
    const auto unchanged = undo.state();
    studio.alert.clear();
    press_enter(*value, "abc");
    // The frame that applies the strip's draft takes its refusal and asks for the frame that shows it; then nothing
    // is left to draw, the field's caret aside, which asks for no frame.
    draw(studio);
    check(studio.alert == "Enter a finite number." && studio.frame_needed(),
        "Timeline view: the frame that refused the strip's draft did not ask for the frame that shows it");
    draw(studio);
    check(shows_alert(studio, "Enter a finite number.") && undo.state() == unchanged,
        "Timeline view: a refused edit in the key strip did not reach the status bar, or changed the document");
    expect_idle(studio, "Timeline view: the studio did not idle after the strip's refusal showed");
    studio.alert.clear();
    draw(studio);
    key(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    key(Rml::Input::KI_RETURN, 0);
    check(rows.focused_item() == clip_item && timeline.selection().objects() == std::vector<std::string>{clip},
        "Timeline view: Ctrl+Home and Enter did not focus and select the clip");
    // Ctrl with an arrow moves item focus to the neighbour in that direction: down from the clip to the summary
    // diamond below it, left to the summary at frame 1, right back, and up to the clip.
    key(Rml::Input::KI_DOWN, Rml::Input::KM_CTRL);
    const std::string below(rows.focused_item());
    key(Rml::Input::KI_LEFT, Rml::Input::KM_CTRL);
    const std::string left(rows.focused_item());
    key(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
    const std::string back(rows.focused_item());
    key(Rml::Input::KI_UP, Rml::Input::KM_CTRL);
    check(below.rfind("summary/", 0) == 0 && left.rfind("summary/", 0) == 0 && left != below &&
        rows.item_bounds(left)->x < rows.item_bounds(below)->x && back == below && rows.focused_item() == clip_item,
        "Timeline view: Ctrl with the arrows did not move item focus to the neighbours");
    key(Rml::Input::KI_DOWN, Rml::Input::KM_CTRL);
    key(Rml::Input::KI_RETURN, 0);
    const auto summary = timeline.selection().objects();
    check(rows.focused_item() == below && !summary.empty() && std::all_of(summary.begin(), summary.end(),
        [&](const std::string& id) { return document.type(id) == key_type; }),
        "Timeline view: Enter did not select the keys of the focused diamond");
    key(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    expect_no_device_errors(studio, "Timeline view: keys");

    // Keyboard input that moves to the workbench takes the rows' focus, and a click on empty space gives it back. The
    // Command Palette takes it too, and closing it gives it back.
    check(workbench.focus_control(add_object_operator), "Timeline view: the toolbar's Add Cube took no focus");
    draw(studio);
    check(!focused(studio, rows.element()) && !focus_key() && !canvas_controls(published),
        "Timeline view: the rows kept keyboard focus while the workbench took it");
    canvas_click(studio, rows, empty_point());
    draw(studio);
    check(focused(studio, rows.element()) && canvas_controls(published),
        "Timeline view: a click on empty space did not focus the rows");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT), "Timeline view: no palette");
    draw(studio);
    check(!focused(studio, rows.element()) && !canvas_controls(published),
        "Timeline view: the rows kept keyboard focus under the palette");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    expect_settles(studio, "Timeline view: closing the palette left frames to draw");
    check(focused(studio, rows.element()) && focus_key(), "Timeline view: closing the palette did not give the rows "
        "their focus back");

    // Requests for the rows' controls reach the timeline alone: Focus moves item focus, and Invoke selects.
    check(workbench.focus_control(add_object_operator), "Timeline view: the toolbar's Add Cube took no focus again");
    draw(studio);
    check(studio.route_accessibility({AccessibleAction::Focus, control, ""}) &&
        studio.route_accessibility({AccessibleAction::Invoke, "host/canvas/timeline/item/" + last, ""}) &&
        !studio.route_accessibility({AccessibleAction::Focus, "host/canvas/timeline-ruler", ""}) &&
        !studio.route_accessibility({AccessibleAction::Focus, "host/other", ""}),
        "Timeline view: the studio did not route the rows' requests to the timeline alone");
    draw(studio);
    check(rows.focused_item() == clip_item && focused(studio, rows.element()) &&
        workbench.focused_control().empty() && timeline.selection().objects() == chosen,
        "Timeline view: a Focus request did not focus the clip and the rows, or Invoke did not select the diamond");
    expect_settles(studio, "Timeline view: the requests left frames to draw");

    const auto next_region = [&] {
        press_key(window, GLFW_KEY_F6);
        draw(studio);
    };
    const auto header = [&](std::string_view mount, const char* failure) {
        next_region();
        auto* button = workbench_document().GetContext()->GetFocusElement();
        check(workbench.view_header_focused(mount) && button && button->IsPseudoClassSet("focus-visible") &&
            !focused(studio, rows.element()) && !canvas_controls(published), failure);
    };
    header("primary", "F6: the primary side bar header did not take visible keyboard focus");
    next_region();
    check(workbench.toolbar_focused(), "F6: the toolbar did not take focus after the primary side bar");
    next_region();
    check(workbench.focused_control() == editor_tab(studio, studio.controller.editors().active()),
        "F6: the active editor tab did not take focus after the toolbar");
    header("secondary", "F6: the secondary side bar header did not take visible keyboard focus");
    header({}, "F6: the panel header did not take visible keyboard focus");
    next_region();
    check(workbench.status_bar_focused(), "F6: the status bar did not take focus after the panel");
    header(command_center_mount, "F6: the Command Center did not take visible keyboard focus");
    next_region();
    check(focused(studio, rows.element()) && !workbench.keyboard_active() && rows.focused_item() == clip_item &&
        timeline.selection().objects() == chosen && canvas_controls(published),
        "F6 return: leaving the Command Center did not restore the canvas focus and selection");
    press_key(window, GLFW_KEY_DOWN, GLFW_MOD_CONTROL);
    draw(studio);
    check(rows.focused_item() != clip_item, "F6 return: the next arrow did not reach the canvas");
    press_key(window, GLFW_KEY_UP, GLFW_MOD_CONTROL);
    draw(studio);
    check(rows.focused_item() == clip_item, "F6 return: the canvas focus did not return to the clip");

    const std::string focus_before(rows.focused_item());
    const auto selection_before = timeline.selection().objects();
    studio.open_palette();
    check(!studio.route_accessibility({AccessibleAction::Focus, "host/canvas/timeline/item/" + last, ""}) &&
        !studio.route_accessibility({AccessibleAction::Invoke, control, ""}) &&
        rows.focused_item() == focus_before && timeline.selection().objects() == selection_before,
        "Modal accessibility: background canvas requests were accepted while the picker owned input");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    studio.frame.blocked = true;
    press_key(window, GLFW_KEY_F6);
    check(!workbench.keyboard_active() && focused(studio, rows.element()),
        "F6: a blocked frame let the workbench take canvas focus");
    check(!studio.route_accessibility({AccessibleAction::Focus, control, ""}) &&
        !studio.route_accessibility({AccessibleAction::Invoke, control, ""}),
        "Modal accessibility: background canvas requests were accepted while the frame was blocked");
    studio.frame.blocked = false;

    // A theme switch recolors the timeline in the frame it takes effect.
    studio.frame.light = true;
    draw(studio);
    expect_colors("Timeline view: the light theme did not recolor the timeline in one frame");
    studio.frame.light = false;
    draw(studio);
    expect_colors("Timeline view: the dark theme did not recolor the timeline in one frame");
    expect_no_device_errors(studio, "Timeline view: themes");

    // A right click on the clip opens the timeline's menu at the pointer, through the studio's menu path with the
    // request's context, and Delete Timeline Items deletes the clip in one undo step.
    const auto right_click = [&](CanvasPoint at, int framebuffer_scale) {
        canvas_pointer(studio, rows, at);
        workbench.clear_focus();
        studio.content->ProcessMouseButtonDown(1, 0);
        studio.content->ProcessMouseButtonUp(1, 0);
        draw(studio, check_width, check_height, framebuffer_scale);
        const auto pixel = canvas_pixel(studio, rows, at);
        const float scale = studio.frame.framebuffer_scale;
        return std::array<float, 2>{pixel[0] / scale, pixel[1] / scale};
    };
    auto pointer = right_click(clip_point(), 1);
    check(workbench.quick_pick_open() && studio.menu && studio.menu->surface == timeline_context_surface &&
        menu_at(studio, pointer), "Timeline view: a right click did not open the timeline's menu at the pointer");
    const auto state = undo.state();
    choose(studio, delete_timeline_items_operator);
    draw(studio);
    check(!document.contains(clip) && undo.undo_label() == "Delete Timeline Items" && !workbench.quick_pick_open(),
        "Timeline view: Delete Timeline Items in the menu did not delete the clip");
    check(actions.invoke("edit.undo") && undo.state() == state && document.contains(clip),
        "Timeline view: undo did not bring the clip back");
    expect_settles(studio, "Timeline view: the studio did not idle after the menu");
    // The Menu key opens it for the focused item, and Escape closes it and gives the rows their focus back.
    canvas_click(studio, rows, empty_point());
    draw(studio);
    key(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    key(Rml::Input::KI_APPS, 0);
    draw(studio);
    check(workbench.quick_pick_open() && studio.menu && studio.menu->surface == timeline_context_surface &&
        workbench.quick_pick_bounds(delete_timeline_items_operator).height > 0,
        "Timeline view: the Menu key did not open the timeline's menu");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    expect_settles(studio, "Timeline view: closing the menu left frames to draw");
    check(!workbench.quick_pick_open() && !studio.menu && focused(studio, rows.element()),
        "Timeline view: closing the menu did not give the rows their focus back");
    // At framebuffer scale 2 the menu still opens at the pointer, in logical coordinates.
    draw(studio, check_width, check_height, 2);
    draw(studio, check_width, check_height, 2);
    pointer = right_click(clip_point(), 2);
    draw(studio, check_width, check_height, 2);
    check(workbench.quick_pick_open() && studio.menu && menu_at(studio, pointer),
        "Timeline view: at framebuffer scale 2 the menu did not open at the pointer");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio, check_width, check_height, 2);
    draw(studio);
    expect_settles(studio, "Timeline view: the studio did not idle after the menu at scale 2");

    // With the rows focused, I keys the selection, and Space plays on the studio's clock: every frame asks for the
    // next while it plays, and none once Space pauses it.
    go_to_frame(studio, 13);
    canvas_click(studio, rows, empty_point());
    draw(studio);
    expect_settles(studio, "Timeline view: the studio did not idle with the rows focused");
    check(focused(studio, rows.element()), "Timeline view: a click on empty space did not focus the rows");
    const auto keyed = undo.state();
    press_key(window, GLFW_KEY_I);
    check(undo.undo_label() == "Key Property" && undo.state() != keyed && actions.invoke("edit.undo") &&
        undo.state() == keyed, "Timeline view: I with the rows focused did not key the selection");
    const auto playhead_at = timeline.transport().playhead();
    press_key(window, GLFW_KEY_K);
    draw(studio);
    check(undo.state() == keyed && timeline.transport().playhead() == playhead_at &&
        !timeline.transport().playing() && focused(studio, rows.element()),
        "Timeline view: K with the rows focused did something");
    expect_settles(studio, "Timeline view: the studio did not idle after the key");
    go_to_frame(studio, 1);
    expect_settles(studio, "Timeline view: the studio did not idle on frame 1");
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    check(timeline.transport().playing() && studio.frame_needed(),
        "Timeline view: Space did not play, or playback asked for no frame");
    // Each played frame renders the viewport once and moves the playhead's item.
    auto renders = studio.viewport.renderer()->render_count();
    auto playhead_x = rows.item_bounds("playhead")->x;
    for (int frames = 2; frames <= 4; ++frames) {
        seconds += 1.0 / 24;
        draw(studio);
        check(timeline.transport().playhead() == frame_at_24(frames) &&
            studio.evaluated.time() == frame_at_24(frames) && studio.frame_needed(),
            "Timeline view: playback did not show the clock's frame and ask for the next");
        check(studio.viewport.renderer()->render_count() == renders + 1 && rows.item_bounds("playhead")->x > playhead_x,
            "Timeline view: a played frame did not render the viewport once or move the playhead");
        renders = studio.viewport.renderer()->render_count();
        playhead_x = rows.item_bounds("playhead")->x;
        // A display faster than the sequence's rate draws frames where the clock has not reached the next frame:
        // nothing new shows, and playback still asks for the next frame, which only the timeline knows.
        seconds += .1 / 24;
        draw(studio);
        check(timeline.transport().playhead() == frame_at_24(frames) && studio.frame_needed() &&
            studio.viewport.renderer()->render_count() == renders,
            "Timeline view: a playing frame that showed no new time stopped asking for frames, or rendered");
    }
    // Space while frame 4 shows pauses on frame 4, though the clock passed frame 5 before the frame that applies it.
    seconds += 1.25 / 24;
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    expect_settles(studio, "Timeline view: a paused timeline asked for frames");
    check(!timeline.transport().playing() && timeline.transport().playhead() == frame_at_24(4),
        "Timeline view: Space did not pause on the frame shown");
    seconds += 1.0 / 24;
    check(idles(studio), "Timeline view: the clock moved a paused timeline");
    draw(studio);
    check(timeline.transport().playhead() == frame_at_24(4), "Timeline view: the clock moved a paused timeline");

    // A clip drag that the release refuses, in the timeline's tick, shows the alert in the next frame and then idles:
    // c, dragged 40 frames left onto a, would overlap b.
    studio.selection.clear();
    {
        Document clips;
        clips.apply(Change().create("seq", sequence_type, {{start_property, frame_at_24(0)},
                {duration_property, frame_at_24(100)}})
            .create_child("seq", "track-1", track_type)
            .create_child("track-1", "a", clip_type, {{start_property, frame_at_24(0)},
                {duration_property, frame_at_24(10)}})
            .create_child("track-1", "b", clip_type, {{start_property, frame_at_24(20)},
                {duration_property, frame_at_24(20)}})
            .create_child("track-1", "c", clip_type, {{start_property, frame_at_24(30)},
                {duration_property, frame_at_24(20)}}));
        studio.document.replace(std::move(clips));
    }
    studio.alert.clear();
    expect_settles(studio, "Timeline view: the studio did not idle with three clips");
    const auto c_bounds = timeline.canvas()->item_bounds("clip/c");
    check(c_bounds.has_value(), "Timeline view: clip c is not drawn");
    const CanvasPoint grip{c_bounds->x + c_bounds->width / 2, c_bounds->y + c_bounds->height / 2};
    const double step = 40 * timeline.canvas()->view().scale_x / 3;
    canvas_pointer(studio, *timeline.canvas(), grip);
    workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, 0);
    for (int move = 1; move <= 3; ++move) {
        canvas_pointer(studio, *timeline.canvas(), {grip.x - step * move, grip.y});
        draw(studio);
    }
    studio.content->ProcessMouseButtonUp(0, 0);
    draw(studio);
    check(studio.alert == "Clips on one track cannot overlap." && studio.frame_needed(),
        "Timeline view: the frame that refused a clip drag did not ask for the frame that shows the alert");
    draw(studio);
    check(shows_alert(studio, "Clips on one track cannot overlap.") && !undo.can_undo(),
        "Timeline view: the refused clip drag did not show its alert, or changed the document");
    expect_idle(studio, "Timeline view: the studio did not idle after the refused drag's alert");
    studio.alert.clear();

    studio.selection.clear();
    studio.document.replace(Document());
    studio.layout.extent(ViewArea::Panel) = panel;
    expect_settles(studio, "Timeline view: the studio did not idle after the step");
    expect_no_device_errors(studio, "Timeline view: end");
}

// Timeline menus. The timeline's menu carries the context of the request that raised it: a right click on the
// transform's property row at frame 25 offers Insert Key Here, which keys the row's components there in one undo step
// and selects the new keys. A menu raised from the keyboard activates its first row on Enter. It replaces a palette or
// a tab menu that was open, and it closes when the pane hides, the timeline detaches or the document is replaced. A
// press on content that takes no focus cancels the rows' focus return, as for any content element.
void check_timeline_menus(Studio& studio, GLFWwindow* window) {
    auto& actions = studio.actions;
    auto& workbench = studio.workbench;
    auto& timeline = studio.timeline;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;

    // cube-1 keyed at frames 1 and 49, with the timeline's rows focused.
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Timeline menus: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 49);
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 1);
    expect_settles(studio, "Timeline menus: the studio did not idle with the keys");
    // The rows canvas, which a detach destroys and an attach makes again.
    const auto rows = [&]() -> Canvas& {
        check(timeline.canvas() != nullptr, "Timeline menus: the timeline shows no rows");
        return *timeline.canvas();
    };
    const auto track = document.children(timeline.sequence()).front();
    const auto row_middle = [&] {
        const auto diamond = rows().item_bounds("keys/property/" + track + "/cube-1/transform/" +
            std::to_string(frame_at_24(49).flicks));
        check(diamond.has_value(), "Timeline menus: the transform's row shows no diamond at frame 49");
        return diamond->y + diamond->height / 2;
    };
    const auto at_frame = [&](double number) {
        return CanvasPoint{(number - rows().view().origin.x) * rows().view().scale_x, row_middle()};
    };
    const auto right_click = [&](CanvasPoint at) {
        canvas_pointer(studio, rows(), at);
        workbench.clear_focus();
        studio.content->ProcessMouseButtonDown(1, 0);
        studio.content->ProcessMouseButtonUp(1, 0);
        draw(studio);
    };
    const auto timeline_menu = [&] {
        return workbench.quick_pick_open() && studio.menu && studio.menu->surface == timeline_context_surface &&
            workbench.quick_pick_bounds(insert_key_here_action).height > 0;
    };
    const auto dismiss = [&](const char* failure) {
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        expect_settles(studio, failure);
        check(!workbench.quick_pick_open() && !studio.menu, failure);
    };

    // Insert Key Here keys the transform's components at the pointer's frame in one undo step.
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: a right click on the property row did not open the menu");
    const auto state = undo.state();
    choose(studio, insert_key_here_action);
    draw(studio);
    const auto inserted = timeline.selection().objects();
    check(undo.state() != state && undo.undo_label() == "Insert Key Here" && inserted.size() == 9 &&
        std::all_of(inserted.begin(), inserted.end(), [&](const std::string& id) {
            return document.type(id) == key_type;
        }), "Timeline menus: Insert Key Here did not key the row in one step and select the new keys");
    go_to_frame(studio, 25);
    check(evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed &&
        evaluated.state("cube-1", object_transform_property, "scale.z") == PropertyState::Keyed,
        "Timeline menus: Insert Key Here did not key the transform at the pointer's frame");
    check(actions.invoke("edit.undo") && undo.state() == state &&
        evaluated.state("cube-1", object_transform_property, "translation.x") != PropertyState::Keyed,
        "Timeline menus: undo did not take the inserted keys back in one step");
    expect_settles(studio, "Timeline menus: the studio did not idle after the insert");

    // Shift+F10 on the focused diamond opens the menu, whose first row Enter activates: Constant Interpolation.
    canvas_click(studio, rows(), at_frame(1));
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
    draw(studio);
    check(timeline_menu(), "Timeline menus: Shift+F10 did not open the menu for the focused diamond");
    const auto keys = timeline.selection().objects();
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    draw(studio);
    check(!keys.empty() && std::all_of(keys.begin(), keys.end(), [&](const std::string& id) {
            const auto* value = document.get(id, interpolation_property);
            return value && std::get<std::string>(*value) == "constant";
        }) && undo.undo_label() == "Set Interpolation" && !workbench.quick_pick_open(),
        "Timeline menus: Enter in a menu raised from the keyboard did not run its first row");
    check(actions.invoke("edit.undo"), "Timeline menus: undo did not run");
    expect_settles(studio, "Timeline menus: the studio did not idle after the keyboard menu");

    // The timeline's menu replaces an open palette, and an open tab menu.
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Timeline menus: no palette");
    draw(studio);
    right_click(at_frame(25));
    check(timeline_menu() && workbench.quick_pick_bounds("edit.undo").height == 0,
        "Timeline menus: the menu did not replace the palette");
    dismiss("Timeline menus: the menu that replaced the palette did not close cleanly");
    context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    check(studio.controller.editor_menu_open(), "Timeline menus: the tab menu did not open");
    right_click(at_frame(25));
    draw(studio);
    check(timeline_menu() && !studio.controller.editor_menu_open() &&
        workbench.quick_pick_bounds("split-right").height == 0,
        "Timeline menus: the menu did not replace the tab menu");
    dismiss("Timeline menus: the menu that replaced the tab menu did not close cleanly");

    // The menu closes when the panel hides, the timeline detaches or the document is replaced.
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: the menu did not open before the hide");
    studio.layout.set_collapsed(ViewArea::Panel, true);
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu, "Timeline menus: the menu stayed open over a hidden pane");
    studio.layout.set_collapsed(ViewArea::Panel, false);
    expect_settles(studio, "Timeline menus: the studio did not idle with the panel back");
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: the menu did not open before the detach");
    studio.detach(studio.timeline);
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu && studio.offered.empty(),
        "Timeline menus: the menu stayed open after the timeline detached");
    studio.attach(studio.timeline);
    expect_settles(studio, "Timeline menus: the studio did not idle with the timeline back");
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: the menu did not open before the replace");
    studio.document.replace(Document(document));
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu, "Timeline menus: the menu stayed open over a new document");
    expect_settles(studio, "Timeline menus: the studio did not idle after the replace");

    // A press on content that takes no focus, while the workbench holds the keyboard, cancels the rows' focus return.
    auto& canvas = rows();
    canvas_click(studio, canvas, at_frame(1));
    draw(studio);
    check(focused(studio, canvas.element()), "Timeline menus: a click did not focus the rows");
    check(workbench.focus_control(add_object_operator), "Timeline menus: the toolbar's Add Cube took no focus");
    auto* content = studio.context.content->GetOwnerDocument();
    auto* decoration = content->AppendChild(content->CreateElement("div"));
    for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"}, {"left", "0px"},
            {"top", "0px"}, {"width", "4px"}, {"height", "4px"}, {"z-index", "1"}, {"focus", "none"}})
        decoration->SetProperty(name, value);
    draw(studio);
    check(!focused(studio, canvas.element()), "Timeline menus: the rows kept focus while the workbench took it");
    studio.content->ProcessMouseMove(1, 1, 0);
    check(studio.content->GetHoverElement() == decoration, "Timeline menus: the press missed the decoration");
    workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, 0);
    studio.content->ProcessMouseButtonUp(0, 0);
    draw(studio);
    check(!focused(studio, canvas.element()) && studio.content->GetFocusElement() == content &&
        workbench.focused_control().empty(), "Timeline menus: a press on empty content did not cancel the rows' focus "
        "return");
    content->RemoveChild(decoration);
    studio.content->ProcessMouseMove(0, 0, 0);
    studio.selection.clear();
    check(actions.invoke(new_action) && document.objects().empty(), "Timeline menus: New did not empty the document");
    expect_settles(studio, "Timeline menus: the studio did not idle after the step");
}

// Strip drafts. A file command commits the key strip's pending draft first, as it commits a Properties draft: Save
// writes it and leaves the document saved, a refused draft stops the save with its reason, and Exit and New count a
// draft as an unsaved change and ask.
void check_strip_drafts(Studio& studio, GLFWwindow* window) {
    auto& actions = studio.actions;
    auto& workbench = studio.workbench;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    TemporaryDirectory directory(studio);
    const auto file = directory.path / "strip.rvis-project";
    const auto sevens = [](const Document& keys) {
        int count = 0;
        for (const auto& id : keys.objects()) {
            const auto* value = keys.type(id) == key_type ? keys.get(id, value_property) : nullptr;
            count += value && std::get<double>(*value) == 7 ? 1 : 0;
        }
        return count;
    };

    // cube-1 keyed at frames 1 and 49 and saved, and the strip showing a key of the last diamond.
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Strip drafts: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 49);
    press_key(window, GLFW_KEY_I);
    check(studio.save_as(file), "Strip drafts: save_as() did not start");
    finish_file_job(studio, "Strip drafts: the save did not complete");
    expect_settles(studio, "Strip drafts: the studio did not idle after the save");
    auto* rows = studio.timeline.canvas();
    check(rows && !undo.modified(), "Strip drafts: the timeline shows no rows, or the save left the document modified");
    const auto size = rows->element()->GetBox().GetSize(Rml::BoxArea::Content);
    const double ratio = studio.frame.scale * studio.frame.framebuffer_scale;
    canvas_click(studio, *rows, {size.x / ratio / 2 + .5, size.y / ratio - 3});
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    draw(studio);
    expect_settles(studio, "Strip drafts: the studio did not idle with a key selected");
    auto* value = field(studio, "timeline-key-value");
    check(value && sevens(document) == 0, "Strip drafts: the strip shows no value for the selected key");

    // Ctrl+S with 7 typed and no Enter saves the 7, and the document is saved after it.
    check(value->Focus(), "Strip drafts: the value took no focus");
    value->SetValue("7");
    press_key(window, GLFW_KEY_END);
    press_key(window, GLFW_KEY_F6);
    draw_once(studio);
    check(workbench.keyboard_active() && !undo.modified(), "F6: leaving the key strip committed its draft");
    press_key(window, GLFW_KEY_BACKSPACE);
    press_key(window, GLFW_KEY_F6, GLFW_MOD_SHIFT);
    draw_once(studio);
    check(!workbench.keyboard_active() && focused(studio, value) && value->GetValue() == "7" && !undo.modified(),
        "Shift+F6: a workbench key edited the draft or the field lost focus on return");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, GLFW_MOD_CONTROL) && studio.file_operation == FileOperation::Save,
        "Strip drafts: Ctrl+S did not start a save");
    finish_file_job(studio, "Strip drafts: the save of the draft did not complete");
    draw(studio);
    check(sevens(document) == 1 && sevens(load_project(file)) == 1 && !undo.modified() &&
        shows_title(studio, window, "strip"), "Strip drafts: the save did not hold the strip's draft, or left the "
        "document modified");

    // A refused draft stops the save with its reason and changes nothing.
    auto state = undo.state();
    check(value->Focus(), "Strip drafts: the value took no focus again");
    value->SetValue("abc");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, GLFW_MOD_CONTROL) && studio.file_operation == FileOperation::None &&
        undo.state() == state, "Strip drafts: a refused draft did not stop the save");
    draw(studio);
    check(shows_alert(studio, "Enter a finite number.") && value->GetValue() == "7",
        "Strip drafts: the refused draft's reason is not the alert, or the field does not show 7 again");
    studio.alert.clear();
    value->Blur();
    draw(studio);
    expect_settles(studio, "Strip drafts: the studio did not idle after the refused draft");
    check(undo.state() == state && studio.alert.empty(), "Strip drafts: leaving the refused field changed something");

    // Exit and New with a draft on a saved document ask about the unsaved change, and Cancel keeps it.
    for (const char* command : {"studio.exit", new_action}) {
        check(value->Focus(), "Strip drafts: the value took no focus for a command");
        value->SetValue("5");
        check(actions.invoke(command), "Strip drafts: the command did not run");
        draw(studio);
        check(studio.prompt.active() && workbench.quick_pick_open() && !glfwWindowShouldClose(window) &&
            undo.modified() && document.contains("cube-1"), "Strip drafts: a command with a draft did not ask");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(!studio.prompt.active() && actions.invoke("edit.undo") && !undo.modified(),
            "Strip drafts: Cancel did not keep the document, or the draft was not one undo step");
        expect_settles(studio, "Strip drafts: the studio did not idle after the question");
    }
    studio.selection.clear();
    check(actions.invoke(new_action) && document.objects().empty(), "Strip drafts: New did not empty the document");
    expect_settles(studio, "Strip drafts: the studio did not idle after the step");
}

// Timeline. The spec's done-when, on an empty document with cube-1 added and selected, through the window's keys, the
// content's pointer and the timeline's canvases, with the clock the check lends: I at frame 1 keys x = 0 and makes
// Sequence 1; at frame 49, reached with Right on the focused rows, a Ctrl+drag to x = 4 keys through the commit
// operator; a Ctrl+drag during playback records each frame it moves at from the curve it began with, and Escape takes
// one back; play draws every frame and pause idles on a stable frame; ruler clicks seek to frames 1, 25 and 49, where
// the cube's tint lies where the cube stored at x = 0, 2 and 4 draws it; loop wraps and Loop off stops; playback moves
// the cube with the panel collapsed; a key drag and a clip drag are one step each; the rows publish every clip and
// diamond and take their requests; Delete takes cube-1's channels in its step; and every edit undoes to the empty
// document and redoes, byte for byte. Each change shows in the first frame drawn after it, and the studio then idles,
// except while it plays. Expected poses come from the view the drag began with, never from numbers written here.
void check_timeline(Studio& studio, GLFWwindow* window, double& seconds) {
    auto& actions = studio.actions;
    auto& timeline = studio.timeline;
    auto& workbench = studio.workbench;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;
    const auto& transport = timeline.transport();
    constexpr double frame_seconds = 1.0 / 24;
    constexpr int ctrl = Rml::Input::KM_CTRL;
    const auto playhead_at = [&](std::int64_t number) {
        return transport.playhead() == frame_at_24(number) && evaluated.time() == frame_at_24(number);
    };
    const auto shown_pose = [&](std::string_view object) {
        const auto* value = evaluated.get(object, object_transform_property);
        check(value && std::holds_alternative<Transform>(*value), "Timeline: cube-1 shows no transform");
        return std::get<Transform>(*value);
    };

    // An empty document, paused on frame 1, and the document at each edit the scenario keeps, for the undo and redo
    // at the end.
    studio.document.replace(Document());
    studio.selection.clear();
    studio.alert.clear();
    studio.layout.set_collapsed(ViewArea::Panel, false);
    // Reserve space for the empty-area clicks before recording the viewport's reference poses.
    const auto panel = studio.layout.extent(ViewArea::Panel);
    studio.layout.extent(ViewArea::Panel).resize(300, check_height);
    check(!undo.can_undo() && !undo.can_redo() && timeline.sequence().empty() && !transport.playing() &&
        transport.loop() && playhead_at(1), "Timeline: the empty document does not rest paused on frame 1");
    std::vector<std::string> points{write_project(document)};
    const auto keep = [&] { points.push_back(write_project(document)); };
    check(actions.invoke(add_object_operator) && document.objects() == std::vector<std::string>{"cube-1"},
        "Timeline: Add Cube did not add cube-1");
    keep();
    studio.selection.select("cube-1");

    // The camera looks along -z from in front, so its right axis is x and a horizontal Ctrl+drag moves x alone, and it
    // backs off, so x = 4 stays in view. The cube stored at x = 0, 2 and 4 gives the tint centroids that the animated cube must match.
    auto* view = studio.viewport.view();
    check(view && view->element(), "Timeline: the viewport has no view");
    const auto camera = view->camera();
    view->camera().yaw_degrees = 0;
    view->camera().zoom(-6);
    draw(studio);
    std::map<int, std::array<double, 2>> stored_at;
    for (const int x : {0, 2, 4}) {
        if (x != 0)
            check(bool(studio.operators.run(set_transform_operator, {{"object", std::string("cube-1")},
                {"transform", Transform{{double(x), 0, 0}}}})), "Timeline: cube-1 did not move for a reference");
        draw(studio);
        const auto centroid = tint_centroid(studio, *view);
        check(centroid && inside(*view, project(*view, {double(x), 0, 0})),
            "Timeline: the selected cube-1 is not drawn in the view");
        stored_at[x] = *centroid;
        if (x != 0) check(actions.invoke("edit.undo"), "Timeline: the reference move was not undone");
    }
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle before the first key");
    check(write_project(document) == points.back(), "Timeline: the references changed the document");
    const auto shows_at = [&](int x) {
        const auto centroid = tint_centroid(studio, *view);
        const auto& expected = stored_at.at(x);
        return centroid && std::abs((*centroid)[0] - expected[0]) <= 1 && std::abs((*centroid)[1] - expected[1]) <= 1;
    };

    // 1. I at frame 1 keys every component of cube-1's transform in one undo step, which makes Sequence 1 (24 fps,
    // frames 1 to 250) with one track, one clip and nine channels, each holding one Bezier key. The frame after it
    // shows the clip in the rows and the cube and the sequence in the Outliner, and the studio idles.
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    const auto sequence = timeline.sequence();
    const auto rate_part = [&](const char* property) {
        const auto* value = document.get(sequence, property);
        return value && std::holds_alternative<std::int64_t>(*value) ? std::get<std::int64_t>(*value) : 0;
    };
    const auto time_of = [&](std::string_view object, const char* property) {
        const auto* value = document.get(object, property);
        return value && std::holds_alternative<Time>(*value) ? std::get<Time>(*value) : Time{-1};
    };
    const auto tracks = objects_of(document, track_type), clips = objects_of(document, clip_type);
    const auto channels = objects_of(document, channel_type), keys = objects_of(document, key_type);
    check(undo.undo_label() == "Key Property" && !sequence.empty() && document.type(sequence) == sequence_type &&
        name_of(studio, sequence) == "Sequence 1" && rate_part(frame_rate_numerator_property) == 24 &&
        rate_part(frame_rate_denominator_property) == 1 && time_of(sequence, start_property) == frame_at_24(1) &&
        time_of(sequence, duration_property) == frame_at_24(250),
        "Timeline: I at frame 1 did not make Sequence 1 at 24 fps over frames 1 to 250");
    check(tracks.size() == 1 && clips.size() == 1 && channels.size() == 9 && keys.size() == 9 &&
        std::all_of(channels.begin(), channels.end(), [&](const std::string& channel) {
            const auto* target = document.get(channel, target_property);
            return target && std::get<Ref>(*target) == Ref{"cube-1"} && document.children(channel).size() == 1;
        }) && std::all_of(keys.begin(), keys.end(), [&](const std::string& key) {
            const auto* interpolation = document.get(key, interpolation_property);
            return interpolation && std::get<std::string>(*interpolation) == "bezier";
        }), "Timeline: I at frame 1 did not make one track, one clip and nine channels of one Bezier key each");
    check(shown_component(studio, "translation.x") == 0 && key_frames(document, "translation.x") ==
        std::vector<double>{1}, "Timeline: I at frame 1 did not key x = 0 there");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && timeline.sequence().empty() &&
        actions.invoke("edit.redo") && timeline.sequence() == sequence, "Timeline: the first key was not one step");
    keep();
    const auto clip = clips.front(), track = tracks.front();
    draw(studio);
    auto* rows = timeline.canvas();
    check(rows && rows->item_bounds("clip/" + clip) && outliner_labels().size() == 2 &&
        outliner_bounds(studio, "cube-1").height > 0 && outliner_bounds(studio, sequence.c_str()).height > 0,
        "Timeline: the frame after the first key does not show its clip and the Outliner's cube and sequence");
    expect_idle(studio, "Timeline: the frame after the first key left another frame to draw");

    // 2. A click on empty space focuses the rows, where Right steps one frame, each shown in the frame after it, 48
    // times. At frame 49 a Ctrl+drag of cube-1 to x = 4, through the content's pointer, keys x there through the
    // commit operator in one undo step: the pointer moves by the pixels between x = 0 and x = 4, so x lands within
    // half a pixel's width of 4, and y and z stay.
    const double ratio = studio.frame.scale * studio.frame.framebuffer_scale;
    const auto size_of = [&](Canvas& canvas) {
        const auto size = canvas.element()->GetBox().GetSize(Rml::BoxArea::Content);
        return CanvasPoint{size.x / ratio, size.y / ratio};
    };
    const auto empty_point = [&] {
        auto& canvas = *timeline.canvas();
        const auto size = size_of(canvas);
        const double bottom = canvas.view().to_view({0, timeline_track_height + 2 * timeline_row_height}).y;
        check(size.y > bottom + 8, "Timeline: the rows canvas has no room below the rows");
        return CanvasPoint{size.x / 2 + 0.5, size.y - 3};
    };
    canvas_click(studio, *rows, empty_point());
    draw(studio);
    check(focused(studio, rows->element()) && studio.keys.get(timeline_focus_key) == ContextValue{true},
        "Timeline: a click on empty space did not focus the rows");
    expect_workbench_follows(studio, "Timeline: the studio did not idle with the rows focused");
    auto& preferences = studio.preferences;
    check(preferences.edit_shortcut(SettingScope::User, next_frame_action, "Ctrl+Shift+F11").empty() &&
        preferences.edit_shortcut(SettingScope::Workspace, last_frame_action, "").empty(),
        "Timeline: transport shortcuts could not be reassigned");
    press_key(window, GLFW_KEY_RIGHT);
    press_key(window, GLFW_KEY_RIGHT, GLFW_MOD_SHIFT);
    press_key(window, GLFW_KEY_END);
    draw(studio);
    check(playhead_at(1), "Timeline: a reassigned or removed transport shortcut still moved the playhead");
    press_key(window, GLFW_KEY_F11, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw(studio);
    check(playhead_at(2), "Timeline: the replacement shortcut failed to advance the playhead");
    press_key(window, GLFW_KEY_LEFT);
    draw(studio);
    check(playhead_at(1) && preferences.edit_shortcut(SettingScope::User, next_frame_action, {}).empty() &&
        preferences.edit_shortcut(SettingScope::Workspace, last_frame_action, {}).empty(),
        "Timeline: changing a binding disturbed an unrelated key or could not be reset");
    for (std::int64_t number = 2; number <= 49; ++number) {
        const auto before = rows->item_bounds("playhead");
        press_key(window, GLFW_KEY_RIGHT);
        draw(studio);
        const auto after = rows->item_bounds("playhead");
        check(playhead_at(number) && before && after && after->x > before->x && properties_show_x(studio),
            "Timeline: Right on the focused rows did not step one frame, in the rows and Properties, in the frame "
            "after it");
        expect_idle(studio, "Timeline: a frame step left another frame to draw");
    }
    const auto origin = projected(*view, {}), four = projected(*view, {4, 0, 0});
    check(std::abs(four[1] - origin[1]) < 0.01 && four[0] > origin[0] + 40,
        "Timeline: x = 0 and x = 4 do not lie on one row of the view, far enough apart");
    const double world_per_pixel = 4 / (four[0] - origin[0]);
    const int distance = static_cast<int>(std::lround(four[0] - origin[0]));
    const auto press_at = composited(*view, project(*view, {}));
    const auto unmoved = shown_pose("cube-1");
    content_press(studio, press_at, ctrl);
    content_move(studio, {press_at[0] + distance * 2 / 3, press_at[1]}, ctrl);
    draw(studio);
    content_move(studio, {press_at[0] + distance, press_at[1]}, ctrl);
    draw(studio);
    content_release(studio, ctrl);
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the Ctrl+drag");
    auto pose = shown_pose("cube-1");
    check(undo.undo_label() == "Set Transform at Time" && std::abs(pose.translation.x - 4) <= world_per_pixel / 2 &&
        pose.translation.y == unmoved.translation.y && pose.translation.z == unmoved.translation.z &&
        evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed &&
        evaluated.state("cube-1", object_transform_property, "translation.y") != PropertyState::Keyed &&
        key_frames(document, "translation.x") == std::vector<double>{1, 49} && shows_at(4),
        "Timeline: a Ctrl+drag at frame 49 did not key x = 4 there alone through the commit operator");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && actions.invoke("edit.redo"),
        "Timeline: the Ctrl+drag at frame 49 was not one step");
    keep();
    const double x_at_49 = pose.translation.x;
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the redo of the Ctrl+drag");

    // 2b. A Ctrl+drag while playing records. It begins at frame 13 and moves there, then the clock passes two frames
    // under a still pointer and the pointer moves again: frames 13 and 15 are keyed, each with the pose the animation
    // showed there when the drag began plus the drag's offset, which puts the cube where the pointer is, and with the
    // untouched components as the animation showed them. Playback goes on through it all, the drag is one undo step
    // and the studio idles after a pause.
    check(actions.invoke(first_frame_action) && playhead_at(1), "Timeline: First Frame did not go to frame 1");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle on frame 1");
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play");
    draw(studio);
    for (std::int64_t number = 2; number <= 13; ++number) {
        seconds += frame_seconds;
        draw(studio);
        check(playhead_at(number) && transport.playing(), "Timeline: playback did not reach frame 13");
        check(properties_show_x(studio), "Timeline: Properties did not show Location X in a played frame");
    }
    const Document began(document);
    const auto base = evaluated.bound_to(began);
    const auto base_pose = [&](std::int64_t number) {
        base->set_time(frame_at_24(number));
        const auto* value = base->get("cube-1", object_transform_property);
        check(value && std::holds_alternative<Transform>(*value), "Timeline: the drag's base shows no transform");
        return std::get<Transform>(*value);
    };
    // Where the pointer put the cube: the pose's projection lies a number of pixels right of the base pose's, on the
    // same row, and every other component is the base's.
    const auto recorded = [&](std::int64_t number, double pixels) {
        const auto at = base_pose(number);
        const auto& moved = shown_pose("cube-1");
        const auto from = projected(*view, at.translation), to = projected(*view, moved.translation);
        auto rest = moved;
        rest.translation.x = at.translation.x;
        return playhead_at(number) && std::abs(to[0] - from[0] - pixels) < 0.05 && std::abs(to[1] - from[1]) < 0.05 &&
            rest == at;
    };
    const auto before_recording = write_project(document);
    const auto recording_state = undo.state();
    const auto start_at = composited(*view, project(*view, base_pose(13).translation));
    content_press(studio, start_at, ctrl);
    content_move(studio, {start_at[0] + 40, start_at[1]}, ctrl);
    check(recorded(13, 40) && undo.undo_label() == "Set Transform at Time",
        "Timeline: the first move of a Ctrl+drag at frame 13 while playing did not key the pointer's place there");
    // Properties shows the recorded value of Location X in each frame the drag plays through.
    const auto shows_location_x = [&](const char* failure) {
        auto* x = field(studio, "inspector-location-x");
        check(x && x->GetValue() == draft_of(studio, "cube-1", "inspector-location-x") &&
            std::abs(std::stod(x->GetValue()) - shown_pose("cube-1").translation.x) < 1e-3, failure);
    };
    draw(studio);
    check(transport.playing(), "Timeline: the Ctrl+drag stopped playback");
    shows_location_x("Timeline: Properties did not show the value recorded at frame 13 in its frame");
    seconds += 2 * frame_seconds;
    draw(studio);
    check(playhead_at(15) && transport.playing() && recorded(15, 40),
        "Timeline: a still pointer did not key the frame that playback showed");
    shows_location_x("Timeline: Properties did not show the value a still pointer recorded at frame 15 in its frame");
    content_move(studio, {start_at[0] + 60, start_at[1]}, ctrl);
    check(recorded(15, 60), "Timeline: the second move at frame 15 did not key the pointer's place there");
    draw(studio);
    shows_location_x("Timeline: Properties did not show the second move's value in its frame");
    content_release(studio, ctrl);
    draw(studio);
    seconds += frame_seconds;
    draw(studio);
    shows_location_x("Timeline: Properties did not show Location X in the frame after the drag");
    const auto recorded_text = write_project(document);
    check(playhead_at(16) && transport.playing() && key_frames(document, "translation.x") ==
        std::vector<double>{1, 13, 15, 49}, "Timeline: the recording drag did not key frames 13 and 15 alone, or "
        "playback did not go on after it");
    check(actions.invoke(play_pause_action) && !transport.playing(), "Timeline: Play/Pause did not pause");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after a pause");
    go_to_frame(studio, 13);
    draw(studio);
    check(recorded(13, 40), "Timeline: frame 13 does not show the recorded pose after the drag");
    check(actions.invoke("edit.undo") && undo.state() == recording_state && write_project(document) ==
        before_recording && actions.invoke("edit.redo") && write_project(document) == recorded_text &&
        actions.invoke("edit.undo"), "Timeline: the recording drag was not one undo step");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the recording drag's undo");

    // Opening the palette and the Properties pane while playing asks for the commit operator, which leaves playback
    // running.
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play again");
    draw(studio);
    auto playing_frame = frame_at(transport.playhead(), {24, 1});
    const auto plays_on = [&](const char* failure) {
        seconds += frame_seconds;
        draw(studio);
        const auto now = frame_at(transport.playhead(), {24, 1});
        check(transport.playing() && now == playing_frame + 1, failure);
        playing_frame = now;
    };
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Timeline: Ctrl+Shift+P did not open the palette while playing");
    plays_on("Timeline: the palette opened while playing stopped playback");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    plays_on("Timeline: closing the palette stopped playback");
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, true);
    plays_on("Timeline: hiding Properties stopped playback");
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, false);
    plays_on("Timeline: showing Properties stopped playback");
    plays_on("Timeline: Properties shown while playing stopped playback");
    auto* shown_x = field(studio, "inspector-location-x");
    check(shown_x && shown_x->IsVisible(true), "Timeline: Properties shown while playing shows no Location X");

    // Escape during a Ctrl+drag while playing takes back everything the drag recorded and leaves the history as it was:
    // the recording drag's undone step is still there to redo.
    const auto cancel_text = write_project(document);
    const auto cancel_state = undo.state();
    check(undo.can_redo() && undo.redo_label() == "Set Transform at Time",
        "Timeline: the recording drag's undo left no redo step");
    const auto cancel_at = composited(*view, project(*view, shown_pose("cube-1").translation));
    content_press(studio, cancel_at, ctrl);
    content_move(studio, {cancel_at[0] + 40, cancel_at[1]}, ctrl);
    plays_on("Timeline: the Ctrl+drag to cancel stopped playback");
    check(write_project(document) != cancel_text, "Timeline: the Ctrl+drag to cancel recorded nothing");
    press_key(window, GLFW_KEY_ESCAPE, GLFW_MOD_CONTROL);
    check(write_project(document) == cancel_text && undo.state() == cancel_state && undo.can_redo() &&
        undo.redo_label() == "Set Transform at Time",
        "Timeline: Escape during a Ctrl+drag did not take back what it recorded and leave the redo step");
    plays_on("Timeline: Escape during a Ctrl+drag stopped playback");
    content_move(studio, {cancel_at[0] + 60, cancel_at[1]}, ctrl);
    content_release(studio, ctrl);
    plays_on("Timeline: the release after Escape stopped playback");
    check(write_project(document) == cancel_text && undo.state() == cancel_state,
        "Timeline: the moves after Escape changed the document");
    check(actions.invoke(play_pause_action) && !transport.playing(), "Timeline: Play/Pause did not pause again");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the cancelled drag");
    check(visible_field(studio, "inspector-location-x", draft_of(studio, "cube-1", "inspector-location-x")),
        "Timeline: Properties does not show cube-1's Location X at the frame playback paused on");
    // Ctrl+Shift+Z and Ctrl+Z through the window redo the recording drag and undo it again.
    press_key(window, GLFW_KEY_Z, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    check(write_project(document) == recorded_text, "Timeline: redo after the cancelled drag did not record again");
    press_key(window, GLFW_KEY_Z, GLFW_MOD_CONTROL);
    check(write_project(document) == cancel_text && undo.state() == cancel_state,
        "Timeline: Ctrl+Z did not undo the recording drag again");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the redo and undo");

    // 3. Space on the focused rows, through the window, plays from frame 1 on the lent clock: each of 24 frames asks
    // for itself, shows the playhead one frame further, renders the viewport once and shows the same Location X in
    // Properties, and a frame drawn before the clock reaches the next frame still asks for one. Space pauses, and the
    // studio idles on a frame that a fresh draw repeats.
    check(actions.invoke(first_frame_action), "Timeline: First Frame did not run");
    canvas_click(studio, *rows, empty_point());
    draw(studio);
    expect_workbench_follows(studio, "Timeline: the studio did not idle on frame 1 before playing");
    check(focused(studio, rows->element()), "Timeline: a click on empty space did not focus the rows again");
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    check(transport.playing(), "Timeline: Space on the rows did not play from frame 1");
    check(studio.frame_needed(), "Timeline: playback did not ask for a frame");
    auto renders = studio.viewport.renderer()->render_count();
    const double played = seconds;
    for (std::int64_t number = 2; number <= 25; ++number) {
        seconds = played + double(number - 1) * frame_seconds;
        check(studio.frame_needed(), "Timeline: playback did not ask for a frame");
        draw(studio);
        check(playhead_at(number) && studio.viewport.renderer()->render_count() == renders + 1,
            "Timeline: a played frame did not show the playhead one frame further, or did not render the viewport once");
        check(properties_show_x(studio), "Timeline: Properties did not show Location X in a played frame");
        renders = studio.viewport.renderer()->render_count();
        seconds = played + (double(number - 1) + 0.5) * frame_seconds;
        draw(studio);
        check(studio.frame_needed() && playhead_at(number) && studio.viewport.renderer()->render_count() == renders,
            "Timeline: playback did not ask for a frame");
        check(properties_show_x(studio), "Timeline: Properties did not show Location X in a played frame");
    }
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    check(!transport.playing() && playhead_at(25) && properties_show_x(studio),
        "Timeline: Space on the rows did not pause on frame 25");
    expect_workbench_follows(studio, "Timeline: the paused studio did not idle on a stable frame");
    seconds += frame_seconds;
    check(idles(studio) && playhead_at(25), "Timeline: the clock moved a paused timeline");

    // 4. A click on the ruler seeks to the frame under it, shown in the frame after it with the cube where the stored
    // cube at x = 0, 2 and 4 is drawn, and the studio then idles.
    auto& ruler = *timeline.ruler();
    for (const auto& [number, x] : {std::pair<std::int64_t, int>{1, 0}, {25, 2}, {49, 4}}) {
        canvas_click(studio, ruler, {(double(number) - ruler.view().origin.x) * ruler.view().scale_x,
            timeline_ruler_height / 2});
        draw(studio);
        check(playhead_at(number) && shows_at(x), number == 1 ? "Timeline: a ruler click at frame 1 does not show "
            "the cube at x = 0" : number == 25 ? "Timeline: a ruler click at frame 25 does not show the cube at x = 2" :
            "Timeline: a ruler click at frame 49 does not show the cube at x = 4");
        check(properties_show_x(studio), "Timeline: Properties did not show a seek in the frame after it");
        expect_workbench_follows(studio, "Timeline: a seek left frames to draw");
    }
    check(shown_component(studio, "translation.x") == x_at_49, "Timeline: frame 49 does not show the key's x");

    // 5. Loop: one more frame of clock after frame 250 shows frame 1, still playing. With Loop off, playback stops on
    // frame 250 and the studio idles.
    check(actions.invoke(last_frame_action) && playhead_at(250), "Timeline: Last Frame did not go to frame 250");
    draw(studio);
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play from 250");
    draw(studio);
    seconds += frame_seconds;
    draw(studio);
    check(playhead_at(1) && transport.playing() && shows_at(0),
        "Timeline: one frame after frame 250 did not loop to frame 1");
    check(actions.invoke(play_pause_action) && actions.invoke(loop_action) && !transport.loop(),
        "Timeline: Loop Playback did not turn the loop off");
    check(actions.invoke(last_frame_action) && actions.invoke(previous_frame_action) &&
        actions.invoke(previous_frame_action) && playhead_at(248), "Timeline: the frame steps did not reach 248");
    draw(studio);
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play from 248");
    draw(studio);
    for (std::int64_t number = 249; number <= 250; ++number) {
        seconds += frame_seconds;
        draw(studio);
        check(playhead_at(number), "Timeline: playback without a loop did not reach frame 250");
    }
    seconds += frame_seconds;
    draw(studio);
    check(playhead_at(250) && !transport.playing(), "Timeline: playback without a loop did not stop on frame 250");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after playback stopped on frame 250");
    check(actions.invoke(loop_action) && transport.loop(), "Timeline: Loop Playback did not turn the loop on again");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle with the loop on again");

    // 6. With the panel collapsed, the timeline shows nothing and playback still moves the cube: each played frame
    // renders the viewport, which is larger now, and from frame 1 to 25 the cube's tint moves as far as its evaluated
    // position projects.
    studio.layout.set_collapsed(ViewArea::Panel, true);
    check(actions.invoke(first_frame_action), "Timeline: First Frame did not run with the panel collapsed");
    draw(studio);
    check(!timeline.canvas() || !timeline.canvas()->element()->IsVisible(true),
        "Timeline: the collapsed panel shows the timeline");
    expect_idle(studio, "Timeline: the studio did not idle with the panel collapsed");
    const auto tint_at_1 = tint_centroid(studio, *view);
    const auto projected_at_1 = projected(*view, shown_pose("cube-1").translation);
    check(actions.invoke(play_pause_action) && transport.playing(),
        "Timeline: Play/Pause did not play with the panel collapsed");
    draw(studio);
    renders = studio.viewport.renderer()->render_count();
    for (std::int64_t number = 2; number <= 25; ++number) {
        seconds += frame_seconds;
        draw(studio);
        check(playhead_at(number) && studio.frame_needed() &&
            studio.viewport.renderer()->render_count() == renders + 1,
            "Timeline: playback with the panel collapsed did not render each frame");
        renders = studio.viewport.renderer()->render_count();
    }
    const auto tint_at_25 = tint_centroid(studio, *view);
    const auto projected_at_25 = projected(*view, shown_pose("cube-1").translation);
    check(tint_at_1 && tint_at_25 && (*tint_at_25)[0] > (*tint_at_1)[0] + 10 &&
        std::abs((*tint_at_25)[0] - (*tint_at_1)[0] - (projected_at_25[0] - projected_at_1[0])) <= 1 &&
        std::abs((*tint_at_25)[1] - (*tint_at_1)[1] - (projected_at_25[1] - projected_at_1[1])) <= 1,
        "Timeline: playback with the panel collapsed did not move the cube as far as its pose projects");
    check(actions.invoke(play_pause_action), "Timeline: Play/Pause did not pause with the panel collapsed");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after playback with the panel collapsed");
    studio.layout.set_collapsed(ViewArea::Panel, false);
    draw(studio);
    rows = timeline.canvas();
    check(rows && rows->element()->IsVisible(true), "Timeline: the panel did not show the timeline again");
    expect_idle(studio, "Timeline: the studio did not idle with the panel back");

    // 7. A key drag from frame 49 to 61 and a clip drag by 12 frames on the rows, through the content's pointer: each
    // previews while it moves, changes the document once on release, in one undo step, shown in the frame after it.
    const auto x_row = [&](double frame) { return (frame - rows->view().origin.x) * rows->view().scale_x; };
    const auto rows_drag = [&](CanvasPoint from, double frames) {
        const auto item = rows->hit(from);
        check(item.has_value(), "Timeline: a drag starts on no item");
        content_press(studio, canvas_pixel(studio, *rows, from));
        for (int step = 1; step <= 3; ++step) {
            content_move(studio, canvas_pixel(studio, *rows, {from.x + x_row(frames * step / 3) - x_row(0), from.y}));
            draw(studio);
            check(rows->item_bounds("drag/" + *item) && !rows->item_bounds(*item) &&
                write_project(document) == points.back(),
                "Timeline: a drag on the rows did not preview its item without changing the document");
        }
        content_release(studio);
        draw(studio);
    };
    const auto diamond = "keys/property/" + track + "/cube-1/transform/" + std::to_string(frame_at_24(49).flicks);
    const auto diamond_bounds = rows->item_bounds(diamond);
    check(diamond_bounds.has_value(), "Timeline: the transform's row shows no diamond at frame 49");
    rows_drag({diamond_bounds->x + diamond_bounds->width / 2, diamond_bounds->y + diamond_bounds->height / 2}, 12);
    check(undo.undo_label() == "Move Keys" && key_frames(document, "translation.x") == std::vector<double>{1, 61} &&
        rows->item_bounds("keys/property/" + track + "/cube-1/transform/" + std::to_string(frame_at_24(61).flicks)) &&
        !rows->item_bounds(diamond), "Timeline: a key drag from frame 49 to 61 did not move the key and show it there");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the key drag");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && actions.invoke("edit.redo"),
        "Timeline: the key drag was not one undo step");
    keep();
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the key drag's redo");
    const auto clip_start = time_of(clip, start_property);
    const auto clip_bounds = rows->item_bounds("clip/" + clip);
    check(clip_bounds.has_value(), "Timeline: the rows show no clip");
    const double clip_left = std::max<double>(clip_bounds->x, 0), clip_right = std::min<double>(clip_bounds->x +
        clip_bounds->width, size_of(*rows).x);
    rows_drag({(clip_left + clip_right) / 2, clip_bounds->y + clip_bounds->height / 2}, 12);
    check(undo.undo_label() == "Move Clips" && time_of(clip, start_property) == clip_start + frame_at_24(12) -
        frame_at_24(0) && key_frames(document, "translation.x") == std::vector<double>{13, 73},
        "Timeline: a clip drag by 12 frames did not move the clip with its keys");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the clip drag");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && actions.invoke("edit.redo"),
        "Timeline: the clip drag was not one undo step");
    keep();
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the clip drag's redo");

    // The window's pointer callback routes a move by where it lands, as GlfwInput does, in frames the size of the
    // window: within timeline_clip_edge of the clip's left edge the rows show the horizontal resize cursor, and over the
    // title bar the content loses the pointer. Presses cannot go through the window, because GlfwInput reads a
    // button's place from the system's cursor, which a check must not move.
    int window_width = 0, window_height = 0;
    glfwGetWindowSize(window, &window_width, &window_height);
    const auto window_frame = [&] {
        draw(studio, window_width, window_height);
        for (int frames = 0; frames < 2 && studio.frame_needed(); ++frames) draw(studio, window_width, window_height);
    };
    window_frame();
    rows = timeline.canvas();
    check(rows != nullptr, "Timeline: the timeline shows no rows at the window's size");
    const auto edge = rows->item_bounds("clip/" + clip);
    check(edge && edge->x > 0, "Timeline: the clip's left edge is not in the rows at the window's size");
    const auto near_edge = canvas_pixel(studio, *rows, {edge->x + 1, edge->y + edge->height / 2});
    const auto move = installed(window, glfwSetCursorPosCallback);
    check(move != nullptr, "Timeline: the window has no cursor position callback");
    const auto cursor = [&] {
        const auto* property = rows->element()->GetLocalProperty(Rml::PropertyId::Cursor);
        return property ? property->Get<Rml::String>() : Rml::String();
    };
    move(window, near_edge[0], near_edge[1]);
    window_frame();
    check(cursor() == "ew-resize" && studio.content->GetHoverElement() != nullptr,
        "Timeline: a move through the window to the clip's edge did not reach the rows and show the resize cursor");
    move(window, near_edge[0], 2);
    window_frame();
    check(studio.content->GetHoverElement() == nullptr && write_project(document) == points.back(),
        "Timeline: a move through the window to the title bar left the content under the pointer");
    draw(studio);
    for (int frames = 0; frames < 2 && studio.frame_needed(); ++frames) draw(studio);
    rows = timeline.canvas();
    expect_idle(studio, "Timeline: the studio did not idle back at the check's size");

    // The rows publish the clip and every diamond under their accessible names, and the studio routes their requests
    // to the timeline: Select selects a diamond's keys, and Focus moves item focus to the clip.
    const auto published = timeline_items(studio.accessibility);
    const auto listed = [&](const std::string& item, const std::string& name) {
        return std::find(published.begin(), published.end(), item + "\t" + name) != published.end();
    };
    const auto key_item = "keys/property/" + track + "/cube-1/transform/" + std::to_string(frame_at_24(73).flicks);
    check(listed("clip/" + clip, name_of(studio, clip)) && listed(key_item, "Key at frame 73"),
        "Timeline: the rows do not publish the clip and the diamond at frame 73 under their names");
    const std::string item_prefix = std::string("host/canvas/") + timeline_canvas_id + "/item/";
    check(studio.route_accessibility({AccessibleAction::Select, item_prefix + key_item, ""}),
        "Timeline: the studio did not route Select on a diamond to the timeline");
    draw(studio);
    const auto selected = timeline.selection().objects();
    check(!selected.empty() && std::all_of(selected.begin(), selected.end(), [&](const std::string& id) {
            return document.type(id) == key_type;
        }) && rows->focused_item() == key_item, "Timeline: Select on a diamond did not select its keys");
    check(studio.route_accessibility({AccessibleAction::Focus, item_prefix + "clip/" + clip, ""}),
        "Timeline: the studio did not route Focus on the clip to the timeline");
    draw(studio);
    check(rows->focused_item() == "clip/" + clip && studio.accessibility.focused == item_prefix + "clip/" + clip,
        "Timeline: Focus on the clip did not move item focus to it");
    timeline.selection().clear();
    draw(studio);
    expect_settles(studio, "Timeline: the studio did not idle after the requests");

    // 10. Delete cube-1 takes its channels and keys in the same undo step, and undo brings them back with the frame
    // at 49 as it was.
    go_to_frame(studio, 49);
    draw(studio);
    const auto before_delete = shown_pixels(studio, *view);
    check(actions.invoke(delete_object_operator) && !document.contains("cube-1") &&
        objects_of(document, channel_type).empty() && objects_of(document, key_type).empty() &&
        document.contains(clip) && undo.undo_label() == "Delete Object",
        "Timeline: Delete did not take cube-1 with its channels and keys in one step");
    const auto deleted_text = write_project(document);
    draw(studio);
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the delete");
    check(actions.invoke("edit.undo") && write_project(document) == points.back(),
        "Timeline: undo did not bring cube-1 and its channels back");
    studio.selection.select("cube-1");
    draw(studio);
    check(shown_pixels(studio, *view) == before_delete, "Timeline: undo did not bring frame 49's pixels back");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the delete's undo");

    // 11. Undo walks back through every kept edit to the empty document, and redo forward again, each document byte
    // for byte as it was, each shown in the frame after it; the delete is redone last and undone. The undo that takes
    // cube-1 away drops it from the selection, whose count the scene's tick publishes.
    for (auto at = points.size() - 1; at > 0; --at) {
        const auto selected = studio.selection.revision();
        check(actions.invoke("edit.undo") && write_project(document) == points[at - 1],
            "Timeline: undo did not return to the document before an edit");
        draw(studio);
        if (studio.selection.revision() != selected) expect_workbench_follows(studio, "Timeline: an undo left frames to draw");
        else expect_idle(studio, "Timeline: an undo left another frame to draw");
    }
    check(!undo.can_undo() && document.objects().empty() && timeline.sequence().empty(),
        "Timeline: undo did not reach the empty document");
    for (std::size_t at = 1; at < points.size(); ++at) {
        check(actions.invoke("edit.redo") && write_project(document) == points[at],
            "Timeline: redo did not return to the document after an edit");
        draw(studio);
        expect_idle(studio, "Timeline: a redo left another frame to draw");
    }
    check(timeline.sequence() == sequence && actions.invoke("edit.redo") && write_project(document) == deleted_text &&
        !undo.can_redo() && actions.invoke("edit.undo") && write_project(document) == points.back(),
        "Timeline: redo did not reach the delete, or its undo the last edit");
    studio.selection.select("cube-1");
    view->camera() = camera;
    studio.layout.extent(ViewArea::Panel) = panel;
    draw(studio);
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the step");
}

// Timeline files. The scenario's document saves, through Ctrl+S's question, as format 2 with the sequence, its
// references and its times, and Ctrl+O's question opens it again while the timeline plays: the same bytes, the same
// poses at the same frames, the same clips and keys in the rows and the same pixels at frame 25, with the timeline on
// the first sequence at its start, paused. The title's unsaved mark follows each step. New while the timeline plays,
// holds a selection and drags a clip leaves no sequence, "No sequence yet.", a paused timeline, an empty timeline
// selection, no undo step and an idle studio.
void check_timeline_files(Studio& studio, GLFWwindow* window, double& seconds) {
    auto& actions = studio.actions;
    auto& timeline = studio.timeline;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;
    const auto& transport = timeline.transport();
    constexpr int ctrl = GLFW_MOD_CONTROL;
    TemporaryDirectory directory(studio);
    const WorkingDirectory working(directory.path);
    const auto sequence = timeline.sequence();
    auto* view = studio.viewport.view();
    check(!sequence.empty() && view && studio.path.empty() && undo.modified() &&
        shows_title(studio, window, std::string(unsaved_marker) + "Untitled"),
        "Timeline files: the scenario's document is not an unsaved, untitled one with a sequence");

    // What the document shows: poses at frames across the keys and the clip's ends, the rows' published items and
    // the viewport's pixels at frame 25.
    const auto poses = [&] {
        std::vector<Transform> found;
        for (const std::int64_t number : {1, 13, 25, 49, 61, 73, 100, 250}) {
            go_to_frame(studio, number);
            const auto* value = evaluated.get("cube-1", object_transform_property);
            check(value && std::holds_alternative<Transform>(*value), "Timeline files: cube-1 shows no transform");
            found.push_back(std::get<Transform>(*value));
        }
        return found;
    };
    const auto picture = [&] {
        studio.selection.select("cube-1");
        go_to_frame(studio, 25);
        draw(studio);
        expect_workbench_follows(studio, "Timeline files: the studio did not idle on frame 25");
        return std::make_pair(timeline_items(studio.accessibility), shown_pixels(studio, *view));
    };
    const auto saved_poses = poses();
    const auto saved_picture = picture();
    const auto saved_text = write_project(document);
    const Document saved_document(document);

    // Ctrl+S on an untitled document asks for a path, and the answer saves format 2 with references and times.
    ask_with(studio, GLFW_KEY_S, ctrl, "Timeline files: Ctrl+S did not ask for a path");
    retype(studio, U"timeline");
    finish_file_job(studio, "Timeline files: the save did not complete");
    const auto file = directory.path / "timeline.rvis-project";
    std::ifstream stream(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    stream.close();
    check(text == saved_text && text.find("\"version\": 2") != std::string::npos &&
        text.find("\"ref\"") != std::string::npos && text.find("\"time\"") != std::string::npos,
        "Timeline files: the saved file does not hold the document in format 2 with references and times");
    draw(studio);
    check(!undo.modified() && studio.path == file && shows_title(studio, window, "timeline"),
        "Timeline files: the title after the save does not show the file without the unsaved mark");
    expect_idle(studio, "Timeline files: the studio did not idle after the save");

    // An edit marks the title, and its undo takes the mark away.
    check(bool(studio.operators.run(rename_object_operator, {{"object", sequence}, {"name", std::string("Shot")}})),
        "Timeline files: the sequence was not renamed");
    draw(studio);
    check(shows_title(studio, window, std::string(unsaved_marker) + "timeline"),
        "Timeline files: an edit did not put the unsaved mark in the title");
    check(actions.invoke("edit.undo"), "Timeline files: undo did not run");
    draw(studio);
    check(shows_title(studio, window, "timeline"), "Timeline files: undo did not take the unsaved mark away");

    // Ctrl+O while the timeline plays opens the file: the same document, on the first sequence at its start, paused.
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline files: Play/Pause did not play");
    draw(studio);
    seconds += 1.0 / 24;
    draw(studio);
    ask_with(studio, GLFW_KEY_O, ctrl, "Timeline files: Ctrl+O did not ask for a path");
    retype(studio, U"timeline.rvis-project");
    finish_file_job(studio, "Timeline files: the load did not complete");
    check(same_document(document, saved_document),
        "Timeline files: the opened file does not hold every object and value of the saved document");
    check(write_project(document) == saved_text && studio.path == file && !undo.can_undo() && !undo.modified() &&
        timeline.sequence() == sequence && !transport.playing() &&
        transport.playhead() == frame_at_24(1) && evaluated.time() == frame_at_24(1) && timeline.selection().empty(),
        "Timeline files: the opened file is not the saved document on its first sequence's start, paused");
    draw(studio);
    check(shows_title(studio, window, "timeline"), "Timeline files: the opened file's title is not its name");
    expect_settles(studio, "Timeline files: the studio did not idle after the load");
    check(poses() == saved_poses, "Timeline files: the opened file does not show the saved poses at the same frames");
    const auto opened_picture = picture();
    check(opened_picture.first == saved_picture.first,
        "Timeline files: the rows of the opened file do not show the saved clips and keys");
    check(opened_picture.second == saved_picture.second,
        "Timeline files: the opened file does not draw frame 25 as the saved document did");

    // New while the timeline plays, with the clip selected and dragged: the empty document, without a sequence.
    auto* rows = timeline.canvas();
    check(rows != nullptr, "Timeline files: the timeline shows no rows");
    std::string clip;
    for (const auto& id : document.objects())
        if (document.type(id) == clip_type) clip = id;
    const auto clip_bounds = rows->item_bounds("clip/" + clip);
    check(clip_bounds.has_value(), "Timeline files: the rows show no clip");
    const CanvasPoint on_clip{std::max<double>(clip_bounds->x, 0) + 40, clip_bounds->y + clip_bounds->height / 2};
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline files: Play/Pause did not play");
    draw(studio);
    canvas_click(studio, *rows, on_clip);
    seconds += 1.0 / 24;
    draw(studio);
    check(timeline.selection().objects() == std::vector<std::string>{clip} && transport.playing(),
        "Timeline files: a click on the clip did not select it while playing");
    content_press(studio, canvas_pixel(studio, *rows, on_clip));
    for (const double moved : {10.0, 30.0}) {
        content_move(studio, canvas_pixel(studio, *rows, {on_clip.x + moved, on_clip.y}));
        seconds += 1.0 / 24;
        draw(studio);
    }
    const auto dragged = rows->item_bounds("drag/clip/" + clip);
    check(dragged && dragged->x > clip_bounds->x + 20 && !rows->item_bounds("clip/" + clip) &&
        write_project(document) == saved_text && transport.playing(),
        "Timeline files: the clip drag did not preview its move without a change while playing");
    check(studio.shortcut(GLFW_KEY_N, GLFW_PRESS, ctrl) && document.objects().empty() && studio.path.empty(),
        "Timeline files: Ctrl+N on the saved document did not empty it");
    content_release(studio);
    draw(studio);
    auto* empty = content_document(studio).GetElementById("timeline-empty");
    check(timeline.sequence().empty() && !transport.playing() && timeline.selection().empty() && !undo.can_undo() &&
        transport.playhead() == frame_at_24(1) && empty && empty->IsVisible(true) &&
        shown_text(*empty).find("No sequence yet.") != std::string::npos,
        "Timeline files: New while playing, selecting and dragging left a sequence, playback, a selection or a step");
    check(shows_title(studio, window, "Untitled"), "Timeline files: New did not show Untitled");
    expect_settles(studio, "Timeline files: the studio did not idle after New");
    seconds += 1.0 / 24;
    check(idles(studio), "Timeline files: the clock moved the new document's timeline");
    studio.selection.clear();
}


} // namespace rmlui_visual::studio_check
