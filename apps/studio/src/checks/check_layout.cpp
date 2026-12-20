#include "check_harness.hpp"
#include "../studio_chrome.hpp"
#include "../studio_table.hpp"

namespace rmlui_visual::studio_check {
namespace {

void current_choice(Studio& studio, std::string_view id) {
    for (const auto surface : {"menubar.view", "palette"}) {
        const auto actions = studio.actions.actions_at(surface);
        const auto choice = std::find_if(actions.begin(), actions.end(), [id](const auto& action) {
            return action.definition.id == id;
        });
        check(choice != actions.end() && choice->status.checked && choice->status.enabled,
            "Layout: the current choice is not marked in View and Command Palette");
    }
}

void expect_centered_picker(Studio& studio) {
    AccessibilityFrame tree;
    studio.workbench.describe_accessibility(tree);
    check(tree.modal && !tree.controls.empty(), "Quick Input: no modal at its new position");
    const auto popup = tree.controls.front().bounds;
    const auto& frame = studio.frame;
    check(popup.x >= 0 && popup.y >= 0 && popup.width > 0 && popup.height > 0 &&
        popup.x + popup.width <= frame.width + 1 && popup.y + popup.height <= frame.height + 1 &&
        std::abs(popup.x * 2 + popup.width - frame.width) <= 2 &&
        std::abs(popup.y * 2 + popup.height - frame.height) <= 2,
        "Quick Input: filtered picker did not stay centered and on screen after resize");
}

void check_title_dock(const char* id, std::string_view symbol, bool top = false) {
    auto* button = workbench_document().GetElementById(title_bar_control(id));
    auto* icon = button ? button->QuerySelector(".icon") : nullptr;
    check(icon && icon->GetAttribute<Rml::String>("name", "") == symbol &&
        bool(icon->GetLocalProperty(Rml::PropertyId::Transform)) == top,
        "Layout: the title icon's narrow strip is not on the opening side");
}

void customize(Studio& studio) {
    auto& workbench = studio.workbench;
    run_from_palette(studio, U"Customize Layout");
    answer(studio, U"Move Panel to Top");
    answer(studio, U"Align Panel to Editor Width");
    answer(studio, U"Primary Side Bar on Right");
    answer(studio, U"Toggle Secondary Side Bar");
    answer(studio, U"Activity Bar on Bottom");
    draw_once(studio);
    current_choice(studio, "studio.ui.panel.position.top");
    current_choice(studio, "studio.ui.panel.align.editor");
    current_choice(studio, "studio.ui.sideBar.position.right");
    current_choice(studio, "studio.ui.activityBar.bottom");
    check_title_dock(primary_side_bar_action, "dock_to_left");
    check_title_dock(secondary_side_bar_action, "dock_to_right");
    check_title_dock(panel_toggle_action, "dock_to_bottom", true);
    const auto& geometry = studio.controller.last_layout();
    const auto scene = workbench.collection_bounds(outliner_view);
    check(workbench.quick_pick_open() && geometry.secondary_sidebar.width == 0 && scene.width > 0 &&
        scene.x >= geometry.editor.x + geometry.editor.width - 1 && std::abs(geometry.panel.x - geometry.editor.x) < 1 &&
        std::abs(geometry.panel.width - geometry.editor.width) < 1 &&
        std::abs(geometry.panel.y + geometry.panel.height - geometry.editor.y) < 1 &&
        studio.timeline.canvas() && studio.timeline.canvas()->element()->GetAbsoluteOffset(Rml::BoxArea::Border).y <
            studio.view_bounds.y, "Customize Layout: Timeline, Outliner and inspector ignored the new arrangement");

    answer(studio, U"Position Quick Input at Center");
    draw_once(studio);
    expect_centered_picker(studio);
    workbench.input_quick_pick({{}, U"Reset Quick Input Position"});
    draw_once(studio, 390, 420, 2);
    expect_centered_picker(studio);
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw_once(studio);
    draw_once(studio);
    const auto input = workbench.quick_pick_bounds();
    check(input.y >= studio.title_height && input.y < studio.title_height + input.height,
        "Quick Input: reset did not return the open picker to the top below the caption");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw_once(studio);
    check(studio.actions.invoke("studio.ui.keyboard-shortcuts"), "Quick Input: could not open Keyboard Shortcuts");
    draw_once(studio, 390, 420, 2);
    const auto header = workbench.quick_pick_bounds(":shortcuts");
    check(header.width > 0 && header.height > 0 && header.y >= studio.title_height,
        "Quick Input: keyboard shortcut controls intercept or lose clicks to the native caption");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
}

void expect_activity_decoration() {
    auto* button = workbench_document().GetElementById(outliner_view);
    Rml::ElementList badges, indicators;
    if (button) {
        button->GetElementsByClassName(badges, "activity-badge");
        button->GetElementsByClassName(indicators, "active-indicator");
    }
    check(badges.size() == 1 && badges.front()->IsVisible(true) && indicators.size() == 1 &&
        indicators.front()->IsVisible(true) && indicators.front()->GetBox().GetSize().y > 0,
        "Activity Bar: the rail lost the scene count or active indicator");
}

void check_activity(Studio& studio) {
    auto& workbench = studio.workbench;
    const auto& geometry = studio.controller.last_layout();
    const auto first = workbench.bounds(outliner_view);
    check(first.width > 0 && first.height > 0 && first.y >= geometry.work_area.y + geometry.work_area.height - 1 &&
        first.y + first.height <= geometry.status_bar.y + 1 && workbench.focus_section(Section::Activity),
        "Activity Bar: bottom destinations are missing, clipped or not focusable");
    expect_activity_decoration();
    check(!workbench.bounds(properties_view).width && !workbench.bounds(controls_view).width &&
        !workbench.bounds(timeline_view).width, "Activity Bar: a secondary or Panel destination appeared");
    check(studio.actions.invoke(controls_action), "View: could not reveal Controls");
    draw_once(studio);
    check(studio.layout.selected(ViewArea::SecondarySideBar) == controls_view && geometry.secondary_sidebar.width > 0 &&
        studio.layout.selected(ViewArea::PrimarySideBar) == outliner_view, "View: Controls changed the primary selection");
    check(studio.actions.invoke(secondary_side_bar_action) &&
        studio.layout.move_container(controls_view, ViewArea::PrimarySideBar), "Could not dock Controls in the primary side bar");
    draw_once(studio);
    check(workbench.focus_section(Section::Activity), "Activity Bar: bottom rail cannot take focus");
    press_key(studio.window, GLFW_KEY_RIGHT);
    check(workbench.focused_control() == controls_view, "Activity Bar: Right did not move to the docked Controls");
    press_key(studio.window, GLFW_KEY_ENTER);
    draw_once(studio);
    draw_once(studio);
    check(studio.layout.selected(ViewArea::PrimarySideBar) == controls_view && !geometry.secondary_sidebar.width,
        "Activity Bar: keyboard activation did not follow the move to the primary side bar");
    check(studio.actions.invoke("studio.ui.activityBar.side"), "Activity Bar: could not move to the side");
    draw_once(studio);
    const auto side = workbench.bounds(outliner_view);
    check(studio.actions.invoke("studio.ui.activityBar.compact"), "Activity Bar: compact command failed");
    draw_once(studio);
    const auto compact = workbench.bounds(outliner_view);
    check(compact.width > 0 && compact.width < side.width && compact.x >= geometry.work_area.x + geometry.work_area.width - 1,
        "Activity Bar: compact rail lost its side or did not shrink");
    check(workbench.focus_section(Section::Activity), "Activity Bar: compact rail cannot take focus");
    press_key(studio.window, GLFW_KEY_DOWN);
    check(workbench.focused_control() == outliner_view, "Activity Bar: Down did not wrap to Outliner");
    press_key(studio.window, GLFW_KEY_ENTER);
    draw_once(studio);
    draw_once(studio);
    expect_activity_decoration();
    check(studio.layout.move_container(controls_view, ViewArea::SecondarySideBar) &&
        studio.actions.invoke(secondary_side_bar_action), "Could not restore the secondary side bar");
    draw_once(studio);
    check(!workbench.bounds(controls_view).width && studio.layout.selected(ViewArea::SecondarySideBar) == properties_view &&
        studio.layout.selected(ViewArea::PrimarySideBar) == outliner_view, "Restoring the inspector changed the rail");
    check(workbench.focus_collection(outliner_view), "Zen: could not focus the Outliner");
    const std::string selected(workbench.focused_control());
    check(studio.actions.invoke("studio.ui.zen"), "Zen: entry from the Outliner failed");
    draw_once(studio);
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    draw_once(studio);
    check(!selected.empty() && workbench.focused_control() == selected, "Zen: lost the selected Outliner row's focus");
}

void check_zen_gestures(Studio& studio) {
    const std::string object(studio.document.preorder().back());
    studio.selection.select(object);
    check(studio.actions.invoke("studio.ui.zen"), "Zen: could not enter with a viewport");
    draw_once(studio);
    auto& view = *studio.viewport.view();
    check(!object.empty() && studio.selection.primary() == object, "Zen: entry lost the selected cube");
    check(studio.content->GetFocusElement() == view.element(), "Zen: the active viewport lost focus");
    const auto corner = composited(view, {8, 8});
    press_key(studio.window, GLFW_KEY_B);
    content_press(studio, corner);
    content_move(studio, {corner[0] + 60, corner[1] + 40});
    check(view.element()->IsClassSet("box-select"), "Zen: could not start a box selection");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    content_release(studio);
    check(studio.layout_ui.zen && !view.element()->IsClassSet("box-select") && studio.selection.primary() == object,
        "Zen: Escape left Zen or committed a cancelled box selection");

    const auto before = transform_of(studio, object);
    const auto state = studio.undo.state();
    const auto point = composited(view, project(view, before.translation));
    content_press(studio, point, Rml::Input::KM_CTRL);
    content_move(studio, {point[0] + 40, point[1]}, Rml::Input::KM_CTRL);
    check(!(transform_of(studio, object) == before), "Zen: object drag did not move the selection");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    content_move(studio, {point[0] + 60, point[1]});
    content_release(studio);
    check(studio.layout_ui.zen && transform_of(studio, object) == before && studio.undo.state() == state,
        "Zen: Escape after releasing Ctrl committed the drag or exited instead of cancelling");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(!studio.layout_ui.zen, "Zen: Escape did not exit after cancelling a drag");
}

void check_layout_shortcuts(Studio& studio) {
    constexpr int ctrl = GLFW_MOD_CONTROL, ctrl_alt = ctrl | GLFW_MOD_ALT;
    auto& prefs = studio.preferences;
    auto& layout = studio.layout;
    auto* window = studio.window;
    const auto title = [](const char* id, bool pressed, std::string_view chord) {
        auto* button = workbench_document().GetElementById(title_bar_control(id));
        check(button && button->GetAttribute<bool>("aria-pressed", !pressed) == pressed &&
            button->GetAttribute<Rml::String>("data-help", "").find(chord) != std::string::npos,
            "Layout shortcuts: the title control lost its pressed state or effective key hint");
    };
    const auto before = layout.serialize();
    title(primary_side_bar_action, true, "Ctrl+B");
    title(secondary_side_bar_action, true, "Ctrl+Alt+B");
    title(panel_toggle_action, true, "Ctrl+J");
    auto* input = field(studio, "inspector-name");
    check(input && input->Focus(), "Layout shortcuts: the inspector did not take focus");
    check(!studio.shortcut(GLFW_KEY_B, GLFW_PRESS, ctrl) && !studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl_alt) &&
        !studio.layout_ui.zen && layout.serialize() == before, "Layout shortcuts: a field lost keyboard ownership");
    input->Blur();
    studio.open_palette();
    draw_once(studio);
    press_key(window, GLFW_KEY_J, ctrl);
    check(studio.workbench.quick_pick_open() && layout.serialize() == before,
        "Layout shortcuts: the panel changed behind Quick Input");
    press_key(window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    press_key(window, GLFW_KEY_B, ctrl);
    press_key(window, GLFW_KEY_B, ctrl_alt);
    press_key(window, GLFW_KEY_J, ctrl);
    draw_once(studio);
    title(primary_side_bar_action, false, "Ctrl+B");
    title(secondary_side_bar_action, false, "Ctrl+Alt+B");
    title(panel_toggle_action, false, "Ctrl+J");
    const auto& geometry = studio.controller.last_layout();
    check(!geometry.primary_sidebar.width && !geometry.secondary_sidebar.width && !geometry.panel.height,
        "Layout shortcuts: the hidden docks still take space");
    check(prefs.edit(SettingScope::Workspace, true, panel_toggle_action, std::string("Ctrl+Alt+F11")).empty(),
        "Layout shortcuts: could not remap Toggle Panel");
    press_key(window, GLFW_KEY_J, ctrl);
    studio.shortcut(GLFW_KEY_F11, GLFW_REPEAT, ctrl_alt);
    draw_once(studio);
    title(panel_toggle_action, false, "Ctrl+Alt+F11");
    press_key(window, GLFW_KEY_F11, ctrl_alt);
    press_key(window, GLFW_KEY_B, ctrl);
    press_key(window, GLFW_KEY_B, ctrl_alt);
    draw_once(studio);
    check(layout.serialize() == before, "Layout shortcuts: reopening the docks lost their selection or size");
    check(prefs.edit(SettingScope::Workspace, true, panel_toggle_action, {}).empty(),
        "Layout shortcuts: could not reset Toggle Panel");
    press_key(window, GLFW_KEY_Z, ctrl_alt);
    draw_once(studio);
    check(studio.layout_ui.zen, "Layout shortcuts: Ctrl+Alt+Z did not enter Zen");
    title(panel_toggle_action, false, "Ctrl+J");
    press_key(window, GLFW_KEY_J, ctrl);
    draw_once(studio);
    check(!studio.layout_ui.zen && layout.serialize() == before && geometry.panel.height > 0,
        "Layout shortcuts: Toggle Panel in Zen hid the saved panel instead of revealing it");
}

void check_empty_timeline(Studio& studio) {
    check(studio.timeline.sequence().empty() && studio.actions.invoke(timeline_action),
        "Zen: could not open the empty Timeline");
    draw_once(studio);
    auto* add = content_document(studio).GetElementById("timeline-add-sequence");
    check(add && add->IsVisible(true) && studio.content->GetFocusElement() == add,
        "Zen: empty Timeline focused hidden rows instead of Add Sequence");
    check(studio.actions.invoke("studio.ui.zen"), "Zen: could not enter from Add Sequence");
    draw_once(studio);
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(!studio.layout_ui.zen && add->IsVisible(true) && studio.content->GetFocusElement() == add,
        "Zen: Escape did not restore Add Sequence focus");
    press_key(studio.window, GLFW_KEY_ENTER);
    draw_once(studio);
    check(!studio.timeline.sequence().empty() && studio.timeline.canvas() &&
        studio.timeline.canvas()->element()->IsVisible(true) &&
        studio.content->GetFocusElement() == studio.timeline.canvas()->element(),
        "Zen: Add Sequence did not activate the Timeline rows");
    check(studio.actions.invoke(undo_action), "Zen: could not undo Add Sequence");
    draw_once(studio);
    check(studio.content->GetFocusElement() == add && add->IsVisible(true) && !studio.keys.truthy(timeline_focus_key),
        "Zen: undo left keyboard routing on hidden rows");
    check(studio.actions.invoke(redo_action), "Zen: could not redo Add Sequence");
    draw_once(studio);
    check(studio.content->GetFocusElement() == studio.timeline.canvas()->element() && studio.keys.truthy(timeline_focus_key),
        "Zen: redo did not return keyboard routing to the rows");
}

void check_panel_buttons(Studio& studio, float height) {
    auto& workbench = studio.workbench;
    const auto& panel = studio.controller.last_layout().panel;
    const auto maximize = view_header_id(ViewHeaderAction::Command, panel_maximize_action);
    const auto restore = view_header_id(ViewHeaderAction::Command, panel_restore_action);
    const auto close = view_header_id(ViewHeaderAction::Command, panel_toggle_action);
    const auto menu = view_header_id(ViewHeaderAction::Menu, studio.layout.selected(ViewArea::Panel));
    const auto button = [&](const std::string& id, std::string_view label, std::string_view symbol) {
        auto* control = workbench_document().GetElementById(id);
        auto* icon = control ? control->QuerySelector(".icon") : nullptr;
        const auto box = workbench.bounds(id);
        check(icon && icon->GetAttribute<Rml::String>("name", "") == symbol &&
            control->GetAttribute<Rml::String>("aria-label", "") == label && !control->HasAttribute("aria-pressed") &&
            box.width > 0 && box.width == box.height, "Panel: missing or mislabeled header button");
        return box;
    };
    const auto expand = button(maximize, "Maximize Panel", "expand_less");
    const auto hide = button(close, "Close Panel", "close");
    const auto more = workbench.bounds(menu);
    check(expand.x + expand.width <= hide.x && hide.x + hide.width <= more.x &&
        expand.width == hide.width && hide.width == more.width && expand.y == hide.y && hide.y == more.y,
        "Panel: header actions do not fit in order before View actions");
    click(studio, expand);
    draw_once(studio);
    check(panel.height > height && workbench.focused_control() == restore && !workbench.bounds(maximize).width,
        "Panel: Maximize did not hand focus to Restore");
    click(studio, button(close, "Close Panel", "close"));
    draw_once(studio);
    const auto toggle = title_bar_control(panel_toggle_action);
    check(!panel.height && !workbench.bounds(close).width && !workbench.bounds(restore).width &&
        workbench.focused_control() == toggle, "Panel: Close left controls active or lost focus");
    click(studio, workbench.bounds(toggle));
    draw_once(studio);
    check(panel.height > height, "Panel: reopening lost the maximized extent");
    click(studio, button(restore, "Restore Panel", "expand_more"));
    draw_once(studio);
    check(std::abs(panel.height - height) < .1f && workbench.focused_control() == maximize,
        "Panel: Restore lost the resized extent or focus");
}

void check_panel_and_zen(Studio& studio) {
    auto& controller = studio.controller;
    const auto& geometry = controller.last_layout();
    studio.layout.extent(ViewArea::Panel).resize(300, 800);
    draw_once(studio);
    const auto height = geometry.panel.height;
    check_panel_buttons(studio, height);
    run_from_palette(studio, U"Maximize Panel");
    draw_once(studio);
    check(geometry.panel.height > height && !studio.actions.status(panel_maximize_action).visible,
        "Panel: maximize did not expand the Timeline");
    run_from_palette(studio, U"Restore Panel");
    draw_once(studio);
    check(std::abs(geometry.panel.height - height) < .1f, "Panel: restore lost the resized extent");
    check(studio.actions.invoke("studio.ui.panel.position.right"), "Panel: could not move to the right");
    draw_once(studio);
    check_title_dock(panel_toggle_action, "dock_to_left");
    check(geometry.panel.x >= geometry.dock_area.x + geometry.dock_area.width - 1 &&
        !studio.actions.status("studio.ui.panel.align.editor").visible, "Panel: a side dock still offers horizontal alignment");
    check(studio.actions.invoke("studio.ui.panel.position.top") && studio.actions.invoke(secondary_side_bar_action) &&
        studio.actions.invoke(timeline_action), "Zen: could not prepare a hidden inspector and focused Timeline");
    draw_once(studio);
    auto sizes = controller.editor_sizes();
    std::vector<SashDescriptor> sashes;
    sizes.layout(studio.view_bounds, studio.frame.scale, &sashes);
    check(sashes.size() == 1 && sizes.resize_sash(sashes.front().id, 55, studio.view_bounds, studio.frame.scale) &&
        controller.restore_editor_sizes(sizes), "Zen: could not resize the split");
    const auto saved_layout = studio.layout.serialize();
    check(studio.timeline.canvas() && studio.content->GetFocusElement() == studio.timeline.canvas()->element(),
        "Zen: the Timeline did not receive focus");
    run_from_palette(studio, U"Toggle Zen Mode");
    draw_once(studio);
    check(!studio.timeline.canvas() && geometry.primary_sidebar.width == 0 && geometry.panel.height == 0 &&
        geometry.status_bar.height == 0 && studio.workbench.bounds(outliner_view).width == 0 &&
        studio.workbench.bounds(add_object_operator).width == 0 && studio.view_bounds.width == check_width,
        "Zen: the editor did not reclaim the hidden regions");
    controller.reset_editor_sizes();
    check(studio.actions.invoke("studio.ui.centered") && studio.preferences.set(&StudioPreferenceValues::zoom, 1.2f),
        "Zen: centered and zoom commands failed");
    draw_once(studio, 1365, 700);
    check(studio.view_bounds.x > 0 && std::abs(studio.view_bounds.width - 900 * studio.frame.scale) < 1 &&
        std::abs(studio.view_bounds.x * 2 + studio.view_bounds.width - 1365) < 1,
        "Centered Layout: unbalanced margins at enlarged zoom");
    draw_once(studio, 700, 500);
    check(studio.view_bounds.x == 0 && studio.view_bounds.width == 700,
        "Centered Layout: margins consumed space in a narrow window");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(!studio.layout_ui.zen && studio.preferences.values().centered_layout, "Zen: Escape did not leave only Zen mode");
    check(controller.editor_sizes().serialize() == sizes.serialize(), "Zen: Escape lost split proportions");
    check(studio.layout.serialize() == saved_layout && geometry.primary_sidebar.width > 0 &&
        geometry.secondary_sidebar.width == 0, "Zen: Escape lost the earlier regions");
    check(studio.timeline.canvas() && studio.timeline.canvas()->element()->IsVisible(true) &&
        studio.content->GetFocusElement() == studio.timeline.canvas()->element(),
        "Zen: Escape did not restore Timeline focus");
    studio.preferences.set(&StudioPreferenceValues::zoom, 1.f);
}

}

void check_layout(Studio& studio) {
    auto& controller = studio.controller;
    auto preferences = std::move(studio.preferences);
    studio.preferences = StudioPreferences({}, studio.actions);
    check(studio.actions.invoke(add_object_operator) && studio.document.size(), "Layout: could not add a cube");
    check_zen_gestures(studio);
    check_layout_shortcuts(studio);
    check_empty_timeline(studio);
    check(studio.actions.invoke("studio.ui.objects") && controller.split_editor(objects_view, SplitDirection::Right),
        "Layout: could not open work across two groups");
    draw_once(studio);
    const auto revision = studio.document.revision();
    const auto undo = studio.undo.state();
    customize(studio);
    check_activity(studio);
    check_panel_and_zen(studio);
    run_from_palette(studio, U"Customize Layout");
    answer(studio, U"Toggle Editor Toolbar");
    answer(studio, U"Toggle Status Bar");
    answer(studio, U"Toggle Panel");
    draw_once(studio);
    const auto& geometry = controller.last_layout();
    check(geometry.panel.height == 0 && geometry.status_bar.height == 0 &&
        std::abs(studio.view_bounds.height - geometry.editor.height) < 1,
        "Customize Layout: the hidden Panel, Toolbar and Status Bar still take space");
    answer(studio, U"Reset Layout");
    draw_once(studio);
    check_title_dock(primary_side_bar_action, "dock_to_right");
    check_title_dock(secondary_side_bar_action, "dock_to_left");
    check_title_dock(panel_toggle_action, "dock_to_bottom");
    check(studio.workbench.quick_pick_open() && !studio.preferences.values().centered_layout && !studio.preferences.values().compact_rail &&
        studio.layout.activity_bar_position() == ActivityBarPosition::Hidden &&
        studio.layout.sidebar_position() == SideBarPosition::Left &&
        studio.layout.panel_position() == PanelPosition::Bottom && studio.layout.panel_alignment() == PanelAlignment::FullWidth &&
        geometry.panel.height > 0 && geometry.status_bar.height > 0 && studio.view_bounds.height < geometry.editor.height &&
        studio.layout.selected(ViewArea::SecondarySideBar) == properties_view && controller.editors().location(viewport_view) &&
        controller.editors().location(objects_view) && controller.editors().is_canonical_two_column() &&
        studio.document.revision() == revision && studio.undo.state() == undo,
        "Reset Layout: host defaults were not restored in Customize Layout or open work was lost");
    studio.workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw_once(studio);
    check(controller.close_editor(objects_view) && studio.actions.invoke(undo_action) &&
        studio.actions.invoke(undo_action), "Layout: could not undo Add Sequence and Add Cube");
    studio.preferences = std::move(preferences);
    controller.request_focus(viewport_view);
    draw_once(studio);
}

} // namespace rmlui_visual::studio_check
