#include "check_harness.hpp"

namespace rmlui_visual::studio_check {
namespace {

void key(Studio& studio, int code, int mods = 0) {
    press_key(studio.window, code, mods);
    draw(studio);
}

void check_open_view(Studio& studio) {
    auto& layout = studio.layout;
    auto& workbench = studio.workbench;
    auto& controller = studio.controller;
    const auto original = layout.serialize();
    ViewPaneDescriptor extra;
    extra.id = "test.findings";
    extra.title = "Findings";
    extra.when = "canInspect";
    extra.open_by_default = false;
    extra.default_area = ViewArea::Panel;
    controller.register_view(extra);
    const auto bell = status_control_id(notification_item);
    check(workbench.focus_control(bell) && studio.actions.invoke("studio.ui.open-view"),
        "Open View: could not open from the status bar");
    draw(studio);
    check(workbench.quick_pick_bounds(extra.id).height == 0 && workbench.quick_pick_bounds(viewport_view).height == 0 &&
        workbench.quick_pick_bounds(controls_view).height > 0, "Open View: incorrect conditional or editor entries");
    key(studio, GLFW_KEY_ESCAPE);
    check(workbench.focused_control() == bell, "Open View: cancellation lost the invoking control");

    studio.keys.set(extra.when, true);
    click(studio, workbench.bounds(menu_bar_title("view")));
    choose(studio, "studio.ui.open-view");
    draw(studio);
    check(workbench.quick_pick_bounds(extra.id).height > 0, "Open View: closed contribution is missing");
    controller.unregister_view(extra.id);
    controller.register_view(extra);
    answer(studio, U"Findings");
    check(!layout.open(extra.id) && !workbench.quick_pick_open(), "Open View: a stale row opened its replacement");
    controller.unregister_view(extra.id);
    layout.remove_container(extra.id);
    studio.keys.remove(extra.when);

    check(layout.move_view(controls_view, properties_view, 1), "Open View: could not move Controls");
    layout.close(controls_view);
    layout.set_view_collapsed(controls_view, true);
    layout.set_collapsed(ViewArea::SecondarySideBar, true);
    check(studio.actions.invoke("studio.ui.zen"), "Open View: could not enter Zen Mode");
    draw(studio);
    run_from_palette(studio, U"Open View...");
    answer(studio, U"Cntrls Properties");
    draw(studio);
    check(!studio.layout_ui.zen && !workbench.quick_pick_open() &&
        layout.selected(ViewArea::SecondarySideBar) == controls_view && !layout.view_collapsed(controls_view) &&
        controller.focused_view(workbench) == controls_view,
        "Open View: searching by pane and container did not reveal and focus the moved view");
    check(layout.restore(original), "Open View: could not restore the original layout");
    workbench.clear_focus();
    draw(studio);
}

void check_notifications(Studio& studio, double& seconds, const std::filesystem::path& directory) {
    auto& workbench = studio.workbench;
    const auto bell = status_control_id(notification_item);
    const auto toast = overlay_control_id(notification_overlay, notification_item);
    const auto project = directory / "notice-$(warning).rvis-project";
    const auto save = [&] {
        check(studio.save_as(project), "Notifications: could not start a save");
        finish_file_job(studio, "Notifications: save did not finish");
        const auto* latest = studio.chrome.latest();
        check(latest && !latest->error && latest->message.find(project.filename().u8string()) != std::string::npos,
            "Notifications: the completed save was not retained with its file name");
        return latest->id;
    };
    const auto first = save();
    expect_settles(studio, "Notifications: a toast kept drawing frames");
    const auto wake = studio.next_step(true, false);
    check(workbench.bounds(toast).width > 0 && wake.step == LoopStep::WaitTimeout && wake.timeout > 0,
        "Notifications: a successful save did not show a timed toast");
    seconds += wake.timeout;
    draw(studio);
    check(workbench.bounds(toast).width == 0 && studio.next_step(true, false).step == LoopStep::Wait,
        "Notifications: an expired toast was still visible or kept the loop awake");
    workbench.clear_focus();
    key(studio, GLFW_KEY_F6, GLFW_MOD_SHIFT);
    check(workbench.view_header_focused(command_center_mount), "Notifications: Shift+F6 missed the Command Center");
    key(studio, GLFW_KEY_F6, GLFW_MOD_SHIFT);
    check(workbench.focused_control() == bell, "Notifications: Shift+F6 did not reach the status bell");
    key(studio, GLFW_KEY_ENTER);
    check(workbench.quick_pick_bounds(first).height > 0, "Notifications: expired save missing from the center");
    choose(studio, first.c_str());
    answer(studio, U"Save As");
    check(studio.prompt.active() && workbench.quick_pick_query() == project.u8string(),
        "Notifications: the expired save's Save As action did not ask for the project path");
    key(studio, GLFW_KEY_ESCAPE);

    run_from_palette(studio, U"Toggle Do Not Disturb Mode");
    const auto second = save();
    auto* status = workbench_document().GetElementById(bell);
    check(status && shown_text(*status).find("Do Not Disturb") != std::string::npos &&
        workbench.bounds(toast).width == 0, "Do Not Disturb: no mode indicator or a routine save was shown");
    click(studio, workbench.bounds(bell));
    check(workbench.quick_pick_bounds(second).height > 0, "Do Not Disturb: a silent save was lost");
    choose(studio, second.c_str());
    // Another completion with the same message must not change what the selected Clear command refers to.
    const auto third = save();
    choose(studio, "clear");
    check(workbench.quick_pick_bounds(first).height > 0 && workbench.quick_pick_bounds(second).height == 0 &&
        workbench.quick_pick_bounds(third).height > 0, "Notifications: Clear removed the wrong duplicate save");
    key(studio, GLFW_KEY_ESCAPE);

    const auto fail_open = [&] {
        check(studio.open(directory / "missing.rvis-project"), "Notifications: could not request the missing project");
        finish_file_job(studio, "Notifications: the failed Open did not finish");
        const auto* failure = studio.chrome.latest();
        check(failure && failure->error && !studio.alert.empty() && failure->message == studio.alert &&
            workbench.bounds(toast).width > 0, "Do Not Disturb: an Open error was dropped or silenced");
        return failure->id;
    };
    const auto first_error = fail_open();
    click(studio, workbench.bounds(status_control_id(alert_item)));
    draw(studio);
    check(studio.alert.empty() && workbench.bounds(toast).width == 0,
        "Notifications: dismissing the alert left its toast open");
    const auto second_error = fail_open();
    click(studio, workbench.bounds(toast));
    check(workbench.quick_pick_bounds(second_error).height > 0 && workbench.bounds(toast).width == 0,
        "Notifications: the error toast did not open the center");
    choose(studio, first_error.c_str());
    choose(studio, "clear");
    check(!studio.alert.empty() && workbench.quick_pick_bounds(second_error).height > 0,
        "Notifications: clearing the earlier failure dismissed a new alert with the same text");
    choose(studio, second_error.c_str());
    choose(studio, "clear");
    check(studio.alert.empty() && workbench.quick_pick_bounds(first).height > 0,
        "Notifications: clearing the active alert did not leave the other entries intact");
    key(studio, GLFW_KEY_ESCAPE);
    fail_open();
    click(studio, workbench.bounds(bell));
    choose(studio, clear_notifications_action);
    check(!studio.chrome.latest() && studio.alert.empty() && workbench.quick_pick_bounds("empty").height > 0 &&
        !studio.actions.status(clear_notifications_action).enabled, "Notifications: Clear All left entries or actions");
    choose(studio, do_not_disturb_action);
    key(studio, GLFW_KEY_ESCAPE);
    check(!studio.preferences.values().do_not_disturb && workbench.bounds(toast).width == 0,
        "Do Not Disturb: disabling the mode replayed a silent notification");
    check(studio.actions.invoke(new_action) && studio.path.empty(), "Notifications: could not return to Untitled");
    draw(studio);
}

AccessibilityFrame toolbar_menu(Studio& studio, std::string_view title, const Rect& trigger) {
    AccessibilityFrame tree;
    studio.workbench.describe_accessibility(tree);
    check(!tree.controls.empty() && tree.controls.front().role == AccessibleRole::Menu &&
        tree.controls.front().name == title && studio.workbench.quick_pick_bounds().height == 0,
        "Toolbar: expected a named menu without a search field");
    const auto& box = tree.controls.front().bounds;
    const auto gap = box.y - trigger.y - trigger.height;
    check(trigger.width > 0 && box.width > 0 && box.height > 0 && std::abs(gap) <= 1 &&
        box.width <= design_metric(content_document(studio), "--size-popup-max") * studio.frame.scale + 1 &&
        (std::abs(box.x - trigger.x) <= 1 || std::abs(box.x + box.width - trigger.x - trigger.width) <= 1),
        "Toolbar: the compact menu did not open under its trigger");
    return tree;
}

const AccessibleControl& menu_item(const AccessibilityFrame& menu, std::string_view name) {
    for (const auto& row : menu.controls)
        if (row.name == name && row.role == AccessibleRole::MenuItem && row.parent == menu.controls.front().id)
            return row;
    throw std::runtime_error("Toolbar: missing menu command " + std::string(name));
}

void check_overflow_pages(Studio& studio) {
    auto& workbench = studio.workbench;
    const auto trigger = workbench.bounds(toolbar_overflow_id);
    click(studio, trigger);
    const auto more = toolbar_menu(studio, "More Actions", trigger);
    check(menu_item(more, "Viewport Tools...").id == more.focused &&
        workbench.quick_pick_bounds(customize_layout_action, QuickPickPart::Separator).height > 0 &&
        workbench.quick_pick_bounds("preferences", QuickPickPart::Separator).height > 0 &&
        !menu_item(more, "Accessibility Help").help.empty(),
        "Toolbar: More Actions lost its initial focus, groups or accessibility command");

    key(studio, GLFW_KEY_ENTER);
    const auto tools = toolbar_menu(studio, "Viewport Tools", trigger);
    check(menu_item(tools, "Select").checked.value_or(false) &&
        workbench.quick_pick_bounds("viewport.boxSelect", QuickPickPart::Separator).height > 0 &&
        workbench.quick_pick_bounds("viewport.grid", QuickPickPart::Separator).height > 0 &&
        workbench.quick_pick_bounds("viewport.resetView", QuickPickPart::Separator).height > 0 &&
        workbench.quick_pick_bounds(more_actions, QuickPickPart::Separator).height > 0,
        "Viewport Tools: missing selected mode or separators between choices, toggles, actions and Back");
    key(studio, GLFW_KEY_DOWN);
    key(studio, GLFW_KEY_ENTER);
    auto* surface = studio.viewport.view()->element();
    check(!workbench.quick_pick_open() && studio.actions.status("viewport.translate").checked &&
        !workbench.keyboard_active() && focused(studio, surface) && surface->IsPseudoClassSet("focus-visible"),
        "Viewport Tools: Enter did not switch to Translate and give the viewport visible keyboard focus");
    click(studio, trigger);
    choose(studio, "viewport.tools");
    choose(studio, "viewport.boxSelect");
    check(!workbench.quick_pick_open() && studio.actions.status("viewport.boxSelect").checked &&
        !workbench.keyboard_active() && focused(studio, surface) && !surface->IsPseudoClassSet("focus-visible"),
        "Viewport Tools: clicking Box Select did not give the viewport pointer focus");
    key(studio, GLFW_KEY_ESCAPE);
    check(!studio.actions.status("viewport.boxSelect").checked && studio.actions.status("viewport.translate").checked &&
        focused(studio, surface) && surface->IsPseudoClassSet("focus-visible"),
        "Viewport Tools: Escape after Box Select did not reach the viewport and restore its transform");
    click(studio, trigger);
    choose(studio, "viewport.tools");
    key(studio, GLFW_KEY_ESCAPE);
    check(!workbench.quick_pick_open() && workbench.focused_control() == toolbar_overflow_id &&
        studio.actions.status("viewport.translate").checked,
        "Viewport Tools: Escape in the menu did not return to More Actions without changing the tool");
    key(studio, GLFW_KEY_ENTER);
    choose(studio, "viewport.tools");
    choose(studio, "viewport.grid");
    click(studio, trigger);
    choose(studio, "viewport.tools");
    const auto updated = toolbar_menu(studio, "Viewport Tools", trigger);
    check(!menu_item(updated, "Select").checked.value_or(false) && menu_item(updated, "Translate").checked.value_or(false) &&
        menu_item(updated, "Grid").checked.value_or(false) && !menu_item(updated, "Axes").checked.value_or(false),
        "Viewport Tools: the independent grid toggle replaced or duplicated the selected transform");
    key(studio, GLFW_KEY_END);
    key(studio, GLFW_KEY_ENTER);
    toolbar_menu(studio, "More Actions", trigger);
    choose(studio, "preferences");
    toolbar_menu(studio, "Preferences", trigger);
    choose(studio, more_actions);
    toolbar_menu(studio, "More Actions", trigger);
    choose(studio, "studio.ui.accessibility-help");
    check(studio.access.open() && !workbench.quick_pick_open(),
        "Toolbar: Accessibility Help did not replace More Actions with the reader");
    key(studio, GLFW_KEY_ESCAPE);
    check(!studio.access.open() && workbench.focused_control() == toolbar_overflow_id,
        "Toolbar: Escape after Accessibility Help lost More Actions");
    key(studio, GLFW_KEY_ENTER);
    choose(studio, "preferences");
    choose(studio, "studio.ui.color-theme");
    check(workbench.quick_pick_bounds().height > 0, "Preferences: Color Theme was not searchable");
    key(studio, GLFW_KEY_ESCAPE);
    check(studio.actions.invoke("viewport.grid") && studio.actions.invoke("viewport.select"),
        "Viewport Tools: could not restore the viewport");
}

void check_tool_and_status_menus(Studio& studio, const std::filesystem::path& preferences) {
    auto& workbench = studio.workbench;
    const auto operation = status_control_id(last_operator_item);
    const auto bell = status_control_id(notification_item);
    const auto customize = status_control_id(customize_status_item);
    workbench.clear_focus();
    key(studio, GLFW_KEY_F6);
    check(workbench.view_header_focused("primary"), "Toolbar: F6 missed the primary side bar");
    key(studio, GLFW_KEY_F6);
    for (int i = 0; i < 3 && workbench.focused_control() != toolbar_overflow_id; ++i) key(studio, GLFW_KEY_TAB);
    check(workbench.focused_control() == toolbar_overflow_id, "Toolbar: Tab did not reach More Actions");
    key(studio, GLFW_KEY_ENTER);
    answer(studio, U"Customize Toolbar");
    const auto tools = toolbar_menu(studio, "Customize Toolbar", workbench.bounds(toolbar_overflow_id));
    check(!menu_item(tools, "Reset Toolbar").enabled && menu_item(tools, "Hide Add Cube").id == tools.focused,
        "Customize Toolbar: Reset is available without customizations or keyboard focus missed the first tool");
    key(studio, GLFW_KEY_END);
    key(studio, GLFW_KEY_UP);
    const auto previous = toolbar_menu(studio, "Customize Toolbar", workbench.bounds(toolbar_overflow_id));
    check(menu_item(previous, "Hide Command Center").id == previous.focused,
        "Customize Toolbar: keyboard navigation did not skip the disabled Reset command");
    answer(studio, U"Add Cube");
    draw(studio);
    check(workbench.bounds(add_object_operator).width == 0 && workbench.quick_pick_bounds(add_object_operator).height > 0,
        "Toolbar: hiding Add Cube did not move it into More Actions");
    answer(studio, U"Add Cube");
    draw(studio);
    check(studio.document.contains("cube-1") && studio.undo.can_undo(),
        "Toolbar: the hidden Add Cube command did not run the operator");

    check(workbench.focus_status_bar() && workbench.focused_control() == operation,
        "Status Bar: last operation did not take focus");
    key(studio, GLFW_KEY_RIGHT);
    key(studio, GLFW_KEY_RIGHT);
    check(workbench.focused_control() == customize, "Status Bar: Right did not reach Customize Status Bar");
    key(studio, GLFW_KEY_ENTER);
    answer(studio, U"Last Operation");
    answer(studio, U"Notifications");
    key(studio, GLFW_KEY_ESCAPE);
    check(workbench.bounds(operation).width == 0 && workbench.bounds(bell).width == 0,
        "Status Bar: toggling items did not hide their controls");
    studio.preferences = StudioPreferences(preferences, studio.actions);
    draw(studio);
    check(workbench.bounds(operation).width == 0 && workbench.bounds(bell).width == 0 &&
        workbench.bounds(add_object_operator).width == 0 && workbench.focus_status_bar() &&
        workbench.focused_control() == customize, "Chrome: reloading preferences lost hidden items or the restore menu");
    key(studio, GLFW_KEY_ENTER);
    choose(studio, last_operator_item);
    choose(studio, notification_item);
    key(studio, GLFW_KEY_ESCAPE);
    check(workbench.bounds(operation).width > 0 && workbench.bounds(bell).width > 0,
        "Status Bar: individual items did not return");
    click(studio, workbench.bounds(operation));
    check(studio.document.objects().empty(), "Status Bar: the restored operation did not undo Add Cube");
    click(studio, workbench.bounds(toolbar_overflow_id));
    choose(studio, reset_toolbar_action);
    draw(studio);
    const auto add = workbench.bounds(add_object_operator);
    const auto undo = workbench.bounds(undo_action);
    const auto redo = workbench.bounds(redo_action);
    check(add.width > 0 && add.x < undo.x && undo.x < redo.x && redo.x < workbench.bounds(toolbar_overflow_id).x,
        "Toolbar: Reset did not restore Add Cube, Undo and Redo in order");

    const auto panel = title_bar_control("studio.ui.panel.toggle");
    context_click(studio, workbench.bounds(panel));
    toolbar_menu(studio, "More Actions", workbench.bounds(panel));
    choose(studio, customize_toolbar_action);
    toolbar_menu(studio, "Customize Toolbar", workbench.bounds(panel));
    choose(studio, "studio.ui.panel.toggle");
    draw(studio);
    check(workbench.bounds(panel).width == 0 && workbench.quick_pick_bounds("studio.ui.panel.toggle").height > 0,
        "Title bar: hiding the Panel button lost its command");
    key(studio, GLFW_KEY_ESCAPE);
    check(workbench.focused_control() == toolbar_overflow_id, "Toolbar: hiding the invoking control lost focus");
    check(workbench.focus_control(add_object_operator), "Toolbar: cannot focus Add Cube");
    key(studio, GLFW_KEY_F10, GLFW_MOD_SHIFT);
    toolbar_menu(studio, "More Actions", add);
    choose(studio, customize_toolbar_action);
    answer(studio, U"Command Center");
    draw(studio);
    check(workbench.view_header_bounds(command_center_mount).width == 0 &&
        workbench.quick_pick_bounds("studio.ui.quick-open").height > 0 &&
        workbench.quick_pick_bounds("studio.commands").height > 0,
        "Toolbar: hiding Command Center lost its navigation commands");
    choose(studio, reset_toolbar_action);
    draw(studio);
    check(workbench.bounds(panel).width > 0 && workbench.view_header_bounds(command_center_mount).width > 0,
        "Toolbar: Reset did not restore title controls");
    check(studio.actions.invoke("studio.ui.toolbar.toggle"), "Toolbar: could not hide the editor toolbar");
    draw(studio);
    context_click(studio, workbench.bounds(panel));
    toolbar_menu(studio, "More Actions", workbench.bounds(panel));
    check(workbench.quick_pick_bounds(add_object_operator).height > 0,
        "Toolbar: a hidden toolbar made its commands inaccessible from the title bar");
    choose(studio, customize_toolbar_action);
    choose(studio, panel_toggle_action);
    draw(studio);
    const auto view = menu_bar_title("view");
    toolbar_menu(studio, "More Actions", workbench.bounds(view));
    choose(studio, customize_toolbar_action);
    choose(studio, reset_toolbar_action);
    key(studio, GLFW_KEY_ESCAPE);
    check(workbench.focused_control() == view && workbench.bounds(panel).width > 0 &&
        studio.actions.invoke("studio.ui.toolbar.toggle"), "Toolbar: restoring the hidden launcher lost the keyboard route");
    draw(studio);
    check(workbench.focus_control(bell), "Status Bar: cannot focus Notifications");
    key(studio, GLFW_KEY_MENU);
    choose(studio, notification_item);
    key(studio, GLFW_KEY_ESCAPE);
    check(workbench.bounds(bell).width == 0 && workbench.focused_control() == customize,
        "Status Bar: removing a focused item lost the keyboard restore route");
    context_click(studio, workbench.bounds(customize));
    choose(studio, "studio.ui.reset-status-bar");
    key(studio, GLFW_KEY_ESCAPE);
    check(workbench.bounds(bell).width > 0, "Status Bar: secondary click did not offer Reset");
}

}

void check_chrome(Studio& studio, double& seconds) {
    TemporaryDirectory directory(studio);
    const auto preferences = directory.path / "studio.prefs";
    auto original = std::move(studio.preferences);
    studio.preferences = StudioPreferences(preferences, studio.actions);
    draw(studio);
    check_open_view(studio);
    check_notifications(studio, seconds, directory.path);
    check_overflow_pages(studio);
    check_tool_and_status_menus(studio, preferences);
    check(studio.actions.invoke(new_action) && !studio.undo.can_redo(), "Chrome: New did not clear the toolbar's redo");
    studio.preferences = std::move(original);
    studio.workbench.clear_focus();
    draw(studio);
    expect_settles(studio, "Chrome: returning from the customization menus did not settle");
}

} // namespace rmlui_visual::studio_check
