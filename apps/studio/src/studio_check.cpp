#include "checks/check_harness.hpp"
#include "studio_editors.hpp"

namespace rmlui_visual {
namespace {

using namespace studio_check;

void run_steps(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged, double& seconds) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    constexpr int ctrl = GLFW_MOD_CONTROL, ctrl_shift = GLFW_MOD_CONTROL | GLFW_MOD_SHIFT;

    check_idle(studio, window);

    // 1. Empty. The empty Outliner's Add Cube action runs object.add, which is then undone.
    draw(studio);
    check(outliner_snapshot(document).state == CollectionState::Empty, "Empty: the Outliner is not empty");
    check(shows_empty_message(studio), "Empty: the Properties pane does not show its empty message");
    const auto add_cube = workbench.bounds(collection_empty_action_id(outliner_view, outliner_view));
    check(add_cube.width > 0 && add_cube.height > 0, "Empty: the Outliner shows no Add Cube action");
    click(studio, add_cube);
    check(document.contains("cube-1"), "Empty: the Outliner's Add Cube action added no cube");
    check(actions.invoke("edit.undo") && document.objects().empty(), "Empty: undo did not remove the added cube");

    // 2. Add and select. The Properties pane rebuilds for the new selection.
    check(actions.invoke(add_object_operator) && document.contains("cube-1"),
        "Add and select: object.add did not create cube-1");
    draw(studio);
    const auto outliner = workbench.collection_bounds(outliner_view);
    check(outliner.width > 0 && outliner.height > 0, "Add and select: the Outliner is not placed");
    click(studio, outliner.x + 20, outliner.y + 12);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"} && studio.selection.primary() == "cube-1",
        "Add and select: clicking the first Outliner row did not select cube-1");
    // The click's frame placed the Properties pane before its dispatch changed the selection, so it asks for the
    // frame that rebuilds the pane.
    check(studio.frame_needed(), "Add and select: the selection change did not ask for the frame that shows it");
    draw(studio);
    check(visible_field(studio, "inspector-name", "Cube 1"),
        "Add and select: the Properties pane did not rebuild for cube-1");

    // 3. Viewport pixels. The frame shows the view's texture where the view is, without a copy.
    auto* view = studio.viewport.view();
    check(view && view->element() && view->texture(), "Viewport pixels: the viewport has no view");
    const auto centre = project(*view, {});
    const auto texel = read(studio, view->texture(), centre);
    check(shows_object(studio, texel), "Viewport pixels: cube-1's projected centre is background");
    check(near(frame_pixel(studio, composited(studio, centre)), texel, 2),
        "Viewport pixels: the frame does not show the view's texel at the view's origin plus the texel");
    check(composited_line(studio, *view, centre[1], true) && composited_line(studio, *view, centre[0], false),
        "Viewport pixels: the frame does not show the row and column through cube-1 texel for texel");

    // 4. Drag. Each Ctrl+drag is one undo step.
    auto& surface = *view->element();
    ctrl_drag(surface, composited(studio, centre), 120);
    const auto moved = transform_of(studio, "cube-1");
    check(moved.translation.x > 0 && undo.undo_label() == "Set Transform",
        "Drag: Ctrl+drag did not move cube-1 through object.set_transform");
    draw(studio);
    check(background(studio, read(studio, view->texture(), centre)), "Drag: the old centre pixel is not background");
    check(shows_object(studio, read(studio, view->texture(), project(*view, moved.translation))),
        "Drag: the new projected centre is background");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == Transform{},
        "Drag: Ctrl+Z (edit.undo) did not restore Transform{}");
    draw(studio);
    check(near(read(studio, view->texture(), centre), texel, 2), "Drag: undo did not restore the old centre pixel");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl_shift) && transform_of(studio, "cube-1") == moved,
        "Drag: Ctrl+Shift+Z (edit.redo) did not move cube-1 again");
    draw(studio);
    // The second drag brings the cube back, so it stays in view at every frame size below.
    ctrl_drag(surface, composited(studio, project(*view, moved.translation)), -120);
    const auto twice = transform_of(studio, "cube-1");
    // The toolbar's Undo and Redo buttons run edit.undo and edit.redo. A button takes its state from the frame's
    // update.
    click(studio, workbench.bounds("edit.undo"));
    check(twice != moved && transform_of(studio, "cube-1") == moved,
        "Drag: a second Ctrl+drag did not add a second undo step, or the toolbar's Undo did not undo it");
    draw(studio);
    click(studio, workbench.bounds("edit.redo"));
    check(transform_of(studio, "cube-1") == twice, "Drag: the toolbar's Redo did not redo the second Ctrl+drag");

    // 5. Rename through Properties. Enter commits the name, and the Outliner draws its row again.
    workbench.input({-1, -1}, &studio.layout);
    draw(studio);
    const auto row = workbench.bounds(collection_control_id(outliner_view, "cube-1", outliner_view));
    check(row.width > 0 && row.height > 0, "Rename: the Outliner shows no row for cube-1");
    const auto row_before = frame_pixels(studio, row);
    auto* name = field(studio, "inspector-name");
    check(name, "Rename: the Properties pane has no name field");
    press_enter(*name, "Box");
    check(name_of(studio, "cube-1") == "Box" && undo.undo_label() == "Rename Object",
        "Rename: Enter in the name field did not rename cube-1");
    draw(studio);
    const auto rows = outliner_snapshot(document).rows;
    check(rows.size() == 1 && rows.front().title == "Box" && frame_pixels(studio, row) != row_before,
        "Rename: the Outliner row title does not read Box");

    // The pane commits an edited field when it loses focus, as one undo step.
    auto* location = field(studio, "inspector-location-y");
    check(location && location->Focus(), "Properties pane: the Location Y field did not take focus");
    location->SetValue("0.5");
    location->Blur();
    check(transform_of(studio, "cube-1").translation.y == 0.5 && undo.undo_label() == "Set Transform",
        "Properties pane: leaving the edited Location Y field did not commit it");
    // The status bar's last-operator item runs edit.undo.
    draw(studio);
    click(studio, workbench.bounds(status_control_id("studio.last-operator")));
    check(transform_of(studio, "cube-1") == twice && undo.undo_label() == "Rename Object",
        "Properties pane: the committed field was not one undo step, or the status bar item did not undo it");

    // Ctrl+Z while a field has focus. The focused field shows the undone value, so leaving it commits nothing and the
    // redo step stays.
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x && location_x->Focus(), "Undo with focus: the Location X field did not take focus");
    press_enter(*location_x, "2.5");
    check(transform_of(studio, "cube-1").translation.x == 2.5, "Undo with focus: Enter did not commit Location X");
    draw(studio);
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == twice,
        "Undo with focus: Ctrl+Z did not undo the committed Location X");
    draw(studio);
    location_x->Blur();
    check(transform_of(studio, "cube-1") == twice && undo.can_redo(),
        "Undo with focus: leaving the field committed its old text again and dropped the redo step");
    check(location_x->GetValue() == draft_of(studio, "cube-1", "inspector-location-x"),
        "Undo with focus: the field does not show the undone Location X");
    // The window's key callback reaches the same shortcuts through the input router.
    const auto key = glfwSetKeyCallback(window, nullptr);
    glfwSetKeyCallback(window, key);
    check(key != nullptr, "Keys: the window has no key callback");
    key(window, GLFW_KEY_Z, 0, GLFW_PRESS, ctrl_shift);
    key(window, GLFW_KEY_Z, 0, GLFW_RELEASE, ctrl_shift);
    check(transform_of(studio, "cube-1").translation.x == 2.5, "Keys: Ctrl+Shift+Z from the window did not redo");
    key(window, GLFW_KEY_Z, 0, GLFW_PRESS, ctrl);
    key(window, GLFW_KEY_Z, 0, GLFW_RELEASE, ctrl);
    check(transform_of(studio, "cube-1") == twice, "Keys: Ctrl+Z from the window did not undo");
    draw(studio);

    // Collapsing the secondary side bar hides the pane, and showing it again shows the same form.
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, true);
    draw(studio);
    name = field(studio, "inspector-name");
    check(name && !name->IsVisible(true), "Properties pane: collapsing its side bar did not hide the pane");
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, false);
    draw(studio);
    check(visible_field(studio, "inspector-name", "Box"),
        "Properties pane: showing its side bar did not show the pane");

    // 6. Palette. The command center opens it over the palette surface.
    const auto listed = actions.actions_at("palette");
    check(std::all_of(palette_actions.begin(), palette_actions.end(),
        [&](const char* id) { return palette_lists(listed, id); }),
        "Palette: the palette surface lacks an edit, object or selection action");
    const auto palette_button = workbench.bounds(command_center_control(CommandCenterAction::CommandPalette));
    check(palette_button.width > 0 && palette_button.height > 0, "Palette: the command center has no palette button");
    click(studio, palette_button);
    check(workbench.quick_pick_open(), "Palette: the command center did not open the Command Palette");
    ActionContext palette_target;
    palette_target.item = studio.selection.primary();
    for (const auto id : palette_actions) {
        const bool shown = workbench.quick_pick_bounds(id).height > 0;
        check(shown == actions.status(id, palette_target).enabled,
            "Palette: the initial commands did not match the available edit, object and selection actions");
    }
    replace_query(studio, U">object.set_parent");
    check(workbench.quick_pick_bounds(set_parent_operator, QuickPickPart::Reason).height > 0,
        "Palette: searching for Set Parent with a single selection did not explain why it was unavailable");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    check(workbench.quick_pick_open() && document.parent("cube-1").empty(),
        "Palette: Enter accepted an unavailable Set Parent command");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open(), "Palette: Escape did not close the Command Palette");

    // 7. High-DPI pass. The view texture has one texel per framebuffer pixel of its body, which is sized in framebuffer
    // pixels, and the frame shows it texel for texel across the whole view.
    draw(studio, 800, 600, 2);
    // The view's body is the editor area below its tab strip.
    const auto strip = workbench.view_header_bounds("workbench.editors.0");
    check(strip.height > 0 && view->texture_width() == std::lround(studio.view_bounds.width * 2) &&
        view->texture_height() == std::lround((studio.view_bounds.height - strip.height) * 2),
        "High-DPI: the view texture is not round(body x 2), the editor area below the tab strip at scale 2");
    check(studio.content->GetDensityIndependentPixelRatio() == 2,
        "High-DPI: the content document does not measure dp at the framebuffer scale");
    const auto sharp_centre = project(*view, twice.translation);
    check(composited_line(studio, *view, sharp_centre[1], true) &&
        composited_line(studio, *view, sharp_centre[0], false),
        "High-DPI: the frame does not show the row and column through cube-1 texel for texel");
    draw(studio);

    // 8. Delete, from the Command Palette that Ctrl+Shift+P opens with the selected object as its item.
    const auto last = project(*view, twice.translation);
    check(inside(*view, last) && shows_object(studio, read(studio, view->texture(), last)),
        "Delete: cube-1 is not drawn before the delete");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, ctrl_shift) && workbench.quick_pick_open(),
        "Delete: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, U"Delete"});
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    check(!document.contains("cube-1") && studio.selection.empty() && !workbench.quick_pick_open(),
        "Delete: Delete Object from the palette did not delete cube-1 and clear the selection");
    draw(studio);
    check(shows_empty_message(studio), "Delete: the Properties pane does not show its empty message");
    check(background(studio, read(studio, view->texture(), last)), "Delete: cube-1's centre pixel is not background");
    check(actions.invoke("edit.undo") && document.contains("cube-1") && name_of(studio, "cube-1") == "Box",
        "Delete: undo did not restore cube-1");
    draw(studio);
    check(shows_object(studio, read(studio, view->texture(), last)), "Delete: the restored cube-1 is not drawn");
    // Selection is view state, so undo does not restore it, and the Outliner follows the empty selection.
    check(studio.selection.empty() && workbench.collection_selection(outliner_view).empty() && selected_rows().empty(),
        "Delete: the Outliner highlights a row without a selection");

    // Detaching the inspector removes its views and its pane, and attaching it again restores them.
    // Only attached modules are ticked.
    studio.detach(studio.inspector);
    check(!studio.layout.has_view(outliner_view) && !studio.layout.has_view(properties_view) &&
        !field(studio, "inspector-name") && !shows_empty_message(studio),
        "Detach: the inspector left its views or its pane behind");
    check(std::find(studio.attached.begin(), studio.attached.end(), &studio.inspector) == studio.attached.end(),
        "Detach: the studio still ticks the detached inspector");
    draw(studio);
    studio.attach(studio.inspector);
    draw(studio);
    check(studio.layout.has_view(properties_view) && shows_empty_message(studio),
        "Detach: attaching the inspector again did not restore its pane");

    // 9. Multi-select. A Ctrl+click on the second Outliner row adds cube-2 to the selection, both rows show as
    // selected in the frame that handles the click and both cubes show the selected tint. A plain click on the first
    // row selects only cube-1 again.
    check(actions.invoke(add_object_operator) && document.contains("cube-2"),
        "Multi-select: object.add did not create cube-2");
    Transform beside;
    beside.translation = {twice.translation.x + 2, twice.translation.y, twice.translation.z};
    const OperatorParams params{{"object", std::string("cube-2")}, {"transform", beside}};
    check(bool(studio.operators.run(set_transform_operator, params)),
        "Multi-select: cube-2 did not move beside cube-1");
    draw(studio);
    const auto first_row = workbench.bounds(collection_control_id(outliner_view, "cube-1", outliner_view));
    const auto second_row = workbench.bounds(collection_control_id(outliner_view, "cube-2", outliner_view));
    check(first_row.height > 0 && second_row.height > 0, "Multi-select: the Outliner does not show both rows");
    click_row(studio, first_row);
    click_row(studio, second_row, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1", "cube-2"} &&
        studio.selection.primary() == "cube-2", "Multi-select: a Ctrl+click on the second row did not add cube-2");
    draw(studio);
    check(selected_rows() == std::vector<std::string>{"Box, cube", "Cube 2, cube"},
        "Multi-select: the Outliner does not show both rows as selected");
    const auto first_cube = project(*view, twice.translation), second_cube = project(*view, beside.translation);
    check(inside(*view, first_cube) && inside(*view, second_cube), "Multi-select: a cube is outside the view");
    check(tinted(read(studio, view->texture(), first_cube)) && tinted(read(studio, view->texture(), second_cube)),
        "Multi-select: the two selected cubes do not both show the selected tint");
    click_row(studio, first_row);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"} && studio.selection.primary() == "cube-1",
        "Multi-select: a plain click on the first row did not select cube-1 alone");
    draw(studio);
    check(selected_rows() == std::vector<std::string>{"Box, cube"} &&
        tinted(read(studio, view->texture(), first_cube)) && !tinted(read(studio, view->texture(), second_cube)),
        "Multi-select: the Outliner or the viewport still shows cube-2 as selected");
    // Shift selects the rows from the anchor, the row of the last plain or Ctrl click, to the clicked one, which
    // becomes the primary.
    click_row(studio, second_row, false, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1", "cube-2"} &&
        studio.selection.primary() == "cube-2", "Multi-select: a Shift+click on the second row did not select both");
    click_row(studio, first_row);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"},
        "Multi-select: a plain click after a Shift+click did not select cube-1 alone");
    // Select All and Clear Selection come from the scene module. Clear Selection follows scene.selectionCount, which
    // the scene's tick publishes, and no module asks for another frame.
    check(actions.invoke(select_all_action) &&
        studio.selection.objects() == std::vector<std::string>{"cube-1", "cube-2"} &&
        studio.selection.primary() == "cube-2",
        "Multi-select: Select All did not select both cubes with cube-2 as the primary");
    draw(studio);
    check(!studio.frame_requested && studio.keys.get(selection_count_key) == ContextValue{2.0} &&
        actions.status(clear_selection_action).enabled,
        "Multi-select: the scene's tick did not publish a count of 2 or asked for another frame");
    // A document change with both selected rebuilds the Outliner's rows, and the frame that shows it highlights both
    // rows in its own pixels, so the loop can wait on it.
    const auto outliner_rows = workbench.collection_bounds(outliner_view);
    check(bool(studio.operators.run(rename_object_operator,
        {{"object", std::string("cube-2")}, {"name", std::string("Cube Two")}})),
        "Multi-select: cube-2 was not renamed");
    draw_once(studio);
    const auto settled = frame_pixels(studio, outliner_rows);
    check(selected_rows() == std::vector<std::string>{"Box, cube", "Cube Two, cube"} && idles(studio),
        "Multi-select: the renamed rows do not both show as selected, or the frame did not idle");
    draw_once(studio);
    check(frame_pixels(studio, outliner_rows) == settled,
        "Multi-select: the Outliner's rows after a document change showed the selection only in a later frame");
    check(bool(studio.operators.run(rename_object_operator,
        {{"object", std::string("cube-2")}, {"name", std::string("Cube 2")}})),
        "Multi-select: cube-2 did not get its name back");
    draw(studio);
    expect_idle(studio, "Multi-select: the studio did not idle with both cubes selected");
    check(actions.invoke(clear_selection_action) && studio.selection.empty(),
        "Multi-select: Clear Selection did not clear the selection");
    draw(studio);
    check(selected_rows().empty() && !actions.status(clear_selection_action).enabled,
        "Multi-select: an empty selection left a highlighted row or Clear Selection enabled");

    // Color. object.set_color colors every selected object in one undo step, and the viewport draws each object's
    // own color once it is no longer selected.
    const auto red = [](const Pixel& pixel) { return pixel[0] > pixel[1] + 30 && pixel[0] > pixel[2] + 30; };
    const auto grey = [](const Pixel& pixel) { return pixel[0] == pixel[1] && pixel[1] == pixel[2]; };
    check(actions.invoke(select_all_action) &&
        bool(studio.operators.run(set_color_operator, {{"color", DocumentColor{1, 0, 0, 1}}})) &&
        undo.undo_label() == "Set Color", "Color: object.set_color did not color the selection as one step");
    // Clear Selection follows scene.selectionCount, which the frame's tick publishes.
    draw(studio);
    check(actions.invoke(clear_selection_action), "Color: Clear Selection did not run");
    draw(studio);
    check(red(read(studio, view->texture(), first_cube)) && red(read(studio, view->texture(), second_cube)),
        "Color: the viewport does not draw both cubes red");
    check(actions.invoke("edit.undo"), "Color: undo did not run");
    draw(studio);
    check(grey(read(studio, view->texture(), first_cube)) && grey(read(studio, view->texture(), second_cube)),
        "Color: undo did not draw both cubes in the default color again");

    // Multi-edit. With both cubes selected, Properties shows Mixed for their differing Location X and disables the
    // name. Enter on 3 moves both cubes in one undo step, and one Ctrl+Z moves both back.
    check(actions.invoke(select_all_action), "Multi-edit: Select All did not run");
    draw(studio);
    auto* shared_x = field(studio, "inspector-location-x");
    auto* shared_name = field(studio, "inspector-name");
    check(shared_x && shared_x->IsVisible(true) && shared_x->GetValue().empty() &&
        shared_x->GetAttribute<Rml::String>("placeholder", "") == "Mixed",
        "Multi-edit: the differing Location X of two cubes does not show Mixed");
    check(shared_name && shared_name->IsDisabled(), "Multi-edit: the name field is enabled for two objects");
    // The camera backs off for this step, so x = 3 stays in the narrow view.
    const auto camera = view->camera();
    view->camera().zoom(-6);
    draw(studio);
    const Vec3 first_moved{3, twice.translation.y, twice.translation.z};
    const Vec3 second_moved{3, beside.translation.y, beside.translation.z};
    const auto first_from = project(*view, twice.translation), second_from = project(*view, beside.translation);
    const auto moved_to = project(*view, first_moved);
    check(inside(*view, first_from) && inside(*view, second_from) && inside(*view, moved_to) &&
        shows_object(studio, read(studio, view->texture(), first_from)) &&
        shows_object(studio, read(studio, view->texture(), second_from)) &&
        background(studio, read(studio, view->texture(), moved_to)),
        "Multi-edit: the view does not show both cubes and x = 3 empty before the edit");
    press_enter(*shared_x, "3");
    check(transform_of(studio, "cube-1").translation == first_moved &&
        transform_of(studio, "cube-2").translation == second_moved && undo.undo_label() == "Set Transform",
        "Multi-edit: Enter on Location X did not set x = 3 on both cubes through object.set_transform");
    draw(studio);
    check(background(studio, read(studio, view->texture(), first_from)) &&
        background(studio, read(studio, view->texture(), second_from)) &&
        shows_object(studio, read(studio, view->texture(), moved_to)),
        "Multi-edit: the viewport does not show both cubes moved to x = 3");
    check(shared_x->GetValue() == "3" && shared_x->GetAttribute<Rml::String>("placeholder", "").empty(),
        "Multi-edit: Location X does not show the shared 3");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == twice &&
        transform_of(studio, "cube-2").translation == beside.translation,
        "Multi-edit: one Ctrl+Z did not move both cubes back");
    draw(studio);
    check(shows_object(studio, read(studio, view->texture(), first_from)) &&
        shows_object(studio, read(studio, view->texture(), second_from)) &&
        background(studio, read(studio, view->texture(), moved_to)) && shared_x->GetValue().empty() &&
        shared_x->GetAttribute<Rml::String>("placeholder", "") == "Mixed",
        "Multi-edit: after the undo the viewport or Location X does not show both cubes back in place");
    view->camera() = camera;
    // A draft left in a field when another Outliner row is clicked commits to the objects it was typed for, as leaving
    // the field does, never to the new selection, and the pane then shows the new selection.
    studio.selection.select("cube-1");
    draw(studio);
    auto* pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Multi-edit: Location X did not take focus");
    pending->SetValue("7");
    const auto steps_label = std::string(undo.undo_label());
    click_row(studio, outliner_bounds(studio, "cube-2"));
    expect_settles(studio, "Multi-edit: the studio did not settle after a click committed a draft");
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"} &&
        transform_of(studio, "cube-1").translation == Vec3{7, twice.translation.y, twice.translation.z} &&
        transform_of(studio, "cube-2").translation == beside.translation && undo.undo_label() == "Set Transform",
        "Multi-edit: a draft typed for cube-1 was not committed to cube-1 when another Outliner row was clicked");
    check(visible_field(studio, "inspector-location-x", draft_of(studio, "cube-2", "inspector-location-x")) &&
        visible_field(studio, "inspector-name", "Cube 2"), "Multi-edit: the pane does not show cube-2 alone");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == twice &&
        undo.undo_label() == steps_label && undo.can_redo(), "Multi-edit: one Ctrl+Z did not undo the draft's commit");
    draw(studio);
    // A refused draft shows its reason as the alert and changes nothing, and the pane still shows the new selection.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    draw(studio);
    pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Multi-edit: Location X did not take focus again");
    pending->SetValue("abc");
    click_row(studio, outliner_bounds(studio, "cube-2"));
    draw(studio);
    draw(studio);
    check(shows_alert(studio, "Enter a finite number.") && transform_of(studio, "cube-1") == twice &&
        undo.undo_label() == steps_label && undo.can_redo(),
        "Multi-edit: a refused draft did not show its reason, or changed the document");
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"} &&
        visible_field(studio, "inspector-location-x", draft_of(studio, "cube-2", "inspector-location-x")),
        "Multi-edit: the pane does not show cube-2 after a refused draft");
    studio.alert.clear();
    // Leaving an unchanged color field commits nothing, so the stored color is not rounded to its text.
    auto* color = field(studio, "inspector-color");
    check(color && color->Focus(), "Multi-edit: the color field did not take focus");
    color->Blur();
    const auto* stored = studio.document.get("cube-2", object_color_property);
    check(stored && std::get<DocumentColor>(*stored) == default_object_color && undo.undo_label() == steps_label &&
        undo.can_redo(), "Multi-edit: leaving the unchanged color field committed it");
    check(actions.invoke(clear_selection_action), "Multi-edit: Clear Selection did not run");
    draw(studio);

    check_viewport_selection(studio, twice.translation, beside.translation);
    check_title_bar(studio);
    check_menus(studio, window);
    check_theme(studio);

    // Anchor. Deleting the anchor's object forgets the anchor, so a new object that reuses its ID is no anchor and
    // a Shift+click after it selects the clicked row alone.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-1")}})) &&
        actions.invoke(add_object_operator) && document.contains("cube-1"),
        "Anchor: cube-1 was not deleted and added again");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"},
        "Anchor: a Shift+click ranged from the anchor of a deleted object whose ID came back");

    check_editor_tab(studio, window);
    check_anchor_after_undo(studio);
    check_anchor_after_delete(studio);
    check_anchor_with_a_foreign_id(studio);
    check_unchanged_selection_keeps_the_draft(studio);
    check_registry_change(studio);
    check_evaluated_properties(studio);
    expect_settles(studio, "Evaluated: lending the studio's own view again left frames to draw");
    check_time_redraws(studio);
    check_driven_drag(studio);
    check_hierarchy(studio);
    check_replace(studio);
    check_prompt(studio, logged);
    check_failures(studio, logged);
    check_toolbar_keys(studio);
    check_detached_refusals(studio);
    check_animation(studio, window, logged);
    check_timeline(studio, window, seconds);
    check_timeline_files(studio, window, seconds);
    check_key_buttons(studio, window, logged);
    check_key_pane(studio, logged);
    check_select_all_drag(studio);
    check_files(studio, window, logged);
    check_timeline_view(studio, window, seconds);
    check_strip_drafts(studio, window);
    check_timeline_menus(studio, window);

    // Canonical types & ephemeral live stream rendering inside Studio's Dawn viewport.
    {
        auto* view = studio.viewport.view();
        check(view && view->element(), "Canonical: viewport view missing");
        const auto saved_camera = view->camera();
        ViewportCamera cam;
        cam.target = {100.0, 0.0, 0.0};
        cam.yaw_degrees = 0.0;
        cam.pitch_degrees = 0.0;
        cam.distance = 8.0;
        view->camera() = cam;

        const auto make_blob = [](const auto& vec, BlobDType dtype, std::vector<std::uint64_t> shape) {
            std::vector<std::uint8_t> bytes(vec.size() * sizeof(vec[0]));
            if (!bytes.empty()) std::memcpy(bytes.data(), vec.data(), bytes.size());
            return Blob::from_bytes(std::move(bytes), dtype, std::move(shape));
        };

        const auto verts = make_blob(std::vector<float>{
            -1.f, -1.f, 0.f,  1.f, -1.f, 0.f,  1.f, 1.f, 0.f,  -1.f, 1.f, 0.f,
        }, BlobDType::Float32, {4, 3});
        const auto faces = make_blob(std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3}, BlobDType::UInt32, {2, 3});
        const auto pc_pts = make_blob(std::vector<float>{2.5f, 0.f, 0.f}, BlobDType::Float32, {1, 3});
        const auto sp_center = make_blob(std::vector<float>{-2.5f, 0.f, 0.f}, BlobDType::Float32, {1, 3});
        const auto sp_rgb = make_blob(std::vector<float>{0.1f, 0.9f, 0.2f}, BlobDType::Float32, {1, 3});
        const auto sp_op = make_blob(std::vector<float>{0.9f}, BlobDType::Float32, {1});
        const auto sp_cov = make_blob(std::vector<float>{0.1f, 0.f, 0.f, 0.1f, 0.f, 0.1f},
            BlobDType::Float32, {1, 6});

        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-mesh")},
            {"type", std::string(mesh_object_type)},
            {"transform", Transform{{100.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}},
            {"vertices", verts},
            {"faces", faces},
            {object_color_property, DocumentColor{0.9, 0.2, 0.2, 1.0}},
        })), "Canonical: scene.add_object failed for mesh");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-pc")},
            {"type", std::string(point_cloud_object_type)},
            {"transform", Transform{{100.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}},
            {"points", pc_pts},
            {"point_size", 0.5},
        })), "Canonical: scene.add_object failed for point_cloud");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-splat")},
            {"type", std::string(gaussian_splats_object_type)},
            {"transform", Transform{{100.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}},
            {"centers", sp_center},
            {"rgbs", sp_rgb},
            {"opacities", sp_op},
            {"covariances", sp_cov},
        })), "Canonical: scene.add_object failed for gaussian_splats");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-light")},
            {"type", std::string(light_directional_type)},
            {"transform", Transform{{0.0, 0.0, 5.0}, {0, 0, 0}, {1, 1, 1}}},
            {object_color_property, DocumentColor{1.0, 1.0, 1.0, 1.0}},
            {"intensity", 1.0},
        })), "Canonical: scene.add_object failed for light_directional");

        draw(studio);
        const Position mesh_px = project(*view, {100.0, 0.0, 0.0});
        const Pixel before = read(studio, view->texture(), mesh_px);
        check(before[0] > before[1] + 50, "Canonical: red mesh did not render in Studio viewport");

        const auto undo_before = studio.undo.state();
        check(studio.set_stream_override("check-mesh", object_transform_property,
            Transform{{103.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}), "Canonical: stream override failed");
        draw(studio);
        const Position moved_px = project(*view, {103.0, 0.0, 0.0});
        check(background(studio, read(studio, view->texture(), mesh_px)),
            "Canonical: streamed transform did not move mesh away from old center");
        const Pixel after = read(studio, view->texture(), moved_px);
        check(after[0] > after[1] + 50, "Canonical: streamed mesh did not render at new position");
        check(studio.undo.state() == undo_before, "Canonical: stream override touched UndoStack");

        studio.clear_all_stream_overrides();
        studio.selection.clear();
        draw_once(studio);
        const auto displayed = [&] {
            return studio.gpu.read_pixels(view->texture(), 0, 0, view->texture_width(), view->texture_height());
        };
        const auto plain = displayed();
        studio.selection.select("check-mesh");
        draw_once(studio);
        const auto highlighted = displayed();
        check(tinted(read(studio, view->texture(), mesh_px)) && highlighted != plain &&
            studio.viewport.capture(viewport_view) == highlighted &&
            studio.viewport.capture(viewport_view, false) == plain && displayed() == highlighted,
            "Capture: selection tint was missing, baked into clean pixels or removed from the editor");
        for (bool depth : {true, false}) {
            check(bool(studio.operators.run(scene_add_object_operator, {
                {"id", std::string(depth ? "check-depth-label" : "check-overlay-label")},
                {"type", std::string(label_object_type)}, {"text", std::string("Private label")},
                {"transform", Transform{{100, depth ? 0.5 : -0.5, 1}}}, {"depth_test", depth},
            })), "Capture: could not add a scene label");
        }
        studio.selection.select("check-mesh");
        draw_once(studio);
        const auto labelled = displayed();
        check(labelled != highlighted && studio.viewport.capture(viewport_view) == highlighted &&
            studio.viewport.capture(viewport_view, false) == plain && displayed() == labelled,
            "Capture: a label reached the image or a filtered readback changed the visible scene");
        for (const char* oid : {"check-depth-label", "check-overlay-label", "check-light", "check-splat", "check-pc",
                "check-mesh"}) {
            check(bool(studio.operators.run(delete_object_operator, {{"object", std::string(oid)}})),
                "Canonical: cleanup delete failed");
        }
        view->camera() = saved_camera;
        draw(studio);
    }

    // 16. Controls pane (native gui_* parity check).
    {
        const std::vector<float> px{0.f, 1.f, 2.f};
        const std::vector<float> py{0.2f, 0.8f, 0.4f, 0.9f, 0.1f, 0.6f};
        const auto bx = Blob::from_bytes(
            std::vector<std::uint8_t>(reinterpret_cast<const std::uint8_t*>(px.data()),
                reinterpret_cast<const std::uint8_t*>(px.data() + px.size())),
            BlobDType::Float32, {3});
        const auto by = Blob::from_bytes(
            std::vector<std::uint8_t>(reinterpret_cast<const std::uint8_t*>(py.data()),
                reinterpret_cast<const std::uint8_t*>(py.data() + py.size())),
            BlobDType::Float32, {2, 3});
        const auto img_blob = Blob::from_bytes({255, 64, 64, 200, 64, 255, 64, 255}, BlobDType::UInt8, {1, 2, 4});

        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("gui-chk-folder")}, {"type", std::string(gui_folder_type)},
            {"label", std::string("Studio Controls")}, {"order", 1.0},
        })), "Controls: failed to add gui_folder");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("gui-chk-btn")}, {"type", std::string(gui_button_type)},
            {"parent", std::string("gui-chk-folder")}, {"label", std::string("Trigger")}, {"order", 1.0},
        })), "Controls: failed to add gui_button");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("gui-chk-sld")}, {"type", std::string(gui_slider_type)},
            {"parent", std::string("gui-chk-folder")}, {"label", std::string("Gain")},
            {"min", 0.0}, {"max", 2.0}, {"step", 0.1}, {"order", 2.0},
        })), "Controls: failed to add gui_slider");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("gui-chk-plot")}, {"type", std::string(gui_plot_type)},
            {"parent", std::string("gui-chk-folder")}, {"label", std::string("Metrics")},
            {"x", bx}, {"y", by}, {"series_labels", std::string("a, b")}, {"order", 3.0},
        })), "Controls: failed to add gui_plot");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("gui-chk-img")}, {"type", std::string(gui_image_type)},
            {"parent", std::string("gui-chk-folder")}, {"label", std::string("Thumb")},
            {"data", img_blob}, {"order", 4.0},
        })), "Controls: failed to add gui_image");

        check(studio.actions.invoke(controls_action), "Controls: studio.controls failed");
        draw(studio);
        auto& content = content_document(studio);
        auto* btn = content.GetElementById("gui-ctrl-gui-chk-btn");
        auto* plot_el = content.GetElementById("gui-plot-canvas-gui-chk-plot");
        auto* img_el = content.GetElementById("gui-image-canvas-gui-chk-img");
        auto* readout = field(studio, "gui-slider-val-gui-chk-sld");
        check(btn && btn->IsVisible(true) && plot_el && plot_el->GetBox().GetSize().y > 10.f &&
            img_el && img_el->GetBox().GetSize().y > 10.f && readout,
            "Controls: gui_* controls did not render in SecondarySideBar");

        btn->Click();
        draw(studio);
        check(std::get<std::int64_t>(*studio.document.get("gui-chk-btn", "clicks")) == 1,
            "Controls: clicking gui_button did not increment clicks");

        const auto undo_before = studio.undo.state();
        check(studio.set_stream_override("gui-chk-sld", "value", 1.25),
            "Controls: failed to set slider stream override");
        draw(studio);
        check(visible_field(studio, "gui-slider-val-gui-chk-sld", "1.25") && studio.undo.state() == undo_before,
            "Controls: slider stream override did not reflect in ControlsPane cleanly");

        studio.clear_all_stream_overrides();
        for (const char* oid : {"gui-chk-img", "gui-chk-plot", "gui-chk-sld", "gui-chk-btn", "gui-chk-folder"}) {
            check(bool(studio.operators.run(delete_object_operator, {{"object", std::string(oid)}})),
                "Controls: cleanup delete failed");
        }
        studio.layout.reveal(properties_view);
        draw(studio);
    }

    check_agent(studio);

    // 17. Errors.
    const auto errors = studio.gpu.take_errors();
    if (!errors.empty()) throw std::runtime_error("Errors: the device reported " + errors.front());
}

// Records, for a check after the studio is gone, the order in which its teardown destroys the panes that its modules
// put in the content and the content context itself. Each module's detach removes its pane while the content it
// borrows still exists, and the modules go in the reverse order of their ticks.
class TeardownProbe final : public Rml::Plugin {
    std::map<const Rml::Element*, std::string> panes_;
    const Rml::Context* content_ = nullptr;

public:
    std::vector<std::string> destroyed;

    ~TeardownProbe() override { Rml::UnregisterPlugin(this); }

    // Watches the children of the content element that hold the viewport's view, the timeline and the Properties
    // pane, and the content context.
    void watch(Studio& studio) {
        auto* content = studio.context.content;
        auto* view = studio.viewport.view();
        check(content && view && view->element(), "Teardown: the studio has no content or no viewport");
        auto& document = *content->GetOwnerDocument();
        const auto pane_of = [&](Rml::Element* inside) -> Rml::Element* {
            for (auto* at = inside; at; at = at->GetParentNode())
                if (at->GetParentNode() == content) return at;
            return nullptr;
        };
        Rml::ElementList empty;
        document.GetElementsByClassName(empty, "properties-empty");
        auto* properties = document.GetElementById("inspector-name");
        if (!properties && !empty.empty()) properties = empty.front();
        for (const auto& [name, inside] : {std::pair<const char*, Rml::Element*>{"viewport", view->element()},
                {"timeline", document.GetElementById("timeline-empty")}, {"inspector", properties}}) {
            auto* pane = inside ? pane_of(inside) : nullptr;
            check(pane && !panes_.count(pane), "Teardown: a module's pane is not a child of the content element");
            panes_[pane] = name;
        }
        content_ = studio.content;
    }

    int GetEventClasses() override { return EVT_BASIC | EVT_ELEMENT; }
    void OnContextDestroy(Rml::Context* context) override {
        if (context == content_) destroyed.emplace_back("content");
    }
    void OnElementDestroy(Rml::Element* element) override {
        const auto found = panes_.find(element);
        if (found == panes_.end()) return;
        destroyed.push_back(found->second);
        panes_.erase(found);
    }
};

void check_window_density(GLFWwindow* window, const std::vector<unsigned char>& font, std::vector<std::string>& logged) {
    StudioOptions options;
    options.load_preferences = false;
    options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
    Studio studio(window, font, std::move(options));
    draw_once(studio);
    const auto scale = installed(window, glfwSetWindowContentScaleCallback);
    scale(window, 1.5f, 1.5f);
    draw_once(studio);
    const auto ratio = [&] {
        return studio.content->GetDensityIndependentPixelRatio() == 1.5f &&
            workbench_document().GetContext()->GetDensityIndependentPixelRatio() == 1.5f;
    };
    check(ratio() && std::abs(studio.title_height -
        design_metric(content_document(studio), "--size-header") * 1.5f) < .5f,
        "Window density: content scale did not enlarge token-sized controls with equal framebuffer and window sizes");
    draw_once(studio, check_width, check_height, 2);
    check(ratio() && studio.frame.scale == .75f,
        "Window density: framebuffer scale counted the monitor density twice");
    const auto errors = studio.gpu.take_errors();
    check(errors.empty(), "Window density: the device reported an error");
}

void check_workbench_and_callback_teardown(GLFWwindow* window, const std::vector<unsigned char>& font,
        std::vector<std::string>& logged) {
    const auto refresh = +[](GLFWwindow*) {};
    const auto size = +[](GLFWwindow*, int, int) {};
    const auto scale = +[](GLFWwindow*, float, float) {};
    const auto focus = +[](GLFWwindow*, int) {};
    const auto old_refresh = installed(window, glfwSetWindowRefreshCallback);
    const auto old_size = installed(window, glfwSetWindowSizeCallback);
    const auto old_framebuffer = installed(window, glfwSetFramebufferSizeCallback);
    const auto old_scale = installed(window, glfwSetWindowContentScaleCallback);
    const auto old_focus = installed(window, glfwSetWindowFocusCallback);
    const auto old_close = installed(window, glfwSetWindowCloseCallback);
    {
        double seconds = 0;
        StudioOptions options;
        options.offscreen = true;
        options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
        options.clock = [&seconds] { return seconds; };
        Studio studio(window, font, std::move(options));
        draw(studio);
        check_chrome(studio, seconds);
        check_ui_navigation(studio);
        check_floating_window(studio);
        check_layout(studio);
        check_editors(studio);
        check_access(studio);
        check_preferences(studio);
        expect_no_device_errors(studio, "Workbench features");
        glfwSetWindowRefreshCallback(window, refresh);
        glfwSetWindowSizeCallback(window, size);
        glfwSetFramebufferSizeCallback(window, size);
        glfwSetWindowContentScaleCallback(window, scale);
        glfwSetWindowFocusCallback(window, focus);
        glfwSetWindowCloseCallback(window, refresh);
    }
    const auto saved_refresh = glfwSetWindowRefreshCallback(window, old_refresh);
    const auto saved_size = glfwSetWindowSizeCallback(window, old_size);
    const auto saved_framebuffer = glfwSetFramebufferSizeCallback(window, old_framebuffer);
    const auto saved_scale = glfwSetWindowContentScaleCallback(window, old_scale);
    const auto saved_focus = glfwSetWindowFocusCallback(window, old_focus);
    const auto saved_close = glfwSetWindowCloseCallback(window, old_close);
    check(saved_refresh == refresh && saved_size == size && saved_framebuffer == size && saved_scale == scale &&
        saved_focus == focus && saved_close == refresh,
        "Callback teardown: destroying Studio replaced a callback installed by a newer owner");
}

}

int run_studio_check(GLFWwindow* window, const std::vector<unsigned char>& font) {
    // RmlUi messages logged outside the workbench's own document loading, including the content document's. The check
    // expects none. The log can run until the workbench is gone, so this outlives the studio.
    std::vector<std::string> logged;
    // The studio's clock, which the check moves by hand, so playback is exact.
    double seconds = 0;
    // Watches the studio's teardown, so it outlives the studio.
    TeardownProbe teardown;
    try {
        check_window_density(window, font, logged);
        check_workbench_and_callback_teardown(window, font, logged);
        StudioOptions options;
        options.offscreen = true;
        options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
        options.clock = [&seconds] { return seconds; };
        Studio studio(window, font, std::move(options));
        run_steps(studio, window, logged, seconds);
        teardown.watch(studio);
        Rml::RegisterPlugin(&teardown);
    } catch (const GpuUnavailable& error) {
        std::cout << "rmlui_visual_studio: skipped: " << error.what() << '\n';
        return 77;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        for (const auto& message : logged) std::cerr << "RmlUi logged: " << message << '\n';
        return 1;
    }
    if (!logged.empty()) {
        std::cerr << "RmlUi logged an unexpected message: " << logged.front() << '\n';
        return 1;
    }
    const std::vector<std::string> order{"inspector", "viewport", "timeline", "content"};
    if (teardown.destroyed != order) {
        std::cerr << "Teardown: the modules did not remove their panes in reverse order before the content went:";
        for (const auto& part : teardown.destroyed) std::cerr << ' ' << part;
        std::cerr << '\n';
        return 1;
    }
    std::cout << "Studio check passed\n";
    return 0;
}

}
