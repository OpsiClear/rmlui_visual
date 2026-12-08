#include "check_harness.hpp"

namespace rmlui_visual::studio_check {

void check_evaluated_properties(Studio& studio) {
    add_four_cubes(studio, "Evaluated: the document did not hold cube-1 to cube-4");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(location_x && location_x->GetValue() == "0", "Evaluated: Location X does not show cube-1's stored x");
    double x = 3;
    EvaluatedView view(studio.document);
    EvaluationProvider provider;
    provider.id = "check.drive";
    provider.evaluate = [&x](const Document& document, Time, OverrideSink& sink) {
        const auto* stored = document.get("cube-1", object_transform_property);
        auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
            Transform();
        transform.translation.x = x;
        sink.set("cube-1", object_transform_property, transform);
    };
    view.add_provider(provider);
    const LentView lent(studio, view);
    const auto showing = [&](const char* value) {
        return field(studio, "inspector-location-x") == location_x && location_x->GetValue() == value;
    };
    draw(studio);
    // The studio's view keys through the timeline and the lent one keys nothing, so the form lost its key buttons and
    // was built again.
    location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(!content_document(studio).GetElementById("inspector-location-x-key") && showing("3"),
        "Evaluated: the lent view's value is not shown, or a view without a keyer shows key buttons");
    expect_idle(studio, "Evaluated: the frame that showed the lent view left another frame to draw");

    x = 10;
    view.set_time(Time{10});
    // The inspector's tick shows a time change made after the pane was placed in the same field, asking no frame.
    check(!studio.inspector.tick(studio.context) && showing("10"),
        "Evaluated: the inspector's tick did not show a time change in place without asking for a frame");
    draw(studio);
    check(showing("10"), "Evaluated: a time change did not refresh the value in the same field");
    expect_idle(studio, "Evaluated: the frame after the time change left another frame to draw");

    auto& context = *content_document(studio).GetContext();
    check(location_x->Focus(), "Evaluated: Location X did not take focus");
    location_x->SetSelectionRange(1, 1);
    x = 20;
    view.set_time(Time{20});
    draw(studio);
    int start = -1, end = -1;
    location_x->GetSelection(&start, &end, nullptr);
    check(showing("20") && context.GetFocusElement() == location_x && start == 1 && end == 1,
        "Evaluated: a focused field without an edit did not follow the time with its focus and caret");
    // A selected range, here the whole text as select-all leaves it, survives a time change too.
    location_x->Select();
    x = 125;
    view.set_time(Time{125});
    draw(studio);
    location_x->GetSelection(&start, &end, nullptr);
    check(showing("125") && context.GetFocusElement() == location_x && start == 0 && end == 3,
        "Evaluated: a focused field without an edit lost its selected range when it followed the time");
    location_x->SetSelectionRange(1, 1);

    location_x->SetValue("8");
    x = 30;
    view.set_time(Time{30});
    draw(studio);
    check(showing("8") && context.GetFocusElement() == location_x,
        "Evaluated: a time change replaced the focused field's edit");
    const auto state = studio.undo.state();
    press_enter(*location_x, "8");
    draw(studio);
    draw(studio);
    check(shows_alert(studio, "The property is animated. Edit its keys instead.") && studio.undo.state() == state &&
        transform_of(studio, "cube-1").translation.x == 0, "Evaluated: a driven draft was not refused unchanged");
    // Leaving the field with its draft is refused the same way, and the field then shows the time's value.
    location_x->Blur();
    for (int frames = 0; frames < 3; ++frames) draw(studio);
    check(showing("30") && studio.undo.state() == state, "Evaluated: the refused field did not show the value again");

    studio.selection.select("cube-2");
    draw(studio);
    location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(location_x && location_x->GetValue() == "0" && location_x->Focus(),
        "Evaluated: cube-2's Location X does not show its stored x or take focus");
    location_x->SetValue("2");
    view.set_time(Time{40});
    draw(studio);
    press_enter(*location_x, "2");
    check(transform_of(studio, "cube-2").translation.x == 2 && studio.undo.undo_label() == "Set Transform",
        "Evaluated: a stored draft did not commit after the time changed");
    location_x->Blur();

    studio.selection.select("cube-1");
    draw(studio);
    location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(location_x && location_x->GetValue() == "30", "Evaluated: cube-1 does not show the view's x");
    studio.context.evaluated = nullptr;
    draw(studio);
    check(showing("0"), "Evaluated: without the view, the same field does not show the stored x");
    expect_idle(studio, "Evaluated: the frame without the view left another frame to draw");
}

// Time redraws. The studio lends its own view, whose time the timeline owns, so the timeline's actions change it. A
// time change between frames asks for one frame, after which the studio idles, with no provider and with one that moves
// cube-1 to its frame number, which the viewport then shows where the time puts it. An unchanged view renders nothing.
void check_time_redraws(Studio& studio) {
    auto& actions = studio.actions;
    add_four_cubes(studio, "Time redraws: the document did not hold cube-1 to cube-4");
    studio.selection.clear();
    check(bool(studio.operators.run(add_sequence_operator, {})) && !studio.timeline.sequence().empty(),
        "Time redraws: Add Sequence did not give the timeline a sequence");
    expect_settles(studio, "Time redraws: the studio did not idle before the time changed");
    check(studio.context.evaluated == &studio.evaluated, "Time redraws: the studio does not lend its own view");
    auto& evaluated = studio.evaluated;
    const auto time = evaluated.time();
    check(actions.invoke(next_frame_action) && evaluated.time() != time,
        "Time redraws: Next Frame did not change the view's time");
    check(studio.frame_needed(), "Time redraws: a time change did not ask for a frame");
    draw(studio);
    expect_idle(studio, "Time redraws: the frame after a time change left another frame to draw");

    auto* view = studio.viewport.view();
    check(view && view->texture(), "Time redraws: the viewport has no view");
    EvaluationProvider provider;
    provider.id = "check.time";
    provider.evaluate = [](const Document& document, Time at, OverrideSink& sink) {
        const auto* stored = document.get("cube-1", object_transform_property);
        auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
            Transform();
        transform.translation.x = double(at.flicks / frame_time(1, {24, 1})->flicks % 4);
        sink.set("cube-1", object_transform_property, transform);
    };
    check(actions.invoke(first_frame_action) && evaluated.time() == frame_time(1, {24, 1}),
        "Time redraws: First Frame did not go to frame 1");
    evaluated.add_provider(provider);
    check(studio.frame_needed(), "Time redraws: an added provider did not ask for a frame");
    draw(studio);
    expect_idle(studio, "Time redraws: the frame after the provider was added left another frame to draw");
    const auto renders = studio.viewport.renderer()->render_count();
    draw(studio);
    check(studio.viewport.renderer()->render_count() == renders && idles(studio),
        "Time redraws: a frame with an unchanged view rendered the viewport or left another frame to draw");
    check(background(studio, read(studio, view->texture(), project(*view, {2, 0, 0}))),
        "Time redraws: the viewport shows an object where the time will put cube-1");
    check(actions.invoke(next_frame_action), "Time redraws: Next Frame did not run");
    check(studio.frame_needed(), "Time redraws: a time change with a provider did not ask for a frame");
    draw(studio);
    // The first frame after the time change renders and shows the new place; any later frame renders nothing.
    check(studio.viewport.renderer()->render_count() == renders + 1 && shows_object_at(studio, *view, {2, 0, 0}),
        "Time redraws: the first frame after the time change did not render and show cube-1 where the time puts it");
    expect_idle(studio, "Time redraws: the frame after the time change left another frame to draw");
    check(studio.viewport.renderer()->render_count() == renders + 1,
        "Time redraws: the viewport rendered again after the frame that showed the time");
    check(evaluated.remove_provider("check.time"), "Time redraws: the provider was not removed");
    check(actions.invoke(first_frame_action), "Time redraws: First Frame did not run");
    draw(studio);
    expect_idle(studio, "Time redraws: the frame after the provider went left another frame to draw");
}

// Driven drag. A provider drives cube-1 to its stored transform, which keeps it in place but makes it driven, and it
// names no commit operator. A Ctrl+drag over cube-1 and cube-2 moves cube-2 alone in one undo step and shows the
// refusal once.
void check_driven_drag(Studio& studio) {
    add_four_cubes(studio, "Driven drag: the document did not hold cube-1 to cube-4");
    Transform beside;
    beside.translation = {2, 0, 0};
    check(bool(studio.operators.run(set_transform_operator,
        {{"object", std::string("cube-2")}, {"transform", beside}})),
        "Driven drag: cube-2 was not moved beside cube-1");
    EvaluationProvider provider;
    provider.id = "check.drive";
    provider.evaluate = [](const Document& document, Time, OverrideSink& sink) {
        if (const auto* stored = document.get("cube-1", object_transform_property))
            sink.set("cube-1", object_transform_property, *stored);
    };
    studio.evaluated.add_provider(provider);
    studio.selection.select("cube-1");
    studio.selection.add("cube-2");
    draw(studio);
    expect_settles(studio, "Driven drag: the studio did not idle before the drag");
    auto* view = studio.viewport.view();
    check(view && view->element(), "Driven drag: the viewport has no view");
    const auto state = studio.undo.state();
    const auto reports = studio.reports;
    ctrl_drag(*view->element(), composited(studio, project(*view, beside.translation)), 120);
    draw(studio);
    const auto moved = transform_of(studio, "cube-2");
    check(transform_of(studio, "cube-1") == Transform{} && moved.translation.x > 2,
        "Driven drag: the drag moved the driven cube-1 or did not move cube-2");
    // The status bar shows the alert in the frame after the one whose dispatch took the refusal.
    expect_settles(studio, "Driven drag: the studio did not idle after the drag");
    check(shows_alert(studio, "The property is animated. Edit its keys instead.") && studio.reports == reports + 1,
        "Driven drag: the refusal was not shown once");
    check(studio.actions.invoke("edit.undo") && studio.undo.state() == state &&
        transform_of(studio, "cube-2") == beside,
        "Driven drag: the drag was not one undo step");
    studio.selection.select("cube-2");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location != nullptr, "Mixed refusals: Location X is missing");
    const auto mixed_reports = studio.reports;
    press_enter(*location, "abc");
    studio.selection.add("cube-1");
    ctrl_drag(*view->element(), composited(studio, project(*view, beside.translation)), 120);
    draw_once(studio);
    check(studio.alert == "Enter a finite number.",
        "Mixed refusals: the viewport overwrote the inspector's refusal before it could be displayed");
    const auto displays = [&](std::string_view reason) {
        auto* item = workbench_document().GetElementById(status_control_id("studio.alert"));
        return item && item->GetInnerRML().find(reason) != std::string::npos;
    };
    draw_once(studio);
    check(displays("Enter a finite number."), "Mixed refusals: the inspector's reason never reached the status item");
    draw_once(studio);
    check(displays("The property is animated. Edit its keys instead.") && studio.reports == mixed_reports + 2,
        "Mixed refusals: the viewport's reason did not follow the inspector's exactly once");
    check(studio.actions.invoke("edit.undo") && studio.undo.state() == state &&
        transform_of(studio, "cube-2") == beside, "Mixed refusals: the second drag did not undo");
    check(studio.evaluated.remove_provider("check.drive"), "Driven drag: the provider was not removed");
    expect_settles(studio, "Driven drag: the studio did not idle after the provider went");
}

// Hierarchy. Set Parent from the palette parents the other selected cube to the primary. The Outliner shows the
// child indented under its parent, a Ctrl+drag of both moves the parent, which carries the child, and the
// parent's disclosure collapses its row.
void check_hierarchy(Studio& studio) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    using Objects = std::vector<std::string>;
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) && document.objects().empty(),
        "Hierarchy: deleting every selected object did not empty the document");
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) &&
        document.objects() == Objects{"cube-1", "cube-2"}, "Hierarchy: Add Cube did not add cube-1 and cube-2");
    Transform above;
    above.translation = {0, 2, 0};
    check(bool(studio.operators.run(set_transform_operator, {{"object", std::string("cube-2")}, {"transform", above}})),
        "Hierarchy: cube-2 did not move above cube-1");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"));
    click_row(studio, outliner_bounds(studio, "cube-1"), true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-1"} && studio.selection.primary() == "cube-1",
        "Hierarchy: the clicks did not select both cubes with cube-1 as the primary");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Hierarchy: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, U"Set Parent"});
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    check(document.parent("cube-2") == "cube-1" && document.roots() == Objects{"cube-1"} &&
        studio.undo.undo_label() == "Set Parent", "Hierarchy: Set Parent from the palette did not parent cube-2");
    draw(studio);
    auto* parent_row = outliner_row("Cube 1, cube");
    auto* child_row = outliner_row("Cube 2, cube");
    check(parent_row && child_row && parent_row->GetAttribute<Rml::String>("aria-level", "") == "1" &&
        child_row->GetAttribute<Rml::String>("aria-level", "") == "2" &&
        parent_row->GetAttribute<Rml::String>("aria-expanded", "") == "true",
        "Hierarchy: the Outliner rows do not show cube-2 one level under the expanded cube-1");
    check(title_left(*child_row) > title_left(*parent_row), "Hierarchy: the Outliner does not indent cube-2");

    // Ctrl+drag moves cube-1 alone in the document, and cube-2 moves with it in the viewport.
    auto* view = studio.viewport.view();
    const auto parent_at = project(*view, {}), child_at = project(*view, above.translation);
    check(inside(*view, parent_at) && inside(*view, child_at) &&
        shows_object(studio, read(studio, view->texture(), child_at)), "Hierarchy: cube-2 is not drawn in the view");
    ctrl_drag(*view->element(), composited(studio, parent_at), 120);
    const auto offset = transform_of(studio, "cube-1").translation;
    check(offset.x > 0 && transform_of(studio, "cube-2") == above,
        "Hierarchy: Ctrl+drag did not move cube-1 alone in the document");
    draw(studio);
    const auto moved_parent = project(*view, offset), moved_child = project(*view, {offset.x, offset.y + 2, offset.z});
    check(inside(*view, moved_parent) && inside(*view, moved_child), "Hierarchy: a moved cube left the view");
    check(shows_object(studio, read(studio, view->texture(), moved_parent)) &&
        background(studio, read(studio, view->texture(), parent_at)), "Hierarchy: cube-1 is not drawn where it moved");
    check(shows_object(studio, read(studio, view->texture(), moved_child)) &&
        background(studio, read(studio, view->texture(), child_at)), "Hierarchy: cube-2 did not move with cube-1");
    check(actions.invoke("edit.undo") && transform_of(studio, "cube-1") == Transform{},
        "Hierarchy: undo did not bring cube-1 back");
    // The undo rebuilt the Outliner's rows, so a frame shows them before the next click presses one.
    draw(studio);

    // The disclosure collapses cube-1's row, which hides cube-2's row, and expands it again.
    const auto disclosure = workbench.bounds(collection_disclosure_id(outliner_view, "cube-1", outliner_view));
    check(disclosure.width > 0 && disclosure.height > 0, "Hierarchy: cube-1's row has no disclosure");
    click(studio, disclosure);
    check(studio.frame_requested && studio.frame_needed(),
        "Hierarchy: the collapsed Outliner did not ask for a frame to show it");
    draw(studio);
    check(!outliner_row("Cube 2, cube") && outliner_row("Cube 1, cube")->GetAttribute<Rml::String>(
        "aria-expanded", "") == "false", "Hierarchy: collapsing cube-1 did not hide cube-2's row");
    click(studio, workbench.bounds(collection_disclosure_id(outliner_view, "cube-1", outliner_view)));
    draw(studio);
    check(outliner_row("Cube 2, cube") != nullptr, "Hierarchy: expanding cube-1 did not show cube-2's row again");
    check(studio.selection.objects() == Objects{"cube-2", "cube-1"}, "Hierarchy: the disclosure changed the selection");

    // Left collapses the focused row and Right expands it, through the collection's keyboard path.
    const auto press = [&](CollectionNavigation navigation) {
        Input input;
        input.collection_navigation = navigation;
        workbench.input(input, &studio.layout);
        draw(studio);
        draw(studio);
    };
    const auto collapsed = [&] {
        auto* row = outliner_row("Cube 1, cube");
        check(row != nullptr, "Hierarchy: cube-1's row is missing");
        return !outliner_row("Cube 2, cube") && row->GetAttribute<Rml::String>("aria-expanded", "") == "false";
    };
    click_row(studio, outliner_bounds(studio, "cube-1"));
    press(CollectionNavigation::Left);
    check(collapsed(), "Hierarchy: Left did not collapse cube-1's row");
    press(CollectionNavigation::Right);
    check(!collapsed() && outliner_row("Cube 2, cube"), "Hierarchy: Right did not expand cube-1's row");

    // A row that loses its last child forgets that it was collapsed, so it opens when it has children again.
    press(CollectionNavigation::Left);
    check(collapsed(), "Hierarchy: Left did not collapse cube-1's row again");
    check(bool(studio.operators.run(clear_parent_operator, {{"object", std::string("cube-2")}})) &&
        bool(studio.operators.run(set_parent_operator,
            {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})),
        "Hierarchy: cube-2 did not leave cube-1 and come back");
    draw(studio);
    check(!collapsed() && outliner_row("Cube 2, cube"), "Hierarchy: cube-1 stayed collapsed after losing its child");

    // Under a parent turned 90 degrees about Z, Ctrl+drag still moves cube-2 with the pointer. cube-2 starts at the
    // parent's origin, where the camera's target is, so the drop point is where its centre lands.
    Transform turned;
    turned.rotation_degrees = {0, 0, 90};
    check(bool(studio.operators.run(set_transform_operator,
            {{"object", std::string("cube-1")}, {"transform", turned}})) &&
        bool(studio.operators.run(set_transform_operator,
            {{"object", std::string("cube-2")}, {"transform", Transform{}}})),
        "Hierarchy: cube-1 did not turn or cube-2 did not move to its origin");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"));
    check(studio.selection.objects() == Objects{"cube-2"}, "Hierarchy: cube-2 is not selected alone");
    const auto start = project(*view, {});
    ctrl_drag(*view->element(), composited(studio, start), 120);
    draw(studio);
    const auto world = object_world_matrix(studio.evaluated, "cube-2");
    const auto landed = project(*view, {world[12], world[13], world[14]});
    check(std::abs(landed[0] - (start[0] + 120)) <= 2 && std::abs(landed[1] - start[1]) <= 2,
        "Hierarchy: Ctrl+drag under a turned parent did not move cube-2 with the pointer");
    check(inside(*view, landed) && shows_object(studio, read(studio, view->texture(), landed)),
        "Hierarchy: cube-2 is not drawn where the pointer dropped it");
}

// A press and release of the primary button on the view element at a frame pixel, as RmlUi sends them.
void check_viewport_selection(Studio& studio, const Vec3& first_at, const Vec3& second_at) {
    using Objects = std::vector<std::string>;
    auto& selection = studio.selection;
    auto* view = studio.viewport.view();
    auto& surface = *view->element();
    draw(studio);
    const auto first = project(*view, first_at), second = project(*view, second_at);
    const Position empty{8, 8};
    check(inside(*view, first) && inside(*view, second) && shows_object(studio, read(studio, view->texture(), first)) &&
        shows_object(studio, read(studio, view->texture(), second)) &&
        background(studio, read(studio, view->texture(), empty)), "Click select: the cubes are not where expected");

    // Click select. A click on cube-1's pixel selects it, and the frame that follows tints it. The Outliner's anchor
    // moves to cube-1, so a Shift+click on cube-2's row ranges from cube-1.
    click_row(studio, outliner_bounds(studio, "cube-2"));
    // The frame after the click shows the new selection in the Outliner's rows, although it highlights them after its
    // last placement, and the loop then waits on that frame.
    const auto outliner = studio.workbench.collection_bounds(outliner_view);
    const auto rows_before = frame_pixels(studio, outliner);
    view_click(surface, composited(studio, first));
    check(selection.objects() == Objects{"cube-1"} && selection.primary() == "cube-1",
        "Click select: a click on cube-1's pixel did not select cube-1");
    draw_once(studio);
    const auto rows_after = frame_pixels(studio, outliner);
    check(idles(studio), "Click select: the frame after the click did not idle");
    check(rows_after != rows_before, "Click select: the frame after the click did not change the Outliner's pixels");
    draw_once(studio);
    check(frame_pixels(studio, outliner) == rows_after,
        "Click select: the Outliner's rows showed the viewport click's selection only in a later frame");
    check(tinted(read(studio, view->texture(), first)) && !tinted(read(studio, view->texture(), second)),
        "Click select: the frame after the click does not tint cube-1 alone");
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(selection.objects() == Objects{"cube-1", "cube-2"} && selection.primary() == "cube-2",
        "Click select: a Shift+click in the Outliner did not range from the cube clicked in the viewport");
    view_click(surface, composited(studio, empty));
    check(selection.empty(), "Click select: a click on empty space did not clear the selection");
    draw(studio);
    check(!tinted(read(studio, view->texture(), first)) && !tinted(read(studio, view->texture(), second)),
        "Click select: the frame after the click on empty space still tints a cube");

    // Box select. B arms a box, and the drag shows the marquee in the focus border's color instead of orbiting.
    const auto camera = view->camera();
    view_key(surface, Rml::Input::KI_B);
    draw(studio);
    check(surface.IsClassSet("box-select"), "Box select: B did not arm a box");
    expect_settles(studio, "Box select: the studio did not idle with a box armed");
    const auto from = composited(studio, {std::min(first[0], second[0]) - 12, std::min(first[1], second[1]) - 12});
    const auto to = composited(studio, {std::max(first[0], second[0]) + 12, std::max(first[1], second[1]) + 12});
    Rml::Dictionary parameters;
    parameters["mouse_x"] = from[0];
    parameters["mouse_y"] = from[1];
    surface.DispatchEvent("dragstart", parameters);
    parameters["mouse_x"] = to[0];
    parameters["mouse_y"] = to[1];
    surface.DispatchEvent("drag", parameters);
    draw(studio);
    Rml::ElementList marquees;
    surface.GetElementsByClassName(marquees, "viewport-marquee");
    check(marquees.size() == 1 && marquees.front()->IsVisible(true), "Box select: the drag shows no marquee");
    auto& marquee = *marquees.front();
    const auto border = marquee.GetProperty<Rml::Colourb>("border-left-color");
    check(shows({border.red, border.green, border.blue, 255}, theme_color(studio, "focusBorder")) &&
        marquee.GetAbsoluteLeft() == from[0] && marquee.GetAbsoluteTop() == from[1] &&
        marquee.GetOffsetWidth() == to[0] - from[0] + 1, "Box select: the marquee is not the focus border's box");
    // The fill is the editor's translucent selection color, so the cubes show through it.
    const auto fill = marquee.GetProperty<Rml::Colourb>("background-color");
    const auto selection_fill = theme_color(studio, "editor.inactiveSelectionBackground");
    check(selection_fill.a < 1 && shows({fill.red, fill.green, fill.blue, 255}, selection_fill) &&
        std::abs(fill.alpha - std::lround(selection_fill.a * 255)) <= 1,
        "Box select: the marquee is not filled with editor.inactiveSelectionBackground");
    surface.DispatchEvent("dragend", parameters);
    check(selection.objects() == Objects{"cube-1", "cube-2"} && selection.primary() == "cube-2",
        "Box select: a box over both cubes did not select both");
    draw(studio);
    check(!marquee.IsVisible(true) && view->camera() == camera, "Box select: the box left its marquee or orbited");
    check(tinted(read(studio, view->texture(), first)) && tinted(read(studio, view->texture(), second)),
        "Box select: the frame after the box does not tint both cubes");

    // Render on change. Frames without input draw the viewport's last texture without rendering it again, and a
    // change renders in the frame that follows it.
    const auto& renderer = *studio.viewport.renderer();
    draw(studio);
    const auto rendered = renderer.render_count();
    draw(studio);
    draw(studio);
    check(renderer.render_count() == rendered && !studio.frame_requested,
        "Render on change: two frames with no input rendered the viewport again");
    check(studio.actions.invoke(clear_selection_action), "Render on change: Clear Selection did not run");
    draw(studio);
    check(renderer.render_count() == rendered + 1 && !tinted(read(studio, view->texture(), first)),
        "Render on change: the frame after a selection change did not render it");
    view_key(surface, Rml::Input::KI_LEFT);
    draw(studio);
    draw(studio);
    check(renderer.render_count() == rendered + 2, "Render on change: an orbit did not render exactly once");
    view_key(surface, Rml::Input::KI_RIGHT);
    draw(studio);
}

// Replace. A draft left in a field when Document::replace() brings in a document that reuses the object's ID is
// dropped with the old form, never committed to the new document's object. The replace clears the undo history, so
// this step runs last.
void check_replace(Studio& studio) {
    const auto& undo = studio.undo;
    check(!studio.document.objects().empty(), "Replace: the document has no object");
    const auto object = studio.document.objects().front();
    // A collapsed row expands again, because the replaced document's objects can reuse the IDs.
    check(studio.document.children(object).size() == 1, "Replace: the first object has no child");
    const auto child = studio.document.children(object).front();
    const auto child_bounds = [&] { return outliner_bounds(studio, child.c_str()); };
    click(studio, studio.workbench.bounds(collection_disclosure_id(outliner_view, object, outliner_view)));
    draw(studio);
    check(child_bounds().height == 0, "Replace: the disclosure did not collapse the first object's row");
    studio.selection.select(object);
    draw(studio);
    const auto before = transform_of(studio, object);
    auto* pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Replace: Location X did not take focus");
    pending->SetValue(before.translation.x == 7 ? "8" : "7");
    Document reopened(studio.document);
    studio.document.replace(std::move(reopened));
    draw(studio);
    check(studio.selection.objects() == std::vector<std::string>{object} && !undo.can_undo(),
        "Replace: the selection or the undo history did not follow the replaced document");
    check(child_bounds().height > 0, "Replace: the Outliner kept the replaced document's collapse state");
    auto* replaced = field(studio, "inspector-location-x");
    check(replaced != nullptr, "Replace: the pane has no Location X field");
    Rml::Dictionary enter;
    enter["value"] = replaced->GetValue();
    enter["linebreak"] = true;
    replaced->DispatchEvent("change", enter);
    replaced->Blur();
    check(transform_of(studio, object) == before && !undo.can_undo(),
        "Replace: a draft typed before the replace was committed to the new document's object");
    check(visible_field(studio, "inspector-location-x", draft_of(studio, object, "inspector-location-x")),
        "Replace: Location X does not show the new document's value");
}

// The text that an element shows, from its text descendants in document order.
// Type registry. A type registered again as not spatial between frames leaves Properties the name alone one frame
// later, and the whole form comes back when the type is spatial again. A registry change that leaves the form's shape
// as it is rebuilds nothing.
void check_registry_change(Studio& studio) {
    auto& types = studio.types;
    add_four_cubes(studio, "Type registry: the document did not hold cube-1 to cube-4");
    studio.selection.select("cube-1");
    expect_settles(studio, "Type registry: the studio did not idle with cube-1 selected");
    check(field(studio, "inspector-location-x") && field(studio, "inspector-color") &&
        visible_field(studio, "inspector-name", "Cube 1"), "Type registry: Properties does not show cube-1's form");
    const auto* found = types.find(cube_object_type);
    check(found && found->spatial, "Type registry: the scene did not register the cube as spatial");
    const auto spatial = *found;
    auto flat = spatial;
    flat.spatial = false;
    check(types.remove(cube_object_type), "Type registry: the cube type was not removed");
    types.add(cube_object_type, flat);
    check(studio.frame_needed(), "Type registry: a registry change did not ask for a frame");
    draw(studio);
    check(!field(studio, "inspector-location-x") && !field(studio, "inspector-color") && key_buttons(studio).empty() &&
        visible_field(studio, "inspector-name", "Cube 1"),
        "Type registry: a cube that is not spatial does not show its name alone one frame later");
    expect_settles(studio, "Type registry: the studio did not idle with the name alone");
    check(types.remove(cube_object_type), "Type registry: the cube type was not removed again");
    types.add(cube_object_type, spatial);
    draw(studio);
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x && location_x->IsVisible(true) && field(studio, "inspector-color") &&
        location_x->GetValue() == draft_of(studio, "cube-1", "inspector-location-x"),
        "Type registry: the spatial cube did not get its whole form back one frame later");
    expect_settles(studio, "Type registry: the studio did not idle with the whole form back");
    mark(*location_x);
    types.add("check-other", {"Other", true});
    check(studio.frame_needed(), "Type registry: a registered type did not ask for a frame");
    draw(studio);
    check(marked(field(studio, "inspector-location-x")) && types.remove("check-other"),
        "Type registry: a registry change that keeps the form's shape rebuilt the form");
    expect_settles(studio, "Type registry: the studio did not idle after the registry changes");

    ObjectTypes lent = types;
    auto hidden = spatial;
    hidden.outliner = false;
    check(lent.remove(cube_object_type), "Lent types: the cube type was not removed");
    lent.add(cube_object_type, hidden);
    struct Restore {
        ModuleContext& context;
        ObjectTypes* previous;
        ~Restore() { context.types = previous; }
    } restore{studio.context, studio.context.types};
    studio.context.types = &lent;
    check(studio.frame_needed(), "Lent types: changing the registry that drives the UI did not wake the studio");
    draw(studio);
    check(outliner_bounds(studio, "cube-1").height == 0, "Lent types: the Outliner still shows a hidden cube");
    expect_settles(studio, "Lent types: the hidden cubes did not settle");
    check(lent.remove(cube_object_type), "Lent types: the hidden cube type was not removed");
    lent.add(cube_object_type, spatial);
    check(studio.frame_needed(), "Lent types: a mutation of the lent registry did not wake the studio");
    draw(studio);
    check(outliner_bounds(studio, "cube-1").height > 0, "Lent types: the Outliner did not show the cube again");
    studio.context.types = &types;
    expect_settles(studio, "Lent types: restoring the original registry did not settle");
}

// Key buttons. The timeline's provider keys through animation.key_property, so Properties shows a key button for each
// transform component and the color, none for the name, and none while the timeline is detached. A time change across
// a key flips a button's class in place in one frame. A focused, half-typed field keeps its text, focus and caret
// through that and through the rebuilds that detaching and attaching the timeline make. A click on a button commits a
// pending draft first and then keys at the view's time, a click on the glyph of the color's button keys the color, and
// Enter and Space on a focused button key, because the studio's own shortcuts leave them to the content.
// Select All with a sequence. Select All selects the shown sequence beside the cubes, and a Ctrl+drag with the sequence
// as the primary moves the cubes as a drag of the cubes alone does: the viewport reads the selection's spatial members.
void check_select_all_drag(Studio& studio) {
    auto& actions = studio.actions;
    const auto& undo = studio.undo;
    studio.document.replace(Document());
    for (int i = 0; i < 4; ++i) check(actions.invoke(add_object_operator), "Select All drag: Add Cube did not run");
    check(studio.document.objects() == std::vector<std::string>{"cube-1", "cube-2", "cube-3", "cube-4"},
        "Select All drag: the document did not hold cube-1 to cube-4");
    Transform beside;
    beside.translation = {2, 0, 0};
    check(bool(studio.operators.run(set_transform_operator, {{"object", std::string("cube-2")},
        {"transform", beside}})), "Select All drag: cube-2 was not moved beside cube-1");
    check(bool(studio.operators.run(add_sequence_operator, {})) && !studio.timeline.sequence().empty(),
        "Select All drag: Add Sequence did not add a sequence");
    const auto sequence = studio.timeline.sequence();
    check(actions.invoke(select_all_action) && studio.selection.size() == 5 && studio.selection.contains(sequence),
        "Select All drag: Select All did not select the cubes and the sequence");
    studio.selection.replace(studio.selection.objects(), sequence);
    expect_settles(studio, "Select All drag: the studio did not idle before the drag");
    auto* view = studio.viewport.view();
    check(view && view->element(), "Select All drag: the viewport has no view");
    const auto from = composited(studio, project(*view, beside.translation));
    const std::vector<std::string> cubes{"cube-1", "cube-2", "cube-3", "cube-4"};
    const auto transforms = [&] {
        std::vector<Transform> found;
        for (const auto& cube : cubes) found.push_back(transform_of(studio, cube));
        return found;
    };
    const auto start = transforms();
    const auto state = undo.state();
    ctrl_drag(*view->element(), from, 120);
    const auto with_sequence = transforms();
    check(with_sequence[1].translation.x > 2 && with_sequence != start && undo.undo_label() == "Set Transform",
        "Select All drag: a Ctrl+drag with the sequence as the primary did not move the cubes");
    check(actions.invoke("edit.undo") && undo.state() == state, "Select All drag: the drag was not one undo step");
    studio.selection.replace(cubes, "cube-4");
    expect_settles(studio, "Select All drag: the studio did not idle with the cubes alone selected");
    ctrl_drag(*view->element(), from, 120);
    check(transforms() == with_sequence,
        "Select All drag: the cubes moved otherwise than when they were selected alone");
    check(actions.invoke("edit.undo") && undo.state() == state, "Select All drag: the second drag was not undone");
    studio.selection.clear();
    expect_settles(studio, "Select All drag: the studio did not idle after the step");
}


} // namespace rmlui_visual::studio_check
