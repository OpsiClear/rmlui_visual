#include "check_harness.hpp"
#include "../studio_table.hpp"

namespace rmlui_visual::studio_check {

void check_floating_window(Studio& studio) {
    auto& controller = studio.controller;
    const auto& tabs = controller.editors();
    auto* view = studio.viewport.view();
    check(view && controller.open_editor(viewport_view) && studio.actions.invoke(add_object_operator),
        "Floating window: could not open a viewport with unsaved work");
    studio.selection.select("cube-1");
    draw_once(studio);
    auto* element = view->element();
    const auto camera = view->camera();
    const auto before = studio.undo.state();
    const auto original = transform_of(studio, "cube-1");
    run_from_palette(studio, U"Move Editor into Floating Window");
    auto* window = studio.floating.window();
    const auto* frame = studio.floating.frame();
    check(window && window != studio.window && frame && frame->texture && frame->texture != studio.gpu.frame().texture,
        "Floating window: the second window did not render independently of the main frame");
    check(studio.floating.editor() == viewport_view && !tabs.location(viewport_view) &&
        !controller.open_editor(viewport_view) && view == studio.viewport.view() && view->element() == element &&
        element->GetContext() != studio.content && element->GetContext()->GetFocusElement() == element &&
        studio.undo.modified() && studio.undo.state() == before && studio.selection.primary() == "cube-1",
        "Floating window: detaching duplicated, reset or failed to focus the live editor");
    const auto check_strip = [](const ViewportView& viewport, bool compact, bool multiple) {
        auto* body = viewport.element()->GetOwnerDocument();
        auto* tab = body->QuerySelector("#pages button.selected");
        const auto height = design_metric(*body, compact ? "--size-control" : "--size-view-header") *
            body->GetContext()->GetDensityIndependentPixelRatio();
        check(tab && std::abs(tab->GetBox().GetSize(Rml::BoxArea::Border).y - height) <= .5f &&
            std::abs(composited(viewport, {0, 0})[1] - height) <= .5f,
            "Floating window: the editor and its tab strip do not meet at the header edge");
        auto* line = tab->QuerySelector(".tab-indicator");
        check((line && line->IsVisible(true)) == multiple, "Floating window: selection line does not match tab choices");
    };
    check_strip(*view, false, false);
    const auto center = project(*view, original.translation);
    const auto color = read(studio, view->texture(), center);
    check(shows_object(studio, color) && near(read(studio, frame->texture, composited(*view, center)), color, 2),
        "Floating window: its surface does not show the unsaved cube");

    press_key(window, GLFW_KEY_RIGHT);
    check(view->camera() != camera, "Floating window: arrow keys did not reach the detached camera");
    glfwSetWindowSize(window, 640, 480);
    draw_once(studio);
    int width = 0, height = 0, pixels_x = 0, pixels_y = 0;
    glfwGetWindowSize(window, &width, &height);
    glfwGetFramebufferSize(window, &pixels_x, &pixels_y);
    check(frame->width == pixels_x && frame->height == pixels_y && view->texture_width() == pixels_x &&
        composited(*view, {0, view->texture_height()})[1] == pixels_y,
        "Floating window: its surface or editor did not follow the new window size");

    // Exercise the child GLFW callbacks, not a synthetic drag dispatched directly on the viewport.
    const auto cursor = installed(window, glfwSetCursorPosCallback);
    const auto mouse = installed(window, glfwSetMouseButtonCallback);
    check(cursor && mouse, "Floating window: missing pointer input");
    const auto at = composited(*view, project(*view, original.translation));
    const double x = static_cast<double>(at[0]) * width / pixels_x, y = static_cast<double>(at[1]) * height / pixels_y;
    cursor(window, x, y);
    mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, GLFW_MOD_CONTROL);
    cursor(window, x + 32, y);
    mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, GLFW_MOD_CONTROL);
    const auto moved = transform_of(studio, "cube-1");
    const auto after = studio.undo.state();
    check(moved != original && after != before, "Floating window: Ctrl+drag did not edit the shared document");
    press_key(window, GLFW_KEY_Z, GLFW_MOD_CONTROL);
    check(studio.undo.state() == before && transform_of(studio, "cube-1") == original,
        "Floating window: Undo did not reach the shared undo stack");
    press_key(window, GLFW_KEY_Z, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    const auto turned = view->camera();
    request_close(window);
    studio.draw_frame(0, 0, 0, 0);
    check(!studio.floating.window() && tabs.active() == viewport_view,
        "Floating window: closing it while the main window was minimized stranded the editor");
    draw_once(studio);
    check(!studio.floating.window() && !glfwWindowShouldClose(studio.window) && !studio.exit_question &&
        tabs.active() == viewport_view && view->element() == element && studio.content->GetFocusElement() == element &&
        view->camera() == turned && studio.undo.modified() && studio.undo.state() == after &&
        transform_of(studio, "cube-1") == moved && shows_object_at(studio, *view, moved.translation),
        "Floating window: closing it lost the edited scene, its view or keyboard focus, or closed Studio");
    press_key(studio.window, GLFW_KEY_LEFT);
    check(view->camera() != turned, "Floating window: keys did not return to the docked editor");
    view->camera() = camera;

    // Closing a split tab normally destroys its view. Neither detaching nor docking may run that close hook.
    check(controller.split_editor(viewport_view, SplitDirection::Right), "Floating window: could not split the editor");
    const auto copy_id = tabs.active();
    auto* copy = studio.viewport.find_view(copy_id);
    check(copy && copy != view && controller.pin_editor(copy_id, true) && studio.actions.invoke("studio.ui.float-editor"),
        "Floating window: could not detach the selected split view");
    draw_once(studio);
    window = studio.floating.window();
    check(window && studio.viewport.find_view(copy_id) == copy && copy->element()->GetContext() != studio.content &&
        view->shown() && view->element()->GetContext() == studio.content,
        "Floating window: a split detached the wrong editor or destroyed the copy");
    press_key(window, GLFW_KEY_W, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(!studio.floating.window() && tabs.active() == copy_id && tabs.pinned(copy_id) &&
        studio.viewport.find_view(copy_id) == copy && studio.content->GetFocusElement() == copy->element() &&
        tabs.location(copy_id) != tabs.location(viewport_view),
        "Floating window: Ctrl+W did not return the same pinned copy to its group with focus");
    check(studio.actions.invoke("studio.ui.float-editor"), "Floating window: could not detach the copy again");
    draw_once(studio);
    window = studio.floating.window();
    check(window, "Floating window: detaching again did not create a window");
    press_key(window, GLFW_KEY_TAB);
    press_key(window, GLFW_KEY_ENTER);
    draw_once(studio);
    check(!studio.floating.window() && studio.viewport.find_view(copy_id) == copy &&
        studio.content->GetFocusElement() == copy->element(),
        "Floating window: its Dock button was not reachable and operable with the keyboard");
    press_key(studio.window, GLFW_KEY_TAB, GLFW_MOD_SHIFT);
    check(studio.content->GetFocusElement() == studio.viewport.view()->element() && tabs.active() == viewport_view,
        "Floating window: Shift+Tab after docking missed the adjacent editor");
    check(studio.actions.invoke("studio.ui.float-editor"), "Floating window: could not move the first split");
    draw_once(studio);
    check(studio.floating.editor() == viewport_view && studio.actions.invoke("studio.ui.dock-editor"),
        "Floating window: the first split did not become the detached editor");
    draw_once(studio);
    press_key(studio.window, GLFW_KEY_TAB);
    check(studio.content->GetFocusElement() == copy->element() && tabs.active() == copy_id,
        "Floating window: docking the first split reversed keyboard traversal order");
    check(controller.close_editor(copy_id) && studio.actions.invoke("edit.undo") && studio.actions.invoke("edit.undo") &&
        studio.document.objects().empty(), "Floating window: could not undo the shared edits after docking");
    check(controller.open_editor(objects_view) && controller.open_editor(viewport_view) &&
        studio.actions.invoke("studio.ui.float-copy-group"), "Floating window: could not copy a mixed editor group");
    draw_once(studio);
    window = studio.floating.window();
    const std::string viewport_copy(studio.floating.editor());
    auto* live_copy = studio.viewport.find_view(viewport_copy);
    check(window && live_copy && live_copy != view && live_copy->element()->GetContext() != studio.content &&
        view->element()->GetContext() == studio.content && tabs.location(objects_view) == tabs.location(viewport_view) &&
        tabs.active() == viewport_view, "Floating window: group copy moved the source or reused its live editor");
    check_strip(*live_copy, false, true);
    press_key(window, GLFW_KEY_TAB, GLFW_MOD_CONTROL);
    draw_once(studio);
    const std::string table_copy(studio.floating.editor());
    auto* grid = studio.objects->find(table_copy);
    check(grid && grid != studio.objects.get() && grid->pane()->GetContext() == live_copy->element()->GetContext() &&
        studio.objects->pane()->GetContext() == studio.content, "Floating window: copied table does not own a distinct pane");
    press_key(window, GLFW_KEY_BACKSLASH, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(live_copy->shown() && studio.actions.invoke("studio.ui.float-compact") &&
        studio.actions.status("studio.ui.float-compact").checked,
        "Floating window: child split hid its first view or lost compact-mode state");
    if (studio.actions.describe("studio.ui.float-top")) {
        check(studio.actions.invoke("studio.ui.float-top") && glfwGetWindowAttrib(window, GLFW_FLOATING) &&
            studio.actions.invoke("studio.ui.float-top") && !glfwGetWindowAttrib(window, GLFW_FLOATING),
            "Floating window: Always on Top did not change its native window");
    }
    check(studio.actions.invoke("studio.ui.float-editor"), "Floating window: another move was refused with a copy open");
    draw_once(studio);
    auto* second_window = studio.floating.window();
    check(studio.floating.count() == 2 && second_window && second_window != window &&
        view->element()->GetContext() != live_copy->element()->GetContext(),
        "Floating window: two floating groups aliased one window");
    request_close(second_window);
    draw_once(studio);
    check(studio.floating.window() == window && tabs.location(viewport_view) && !tabs.location(viewport_copy),
        "Floating window: closing one group returned the wrong editor");
    press_key(window, GLFW_KEY_W, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(studio.floating.window() == window && tabs.location(table_copy) && grid->pane()->GetContext() == studio.content &&
        !tabs.location(viewport_copy), "Floating window: Ctrl+W returned other tabs with the current table");
    check_strip(*live_copy, true, false);
    request_close(window);
    draw_once(studio);
    check(!studio.floating.window() && controller.close_editor(table_copy) && !studio.objects->find(table_copy) &&
        controller.close_editor(viewport_copy) && !studio.viewport.find_view(viewport_copy) &&
        controller.close_editor(objects_view) && controller.open_editor(viewport_view),
        "Floating window: closing duplicates left stale controls or damaged the original");
    studio.workbench.clear_focus();
    content_document(studio).Focus();
    draw_once(studio);
    expect_no_device_errors(studio, "Floating window");
}

}
