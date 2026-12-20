#include "check_harness.hpp"
#include "../studio_editors.hpp"
#include "../studio_table.hpp"

#include <RmlUi/Core.h>

namespace rmlui_visual::studio_check {

void check_editors(Studio& studio) {
    auto& controller = studio.controller;
    const auto& groups = controller.editors();
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    auto& preferences = studio.preferences;
    auto saved_preferences = std::exchange(preferences, StudioPreferences({}, actions));
    check(controller.open_editor(viewport_view) && actions.invoke("studio.ui.duplicate-editor") &&
        actions.invoke("studio.ui.pin-editor"), "Editor sizing: could not open and pin a copy");
    draw_once(studio);
    const auto pinned = groups.active();
    const auto group = groups.focused();
    const auto order = groups.group(group).tabs;
    const auto pinned_tab = editor_tab(studio, pinned);
    const auto other_tab = editor_tab(studio, viewport_view);
    const auto normal = workbench.bounds(pinned_tab);
    check(groups.pinned(pinned) && normal.width > 0 && workbench.bounds(other_tab).y == normal.y,
        "Editor sizing: the pinned and unpinned tabs did not start on one row");
    check(actions.invoke("studio.ui.pinned-tabs-shrink"), "Editor sizing: Shrink was unavailable");
    draw_once(studio);
    const auto shrink = workbench.bounds(pinned_tab);
    check(actions.invoke("studio.ui.pinned-tabs-compact") && actions.invoke("studio.ui.pinned-row"),
        "Editor sizing: compact or separate-row control was unavailable");
    draw_once(studio);
    const auto compact = workbench.bounds(pinned_tab);
    const auto other = workbench.bounds(other_tab);
    auto* left_view = studio.viewport.views().back();
    check(normal.width > shrink.width && shrink.width > compact.width && compact.width > 0 && shows_icon(pinned_tab) &&
        other.y >= compact.y + compact.height - .5f && left_view->element()->GetAbsoluteTop() >= other.y + other.height - .5f &&
        groups.active() == pinned && groups.group(group).tabs == order &&
        workbench_document().GetElementById(pinned_tab)->GetAttribute<Rml::String>("aria-label", "") == "Viewport",
        "Editor sizing: sizes were not distinct or the second row overlapped content, reordered or lost the tab");

    run_from_palette(studio, U"Toggle Editor Group Lock");
    check(groups.locked(group) && actions.invoke("studio.ui.duplicate-editor"),
        "Editor lock: the palette did not lock the group or an implicit open was refused");
    const auto right = groups.active();
    const auto right_group = groups.focused();
    draw_once(studio);
    auto* right_view = studio.viewport.views().back();
    const auto right_tab = editor_tab(studio, right);
    const auto left_mount = "workbench.editors." + std::to_string(group);
    const auto unlock = view_mount_control_id(left_mount, view_header_id(ViewHeaderAction::Command, "unlock"));
    check(group != right_group && groups.group(group).tabs == order && groups.group(group).selected == pinned &&
        left_view->shown() && right_view->shown() && workbench.bounds(unlock).width > 0,
        "Editor lock: a new tab displaced locked work or the locked group had no indicator");
    const auto key = [&](int code, int mods) {
        press_key(studio.window, code, mods);
        draw_once(studio);
    };
    key(GLFW_KEY_1, GLFW_MOD_CONTROL);
    check(groups.active() == pinned && studio.content->GetFocusElement() == left_view->element(),
        "Editor navigation: Ctrl+1 did not focus the first group's selected editor");
    key(GLFW_KEY_RIGHT, GLFW_MOD_CONTROL | GLFW_MOD_ALT);
    check(groups.active() == right && studio.content->GetFocusElement() == right_view->element(),
        "Editor navigation: Ctrl+Alt+Right did not focus the neighboring editor");
    key(GLFW_KEY_LEFT, GLFW_MOD_ALT);
    check(groups.active() == pinned, "Editor navigation: Alt+Left did not go back across groups");
    key(GLFW_KEY_RIGHT, GLFW_MOD_ALT);
    check(groups.active() == right, "Editor navigation: Alt+Right did not return to the later visit");
    key(GLFW_KEY_TAB, GLFW_MOD_CONTROL);
    check(groups.active() == pinned, "Editor navigation: Ctrl+Tab did not reach the preceding visit");
    key(GLFW_KEY_TAB, GLFW_MOD_CONTROL);
    check(groups.active() == viewport_view, "Editor navigation: repeated Ctrl+Tab did not traverse recent editors");
    key(GLFW_KEY_TAB, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    studio.shortcut(GLFW_KEY_LEFT_CONTROL, GLFW_RELEASE, 0);
    check(groups.active() == pinned && studio.content->GetFocusElement() == left_view->element(),
        "Editor navigation: reverse cycling did not return focus to the pinned tab");

    const auto grid = groups.grid().serialize();
    const auto width = left_view->texture_width();
    check(actions.invoke("studio.ui.maximize-editor-group"), "Editor maximize: command was unavailable");
    draw_once(studio);
    const auto restore = view_mount_control_id(left_mount, view_header_id(ViewHeaderAction::Command, "restore"));
    check(groups.maximized() && groups.locked(group) && !right_view->shown() && workbench.bounds(right_tab).width == 0 &&
        left_view->texture_width() > width && workbench.bounds(restore).width > 0,
        "Editor maximize: the locked group did not fill the editor area or the other split remained interactive");
    click(studio, workbench.bounds(restore));
    check(!groups.maximized() && groups.grid().serialize() == grid && groups.locked(group) &&
        right_view->shown() && left_view->texture_width() == width,
        "Editor maximize: Restore failed to recover both surfaces, split weights or the lock");

    check(actions.invoke(add_object_operator), "Editor dimming: could not create the shared scene");
    check(!actions.invoke("studio.ui.close-saved") && groups.group(group).tabs == order,
        "Close Saved used the last frame's clean indicator after an edit");
    studio.selection.clear();
    draw_once(studio);
    const auto position = transform_of(studio, studio.document.preorder().front()).translation;
    const auto left_pixel = composited(*left_view, project(*left_view, position));
    const auto right_pixel = composited(*right_view, project(*right_view, position));
    const auto left_before = frame_pixel(studio, left_pixel), right_before = frame_pixel(studio, right_pixel);
    check(actions.invoke("studio.ui.dim-inactive"), "Editor dimming: control was unavailable");
    draw_once(studio);
    check(near(frame_pixel(studio, left_pixel), left_before, 1) && !near(frame_pixel(studio, right_pixel), right_before, 3),
        "Editor dimming: the focused surface changed or the inactive surface was not dimmed");
    content_press(studio, right_pixel, 0);
    content_release(studio, 0);
    draw_once(studio);
    check(groups.active() == right && studio.content->GetFocusElement() == right_view->element(),
        "Editor dimming: a press on the dimmed surface did not activate its group");
    preferences.set(&StudioPreferenceValues::theme, "hc-dark");
    draw_once(studio);
    check(workbench.focus_control(pinned_tab), "Editor dimming: keyboard could not focus the inactive tab");
    draw_once(studio);
    auto* focused = workbench_document().GetElementById(pinned_tab);
    check(focused && workbench.focused_control() == pinned_tab && workbench_document().IsClassSet("contrast") &&
        focused->GetComputedValues().opacity() == 1 && focused->GetComputedValues().border_left_width() >=
            design_metric(*focused, "--border-indicator") * studio.frame.scale,
        "Editor dimming: high contrast weakened or hid the focused tab outline");

    workbench.clear_focus();
    check(preferences.edit(SettingScope::User, false, theme_setting, {}).empty(),
        "Editor dimming: could not restore the initial theme");
    constexpr auto reopen = "studio.ui.reopen-closed-editor";
    const auto state = studio.undo.state(), revision = studio.document.revision();
    auto* primary = studio.viewport.view();
    context_click(studio, workbench.bounds(other_tab));
    check(controller.editor_menu_open() && !workbench.quick_pick_bounds("close-saved").height,
        "Close Saved was offered for a modified document");
    choose(studio, "close-all");
    check(groups.group(group).tabs == std::vector<std::string>{pinned} && groups.location(right) == right_group &&
        !primary->shown() && studio.undo.modified() && studio.undo.state() == state && studio.document.revision() == revision,
        "Close All crossed a split or pin, or changed the live document");
    key(GLFW_KEY_T, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    check(groups.active() == viewport_view && groups.group(group).tabs == order && groups.dirty(viewport_view) &&
        studio.viewport.view() == primary && primary->shown() && studio.content->GetFocusElement() == primary->element() &&
        studio.undo.state() == state && studio.document.revision() == revision,
        "Ctrl+Shift+T did not restore the modified live viewport with focus");
    check(actions.invoke("studio.ui.dim-inactive") && actions.invoke("studio.ui.pinned-row") &&
        actions.invoke("studio.ui.pinned-tabs-normal") && controller.close_editor(right) &&
        controller.set_editor_locked(group, false) && controller.close_editor(pinned) && actions.invoke(undo_action),
        "Editors: could not restore the original workbench and scene");
    controller.request_focus(viewport_view);
    draw_once(studio);
    check(groups.active() == viewport_view && !controller.can_navigate_editor(-1) && !controller.can_navigate_editor(1) &&
        studio.content->GetFocusElement() == studio.viewport.view()->element(),
        "Editor history: closed copies survived in navigation or obscured the remaining editor");

    controller.clear_closed_editors();
    check(!actions.invoke(reopen) && actions.invoke("studio.ui.objects") && actions.invoke("studio.ui.duplicate-editor"),
        "Editor recovery: could not open the table and its copy");
    const auto copy = groups.active();
    draw_once(studio);
    click(studio, workbench.bounds(editor_tab(studio, viewport_view)), true);
    check(groups.target_count(viewport_view) == 2 && !actions.status("studio.ui.close-right").enabled,
        "Close to the Right ignored the rightmost selected tab");
    context_click(studio, workbench.bounds(editor_tab(studio, objects_view)));
    choose(studio, "close-right");
    check(groups.group(group).tabs == std::vector<std::string>{viewport_view, objects_view} &&
        !studio.objects->find(copy), "Close to the Right on an unselected tab kept a disposable copy alive");
    run_from_palette(studio, U"Reopen Closed Editor");
    check(groups.active() != copy && groups.active() != objects_view && studio.objects->find(groups.active()) &&
        controller.editor_title(groups.active()) == "Objects" && !actions.status(reopen).enabled,
        "the palette tried to recover the destroyed table instead of using its live source");
    check(controller.open_editor(objects_view) && actions.invoke("studio.ui.close-right") &&
        groups.group(group).tabs == std::vector<std::string>{viewport_view, objects_view},
        "the registered Close to the Right command did not follow the active tab");
    controller.clear_closed_editors();
    draw_once(studio);
    context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    choose(studio, "close-saved");
    check(groups.active().empty() && !actions.status("studio.ui.close-all").enabled &&
        !actions.status("studio.ui.close-saved").enabled && actions.status(reopen).enabled,
        "Close Saved left a saved view open or offered another close on an empty group");
    check(preferences.edit(SettingScope::User, true, reopen, "Ctrl+Alt+F12").empty(),
        "Editor recovery: could not rebind Reopen Closed Editor");
    key(GLFW_KEY_T, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    check(groups.active().empty(), "the released Reopen Closed Editor shortcut still ran");
    key(GLFW_KEY_F12, GLFW_MOD_CONTROL | GLFW_MOD_ALT);
    check(groups.active() == objects_view, "the rebound recovery command did not restore the last tab");
    key(GLFW_KEY_F12, GLFW_MOD_CONTROL | GLFW_MOD_ALT);
    check(groups.group(group).tabs == std::vector<std::string>{viewport_view, objects_view} &&
        groups.active() == viewport_view && !actions.status(reopen).enabled &&
        studio.content->GetFocusElement() == primary->element(), "repeated recovery lost order or left focus outside the viewport");
    check(controller.close_editor(objects_view) && actions.status(reopen).enabled && actions.invoke(new_action) &&
        !actions.status(reopen).enabled && !groups.location(objects_view),
        "a new document retained a recovery action for the previous document");
    draw_once(studio);
    preferences = std::move(saved_preferences);
}

} // namespace rmlui_visual::studio_check
