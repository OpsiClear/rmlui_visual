#include "check_harness.hpp"

#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
#include <lodepng.h>
#endif

namespace rmlui_visual::studio_check {
namespace {

void check_viewport_export(Studio& studio, const std::filesystem::path& dir) {
    WorkingDirectory working(dir);
    auto& actions = studio.actions;
    const auto path = studio.path;
    const auto state = studio.undo.state();
    studio.present_editors = false;
    draw_once(studio);
    check(!actions.status(save_image_action).visible && !actions.invoke(save_image_action),
        "PNG: a hidden viewport offered export");
    studio.present_editors = true;
    draw_once(studio);
    check(palette_lists(actions.actions_at("viewport.tools"), save_image_action),
        "PNG: export is missing from Viewport Tools");
    run_from_palette(studio, U"Save Image as PNG");
    check(studio.prompt.active() && studio.workbench.quick_pick_query() == "render.png",
        "PNG: the palette did not ask for an image path");
    std::filesystem::create_directory("folder.png");
    replace_query(studio, U"folder");
    check(accept_refusal(studio) == "folder.png is a folder.", "PNG: the destination folder was not refused");
    studio.workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw_once(studio);
    check(!studio.prompt.active() && studio.file_operation == FileOperation::None, "PNG: Escape started a write");

    // Another writer claims the path after acceptance but before the worker can publish the image.
    {
        JobGate gate(studio.jobs);
        check(actions.invoke(save_image_action), "PNG: the image prompt did not reopen");
        draw_once(studio);
        retype(studio, U"snapshot");
        check(file_actions_disabled(studio) && !actions.status(save_image_action).enabled,
            "PNG: another file command could run during export");
        write_file("snapshot.png", "keep");
        gate.release();
        finish_file_job(studio, "PNG: the conflicting save did not complete");
    }
    const auto intact = [] {
        std::ifstream file("snapshot.png", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {}) == "keep";
    };
    check(intact() && studio.alert == studio.file_alert && studio.alert.rfind("Could not save snapshot.png: ", 0) == 0 &&
        !has_temporary_file(dir), "PNG: an unapproved write replaced the new file or failed silently");
    check(actions.invoke(save_image_action), "PNG: export did not recover from a failed save");
    draw_once(studio);
    retype(studio, U"\"snapshot.png\"");
    choose(studio, "Cancel");
    check(intact() && studio.file_operation == FileOperation::None, "PNG: Cancel overwrote the destination");

    auto& controller = studio.controller;
    check(controller.split_editor(viewport_view, SplitDirection::Right), "PNG: could not split the viewport");
    draw_once(studio);
    const auto copy = controller.editors().active();
    const auto* view = studio.viewport.find_view(copy);
    check(view && view != studio.viewport.view() && actions.invoke("viewport.grid"),
        "PNG: could not show guides on the active split");
    draw_once(studio, check_width, check_height, 2);
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
    const int width = view->texture_width(), height = view->texture_height();
    const auto expected = studio.gpu.read_pixels(view->texture(), 0, 0, width, height);
#endif
    check(actions.invoke(save_image_action) && controller.close_editor(copy),
        "PNG: could not close the split while choosing a file");
    draw_once(studio);
    retype(studio, U"snapshot");
    choose(studio, "Replace");
    finish_file_job(studio, "PNG: the approved replacement did not complete");
    const auto* notice = studio.chrome.latest();
    check(notice && !notice->error && notice->message == "Saved snapshot.png" && studio.alert.empty() &&
        studio.path == path && studio.undo.state() == state && studio.undo.modified() && !has_temporary_file(dir),
        "PNG: export changed the project, left a temporary file or did not report success");
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
    std::vector<std::uint8_t> decoded;
    unsigned w = 0, h = 0;
    check(!lodepng::decode(decoded, w, h, "snapshot.png") && w == unsigned(width) && h == unsigned(height) &&
        decoded == expected, "PNG: export did not preserve the displayed split's texture, dimensions and guides");
#endif
}

}

void check_temporary_directory(Studio& studio) {
    TemporaryDirectory parent(studio);
    const auto occupied = parent.path / "occupied", available = parent.path / "available";
    std::filesystem::create_directory(occupied);
    const auto sentinel = occupied / "sentinel";
    write_file(sentinel, "keep");
    unsigned candidates = 0;
    {
        TemporaryDirectory directory(studio, [&] { return candidates++ == 0 ? occupied : available; });
        check(std::filesystem::exists(sentinel) && directory.path == available && candidates == 2,
            "Temporary directory: an occupied candidate was erased instead of retried");
    }
    std::ifstream stream(sentinel);
    std::string text;
    stream >> text;
    check(text == "keep" && !std::filesystem::exists(available),
        "Temporary directory: teardown removed an unowned directory or left the owned one");
}

// Opens a question with a shortcut, and draws the frame that shows its rows.
void check_exit(Studio& studio, GLFWwindow* window, const std::filesystem::path& dir) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& undo = studio.undo;
    const auto closing = [&] { return glfwWindowShouldClose(window) == GLFW_TRUE; };
    const auto keep_open = [&] { glfwSetWindowShouldClose(window, GLFW_FALSE); };
    check(!undo.modified() && !closing(), "Exit: the document has unsaved changes");
    request_close(window);
    check(closing() && !studio.prompt.active(), "Exit: closing an unmodified document asked or did not close");
    keep_open();
    check(actions.invoke("studio.exit") && closing() && !studio.prompt.active(),
        "Exit: Exit of an unmodified document asked or did not close");
    keep_open();
    draw(studio);

    check(actions.invoke(add_object_operator) && undo.modified(), "Exit: Add Cube did not run");
    request_close(window);
    check(!closing() && studio.prompt.active() && studio.prompt.prompt().placeholder == "Save changes to draft?",
        "Exit: closing with unsaved changes did not ask about the named document");
    draw(studio);
    const auto session = workbench.quick_pick_session();
    request_close(window);
    draw(studio);
    check(!closing() && studio.prompt.active() && workbench.quick_pick_session() == session,
        "Exit: a second close request asked again or closed");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!closing() && !studio.prompt.active() && undo.modified(), "Exit: Escape closed or changed the document");
    request_close(window);
    draw(studio);
    choose(studio, "Cancel");
    check(!closing() && !studio.prompt.active() && undo.modified(), "Exit: Cancel closed");
    check(actions.invoke("studio.exit") && studio.prompt.active() && !closing(),
        "Exit: Exit with unsaved changes did not ask");
    draw(studio);
    choose(studio, "Don't Save");
    check(closing() && undo.modified(), "Exit: Don't Save did not close");
    keep_open();
    request_close(window);
    draw(studio);
    choose(studio, "Save");
    check(!closing() && studio.file_operation == FileOperation::Save, "Exit: Save closed before the save completed");
    finish_file_job(studio, "Exit: the save did not complete");
    check(closing() && !undo.modified(), "Exit: the completed save did not close");
    keep_open();
    draw(studio);

    // A failed save keeps the window open and says why.
    const auto doomed = dir / "doomed-exit.rvis-project";
    check(studio.save_as(doomed), "Exit: save_as() did not start");
    finish_file_job(studio, "Exit: the save to doomed-exit did not complete");
    block(doomed);
    check(actions.invoke(add_object_operator) && undo.modified(), "Exit: Add Cube did not run again");
    request_close(window);
    draw(studio);
    choose(studio, "Save");
    finish_file_job(studio, "Exit: the failing save did not complete");
    check(!closing() && undo.modified() && studio.alert.rfind("Could not save doomed-exit.rvis-project: ", 0) == 0,
        "Exit: a failed save closed or did not say why");

    // A close request while a save runs waits for its completion, which closes the saved document.
    {
        JobGate gate(studio.jobs);
        check(studio.save_as(dir / "waiting"), "Exit: save_as() did not start the waiting save");
        request_close(window);
        check(!closing() && !studio.prompt.active() && studio.close_pending,
            "Exit: a close during a save did not wait");
        gate.release();
        finish_file_job(studio, "Exit: the waiting save did not complete");
    }
    check(closing() && !undo.modified() && !studio.close_pending,
        "Exit: the close that waited for the save did not close");
    keep_open();
    studio.alert.clear();
    draw(studio);

    // Exit commits a focused field's draft before it tests for unsaved changes, so a draft typed on a clean document
    // asks instead of being lost. A refused draft keeps the window open and says why.
    check(studio.document.contains("cube-1"), "Exit: cube-1 is missing");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus() && !undo.modified(), "Exit: Location X did not take focus");
    location->SetValue("9");
    check(actions.invoke("studio.exit") && !closing() && studio.prompt.active() &&
        transform_of(studio, "cube-1").translation.x == 9, "Exit: Exit did not commit the draft and ask");
    draw(studio);
    choose(studio, "Cancel");
    check(!closing() && undo.modified() && actions.invoke("edit.undo") && !undo.modified(),
        "Exit: Cancel closed, or the committed draft did not undo");
    draw(studio);
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Exit: Location X did not take focus again");
    location->SetValue("abc");
    check(actions.invoke("studio.exit") && !closing() && !studio.prompt.active() &&
        studio.alert == "Enter a finite number.", "Exit: a refused draft closed or did not say why");
    studio.alert.clear();
    draw(studio);
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Refused blur: Location X did not take focus");
    location->SetValue("abc");
    content_document(studio).Focus();
    request_close(window);
    check(!closing() && !studio.prompt.active() && studio.alert == "Enter a finite number.",
        "Refused blur: a close before drawing lost a queued validation refusal");
    studio.alert.clear();
    draw(studio);
}

void check_cancelled_jobs(Studio& studio, GLFWwindow* window, const std::filesystem::path& saved,
        const std::filesystem::path& directory) {
    const auto before = write_project(studio.document);
    const auto generation = studio.generation;
    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Cancelled jobs: the load did not start");
        request_close(window);
        studio.file_job.cancel();
        gate.release();
        finish_file_job(studio, "Cancelled jobs: the cancelled load did not complete");
    }
    check(!studio.close_pending && glfwWindowShouldClose(window) && studio.generation == generation &&
        write_project(studio.document) == before,
        "Cancelled jobs: the cancelled load stranded a deferred close or changed the document");
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    draw(studio);
    check(studio.actions.invoke(add_object_operator), "Cancelled jobs: Add Cube did not run");
    const auto snapshot = write_project(studio.document);
    const auto target = directory / "cancelled-save.rvis-project";
    check(studio.save_as(target), "Cancelled jobs: Save As did not start");
    studio.file_job.wait();
    studio.file_job.cancel();
    request_close(window);
    finish_file_job(studio, "Cancelled jobs: the cancelled save did not complete");
    check(studio.path == target && !studio.undo.modified() && !studio.close_pending &&
        glfwWindowShouldClose(window) && write_project(load_project(target)) == snapshot,
        "Cancelled jobs: a committed cancelled save did not reconcile its path, saved state and close");
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    draw(studio);
    check(studio.open(saved), "Cancelled jobs: the subsequent load did not start");
    finish_file_job(studio, "Cancelled jobs: the subsequent load did not complete");
    check(!glfwWindowShouldClose(window) && !studio.close_pending,
        "Cancelled jobs: a later completion replayed the deferred close");
}

// Loads that land while the user works. A load applies when the undo state did not change while the file loaded, and
// nothing left over from before it then edits the new document. It is refused when the document changed meanwhile.
void check_loads(Studio& studio, std::vector<std::string>& logged, const std::filesystem::path& saved,
        const std::string& saved_text) {
    auto& workbench = studio.workbench;
    auto& operators = studio.operators;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const std::string refused = "Could not open Sz\xC3\xA8ne \xE9\x9B\xAA.rvis-project because the document changed "
        "while it was loading.";
    auto* view = studio.viewport.view();
    check(view && view->shown(), "Load: the viewport does not show");
    const auto load = [&](const char* failure) {
        check(studio.open(saved), failure);
        finish_file_job(studio, failure);
    };
    load("Load: the first load did not complete");
    draw(studio);

    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Stale load: the load before a clean replace did not start");
        studio.document.replace(Document{});
        const auto replaced = studio.generation;
        gate.release();
        finish_file_job(studio, "Stale load: the load after a clean replace did not complete");
        check(document.objects().empty() && studio.generation == replaced && shows_alert(studio, refused),
            "Stale load: a load overwrote a clean replacement");
    }
    load("Stale load: restoring the saved file did not complete");
    check(bool(operators.run(rename_object_operator,
        {{"object", std::string("cube-1")}, {"name", std::string("Changed")}})),
        "Stale load: the rename did not run");
    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Stale load: the load before undo did not start");
        check(studio.actions.invoke("edit.undo") && !undo.modified(),
            "Stale load: undo did not reach the saved state");
        const auto replaced = studio.generation;
        gate.release();
        finish_file_job(studio, "Stale load: the load after undo did not complete");
        check(studio.generation == replaced && undo.can_redo() && shows_alert(studio, refused),
            "Stale load: a load overwrote an undo to the saved state");
    }
    load("Stale load: restoring the saved file after undo did not complete");

    // The opened file reuses the IDs of the open document, so an Open clears the selection, and the Outliner's anchor
    // and collapse state start over: Properties shows no object, cube-1's row is expanded again, and a Shift+click
    // selects the clicked row alone.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    click(studio, workbench.bounds(collection_disclosure_id(outliner_view, "cube-1", outliner_view)));
    draw(studio);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"} &&
        field(studio, "inspector-location-x") != nullptr && outliner_bounds(studio, "cube-2").height == 0,
        "Load: cube-1 is not selected in Properties with its row collapsed");
    load("Load: the load after a selection did not complete");
    draw(studio);
    check(studio.selection.empty() && workbench.collection_selection(outliner_view).empty() &&
        field(studio, "inspector-location-x") == nullptr,
        "Load: the selection or its Properties survived an Open of a file that reuses the IDs");
    check(outliner_bounds(studio, "cube-2").height > 0, "Load: the Outliner kept the collapse state after an Open");
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"},
        "Load: a Shift+click after an Open ranged from the anchor of the replaced document");
    studio.selection.select("cube-1");
    draw(studio);

    // A Ctrl+press that has not passed the click slop changed nothing, so the load applies and ends it: the drag that
    // follows neither moves the loaded cube-1 nor records a step.
    const auto at = composited(studio, project(*view, {}));
    Rml::Dictionary parameters;
    parameters["ctrl_key"] = 1;
    parameters["mouse_x"] = at[0];
    parameters["mouse_y"] = at[1];
    view->element()->DispatchEvent("dragstart", parameters);
    const auto generation = studio.generation;
    load("Load: the load during a Ctrl+press did not complete");
    check(studio.generation == generation + 1, "Load: the load during a Ctrl+press was refused");
    parameters["mouse_x"] = at[0] + 120;
    view->element()->DispatchEvent("drag", parameters);
    view->element()->DispatchEvent("dragend", parameters);
    check(transform_of(studio, "cube-1") == Transform{} && !undo.can_undo() && !undo.modified() &&
        studio.selection.empty(), "Load: the Ctrl+drag moved the loaded cube-1 after the load");
    studio.selection.select("cube-1");
    draw(studio);
    // A Ctrl+drag that moved cube-1 while the file loaded recorded a step, so the load is refused and the moved cube
    // stays.
    parameters["mouse_x"] = at[0];
    view->element()->DispatchEvent("dragstart", parameters);
    check(studio.open(saved), "Load: open() during a Ctrl+drag did not start");
    parameters["mouse_x"] = at[0] + 60;
    view->element()->DispatchEvent("drag", parameters);
    const auto moved = transform_of(studio, "cube-1");
    check(moved.translation.x > 0, "Load: the Ctrl+drag did not move cube-1");
    finish_file_job(studio, "Load: the load during a Ctrl+drag did not complete");
    view->element()->DispatchEvent("dragend", parameters);
    check(studio.generation == generation + 1 && transform_of(studio, "cube-1") == moved &&
        shows_alert(studio, refused),
        "Load: a load that a Ctrl+drag overtook replaced the document or did not say why");
    check(studio.actions.invoke("edit.undo") && transform_of(studio, "cube-1") == Transform{} && !undo.modified(),
        "Load: undo did not bring cube-1 back");
    draw(studio);

    // A group opened before the load started has not changed the undo state since, so the load applies and discards
    // the group.
    operators.begin_group("Check group");
    check(bool(operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("G")}})),
        "Load: the rename in the group did not run");
    load("Load: the load in the group did not complete");
    operators.end_group();
    check(name_of(studio, "cube-1") == "W\xC3\xBCrfel" && !undo.can_undo() && !undo.modified(),
        "Load: the open undo group survived the load");
    // A group opened while the file loads changed the undo state, so the load is refused.
    const auto replaced = studio.generation;
    check(studio.open(saved), "Load: open() before the group did not start");
    operators.begin_group("Check group");
    finish_file_job(studio, "Load: the load overtaken by a group did not complete");
    check(studio.generation == replaced && shows_alert(studio, refused),
        "Load: a load overtaken by a group replaced the document or did not say why");
    operators.end_group();
    check(!undo.can_undo() && !undo.modified(), "Load: the empty group left a step");
    draw(studio);

    // With a pending Properties draft, which the load drops.
    studio.selection.select("cube-1");
    draw(studio);
    auto* pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Load: Location X did not take focus");
    pending->SetValue("7");
    load("Load: the load with a draft did not complete");
    draw(studio);
    check(studio.selection.empty() && field(studio, "inspector-location-x") == nullptr,
        "Load: the load with a draft kept the selection or its form");
    studio.selection.select("cube-1");
    draw(studio);
    auto* field_after = field(studio, "inspector-location-x");
    check(field_after != nullptr, "Load: the pane has no Location X field");
    Rml::Dictionary enter;
    enter["value"] = field_after->GetValue();
    enter["linebreak"] = true;
    field_after->DispatchEvent("change", enter);
    field_after->Blur();
    check(transform_of(studio, "cube-1") == Transform{} && !undo.can_undo(),
        "Load: the draft was committed after the load");
    // With a parameter prompt open, which the load cancels.
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active(), "Load: Rename Object did not ask");
    load("Load: the load with a prompt did not complete");
    check(!studio.prompt.active() && !workbench.quick_pick_open(), "Load: the prompt survived the load");
    // A listener that throws during the load's replace shows as the alert and the log, and the frame goes on.
    const auto token = document.subscribe([](const DocumentChange&) {
        throw std::runtime_error("The check listener failed");
    });
    const auto loaded = studio.generation;
    check(studio.open(saved), "Load: open() with a throwing listener did not start");
    try {
        finish_file_job(studio, "Load: the load with a throwing listener did not complete");
    } catch (const std::exception&) {
        document.unsubscribe(token);
        throw;
    }
    document.unsubscribe(token);
    check(write_project(document) == saved_text && studio.path == saved && studio.generation == loaded + 1 &&
        shows_alert(studio, "The check listener failed. The change was made, and the undo history was cleared."),
        "Load: a listener that threw during the load did not show as the alert");
    expect_logged(logged, "A command failed: The check listener failed",
        "Load: the listener's exception was not logged");
    studio.alert.clear();

    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Captured Delete: the load did not start");
        studio.selection.select("cube-1");
        studio.open_palette();
        draw(studio);
        replace_query(studio, U">Delete Object");
        check(workbench.quick_pick_bounds(delete_object_operator).height > 0,
            "Captured Delete: Delete Object was not offered");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
        gate.release();
        finish_file_job(studio, "Captured Delete: the load did not complete");
        check(write_project(document) == saved_text && !undo.can_undo() && !workbench.quick_pick_open(),
            "Captured Delete: an old palette acceptance edited the loaded document");
    }
}

// Drafts that a selection change commits. The pane commits while the frame places the side bars, after the title bar
// and the Outliner were placed, so the next frame shows the commit: the title gains the unsaved marker and the
// Outliner a new name, and the studio then idles on a frame that is not stale. A draft whose objects all went is
// dropped without an alert, because nothing the user did was refused.
void check_draft_frames(Studio& studio, GLFWwindow* window, const std::string& title) {
    const auto& undo = studio.undo;
    check(!undo.modified() && shows_title(studio, window, title), "Draft frames: the document is not clean");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft frames: Location X did not take focus");
    location->SetValue("7");
    click_row(studio, outliner_bounds(studio, "cube-2"));
    expect_settles(studio, "Draft frames: the studio did not settle after a click committed a draft");
    check(transform_of(studio, "cube-1").translation.x == 7 && undo.undo_label() == "Set Transform",
        "Draft frames: the click did not commit the draft to cube-1");
    check(shows_title(studio, window, unsaved_marker + title),
        "Draft frames: the title does not show the unsaved marker after a click committed a draft");

    auto* name = field(studio, "inspector-name");
    check(name && name->Focus(), "Draft frames: the name field did not take focus");
    name->SetValue("Lid");
    click_row(studio, outliner_bounds(studio, "cube-1"));
    expect_settles(studio, "Draft frames: the studio did not settle after a click committed a rename");
    check(name_of(studio, "cube-2") == "Lid" && outliner_row("Lid, cube") != nullptr,
        "Draft frames: the Outliner does not show the name that a click committed");

    studio.alert.clear();
    studio.selection.select("cube-2");
    draw(studio);
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft frames: Location X did not take focus for cube-2");
    location->SetValue("9");
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-2")}})),
        "Draft frames: cube-2 was not deleted");
    expect_settles(studio, "Draft frames: the studio did not settle after the draft's object was deleted");
    check(studio.alert.empty() && studio.selection.empty() && undo.undo_label() == "Delete Object",
        "Draft frames: a draft whose object was deleted showed an alert or was committed");

    for (int step = 0; step < 3; ++step) check(studio.actions.invoke("edit.undo"), "Draft frames: undo did not run");
    draw(studio);
    check(!undo.modified() && studio.document.contains("cube-2") && name_of(studio, "cube-2") != "Lid" &&
        transform_of(studio, "cube-1") == Transform{}, "Draft frames: undo did not bring the clean document back");
    expect_settles(studio, "Draft frames: the studio did not settle after the undos");
}

// The version 2 fixture, copied into the check's directory: a camera of a type nobody registered, and a sequence with a
// track, a clip, a channel and a key, whose types the studio's animation registers, holding references and times at
// the limits of int64. It opens without an alert or a log line. The Outliner lists the camera, the cube and the
// sequence, and none of the sequence's hidden descendants. The studio follows the sequence, whose channel drives
// nothing because its component does not fit the transform. Selecting each object, through the Outliner where it has a
// row and through the selection otherwise, shows it in Properties and changes nothing, and the file saves back to the
// same bytes. The clean document at `back` is opened again afterwards.
void check_version2_fixture(Studio& studio, std::vector<std::string>& logged, const std::filesystem::path& dir,
        const std::filesystem::path& back) {
    namespace fs = std::filesystem;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    check(!undo.modified() && studio.file_operation == FileOperation::None, "Version 2: the document is not clean");
    const auto restored = write_project(document);
    const auto logged_before = logged.size();
    const auto copy = dir / "version2.rvis-project";
    fs::copy_file(fs::u8path(RMLUI_VISUAL_PROJECT_FIXTURES) / "version2.rvis-project", copy);
    std::ifstream stream(copy, std::ios::binary);
    // The fixture is what the writer produced, and .gitattributes keeps a checkout from converting it, so the three
    // comparisons below are byte for byte. A format version bump regenerates the fixture with the new writer.
    const std::string fixture{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    stream.close();

    studio.alert.clear();
    check(studio.open(copy), "Version 2: open() did not start");
    finish_file_job(studio, "Version 2: the load did not complete");
    draw(studio);
    check(studio.path == copy && studio.alert.empty() && !undo.modified() && document.size() == 7 &&
        write_project(document) == fixture, "Version 2: the fixture did not open as it is");
    check(!studio.types.find("camera") && studio.types.shown("camera") && studio.types.shown(sequence_type),
        "Version 2: the camera or the sequence is hidden");
    for (const char* type : {track_type, clip_type, channel_type, key_type})
        check(studio.types.find(type) && !studio.types.shown(type), "Version 2: a type under the sequence is shown");
    for (const char* object : {"camera-1", "cube-1", "sequence-1"})
        check(outliner_bounds(studio, object).height > 0, "Version 2: the Outliner does not show a shown object");
    for (const char* object : {"track-1", "clip-1", "channel-1", "key-1"})
        check(outliner_bounds(studio, object).height == 0, "Version 2: the Outliner shows a hidden object");
    check(outliner_labels().size() == 3, "Version 2: the Outliner does not list three rows");
    check(studio.timeline.sequence() == "sequence-1" && !studio.evaluated.driver("cube-1", object_transform_property),
        "Version 2: the timeline does not follow the sequence, or its channel drives the cube");
    // The timeline's types are not spatial, so Properties shows their names alone, and the camera, whose type nobody
    // registered, counts as spatial.
    for (const char* object : {"key-1", "camera-1", "channel-1", "sequence-1", "clip-1", "track-1"}) {
        if (studio.types.shown(document.type(object))) click_row(studio, outliner_bounds(studio, object));
        else studio.selection.select(object);
        draw(studio);
        const bool spatial = std::string_view(object) == "camera-1";
        check(studio.selection.objects() == std::vector<std::string>{object} &&
            (field(studio, "inspector-location-x") != nullptr) == spatial &&
            (field(studio, "inspector-color") != nullptr) == spatial && field(studio, "inspector-name") != nullptr,
            "Version 2: Properties does not show a fixture object's name alone, or the camera's whole form");
        check(studio.alert.empty() && !undo.modified() && write_project(document) == fixture,
            "Version 2: selecting a fixture object showed an alert or changed the document");
    }
    check(logged.size() == logged_before, "Version 2: the fixture logged a message");

    const auto saved = dir / "version2-saved.rvis-project";
    check(studio.save_as(saved), "Version 2: save_as() did not start");
    finish_file_job(studio, "Version 2: the save did not complete");
    std::ifstream written(saved, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(written), std::istreambuf_iterator<char>()};
    check(studio.alert.empty() && !undo.modified() && bytes == fixture,
        "Version 2: the fixture did not save back to the same bytes");

    check(studio.open(back), "Version 2: open() of the clean document did not start");
    finish_file_job(studio, "Version 2: the load of the clean document did not complete");
    draw(studio);
    check(studio.path == back && !undo.modified() && write_project(document) == restored && studio.selection.empty(),
        "Version 2: the clean document did not open again");
    check(logged.size() == logged_before, "Version 2: the fixture logged a message");
}

// The centroid of the selected tint in the view's texture, in texels, or nothing when no texel shows it.
void check_files(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged) {
    check_temporary_directory(studio);
    namespace fs = std::filesystem;
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    auto& operators = studio.operators;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    constexpr int ctrl = GLFW_MOD_CONTROL, ctrl_shift = GLFW_MOD_CONTROL | GLFW_MOD_SHIFT;
    using Objects = std::vector<std::string>;
    TemporaryDirectory directory(studio);
    const auto& dir = directory.path;
    studio.alert.clear();
    draw(studio);

    // The commands are actions in the palette and the File menu. None of them, and none of their questions, is an
    // operator.
    const auto palette = actions.actions_at("palette");
    const auto file_menu = actions.actions_at("menubar.file");
    for (const char* id : {new_action, open_action, save_action, save_as_action})
        check(palette_lists(palette, id) && palette_lists(file_menu, id),
            "Files: New, Open, Save and Save As are not all in the palette and the File menu");
    for (const auto& described : operators.list())
        check(described.id.rfind("studio.", 0) != 0, "Files: the studio registered an operator");
    click(studio, workbench.bounds(menu_bar_title("file")));
    check(studio.menu && workbench.quick_pick_bounds(open_action).height > 0 &&
        workbench.quick_pick_bounds(save_as_action).height > 0 && workbench.quick_pick_bounds("studio.exit").height > 0,
        "Files: the File menu does not show Open, Save As and Exit");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);

    // New with unsaved changes asks Save, Don't Save or Cancel about the named document. Escape and Cancel change
    // nothing, and Don't Save empties the document.
    check(actions.invoke(add_object_operator) && undo.modified(), "Files: the document has no unsaved change");
    check_viewport_export(studio, dir);
    const auto objects = document.objects();
    const auto generation = studio.generation;
    ask_with(studio, GLFW_KEY_N, ctrl, "Files: Ctrl+N with unsaved changes did not ask");
    check(studio.prompt.prompt().placeholder == "Save changes to Untitled?" &&
        workbench.quick_pick_bounds("Save").height > 0 && workbench.quick_pick_bounds("Don't Save").height > 0 &&
        workbench.quick_pick_bounds("Cancel").height > 0,
        "Files: the question does not name the document or offer Save, Don't Save and Cancel");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && document.objects() == objects &&
        undo.modified() && studio.generation == generation, "Files: Escape on the question changed the document");
    ask_with(studio, GLFW_KEY_N, ctrl, "Files: Ctrl+N did not ask again");
    choose(studio, "Cancel");
    check(!studio.prompt.active() && document.objects() == objects && undo.modified() &&
        studio.generation == generation, "Files: Cancel changed the document");
    ask_with(studio, GLFW_KEY_N, ctrl, "Files: Ctrl+N did not ask a third time");
    choose(studio, "Don't Save");
    check(document.objects().empty() && !undo.modified() && !undo.can_undo() && studio.path.empty() &&
        studio.generation == generation + 1, "Files: Don't Save did not start an empty untitled document");
    draw(studio);
    check(shows_title(studio, window, "Untitled"), "Files: the new document's title is not Untitled");

    // Save and reopen. A parent and a child with a color and a non-ASCII name go through save_as(), which appends the
    // extension, and come back from open() after New.
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) &&
        bool(operators.run(set_parent_operator,
            {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})) &&
        bool(operators.run(set_color_operator, {{"object", std::string("cube-2")},
            {"color", DocumentColor{.1, .2, .3, .4}}})) &&
        bool(operators.run(rename_object_operator, {{"object", std::string("cube-1")},
            {"name", std::string("W\xC3\xBCrfel")}})), "Files: the parent and child were not built");
    const auto saved_text = write_project(document);
    const auto saved = dir / fs::u8path("Sz\xC3\xA8ne \xE9\x9B\xAA.rvis-project");
    const std::string saved_title = "Sz\xC3\xA8ne \xE9\x9B\xAA";
    {
        JobGate gate(studio.jobs);
        check(studio.save_as(dir / fs::u8path("Sz\xC3\xA8ne \xE9\x9B\xAA")) &&
            studio.file_operation == FileOperation::Save, "Files: save_as() did not start a save");
        check(file_actions_disabled(studio), "Files: the file commands are not disabled while a save runs");
        check(!studio.open(saved) && !studio.save_as(saved), "Files: a second file job started while a save runs");
        // Ctrl+S while the save runs says why it waits.
        check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, ctrl) && studio.alert == "A file operation is in progress.",
            "Files: Ctrl+S during a save did not say why it waits");
        draw(studio);
        check(workbench.bounds(status_control_id("studio.file-job")).width > 0,
            "Files: the status bar does not show the running save");
        gate.release();
        finish_file_job(studio, "Files: the save did not complete");
    }
    check(studio.path == saved && fs::is_regular_file(saved) && !undo.modified() &&
        workbench.bounds(status_control_id("studio.file-job")).width == 0,
        "Files: the save did not set the path, write the file and mark the document saved");
    check(shows_alert(studio, "A file operation is in progress."),
        "Files: the completed save cleared an alert that was not its own");
    studio.alert.clear();
    draw(studio);
    check(shows_title(studio, window, saved_title), "Files: the title does not show the saved file's name");
    check(studio.shortcut(GLFW_KEY_N, GLFW_PRESS, ctrl) && !studio.prompt.active() && document.objects().empty() &&
        studio.path.empty() && !undo.modified(), "Files: Ctrl+N without unsaved changes asked or did not run");
    draw(studio);
    check(shows_title(studio, window, "Untitled"), "Files: New did not show Untitled");
    check(studio.open(saved), "Files: open() did not start a load");
    finish_file_job(studio, "Files: the load did not complete");
    const auto* color = document.get("cube-2", object_color_property);
    check(write_project(document) == saved_text && document.parent("cube-2") == "cube-1" &&
        document.roots() == Objects{"cube-1"} && name_of(studio, "cube-1") == "W\xC3\xBCrfel" && color &&
        std::get<DocumentColor>(*color) == DocumentColor{.1, .2, .3, .4},
        "Files: the reopened document lost its hierarchy, color or names");
    check(!undo.can_undo() && !undo.modified() && studio.path == saved && shows_title(studio, window, saved_title),
        "Files: the reopened document has undo steps or a wrong title");

    // Unsaved marker. An edit puts the marker in the title, and undo takes it away again.
    check(bool(operators.run(rename_object_operator,
        {{"object", std::string("cube-2")}, {"name", std::string("Lid")}})),
        "Unsaved marker: the rename did not run");
    check(studio.frame_needed(), "Unsaved marker: an edit did not ask for the frame that shows the marker");
    draw(studio);
    check(shows_title(studio, window, unsaved_marker + saved_title), "Unsaved marker: an edit did not show the marker");
    check(actions.invoke("edit.undo"), "Unsaved marker: undo did not run");
    draw(studio);
    check(shows_title(studio, window, saved_title), "Unsaved marker: undo did not take the marker away");
    check_draft_frames(studio, window, saved_title);

    // Stale save. An edit made while the save runs stays unsaved, and Open is refused until the save completes.
    const auto stale = dir / "stale.rvis-project";
    {
        JobGate gate(studio.jobs);
        check(studio.save_as(stale), "Stale save: save_as() did not start");
        check(actions.invoke(add_object_operator) && document.contains("cube-3"), "Stale save: Add Cube did not run");
        const auto before = write_project(document);
        check(!studio.open(saved) && studio.file_operation == FileOperation::Save &&
            write_project(document) == before &&
            studio.path == saved && studio.generation == generation + 3,
            "Stale save: open() during the save started or changed something");
        gate.release();
        finish_file_job(studio, "Stale save: the save did not complete");
    }
    check(studio.path == stale && undo.modified() && shows_title(studio, window, std::string(unsaved_marker) + "stale"),
        "Stale save: the save marked the edit made while it ran as saved");
    check(write_project(load_project(stale)) == saved_text, "Stale save: the file does not hold the copied state");
    check(actions.invoke("edit.undo") && !undo.modified(),
        "Stale save: undoing the later edit did not reach the saved state");
    draw(studio);
    // Behind that rule, a replace made elsewhere while a save runs keeps the save from taking the document's path or
    // marking it saved.
    {
        JobGate gate(studio.jobs);
        const auto replaced = studio.generation;
        check(studio.save_as(dir / "guarded"), "Stale save: save_as() did not start before the replace");
        Document copy(document);
        studio.document.replace(std::move(copy));
        check(studio.generation == replaced + 1 && actions.invoke(add_object_operator) && undo.modified(),
            "Stale save: the replace did not count, or Add Cube did not run");
        gate.release();
        finish_file_job(studio, "Stale save: the save across the replace did not complete");
    }
    check(fs::is_regular_file(dir / "guarded.rvis-project") && studio.path == stale && undo.modified(),
        "Stale save: a save that a replace overtook took the path or marked the document saved");
    check(actions.invoke("edit.undo") && !undo.modified(), "Stale save: undo did not remove the cube");
    draw(studio);

    // Open a newer file, or a damaged one, with the marker showing and both undo and redo available. The alert says
    // why, and the document, its undo and redo steps, its path and its title stay.
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) && actions.invoke("edit.undo") &&
        undo.can_undo() && undo.can_redo() && undo.modified(), "Open a newer file: no undo and redo steps");
    const auto newer = std::to_string(project_version + 1);
    write_file(dir / "newer.rvis-project",
        R"({"format": "rmlui-visual-project", "version": )" + newer + R"(, "objects": []})");
    write_file(dir / "damaged.rvis-project", R"({"format": "rmlui-visual-project", "version": )");
    write_file(dir / "dangling.rvis-project", R"({"format":"rmlui-visual-project","version":2,"objects":[{"id":"c",)"
        R"("type":"x","properties":{"to":{"ref":"gone"}},"children":[]}]})");
    for (const char* name : {"newer.rvis-project", "dangling.rvis-project", "damaged.rvis-project"}) {
        const auto text = write_project(document);
        const auto state = undo.state();
        const std::string undo_label(undo.undo_label()), redo_label(undo.redo_label());
        const auto title = studio.document_title();
        const auto replaced = studio.generation;
        check(studio.open(dir / name), "Open a newer file: open() did not start");
        finish_file_job(studio, "Open a newer file: the load did not complete");
        check(write_project(document) == text && undo.state() == state && undo.undo_label() == undo_label &&
            undo.redo_label() == redo_label && undo.can_redo() && studio.document_title() == title &&
            title.rfind(unsaved_marker, 0) == 0 && studio.generation == replaced && studio.path == stale,
            "Open a newer file: the refused load changed the document, its steps, its path or its title");
        draw(studio);
        check(shows_title(studio, window, title), "Open a newer file: the title changed");
    }
    check(studio.alert.rfind("Could not open damaged.rvis-project: Damaged project file at byte ", 0) == 0 &&
        studio.alert.back() == '.', "Open a newer file: the damaged file's alert does not say why");
    check(studio.open(dir / "newer.rvis-project"), "Open a newer file: open() did not start again");
    finish_file_job(studio, "Open a newer file: the load did not complete again");
    draw(studio);
    check(shows_alert(studio, "Could not open newer.rvis-project: The project needs a newer version: " + newer + "."),
        "Open a newer file: the alert does not say that the file needs a newer version");
    check(studio.open(dir / "dangling.rvis-project"), "Open a newer file: open() of the dangling file did not start");
    finish_file_job(studio, "Open a newer file: the load of the dangling file did not complete");
    draw(studio);
    check(shows_alert(studio, "Could not open dangling.rvis-project: Dangling reference: c.to."),
        "Open a newer file: the alert does not name the dangling reference");
    check(actions.invoke("edit.undo") && !undo.modified(), "Open a newer file: undo did not reach the saved state");
    check_version2_fixture(studio, logged, dir, stale);

    // A save that fails leaves the path and the saved state, says why and leaves no temporary file. The next save
    // that succeeds takes its alert away.
    fs::create_directories(dir / "blocked.rvis-project");
    check(actions.invoke(add_object_operator) && undo.modified(),
        "Files: Add Cube did not run before the failing save");
    check(studio.save_as(dir / "blocked"), "Files: save_as() did not start the failing save");
    finish_file_job(studio, "Files: the failing save did not complete");
    check(studio.path == stale && undo.modified() &&
        studio.alert.rfind("Could not save blocked.rvis-project: Cannot write the project file: ", 0) == 0,
        "Files: a failed save changed the path or the saved state, or did not say why");
    check(!has_temporary_file(dir), "Files: a failed save left a temporary file");
    draw(studio);

    {
        WorkingDirectory working(dir);
        // Save As starts from the document's path. A relative path resolves against the working directory, and the
        // extension is appended.
        ask_with(studio, GLFW_KEY_S, ctrl_shift, "Save As: Ctrl+Shift+S did not ask for a path");
        check(workbench.quick_pick_query() == stale.u8string(), "Save As: the question does not start from the path");
        retype(studio, U"relative");
        check(studio.file_operation == FileOperation::Save, "Save As: the answer did not start a save");
        finish_file_job(studio, "Save As: the save did not complete");
        check(studio.path == dir / "relative.rvis-project" && fs::is_regular_file(studio.path) && !undo.modified(),
            "Save As: the relative path did not resolve against the working directory");
        check(studio.alert.empty(), "Save As: the successful save left the failed save's alert");

        // A folder or a path without a file name keeps the question open with the reason on its accept row.
        ask_with(studio, GLFW_KEY_S, ctrl_shift, "Save As: Ctrl+Shift+S did not ask again");
        replace_query(studio, U"blocked");
        check(accept_refusal(studio) == "blocked.rvis-project is a folder.", "Save As: a folder was not refused");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
        draw(studio);
        check(studio.prompt.active() && studio.file_operation == FileOperation::None,
            "Save As: Enter on a refused path ended the question or saved");
        replace_query(studio, U"sub/");
        check(accept_refusal(studio) == "Type a file name.", "Save As: a path without a file name was not refused");
        replace_query(studio, U"\"\"");
        check(accept_refusal(studio) == "Type a file name.", "Save As: an empty quoted path was not refused");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);

        // An existing file asks Replace or Cancel, naming it. Escape, Cancel and another picker write nothing, and
        // Replace writes it.
        const auto relative = studio.path;
        const auto ask_replace = [&](const char* failure) {
            ask_with(studio, GLFW_KEY_S, ctrl_shift, failure);
            retype(studio, U"stale");
            check(studio.prompt.active() && studio.prompt.prompt().placeholder == "Do you want to replace "
                "stale.rvis-project?" && workbench.quick_pick_bounds("Replace").height > 0 &&
                workbench.quick_pick_bounds("Cancel").height > 0 && studio.file_operation == FileOperation::None,
                failure);
        };
        ask_replace("Save As: an existing file did not ask Replace or Cancel");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None && studio.path == relative,
            "Save As: Escape on Replace or Cancel saved");
        ask_replace("Save As: an existing file did not ask again");
        choose(studio, "Cancel");
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None && studio.path == relative,
            "Save As: Cancel saved");
        ask_replace("Save As: an existing file did not ask a third time");
        studio.open_palette();
        draw(studio);
        check(!studio.prompt.active(), "Save As: the palette did not replace Replace or Cancel");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(studio.file_operation == FileOperation::None && studio.path == relative,
            "Save As: the replaced question saved");
        ask_replace("Save As: an existing file did not ask a fourth time");
        choose(studio, "Replace");
        finish_file_job(studio, "Save As: Replace did not save");
        check(studio.path == stale && write_project(load_project(stale)) == write_project(document),
            "Save As: Replace did not write the existing file");

        // Escape on the path question, or another picker over it, opens nothing.
        ask_with(studio, GLFW_KEY_O, ctrl, "Open: Ctrl+O did not ask for a path");
        replace_query(studio, U"blocked.rvis-project");
        check(accept_refusal(studio) == "blocked.rvis-project is a folder.", "Open: a folder was not refused");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None, "Open: Escape started a load");
        ask_with(studio, GLFW_KEY_O, ctrl, "Open: Ctrl+O did not ask again");
        studio.open_palette();
        draw(studio);
        check(!studio.prompt.active() && workbench.quick_pick_bounds(add_object_operator).height > 0,
            "Open: the palette did not replace the path question");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(studio.file_operation == FileOperation::None, "Open: the replaced question started a load");

        // Open with unsaved changes asks after the path. Another picker over the question opens nothing.
        check(actions.invoke(add_object_operator) && undo.modified(), "Open: Add Cube did not run");
        const auto changed = write_project(document);
        const auto open_saved = [&](const char* failure) {
            ask_with(studio, GLFW_KEY_O, ctrl, failure);
            answer(studio, U"Szène 雪.rvis-project");
            check(studio.prompt.active() && studio.prompt.prompt().placeholder == "Save changes to stale?" &&
                workbench.quick_pick_bounds("Don't Save").height > 0, failure);
        };
        open_saved("Open: unsaved changes did not ask about the named document after the path");
        studio.open_palette();
        draw(studio);
        check(!studio.prompt.active(), "Open: the palette did not replace Save, Don't Save or Cancel");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(studio.file_operation == FileOperation::None && write_project(document) == changed,
            "Open: the replaced question saved or opened");
        // The path resolved when it was answered, so a later change of the working directory does not move it. Save
        // saves the open document first, then opens the file.
        open_saved("Open: unsaved changes did not ask again");
        fs::create_directories(dir / "sub");
        fs::current_path(dir / "sub");
        choose(studio, "Save");
        check(studio.file_operation == FileOperation::Save, "Open: Save did not start a save");
        finish_file_job(studio, "Open: the save before the load did not complete");
        check(studio.file_operation == FileOperation::Open, "Open: the completed save did not start the load");
        finish_file_job(studio, "Open: the load did not complete");
        check(write_project(load_project(stale)) == changed && studio.path == saved &&
            write_project(document) == saved_text && !undo.modified(),
            "Open: Save did not save the changes and then open the chosen file");
        fs::current_path(dir);

        // A failed save aborts the Open that waited for it.
        const auto doomed = dir / "doomed.rvis-project";
        check(studio.save_as(doomed), "Open: save_as() did not start");
        finish_file_job(studio, "Open: the save to doomed did not complete");
        block(doomed);
        check(actions.invoke(add_object_operator) && undo.modified(), "Open: Add Cube did not run again");
        const auto kept = write_project(document);
        ask_with(studio, GLFW_KEY_O, ctrl, "Open: Ctrl+O did not ask a fourth time");
        answer(studio, U"Szène 雪.rvis-project");
        choose(studio, "Save");
        finish_file_job(studio, "Open: the failing save did not complete");
        check(studio.file_operation == FileOperation::None && studio.path == doomed && undo.modified() &&
            write_project(document) == kept && studio.alert.rfind("Could not save doomed.rvis-project: ", 0) == 0,
            "Open: a failed save did not abort the Open, or did not say why");
        check(studio.open(saved), "Open: open() did not start after the failed save");
        finish_file_job(studio, "Open: the load after the failed save did not complete");

        // New → Save → Save As: an untitled document asks for a path, saves, and then starts the new document.
        check(actions.invoke(new_action) && studio.path.empty() && actions.invoke(add_object_operator),
            "New: New or Add Cube did not run");
        ask_with(studio, GLFW_KEY_N, ctrl, "New: Ctrl+N with unsaved changes did not ask");
        choose(studio, "Save");
        check(studio.prompt.active() && workbench.quick_pick_query().empty() &&
            workbench.quick_pick_bounds("accept").height > 0,
            "New: Save of an untitled document did not ask for a path");
        answer(studio, U"chain");
        finish_file_job(studio, "New: the save before New did not complete");
        check(document.objects().empty() && studio.path.empty() && !undo.modified() &&
            load_project(dir / "chain.rvis-project").objects().size() == 1,
            "New: the save did not continue with an empty untitled document");
    }

    // Save of an untitled document asks for a path, as Save As does.
    check(actions.invoke(add_object_operator), "Save: Add Cube did not run");
    draw(studio);
    ask_with(studio, GLFW_KEY_S, ctrl, "Save: Ctrl+S on an untitled document did not ask for a path");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(studio.file_operation == FileOperation::None && studio.path.empty() && undo.modified(),
        "Save: Escape on the path question saved");

    // A file name with $( shows as text, also in the compact command center.
    check(studio.save_as(dir / "$(add) box"), "Files: save_as() did not start");
    finish_file_job(studio, "Files: the save of $(add) box did not complete");
    check(shows_title(studio, window, "$(add) box"), "Files: a file name with $( does not show as text");
    draw(studio, 650, check_height);
    check(caption_text().find("$(add) box") != std::string::npos,
        "Files: the compact command center does not show a file name with $( as text");
    draw(studio);

    // Ctrl+S through the window's key callback saves the titled document.
    const auto key = installed(window, glfwSetKeyCallback);
    check(actions.invoke(add_object_operator) && undo.modified(), "Save: Add Cube did not run");
    key(window, GLFW_KEY_S, 0, GLFW_PRESS, ctrl);
    key(window, GLFW_KEY_S, 0, GLFW_RELEASE, ctrl);
    check(studio.file_operation == FileOperation::Save, "Save: Ctrl+S from the window did not start a save");
    finish_file_job(studio, "Save: the save did not complete");
    check(!undo.modified() && shows_title(studio, window, "$(add) box"), "Save: Ctrl+S did not save");

    // Save commits a focused field's draft first, and a refused draft aborts the save with its reason.
    const auto draft = dir / "draft.rvis-project";
    check(studio.open(saved), "Draft: open() did not start");
    finish_file_job(studio, "Draft: the load did not complete");
    check(studio.save_as(draft), "Draft: save_as() did not start");
    finish_file_job(studio, "Draft: the save did not complete");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft: Location X did not take focus");
    location->SetValue("7");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, ctrl) && studio.file_operation == FileOperation::Save &&
        transform_of(studio, "cube-1").translation.x == 7, "Draft: Ctrl+S did not commit the draft and save");
    finish_file_job(studio, "Draft: the save with the draft did not complete");
    const auto drafted = load_project(draft);
    check(std::get<Transform>(*drafted.get("cube-1", object_transform_property)).translation.x == 7 &&
        !undo.modified(), "Draft: the file does not hold the committed draft");
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft: Location X did not take focus again");
    location->SetValue("abc");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, ctrl) && studio.file_operation == FileOperation::None &&
        studio.alert == "Enter a finite number." && write_project(load_project(draft)) == write_project(drafted),
        "Draft: a refused draft did not abort the save with its reason");
    studio.alert.clear();
    draw(studio);

    // Open commits a focused field's draft before it tests for unsaved changes, so a draft typed on a clean document
    // asks Save, Don't Save or Cancel instead of being lost. A refused draft aborts the Open with its reason.
    {
        WorkingDirectory working(dir);
        location = field(studio, "inspector-location-x");
        check(location && location->Focus() && !undo.modified(), "Draft: Location X did not take focus before Open");
        location->SetValue("8");
        ask_with(studio, GLFW_KEY_O, ctrl, "Draft: Ctrl+O with a draft did not ask for a path");
        answer(studio, U"draft.rvis-project");
        check(studio.prompt.active() && studio.prompt.prompt().placeholder == "Save changes to draft?" &&
            transform_of(studio, "cube-1").translation.x == 8 && studio.file_operation == FileOperation::None,
            "Draft: Open did not commit the draft and ask about the unsaved change");
        choose(studio, "Don't Save");
        finish_file_job(studio, "Draft: the Open after Don't Save did not complete");
        check(transform_of(studio, "cube-1").translation.x == 7 && !undo.modified(),
            "Draft: Don't Save did not open the file");
        studio.selection.select("cube-1");
        draw(studio);
        location = field(studio, "inspector-location-x");
        check(location && location->Focus(), "Draft: Location X did not take focus before the refused Open");
        location->SetValue("abc");
        ask_with(studio, GLFW_KEY_O, ctrl, "Draft: Ctrl+O with a refused draft did not ask for a path");
        answer(studio, U"draft.rvis-project");
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None &&
            studio.alert == "Enter a finite number.", "Draft: a refused draft did not abort the Open with its reason");
        studio.alert.clear();
        draw(studio);
    }

    check_exit(studio, window, dir);
    check_loads(studio, logged, saved, saved_text);
    check_cancelled_jobs(studio, window, saved, dir);
    expect_settles(studio, "Files: the studio did not idle after the file steps");
}


} // namespace rmlui_visual::studio_check
