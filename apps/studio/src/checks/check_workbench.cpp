#include "check_harness.hpp"
#include <rmlui_visual/scene_model.hpp>
#include "../studio_table.hpp"
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
#include "../studio_web_bridge.hpp"
#endif

namespace rmlui_visual::studio_check {

void check_title_bar(Studio& studio) {
    auto& workbench = studio.workbench;
    draw(studio);
    const auto scale = studio.frame.scale;
    const auto header = design_metric(content_document(studio), "--size-header") * scale;
    check(std::abs(studio.title_height - header) <= .5f, "Title bar: the bar is not --size-header tall");
    const auto center = workbench.view_header_bounds(command_center_mount);
    check(center.width > 0 && center.y >= 0 && center.y + center.height <= studio.title_height + .5f,
        "Title bar: the command center is not in the title bar");
    check(studio.view_bounds.y >= studio.title_height, "Title bar: the editor area starts inside the title bar");
    const auto view = workbench.bounds(menu_bar_title("view"));
    check(workbench.bounds(menu_bar_title("file")).width > 0 && workbench.bounds(menu_bar_title("edit")).width > 0 &&
        view.width > 0 && view.x + view.width < center.x - 4,
        "Title bar: the menu bar does not show File, Edit and View before the command center");
    for (const char* toggle : {"studio.toggle-primary-side-bar", "studio.toggle-secondary-side-bar"}) {
        check(workbench.bounds(title_bar_control(toggle)).width > 0 && workbench.bounds(toggle).width == 0,
            "Title bar: a side bar toggle is not a title bar layout control only");
        check(shows_icon(title_bar_control(toggle)), "Title bar: a side bar toggle does not show its icon");
    }
#ifdef _WIN32
    check(workbench.bounds(window_close_id).width > 0, "Title bar: the custom title bar has no window controls");
    check(studio.undo.modified(), "Custom close: the document has no unsaved changes");
    const auto before_close = write_project(studio.document);
    click(studio, workbench.bounds(window_close_id));
    check(!glfwWindowShouldClose(studio.window) && studio.prompt.active(),
        "Custom close: unsaved work did not keep the window open and ask to save");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!glfwWindowShouldClose(studio.window) && !studio.prompt.active() &&
        write_project(studio.document) == before_close, "Custom close: cancel changed the document or closed");
#endif
    for (const char* tool : {add_object_operator, "edit.undo", "edit.redo"})
        check(shows_icon(tool), "Title bar: a toolbar button does not show its icon");
    const Position gap{static_cast<int>((view.x + view.width + center.x) / 2), static_cast<int>(header / 2)};
    check(shows(frame_pixel(studio, gap), over(theme_color(studio, "titleBar.activeBackground"),
        theme_color(studio, "editor.background"))), "Title bar: the bar does not paint titleBar.activeBackground");
}

namespace {

void check_command_history(Studio& studio) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    bool enabled = true;
    std::vector<std::string> captured;
    constexpr auto id = "check.inspect";
    actions.add_contextual({id, "Inspect Current Cube", "Review", "Alt+9", "properties", {{"palette"}}},
        [&](const ActionContext& context) { captured.push_back(context.item); },
        [&](const ActionContext&) { return ActionStatus{true, enabled, false, enabled ? "" : "Select a specimen."}; });
    studio.selection.select("cube-1");
    run_from_palette(studio, U"Review properties Alt+9");
    studio.selection.clear();
    studio.open_palette("");
    draw(studio);
    replace_query(studio, U">");
    const auto& rows = studio.picker->search->rows();
    check(!rows.empty() && rows.front().id == id && rows.front().priority > 0 &&
        std::count_if(rows.begin(), rows.end(), [&](const auto& row) { return row.id == id; }) == 1 &&
        std::none_of(rows.begin(), rows.end(), [](const auto& row) { return row.id == "studio.commands"; }) &&
        workbench.quick_pick_bounds(id, QuickPickPart::Separator).height > 0,
        "Palette: the most recent command did not lead Quick Open's commands in a separate group");
    auto* list = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)->GetElementById("quick-pick-results");
    Rml::ElementList headings;
    list->GetElementsByClassName(headings, "quick-pick-separator");
    check(headings.size() == 2 && shown_text(*headings.front()) == "Recently Used" &&
        shown_text(*headings.back()) == "Other Commands", "Palette: duplicated categories or missing history headings");
    const auto bottom = list->GetAbsoluteOffset(Rml::BoxArea::Border).y + list->GetClientHeight();
    bool aligned = false;
    for (int i = 0; i < list->GetNumChildren(); ++i) {
        auto* child = list->GetChild(i);
        if (!child->IsClassSet("quick-pick-row")) continue;
        const auto edge = child->GetAbsoluteOffset(Rml::BoxArea::Border).y + child->GetBox().GetSize(Rml::BoxArea::Border).y;
        if (std::abs(edge - bottom) < .5f) aligned = true;
    }
    check(aligned, "Palette: the initial list clipped its last row");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    check(captured == std::vector<std::string>{"cube-1", ""},
        "Palette: reusing a command retained the previous selection");
    press_key(studio.window, GLFW_KEY_F1);
    draw(studio);
    const auto command = workbench.quick_pick_bounds(id);
    const auto shortcut = workbench.quick_pick_bounds(id, QuickPickPart::Shortcut);
    const auto metric = [&](const char* name) { return design_metric(content_document(studio), name) * studio.frame.scale; };
    const auto inset = metric("--space-3") + metric("--border-width");
    check(std::abs(command.height - metric("--size-row")) <= .5f && shortcut.height > 0 &&
        shortcut.height <= command.height && shortcut.width > shortcut.height &&
        std::abs(shortcut.x + shortcut.width + inset - command.x - command.width) <= .5f,
        "Palette: F1 did not show Alt+9 in a single-line chip at the right of a compact row");
    enabled = false;
    draw(studio);
    check(workbench.quick_pick_bounds(id).height == 0, "Palette: a disabled command remained in history");
    replace_query(studio, U">specimen");
    check(workbench.quick_pick_bounds(id, QuickPickPart::Reason).height > 0 &&
        workbench.quick_pick_bounds(id, QuickPickPart::Separator).height == 0,
        "Palette: unavailable commands could not be found by reason outside history");
    enabled = true;
    replace_query(studio, U">check.inspect");
    check(actions.remove(id), "Palette: could not withdraw the inspection command");
    actions.add({id, "Inspect Current Cube", "Review", "", "", {{"palette"}}},
        [&] { captured.emplace_back("replacement"); });
    draw(studio);
    check(studio.picker->search->rows().empty(), "Palette: an existing result rebound to a replacement command");
    actions.remove(id);
    retype(studio, U">Clear Command History");
    check(!workbench.quick_pick_open() && !actions.status("studio.ui.clear-command-history").visible &&
        captured.size() == 2, "Palette: clearing recorded itself or invoked a stale command");
}

}

void check_ui_navigation(Studio& studio) {
    auto& workbench = studio.workbench;
    auto& controller = studio.controller;
    auto* window = studio.window;
    check(studio.actions.invoke(add_object_operator), "Objects table: Add Cube failed");
    check_command_history(studio);
    studio.selection.clear();
    run_from_palette(studio, U"Objects Table");
    check(controller.editors().active() == objects_view && !workbench.quick_pick_open(),
        "Objects table: Command Palette did not open its editor");
    press_key(window, GLFW_KEY_DOWN);
    draw(studio);
    check(!studio.document.preorder().empty() && studio.selection.primary() == studio.document.preorder().front(),
        "Objects table: the grid's first row did not select its object");
    press_key(window, GLFW_KEY_TAB, GLFW_MOD_SHIFT);
    draw(studio);
    check(studio.accessibility.focused.rfind("host/table/", 0) == 0,
        "Objects table: Shift+Tab from the grid did not reach a header");

    const auto name_header = [&]() {
        const auto& controls = studio.accessibility.controls;
        const auto header = std::find_if(controls.begin(), controls.end(), [](const AccessibleControl& control) {
            return control.id.rfind("host/table/", 0) == 0 && control.name == "Name" && control.focusable;
        });
        check(header != controls.end(), "Objects table: Name has no accessible column header");
        return *header;
    };
    const auto before = name_header();
    check(studio.route_accessibility({AccessibleAction::Focus, before.id, {}}),
        "Objects table: the Name header did not take focus");
    press_key(window, GLFW_KEY_RIGHT);
    draw(studio);
    const auto wider = name_header();
    const auto& controls = studio.accessibility.controls;
    check(studio.accessibility.focused == before.id && wider.bounds.width > before.bounds.width &&
        wider.value != before.value && std::any_of(controls.begin(), controls.end(), [&](const auto& item) {
            return item.live && item.name.find("Name") != std::string::npos &&
                item.name.find(wider.value) != std::string::npos;
        }), "Objects table: resizing did not retain focus, widen the column and announce its width");
    press_key(window, GLFW_KEY_HOME);
    draw(studio);
    check(name_header().value == before.value && studio.accessibility.focused == before.id,
        "Objects table: Home did not restore the width at the same header");

    check(studio.shortcut(GLFW_KEY_W, GLFW_REPEAT, GLFW_MOD_CONTROL) &&
        studio.controller.editors().active() == objects_view,
        "Close Editor: a held shortcut closed another tab");
    press_key(window, GLFW_KEY_P, GLFW_MOD_CONTROL);
    draw(studio);
    check(workbench.quick_pick_bounds(viewport_view).height > 0 && workbench.quick_pick_bounds(undo_action).height == 0,
        "Quick Open: Ctrl+P showed commands instead of open editors");
    press_key(window, GLFW_KEY_ESCAPE);
    draw(studio);
    check(!workbench.quick_pick_open() && studio.accessibility.focused == before.id &&
        studio.controller.editors().active() == objects_view, "Quick Open: Escape lost the invoking table header");
    click(studio, workbench.bounds(command_center_control(CommandCenterAction::QuickOpen)));
    check(workbench.quick_pick_open(), "Quick Open: the command center did not open a picker");
    answer(studio, U"Viewport");
    draw(studio);
    check(controller.editors().active() == viewport_view && studio.content->GetFocusElement() ==
        studio.viewport.view()->element() && !studio.route_accessibility({AccessibleAction::Focus, before.id, {}}),
        "Quick Open: did not transfer focus from the Objects table to the viewport");
    {
        auto& camera = studio.viewport.view()->camera();
        const auto original = camera;
        const auto revision = studio.document.revision();
        const auto selection = studio.selection.objects();
        press_key(window, GLFW_KEY_P, GLFW_MOD_CONTROL);
        draw(studio);
        const auto session = workbench.quick_pick_session();
        workbench.input_quick_pick({{}, U"?@", {QuickPickKey::Accept}});
        draw(studio);
        check(workbench.quick_pick_open() && workbench.quick_pick_session() == session &&
            workbench.quick_pick_query() == "@", "Quick Open: choosing a provider closed the picker or left the old query");
        answer(studio, U"absent-guaranteed-31592");
        check(workbench.quick_pick_open() && studio.selection.objects() == selection && camera == original,
            "Quick Open: an unmatched object query invoked the previous row");
        retype(studio, U":12.25, -3.5 0");
        check(workbench.quick_pick_open() && camera == original, "Go to Location: ignored an extra coordinate");
        retype(studio, U":12.25, -3.5");
        auto expected = original;
        expected.target.x = 12.25;
        expected.target.y = -3.5;
        check(!workbench.quick_pick_open() && camera == expected && studio.selection.objects() == selection,
            "Go to Location: changed depth, orbit, zoom or selection");
        studio.selection.clear();
        press_key(window, GLFW_KEY_O, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
        draw(studio);
        const auto id = studio.document.preorder().front();
        const auto world = object_world_matrix(studio.evaluated, id);
        expected.target = {world[12], world[13], world[14]};
        const std::u32string query(id.begin(), id.end());
        answer(studio, query.c_str());
        check(studio.selection.primary() == id && camera == expected && studio.document.revision() == revision,
            "Go to Object: did not select and center an existing object without editing it");
        camera = original;
    }
    const auto previous_region = [&] {
        press_key(window, GLFW_KEY_F6, GLFW_MOD_SHIFT);
        draw(studio);
    };
    previous_region();
    check(workbench.view_header_focused(command_center_mount), "Shift+F6: did not reach the Command Center");
    press_key(window, GLFW_KEY_F6);
    draw(studio);
    check(!workbench.keyboard_active() && studio.content->GetFocusElement() == studio.viewport.view()->element(),
        "F6: did not reverse Shift+F6 and restore the editor");
    previous_region();
    previous_region();
    check(workbench.status_bar_focused(), "Shift+F6: did not reach the status bar");
    previous_region();
    check(workbench.view_header_focused(), "Shift+F6: did not reach the panel header");
    previous_region();
    check(workbench.view_header_focused("secondary"), "Shift+F6: did not reach the secondary side bar");
    previous_region();
    check(workbench.focused_control() == editor_tab(studio, viewport_view), "Shift+F6: missed the active editor tab");
    previous_region();
    check(workbench.toolbar_focused(), "Shift+F6: did not reach the toolbar");
    previous_region();
    check(workbench.view_header_focused("primary"), "Shift+F6: did not reach the primary side bar");
    previous_region();
    check(!workbench.keyboard_active() && studio.content->GetFocusElement() == studio.viewport.view()->element(),
        "Shift+F6: leaving the primary side bar did not restore the editor");
    check(controller.split_editor(objects_view, SplitDirection::Right),
        "Objects table: could not split the table beside the viewport");
    draw(studio);
    press_key(window, GLFW_KEY_1, GLFW_MOD_CONTROL);
    draw(studio);
    check(controller.editors().active() == viewport_view &&
        studio.route_accessibility({AccessibleAction::Focus, before.id, {}}) &&
        controller.editors().active() == objects_view, "Accessibility: the focused header left the viewport active");
    draw(studio);
    check(studio.accessibility.focused == before.id, "Accessibility: activating a split stole focus from its header");
    press_key(window, GLFW_KEY_W, GLFW_MOD_CONTROL);
    draw(studio);
    check(controller.editors().active() == viewport_view && !controller.editors().location(objects_view),
        "Close Editor: did not close the split that received accessibility focus");

    auto& prefs = studio.preferences;
    check(prefs.edit(SettingScope::User, true, rename_object_operator, "F2").empty(),
        "Shortcuts: could not bind Rename Object");
    press_key(window, GLFW_KEY_F2);
    draw(studio);
    check(studio.prompt.active(), "Shortcuts: Rename Object did not target the selection");
    answer(studio, U"Renamed");
    check(name_of(studio, "cube-1") == "Renamed" && studio.actions.invoke(undo_action) &&
        studio.actions.invoke(undo_action) && studio.document.objects().empty() &&
        prefs.edit(SettingScope::User, true, rename_object_operator, {}).empty(),
        "Shortcuts: rename did not apply to the selected cube as one undoable change");

    auto& layout = studio.layout;
    check(layout.move_container(outliner_view, ViewArea::Panel), "Sidebar: could not move Outliner to the Panel");
    draw(studio);
    const auto unavailable = studio.actions.status(primary_side_bar_action);
    check(!unavailable.enabled && !unavailable.checked && !studio.actions.invoke(primary_side_bar_action) &&
        controller.last_layout().primary_sidebar.width == 0, "Sidebar: the empty region still offered a toggle");
    check(layout.move_container(outliner_view, ViewArea::PrimarySideBar), "Sidebar: could not return Outliner");
    layout.close(outliner_view);
    check(!studio.actions.status(primary_side_bar_action).checked && studio.actions.invoke(primary_side_bar_action) &&
        layout.selected(ViewArea::PrimarySideBar) == outliner_view, "Sidebar: the toggle did not reopen a closed view");
    draw(studio);
}

// 11. Menus. A title opens its menu, which lists the actions on its menubar.* surface. Right moves to the next menu,
// a chosen row runs its action, and a narrow bar collapses its titles into one menu that opens the chosen menu.
void check_menus(Studio& studio, GLFWwindow* window) {
    auto& workbench = studio.workbench;
    const auto& undo = studio.undo;
    const auto pick = [&](const char* id) {
        const auto row = workbench.quick_pick_bounds(id);
        check(row.height > 0, "Menus: the open menu does not show a row it should");
        const auto at = centre_of(row);
        const float x = static_cast<float>(at[0]), y = static_cast<float>(at[1]);
        workbench.input_quick_pick({{x, y, 0, true}});
        workbench.input_quick_pick({{x, y, 0, false, true}});
        draw(studio);
    };

    const auto file = workbench.bounds(menu_bar_title("file"));
    click(studio, file);
    check(workbench.quick_pick_open() && studio.menu && studio.menu->menu == "file" &&
        workbench.quick_pick_bounds("studio.exit").height > 0 && workbench.quick_pick_bounds("edit.undo").height == 0,
        "Menus: clicking File did not open the File menu with Exit");
    QuickPickInput right;
    right.pointer = {file.x + file.width / 2, file.y + file.height / 2};
    right.keys = {QuickPickKey::Right};
    workbench.input_quick_pick(right);
    draw(studio);
    check(studio.menu && studio.menu->menu == "edit" && workbench.quick_pick_bounds("edit.undo").height > 0 &&
        workbench.quick_pick_bounds("edit.redo").height > 0 && workbench.quick_pick_bounds("studio.exit").height == 0,
        "Menus: Right in the File menu did not open the Edit menu with Undo and Redo");
    const std::string undone(undo.undo_label());
    check(!undone.empty(), "Menus: there is no step for the Edit menu to undo");
    pick("edit.undo");
    check(!workbench.quick_pick_open() && !studio.menu && undo.redo_label() == undone,
        "Menus: Undo in the Edit menu did not undo the last step");
    check(studio.actions.invoke("edit.redo") && undo.undo_label() == undone,
        "Menus: redo after the menu's undo failed");

    // The View menu's side bar toggles are checked while their side bars show, and the title bar's layout control
    // toggles the same side bar.
    click(studio, workbench.bounds(menu_bar_title("view")));
    const auto toggle = studio.actions.describe("studio.toggle-primary-side-bar");
    check(studio.menu && studio.menu->menu == "view" && workbench.quick_pick_bounds("studio.commands").height > 0 &&
        toggle && toggle->status.checked, "Menus: the View menu does not list its actions with the side bar checked");
    pick("studio.toggle-primary-side-bar");
    draw(studio);
    check(studio.layout.collapsed(ViewArea::PrimarySideBar) &&
        workbench.collection_bounds(outliner_view).width == 0,
        "Menus: Toggle Primary Side Bar in the View menu did not hide the Outliner");
    click(studio, workbench.bounds(title_bar_control("studio.toggle-primary-side-bar")));
    draw(studio);
    check(!studio.layout.collapsed(ViewArea::PrimarySideBar) && workbench.collection_bounds(outliner_view).width > 0,
        "Menus: the title bar's side bar toggle did not show the Outliner again");

    // The View menu opens the Command Palette in its place.
    click(studio, workbench.bounds(menu_bar_title("view")));
    pick("studio.commands");
    check(workbench.quick_pick_open() && !studio.menu && workbench.quick_pick_bounds("edit.undo").height > 0,
        "Menus: Command Palette in the View menu did not open the Command Palette");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open(), "Menus: Escape did not close the Command Palette");

    // Exit asks about the unsaved changes first, and Don't Save asks the window to close.
    check(studio.undo.modified(), "Menus: the document has no unsaved changes");
    click(studio, workbench.bounds(menu_bar_title("file")));
    pick("studio.exit");
    check(!glfwWindowShouldClose(window) && studio.prompt.active(), "Menus: Exit with unsaved changes did not ask");
    pick("Don't Save");
    check(glfwWindowShouldClose(window), "Menus: Don't Save did not ask the window to close");
    glfwSetWindowShouldClose(window, GLFW_FALSE);

    // A narrow bar collapses the titles into one menu, which opens the chosen menu in its place.
    constexpr int narrow = 400;
    draw(studio, narrow, check_height);
    const auto collapsed = workbench.bounds(application_menu_id);
    check(collapsed.width > 0 && workbench.bounds(menu_bar_title("file")).width == 0,
        "Menus: a narrow title bar did not collapse its menu titles");
    Input pointer{collapsed.x + collapsed.width / 2, collapsed.y + collapsed.height / 2};
    pointer.down = true;
    workbench.input(pointer, &studio.layout);
    draw(studio, narrow, check_height);
    pointer.down = false;
    pointer.up = true;
    workbench.input(pointer, &studio.layout);
    draw(studio, narrow, check_height);
    check(studio.menu && studio.menu->surface == menu_bar_surface && workbench.quick_pick_bounds("edit").height > 0,
        "Menus: the collapsed menu does not list the menus");
    const auto edit = centre_of(workbench.quick_pick_bounds("edit"));
    const float x = static_cast<float>(edit[0]), y = static_cast<float>(edit[1]);
    workbench.input_quick_pick({{x, y, 0, true}});
    workbench.input_quick_pick({{x, y, 0, false, true}});
    draw(studio, narrow, check_height);
    check(studio.menu && studio.menu->menu == "edit" && workbench.quick_pick_bounds("edit.undo").height > 0,
        "Menus: choosing Edit in the collapsed menu did not open the Edit menu");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu, "Menus: Escape did not close the Edit menu");
    expect_settles(studio, "Menus: the studio did not idle after the menu bar's menus closed");
}

// The opaque color of a content pane's pixel well inside the pane that holds an element, away from its text.
void check_theme(Studio& studio) {
    auto& workbench = studio.workbench;
    const auto outliner = workbench.collection_bounds(outliner_view);
    click(studio, outliner.x + 20, outliner.y + 12);
    draw(studio);
    check(visible_field(studio, "inspector-name", "Box"), "Theme: selecting cube-1 did not show its fields");
    const auto expect = [&](const char* when) {
        const auto pane = over(theme_color(studio, "sideBar.background"), theme_color(studio, "editor.background"));
        auto* name = field(studio, "inspector-name");
        check(name != nullptr, "Theme: the Properties pane has no name field");
        check(shows(pane_pixel(studio, *name), pane), when);
        const auto offset = name->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto height = name->GetBox().GetSize(Rml::BoxArea::Border).y;
        const Position inside{static_cast<int>(offset.x + 2), static_cast<int>(offset.y + height / 2)};
        check(shows(frame_pixel(studio, inside), over(theme_color(studio, "input.background"), pane)), when);
        // The viewport clears to editor.background, so a corner texel away from the cube shows it.
        check(shows(frame_pixel(studio, composited(studio, {2, 2})), theme_color(studio, "editor.background")),
            "Theme: the viewport does not clear to editor.background");
    };
    // The content document's body carries VS Code's theme-type class, as the workbench's does, so module sheets can
    // scope rules by theme type.
    const auto theme_class = [&](const char* type) {
        auto& body = content_document(studio);
        int set = 0;
        for (const char* name : {"vs", "vs-dark", "hc-black", "hc-light"}) set += body.IsClassSet(name) ? 1 : 0;
        return set == 1 && body.IsClassSet(type);
    };
    expect("Theme: the Properties pane or its field does not paint the dark theme's colors");
    check(theme_class("vs-dark"), "Theme: the content body does not carry vs-dark alone in the dark theme");
    const auto dark = theme_color(studio, "sideBar.background");
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    ColorTheme published;
    check(update_studio_web_theme(published, workbench), "Web theme: the initial colors were missing");
    studio.preferences.set(&StudioPreferenceValues::density, "compact");
    draw(studio);
    check(!update_studio_web_theme(published, workbench),
        "Web theme: changing only native density reset the browser's live theme");
    studio.preferences.set(&StudioPreferenceValues::density, "default");
    draw(studio);
#endif
    studio.preferences.set(&StudioPreferenceValues::theme, "dark-plus");
    draw(studio);
    check(workbench.theme_label() == "Dark+" && theme_class("vs-dark"), "Theme: Dark+ was not selected");
    expect("Theme: the visible content did not follow a dark-to-dark switch");
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    check(update_studio_web_theme(published, workbench) && published.label == "Dark+" &&
        published.colors.at("editor.background") == theme_color(studio, "editor.background"),
        "Web theme: same-mode changes lost their label or resolved colors");
#endif
    studio.preferences.set(&StudioPreferenceValues::theme, "visual-studio-dark");
    draw(studio);
    check(workbench.theme_label() == "Dark (Visual Studio)", "Theme: identical colors hid a distinct selection");
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    check(update_studio_web_theme(published, workbench) && published.label == "Dark (Visual Studio)",
        "Web theme: an identical palette retained the old selection's name");
#endif
    studio.preferences.edit(SettingScope::User, false, theme_setting, {});
    draw(studio);
    studio.frame.light = true;
    check(studio.frame_needed(), "Theme: a theme change did not ask for a frame");
    draw(studio);
    check(theme_color(studio, "sideBar.background") != dark, "Theme: the light theme has the dark side bar color");
    expect("Theme: the Properties pane or its field did not follow the light theme");
    check(theme_class("vs"), "Theme: the content body does not carry vs alone in the light theme");
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    check(update_studio_web_theme(published, workbench) && published.type == ColorThemeType::Light &&
        published.colors.at("sideBar.background") == theme_color(studio, "sideBar.background"),
        "Web theme: the browser did not receive the changed sidebar color");
#endif
    studio.frame.contrast = ContrastColors{0x000000, 0xffffff, 0x1aebff, 0x000000, 0x3ff23f};
    draw(studio);
    check(theme_class("hc-black") && workbench.theme_label() == builtin_color_theme(BuiltinTheme::HighContrastDark).label,
        "Theme: a dark system contrast palette did not override the light theme and its label");
    studio.frame.contrast.reset();
    studio.frame.light = false;
    draw(studio);
    expect("Theme: the Properties pane or its field did not return to the dark theme");
    check(theme_class("vs-dark"), "Theme: the content body does not carry vs-dark again");
}

// The Outliner row with an accessible label, or null.
void check_anchor_after_undo(Studio& studio) {
    using Objects = std::vector<std::string>;
    add_four_cubes(studio, "Pruned anchor: the document did not hold cube-1 to cube-4");
    click_row(studio, outliner_bounds(studio, "cube-1"));
    click_row(studio, outliner_bounds(studio, "cube-4"), false, true);
    check(studio.selection.objects() == Objects{"cube-1", "cube-2", "cube-3", "cube-4"},
        "Pruned anchor: the Shift+click did not select cube-1 to cube-4");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, GLFW_MOD_CONTROL) && !studio.document.contains("cube-4") &&
        studio.selection.objects() == Objects{"cube-1", "cube-2", "cube-3"},
        "Pruned anchor: Ctrl+Z did not remove cube-4 from the document and the selection");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(studio.selection.objects() == Objects{"cube-1", "cube-2"} && studio.selection.primary() == "cube-2",
        "Pruned anchor: a Shift+click after an undo did not range from the anchor cube-1");
}

// A Ctrl+click moves the anchor to the row it deselects, which a Delete of the selection leaves in the document.
void check_anchor_after_delete(Studio& studio) {
    using Objects = std::vector<std::string>;
    add_four_cubes(studio, "Pruned anchor: the document did not hold cube-1 to cube-4 again");
    click_row(studio, outliner_bounds(studio, "cube-1"));
    click_row(studio, outliner_bounds(studio, "cube-3"), false, true);
    click_row(studio, outliner_bounds(studio, "cube-2"), true);
    check(studio.selection.objects() == Objects{"cube-1", "cube-3"},
        "Pruned anchor: the Ctrl+click did not leave cube-1 and cube-3 selected");
    check(studio.actions.invoke(delete_object_operator) && studio.selection.empty() &&
        studio.document.objects() == Objects{"cube-2", "cube-4"}, "Pruned anchor: Delete did not empty the selection");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-4"), false, true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-4"} && studio.selection.primary() == "cube-4",
        "Pruned anchor: a Shift+click after a delete did not range from the anchor cube-2");
}

// Foreign ID. A host may select an ID the document never held. Only a change that removes an object prunes the
// selection and the Outliner's copy of it, and only of the objects it removed, so the two stay equal across a transform
// change and across a removal of another object, and a Shift+click still ranges from the anchor rather than from the
// primary.
void check_anchor_with_a_foreign_id(Studio& studio) {
    using Objects = std::vector<std::string>;
    add_four_cubes(studio, "Foreign ID: the document did not hold cube-1 to cube-4");
    // The anchor goes to cube-2, which the last Ctrl+click deselects, so the primary is cube-1.
    const auto anchor_on_cube_2 = [&](const char* failure) {
        studio.selection.replace({"ghost"});
        draw(studio);
        click_row(studio, outliner_bounds(studio, "cube-1"), true);
        click_row(studio, outliner_bounds(studio, "cube-2"), true);
        click_row(studio, outliner_bounds(studio, "cube-2"), true);
        check(studio.selection.objects() == Objects{"ghost", "cube-1"} && studio.selection.primary() == "cube-1",
            failure);
    };
    anchor_on_cube_2("Foreign ID: the Ctrl+clicks did not leave ghost and cube-1 selected");
    Transform moved;
    moved.translation.x = 3;
    check(bool(studio.operators.run(set_transform_operator,
            {{"object", std::string("cube-3")}, {"transform", moved}})) &&
        studio.selection.objects() == Objects{"ghost", "cube-1"},
        "Foreign ID: the transform change did not run or pruned the selection");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-4"), false, true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-3", "cube-4"},
        "Foreign ID: a Shift+click after a transform change did not range from the anchor cube-2");
    anchor_on_cube_2("Foreign ID: the Ctrl+clicks did not leave ghost and cube-1 selected again");
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-4")}})) &&
        studio.selection.objects() == Objects{"ghost", "cube-1"},
        "Foreign ID: the removal of cube-4 did not run or pruned more than the removed objects");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-3"), false, true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-3"},
        "Foreign ID: a Shift+click after a removal did not range from the anchor cube-2");
}

// Unchanged selection. A selection changed and changed back between frames selects what the form shows, so a focused
// draft stays in its field uncommitted.
void check_unchanged_selection_keeps_the_draft(Studio& studio) {
    add_four_cubes(studio, "Unchanged selection: the document did not hold cube-1 to cube-4");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Unchanged selection: Location X did not take focus");
    location->SetValue("5");
    const auto state = studio.undo.state();
    const auto before = transform_of(studio, "cube-1");
    studio.selection.clear();
    studio.selection.add("cube-1");
    draw(studio);
    auto* focused = content_document(studio).GetContext()->GetFocusElement();
    check(field(studio, "inspector-location-x") == location && focused == location && location->GetValue() == "5",
        "Unchanged selection: the pane rebuilt the form or dropped the focused draft");
    check(studio.undo.state() == state && transform_of(studio, "cube-1") == before,
        "Unchanged selection: the pane committed the draft");
    location->SetValue(draft_of(studio, "cube-1", "inspector-location-x"));
    location->Blur();
    draw(studio);
    check(studio.undo.state() == state, "Unchanged selection: the blur of the restored text committed it");
}

void check_prompt(Studio& studio, std::vector<std::string>& logged) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) &&
        actions.invoke(add_object_operator) && document.objects() == std::vector<std::string>{"cube-1"},
        "Prompt: the document does not hold cube-1 alone");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-1"));
    check(studio.selection.primary() == "cube-1", "Prompt: the click did not select cube-1");

    // Rename Object asks for the name, and Enter renames cube-1.
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active() && workbench.quick_pick_open() && workbench.quick_pick_bounds("accept").height > 0,
        "Prompt: Rename Object from the palette did not ask for the name");
    answer(studio, U"Box");
    check(name_of(studio, "cube-1") == "Box" && undo.undo_label() == "Rename Object" && !studio.prompt.active() &&
        !workbench.quick_pick_open(), "Prompt: the answer did not rename cube-1 as one step");
    draw(studio);
    check(outliner_row("Box, cube") != nullptr, "Prompt: the Outliner does not show Box");

    // Set Color asks for the color, and the cube draws red once it is no longer selected.
    run_from_palette(studio, U"Set Color");
    answer(studio, U"#FF0000");
    check(undo.undo_label() == "Set Color" && !studio.prompt.active(), "Prompt: Set Color did not run");
    check(actions.invoke(clear_selection_action), "Prompt: Clear Selection did not run");
    draw(studio);
    draw(studio);
    auto* view = studio.viewport.view();
    check(view != nullptr, "Prompt: the viewport has no view");
    const auto centre = project(*view, transform_of(studio, "cube-1").translation);
    const auto pixel = read(studio, view->texture(), centre);
    check(inside(*view, centre) && pixel[0] > pixel[1] + 30 && pixel[0] > pixel[2] + 30,
        "Prompt: the viewport does not draw cube-1 red");

    // Escape on the question runs nothing.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    const auto state = undo.state();
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active(), "Prompt: Rename Object did not ask again");
    workbench.input_quick_pick({{}, U"Crate"});
    draw(studio);
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && undo.state() == state &&
        undo.undo_label() == "Set Color" && name_of(studio, "cube-1") == "Box",
        "Prompt: Escape on the question ran the operator or changed the undo label");

    // Another picker that opens over the question drops the prompt, and the palette shows its commands.
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active(), "Prompt: Rename Object did not ask again");
    studio.open_palette();
    draw(studio);
    check(!studio.prompt.active() && workbench.quick_pick_open() &&
        workbench.quick_pick_bounds(add_object_operator).height > 0,
        "Prompt: the Command Palette that replaced the question does not show its commands");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open() && undo.state() == state, "Prompt: the replaced question ran");

    // A replaced document ends the prompt and closes its question.
    run_from_palette(studio, U"Rename Object");
    Document reopened(studio.document);
    studio.document.replace(std::move(reopened));
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && name_of(studio, "cube-1") == "Box",
        "Prompt: a replace did not end the prompt and close its question");

    // A target removed while the question is open makes the run refuse, and the alert shows the reason until a click
    // dismisses it.
    run_from_palette(studio, U"Rename Object");
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-1")}})),
        "Prompt: cube-1 was not deleted");
    answer(studio, U"Crate");
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && shows_alert(studio, "Select an object."),
        "Prompt: the refused run did not show its reason in the status bar");
    click(studio, workbench.bounds(status_control_id("studio.alert")));
    draw(studio);
    check(studio.alert.empty() && workbench.bounds(status_control_id("studio.alert")).width == 0,
        "Prompt: a click did not dismiss the alert");
    check(actions.invoke("edit.undo") && document.contains("cube-1"), "Prompt: undo did not restore cube-1");

    // An operator that throws from the palette is a refusal with the exception's message, and the studio goes on.
    studio.operators.add({"check.throw", "Throw in the Check", "Check", "", "", {{"palette", 9, 0}}},
        [](const Document&, const OperatorParams&, const ActionContext&) -> Change {
            throw std::runtime_error("The check operator failed");
        });
    run_from_palette(studio, U"Throw in the Check");
    draw(studio);
    studio.operators.remove("check.throw");
    check(shows_alert(studio, "The check operator failed."), "Prompt: the exception did not show as the alert");
    expect_logged(logged, "A command failed: The check operator failed", "Prompt: the exception was not logged");

    // An operator whose poll throws shows as unavailable, and the frames that ask for its status log nothing. A run
    // that finds it unavailable shows the reason and logs the poll's message once.
    bool poll_throws = true;
    studio.operators.add({"check.poll", "Poll in the Check", "Check", "", "", {{"palette", 9, 1}}},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); },
        [&poll_throws](const Document&, const OperatorParams&, const ActionContext&) -> ActionStatus {
            if (poll_throws) throw std::runtime_error("The check poll failed");
            return {};
        });
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Prompt: Ctrl+Shift+P did not open the Command Palette");
    workbench.input_quick_pick({{}, U"Poll in the Check"});
    for (int i = 0; i < 3; ++i) draw(studio);
    const auto unavailable = studio.actions.status("check.poll");
    check(logged.empty() && !unavailable.enabled && unavailable.disabled_reason == "The operator is not available.",
        "Prompt: a throwing poll was not unavailable, or its frames logged it");
    poll_throws = false;
    draw(studio);
    // The poll throws again between the frame that showed the row enabled and the run.
    poll_throws = true;
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    draw(studio);
    studio.operators.remove("check.poll");
    check(shows_alert(studio, "The operator is not available."), "Prompt: the throwing poll did not show as the alert");
    expect_logged(logged, "A command failed: The check poll failed", "Prompt: the poll's exception was not logged once");

    // A rejected Properties draft shows its reason in the same alert, and an edit that applies outdates it.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    check(studio.selection.primary() == "cube-1", "Prompt: the click did not select cube-1 again");
    // The pane builds the form for the new selection in the frame after the click.
    draw(studio);
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x != nullptr, "Prompt: the Properties pane has no Location X field");
    press_enter(*location_x, "abc");
    draw(studio);
    draw(studio);
    check(shows_alert(studio, "Enter a finite number."), "Prompt: the rejected draft did not show its reason");
    location_x = field(studio, "inspector-location-x");
    press_enter(*location_x, "0.5");
    draw(studio);
    draw(studio);
    check(transform_of(studio, "cube-1").translation.x == 0.5 && studio.alert.empty() &&
        workbench.bounds(status_control_id("studio.alert")).width == 0,
        "Prompt: an applied commit did not dismiss the alert");
}

// The ID of an editor view's tab in the group that holds it, or empty.
void check_editor_tab(Studio& studio, GLFWwindow* window) {
    auto& workbench = studio.workbench;
    const auto& controller = studio.controller;
    draw(studio);
    auto* first = studio.viewport.view();
    const auto cube = transform_of(studio, "cube-1").translation;
    const auto tab = workbench.bounds(editor_tab(studio, viewport_view));
    auto* tab_element = workbench_document().GetElementById(editor_tab(studio, viewport_view));
    check(tab.width > 0 && tab.height > 0 && tab_element &&
        tab_element->GetInnerRML().find("Viewport") != std::string::npos,
        "Editor tab: the editor area shows no Viewport tab");
    check(first->element()->GetAbsoluteTop() >= tab.y + tab.height - .5f &&
        first->texture_width() == std::lround(studio.view_bounds.width),
        "Editor tab: the view is not the whole editor area below its tab");

    // The tab menu survives a frame without the palette over it, and its Split Right copies the view.
    context_click(studio, tab);
    check(controller.editor_menu_open() && workbench.quick_pick_bounds("split-right").height > 0,
        "Editor tab: the tab's context menu did not open with Split Right");
    draw(studio);
    check(controller.editor_menu_open() && workbench.quick_pick_bounds("split-right").height > 0 &&
        workbench.quick_pick_bounds(add_object_operator).height == 0,
        "Editor tab: the tab menu did not survive a frame, or the palette was placed over it");
    expect_settles(studio, "Editor tab: the studio did not idle with the tab menu open");
    choose(studio, "split-right");
    draw(studio);
    const auto views = studio.viewport.views();
    check(!controller.editor_menu_open() && !workbench.quick_pick_open() && views.size() == 2 &&
        views.front() == first && controller.editors().active_groups().size() == 2,
        "Editor tab: Split Right did not copy the viewport into a second group");
    auto& copy = *views.back();
    const auto left = workbench.bounds(editor_tab(studio, viewport_view));
    const auto right = workbench.bounds(editor_tab(studio, "viewport.2"));
    check(left.width > 0 && right.width > 0 && right.x >= left.x + left.width && std::abs(right.y - left.y) < 1 &&
        composited(copy, {0, 0})[0] >= composited(*first, {0, 0})[0] + first->texture_width(),
        "Editor tab: the two tabs and their views are not side by side");
    check(shows_object_at(studio, *first, cube) && shows_object_at(studio, copy, cube),
        "Editor tab: the two views do not both show the cube");
    expect_settles(studio, "Editor tab: the studio did not idle with two split views");

    // A drag in the right view orbits its camera alone and leaves the left view's pixels unchanged.
    const auto camera = first->camera();
    const auto left_pixels = shown_pixels(studio, *first), right_pixels = shown_pixels(studio, copy);
    const auto from = composited(copy, {copy.texture_width() / 2, copy.texture_height() / 2});
    Rml::Dictionary parameters;
    parameters["mouse_x"] = from[0];
    parameters["mouse_y"] = from[1];
    copy.element()->DispatchEvent("dragstart", parameters);
    parameters["mouse_x"] = from[0] + 60;
    copy.element()->DispatchEvent("drag", parameters);
    copy.element()->DispatchEvent("dragend", parameters);
    draw(studio);
    check(first->camera() == camera && copy.camera() != camera && shown_pixels(studio, *first) == left_pixels &&
        shown_pixels(studio, copy) != right_pixels,
        "Editor tab: a drag in the right view changed the left view, or did not orbit the right one");

    // Split Right focused the copy's surface, so the window's keys reach it alone. An armed box disarms when its view
    // loses focus.
    const auto key = glfwSetKeyCallback(window, nullptr);
    glfwSetKeyCallback(window, key);
    const auto press = [&](int code) {
        key(window, code, 0, GLFW_PRESS, 0);
        key(window, code, 0, GLFW_RELEASE, 0);
    };
    check(key && studio.content->GetFocusElement() == copy.element(), "Editor tab: Split Right did not focus the copy");
    press_key(window, GLFW_KEY_TAB, GLFW_MOD_SHIFT);
    check(studio.content->GetFocusElement() == first->element(), "Editor tab: Shift+Tab did not reach the first viewport");
    check(controller.editors().active() == viewport_view,
        "Editor tab: reverse tabbing into the first viewport did not activate its split");
    press(GLFW_KEY_TAB);
    check(studio.content->GetFocusElement() == copy.element(), "Editor tab: Tab did not reach the second viewport");
    check(controller.editors().active() == "viewport.2",
        "Editor tab: tabbing into the second viewport left the other split active");
    const auto turned = copy.camera();
    press(GLFW_KEY_LEFT);
    press(GLFW_KEY_B);
    check(first->camera() == camera && copy.camera() != turned && copy.element()->IsClassSet("box-select") &&
        !first->element()->IsClassSet("box-select"), "Editor tab: a key acted on the view without focus");
    press(GLFW_KEY_ESCAPE);
    check(!copy.element()->IsClassSet("box-select"), "Editor tab: Escape did not disarm the focused view");
    press(GLFW_KEY_B);
    draw(studio);

    // A click on the left tab selects it and focuses its view's surface, which disarms the copy's box, and an arrow
    // key then orbits the left view.
    click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    draw(studio);
    check(controller.editors().active() == viewport_view && studio.content->GetFocusElement() == first->element() &&
        !copy.element()->IsClassSet("box-select"),
        "Editor tab: a click on the Viewport tab did not select it and focus its view, or left the copy armed");
    press(GLFW_KEY_RIGHT);
    check(first->camera() != camera, "Editor tab: an arrow key after the tab click did not orbit the left view");
    first->camera() = camera;
    draw(studio);

    // A frame that does not present the editors closes the tab menu that the controller holds.
    context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    check(controller.editor_menu_open(), "Editor tab: the tab menu did not open again");
    studio.present_editors = false;
    draw(studio);
    draw(studio);
    studio.present_editors = true;
    check(!controller.editor_menu_open() && !workbench.quick_pick_open() && !first->shown() && !copy.shown(),
        "Editor tab: frames without the editors kept the tab menu or showed a view");
    draw(studio);
    check(first->shown() && copy.shown(), "Editor tab: the views did not show again with the editors");

    // Closing the copy from its tab menu destroys it, and the first view fills the editor area again.
    context_click(studio, workbench.bounds(editor_tab(studio, "viewport.2")));
    choose(studio, "close");
    draw(studio);
    check(studio.viewport.views() == std::vector<ViewportView*>{first} &&
        controller.editors().active_groups().size() == 1 && editor_tab(studio, "viewport.2").empty() &&
        first->texture_width() == std::lround(studio.view_bounds.width) && shows_object_at(studio, *first, cube),
        "Editor tab: closing the copy did not restore one view at full width");
    expect_settles(studio, "Editor tab: the studio did not idle after the tab menu closed the copy");

    // Closing the last Viewport tab empties the editor area, and Viewport in the View menu opens it again.
    context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    choose(studio, "close");
    draw(studio);
    check(editor_tab(studio, viewport_view).empty() && !first->shown() && studio.viewport.views().size() == 1,
        "Editor tab: closing the Viewport tab did not empty the editor area");
    click(studio, workbench.bounds(menu_bar_title("view")));
    choose(studio, "studio.viewport");
    draw(studio);
    check(!editor_tab(studio, viewport_view).empty() && first->shown() &&
        studio.content->GetFocusElement() == first->element() && shows_object_at(studio, *first, cube),
        "Editor tab: Viewport in the View menu did not bring the viewport back, focused and drawn");

    // The editor tabs are part of what a frame shows, so a tab closed between frames asks for the frame that shows the
    // editor area without it.
    expect_settles(studio, "Editor tab: the studio did not idle with the viewport back");
    check(studio.controller.close_editor(viewport_view) && studio.frame_needed(),
        "Editor tab: closing the Viewport tab between frames did not ask for a frame");
    draw(studio);
    check(!first->shown(), "Editor tab: the frame after the tab closed still shows the viewport");
    check(studio.actions.invoke("studio.viewport"), "Editor tab: Viewport did not run");
    expect_settles(studio, "Editor tab: the studio did not idle after the viewport came back");
    check(first->shown(), "Editor tab: Viewport did not bring the closed tab back");
}

// 14. Failures. An exception from an operator or a document listener never reaches the frame loop or RmlUi's and
// GLFW's callbacks: the toolbar, the shortcuts, the status bar's last-operator item, the Properties pane, the
// Outliner's Add Cube, a Ctrl+drag and Split Right show it as the alert, which says when the change was made and the
// undo history cleared, and the exception's message goes to the log as an error. The alert shows a reason's $( as text.
void check_failures(Studio& studio, std::vector<std::string>& logged) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const std::string made = " The change was made, and the undo history was cleared.";
    const std::string listener = "The check listener failed";
    const std::string failed = "A command failed: " + listener;
    const auto rejecting = [&] {
        return document.subscribe([](const DocumentChange&) { throw std::runtime_error("The check listener failed"); });
    };
    studio.alert.clear();
    draw(studio);

    // The toolbar's Add Cube.
    const auto before = document.objects().size();
    auto token = rejecting();
    click(studio, workbench.bounds(add_object_operator));
    document.unsubscribe(token);
    draw(studio);
    check(document.objects().size() == before + 1 && !undo.can_undo() && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw after the toolbar's Add Cube did not show as the alert");
    expect_logged(logged, failed, "Failures: the toolbar's exception was not logged");

    // Ctrl+Z.
    check(actions.invoke(add_object_operator) && undo.can_undo(), "Failures: Add Cube did not run");
    token = rejecting();
    const bool handled = studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, GLFW_MOD_CONTROL);
    document.unsubscribe(token);
    draw(studio);
    check(handled && !undo.can_undo() && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw during Ctrl+Z did not show as the alert");
    expect_logged(logged, failed, "Failures: the exception of Ctrl+Z was not logged");

    // The status bar's last-operator item.
    check(actions.invoke(add_object_operator) && undo.can_undo(), "Failures: Add Cube did not run again");
    draw(studio);
    token = rejecting();
    click(studio, workbench.bounds(status_control_id("studio.last-operator")));
    document.unsubscribe(token);
    draw(studio);
    check(!undo.can_undo() && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw during the status bar's undo did not show as the alert");
    expect_logged(logged, failed, "Failures: the status bar's exception was not logged");

    // The Properties pane catches what is not a std::exception too.
    const auto object = document.objects().front();
    studio.selection.select(object);
    draw(studio);
    auto* location = field(studio, "inspector-location-z");
    check(location != nullptr, "Failures: the Properties pane has no Location Z field");
    token = document.subscribe([](const DocumentChange&) { throw 7; });
    press_enter(*location, "0.25");
    document.unsubscribe(token);
    draw(studio);
    draw(studio);
    check(transform_of(studio, object).translation.z == .25 && shows_alert(studio, "The command failed." + made),
        "Failures: a listener that threw during a Properties commit did not show as the alert");
    expect_logged(logged, "A command failed: An exception that is not a std::exception",
        "Failures: the Properties pane's exception was not logged");

    // Two failed commits before a frame both reach the log, and the alert shows each in turn.
    int failures = 0;
    token = document.subscribe([&failures](const DocumentChange&) {
        throw std::runtime_error(++failures == 1 ? "The first commit failed" : "The second commit failed");
    });
    auto* location_x = field(studio, "inspector-location-x");
    location = field(studio, "inspector-location-y");
    check(location_x && location, "Failures: the Properties pane has no Location X or Y field");
    press_enter(*location_x, "1.5");
    press_enter(*location, "1.75");
    document.unsubscribe(token);
    // Each frame takes one refusal after placing the status bar, which shows it in the frame after.
    const auto shown_alert = [&] {
        auto* item = workbench_document().GetElementById(status_control_id("studio.alert"));
        return item ? shown_text(*item) : std::string();
    };
    draw(studio);
    check(failures == 2 && studio.alert == "The first commit failed." + made && studio.frame_needed(),
        "Failures: the first of two failed commits was not taken, or did not ask for a frame");
    draw(studio);
    check(shown_alert().find("The first commit failed.") != std::string::npos &&
        studio.alert == "The second commit failed." + made && studio.frame_needed(),
        "Failures: the first of two failed commits did not show as the alert, or the second did not follow");
    draw(studio);
    check(shows_alert(studio, "The second commit failed." + made) &&
        shown_alert().find("The second commit failed.") != std::string::npos && !studio.frame_needed(),
        "Failures: the second of two failed commits did not show as the alert");
    expect_idle(studio, "Failures: the studio did not idle once the alerts settled");
    expect_logged(logged, std::vector<std::string>{"A command failed: The first commit failed",
        "A command failed: The second commit failed"}, "Failures: the two failed commits were not both logged");

    // A Ctrl+drag commits inside RmlUi's event dispatch. The failed commit ends the drag, which alerts once.
    auto* view = studio.viewport.view();
    const auto start = transform_of(studio, object).translation;
    const auto at = project(*view, start);
    check(inside(*view, at), "Failures: the selected object is not in the view");
    token = rejecting();
    try {
        ctrl_drag(*view->element(), composited(*view, at), 90);
    } catch (const std::exception&) {
        document.unsubscribe(token);
        check(false, "Failures: a listener's exception left the viewport's event dispatch");
    }
    document.unsubscribe(token);
    // The frame after the drag takes the refusal after placing the status bar, so it asks for the frame that shows it.
    draw(studio);
    check(studio.frame_needed(), "Failures: the alert of a Ctrl+drag did not ask for the frame that shows it");
    draw(studio);
    check(transform_of(studio, object).translation != start && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw during a Ctrl+drag did not show as the alert");
    expect_logged(logged, failed, "Failures: the Ctrl+drag's exception was not logged");
    check(std::find(logged.begin(), logged.end(), failed) == logged.end(),
        "Failures: the ended Ctrl+drag failed again on a later move");
    expect_settles(studio, "Failures: the studio did not idle with the Ctrl+drag's alert");

    // The Outliner's Add Cube, which its empty state offers.
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) && document.objects().empty(),
        "Failures: deleting every object did not empty the document");
    draw(studio);
    token = rejecting();
    click(studio, workbench.bounds(collection_empty_action_id(outliner_view, outliner_view)));
    document.unsubscribe(token);
    draw(studio);
    check(document.objects().size() == 1 && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw after the Outliner's Add Cube did not show as the alert");
    expect_logged(logged, failed, "Failures: the Outliner's exception was not logged");

    // A Split Right whose copy cannot mount is refused, with the alert and the log.
    auto* panes = studio.context.content;
    constexpr auto missing_id = "check-missing-row";
    bool threw = false, restored = false;
    try {
        with_unmounted_content(studio, [&] {
            context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
            choose(studio, missing_id);
        });
    } catch (const std::runtime_error& error) {
        threw = std::string_view(error.what()) == missing_quick_pick_row(missing_id);
        restored = studio.context.content == panes;
    }
    studio.context.content = panes;
    check(threw && restored, "Failed split: an exception left the content parent pointing at a destroyed substitute");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    with_unmounted_content(studio, [&] {
        context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
        choose(studio, "split-right");
    });
    draw(studio);
    check(studio.viewport.views().size() == 1 && studio.controller.editors().active_groups().size() == 1 &&
        shows_alert(studio, "The view could not be copied."), "Failures: a failed Split Right did not show the alert");
    expect_logged(logged, "A command failed: The viewport view cannot mount under its parent: viewport.2",
        "Failures: the failed Split Right was not logged");

    // A reason's $( shows as text, after the one warning icon.
    studio.operators.add({"check.refuse", "Refuse in the Check", "Check", "", "", {{"palette", 9, 0}}},
        [](const Document&, const OperatorParams&, const ActionContext&) -> Change {
            throw std::runtime_error("The name $(add) is taken");
        });
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Failures: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, U"Refuse in the Check"});
    draw(studio);
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    studio.operators.remove("check.refuse");
    draw(studio);
    expect_logged(logged, "A command failed: The name $(add) is taken",
        "Failures: the refusing operator was not logged");
    auto* item = workbench_document().GetElementById(status_control_id("studio.alert"));
    Rml::ElementList icons;
    if (item) item->GetElementsByClassName(icons, "icon");
    // The escaped form shows "$(add)" after "name ", where an icon or a stray backslash would differ.
    check(shows_alert(studio, "The name $(add) is taken.") && item && icons.size() == 1 &&
        shown_text(*item).find("The name $(add) is taken.") != std::string::npos,
        "Failures: the alert did not show the reason's $( as text after the one warning icon");
    studio.alert.clear();
    draw(studio);
    expect_settles(studio, "Failures: the studio did not idle after the alert was dismissed");
}

// Whether the loop would wait at most until the next caret blink, which RmlUi toggles every 0.7 s.
// 0. Idle. Frames without input leave nothing to draw, so the loop waits for input alone. An edit, a job completion
// and a window event each ask for one frame, which leaves nothing to draw again, and a focused text field makes the
// loop wait only until its caret blinks.
void check_module_ticks(Studio& studio) {
    struct TickModule final : Module {
        Studio& studio;
        int ticks = 0;
        std::function<void()> during_tick;

        explicit TickModule(Studio& studio) : studio(studio) {}
        ~TickModule() override { studio.detach(*this); }
        std::string_view id() const override { return "check-tick"; }
        void attach(ModuleContext&) override {}
        void detach(ModuleContext&) override {}
        bool tick(ModuleContext&) override {
            ++ticks;
            if (during_tick) during_tick();
            return false;
        }
    } first(studio), second(studio);
    studio.attach(first);
    studio.attach(second);
    first.during_tick = [&] { studio.detach(second); };
    draw(studio);
    check(second.ticks == 0, "Module ticks: a detached module was ticked later in the same frame");
    studio.attach(second);
    first.during_tick = [&] {
        studio.detach(second);
        studio.attach(second);
    };
    draw(studio);
    check(second.ticks == 0, "Module ticks: a new registration was ticked through an old snapshot");
    first.during_tick = {};
    draw_once(studio);
    check(second.ticks == 1, "Module ticks: the new registration did not tick in the next frame");
}

void check_idle(Studio& studio, GLFWwindow* window) {
    check_module_ticks(studio);
    auto& actions = studio.actions;
    // The loop's wait: a needed frame and a delay of 0 draw at once, a positive delay is the wait, and a NaN or
    // negative delay draws at once only once in a row and then waits for input alone.
    const double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
    check(loop_wait(true, inf, false) == 0 && loop_wait(true, .5, true) == 0, "Loop wait: a needed frame waited");
    check(loop_wait(false, 0, false) == 0 && loop_wait(false, 0, true) == 0, "Loop wait: a delay of 0 waited");
    check(loop_wait(false, 1e-9, false) == 1e-9 && loop_wait(false, .7, true) == .7,
        "Loop wait: a positive delay was not the wait");
    check(std::isinf(loop_wait(false, inf, false)), "Loop wait: an infinite delay did not wait for input alone");
    check(loop_wait(false, nan, false) == 0 && std::isinf(loop_wait(false, nan, true)),
        "Loop wait: a NaN delay did not draw once and then wait for input alone");
    check(loop_wait(false, -1, false) == 0 && std::isinf(loop_wait(false, -1, true)),
        "Loop wait: a negative delay did not draw once and then wait for input alone");
    for (int frames = 0; frames < 3; ++frames) draw(studio);
    check(idles(studio), "Idle: three frames without input left a frame to draw or an update to wait for");
    check(studio.next_step(true, false).step == LoopStep::Wait && studio.next_step(false, true).step == LoopStep::Wait,
        "Loop: an idle studio or an empty size did not wait for events");
    const auto retry = studio.next_step(false, false);
    check(retry.step == LoopStep::WaitTimeout && retry.timeout > 0 && retry.timeout < 1,
        "Loop: a frame the surface could not take was not retried shortly");

    check(actions.invoke(add_object_operator), "Edit wakes: Add Cube did not run");
    check(studio.frame_needed() && studio.idle_timeout() == 0 && studio.next_step(true, false).step == LoopStep::Poll,
        "Edit wakes: the edit did not ask for a frame");
    draw(studio);
    check(idles(studio), "Edit wakes: the frame after the edit left another frame to draw");

    // The object-type registry decides what the Outliner lists, so a module that registers or removes a type between
    // frames asks for the frame that shows it.
    studio.types.add("check-hidden", {"Check", false});
    check(studio.frame_needed(), "Type wakes: a registered type did not ask for a frame");
    draw(studio);
    check(idles(studio), "Type wakes: the frame after the registration left another frame to draw");
    check(studio.types.remove("check-hidden") && studio.frame_needed(),
        "Type wakes: a removed type did not ask for a frame");
    draw(studio);
    check(idles(studio), "Type wakes: the frame after the removal left another frame to draw");

    const auto background = studio.workbench.theme_color("editor.background");
    check(background.has_value(), "Theme wakes: the theme has no editor background");
    studio.workbench.set_color_customizations({{"editor.background",
        ThemeColor{255 - background->r, 255 - background->g, 255 - background->b, 1}}});
    check(studio.frame_needed(), "Theme wakes: a stylesheet change left the studio asleep");
    draw(studio);
    check(shows(frame_pixel(studio, composited(studio, {2, 2})), theme_color(studio, "editor.background")),
        "Theme wakes: the viewport did not follow the new editor background");
    expect_settles(studio, "Theme wakes: the customized frame did not settle");
    studio.workbench.set_color_customizations({});
    check(studio.frame_needed(), "Theme wakes: removing a customization left the studio asleep");
    draw(studio);
    expect_settles(studio, "Theme wakes: the restored frame did not settle");

    bool completed = false;
    auto job = studio.jobs.submit<int>([](JobProgress&) { return 7; },
        [&completed](JobResult<int> result) { completed = result.value == 7; });
    job.wait();
    check(studio.frame_needed() && !completed, "Job wakes: a ready completion did not ask for a frame, or ran early");
    draw(studio);
    check(completed && idles(studio), "Job wakes: the next frame did not drain the completion and settle");

    // The studio's window callbacks ask for a frame and post an empty event, so a loop that waits for events returns
    // at once. The wait is bounded, and the event queue is empty before the callback runs.
    const auto refresh = installed(window, glfwSetWindowRefreshCallback);
    const auto size = installed(window, glfwSetWindowSizeCallback);
    const auto framebuffer = installed(window, glfwSetFramebufferSizeCallback);
    const auto scale = installed(window, glfwSetWindowContentScaleCallback);
    const auto focus = installed(window, glfwSetWindowFocusCallback);
    const auto close = installed(window, glfwSetWindowCloseCallback);
    check(refresh && size && framebuffer && scale && focus && close,
        "Window events: the studio installed no window callbacks");
    glfwPollEvents();
    draw(studio);
    check(idles(studio), "Window events: the frame after the polled events left another frame to draw");
    refresh(window);
    const auto waited = std::chrono::steady_clock::now();
    glfwWaitEventsTimeout(5);
    check(std::chrono::steady_clock::now() - waited < std::chrono::seconds(2),
        "Window events: a refresh did not wake a loop that waits for events");
    const auto wakes = [&](const char* failure, const std::function<void()>& event) {
        event();
        check(studio.frame_needed(), failure);
        draw(studio);
        check(idles(studio), failure);
    };
    wakes("Window events: a refresh did not ask for one frame", [&] { refresh(window); });
    wakes("Window events: a resize did not ask for one frame", [&] { size(window, check_width, check_height); });
    wakes("Window events: a framebuffer resize did not ask for one frame",
        [&] { framebuffer(window, check_width, check_height); });
    wakes("Window events: a content scale change did not ask for one frame", [&] { scale(window, 1, 1); });
    wakes("Window events: a focus change did not ask for one frame", [&] { focus(window, GLFW_TRUE); });
    // A close request wakes the loop, which then closes instead of waiting. GLFW sets the flag before the callback.
    close(window);
    glfwSetWindowShouldClose(window, GLFW_TRUE);
    check(studio.frame_needed() && studio.next_step(true, false).step == LoopStep::Close &&
        studio.next_step(false, true).step == LoopStep::Close, "Window events: a close request did not end the loop");
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    glfwPollEvents();
    draw(studio);
    check(idles(studio), "Window events: the frames after the window events did not idle");

    // A focused Properties field and the open Command Palette blink their carets.
    studio.selection.select("cube-1");
    draw(studio);
    auto* name = field(studio, "inspector-name");
    check(name && name->Focus(), "Caret: the name field did not take focus");
    draw(studio);
    check(waits_for_blink(studio), "Caret: a focused Properties field did not wait for its caret blink");
    const auto blink = studio.next_step(true, false);
    check(blink.step == LoopStep::WaitTimeout && blink.timeout == studio.idle_timeout(),
        "Caret: the loop does not wait for the caret's blink");
    name->Blur();
    draw(studio);
    check(idles(studio), "Caret: leaving the field left an update to wait for");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT), "Caret: no Command Palette");
    // The frame that shows the palette publishes the context keys of an open Quick Pick before the studio records what
    // it shows, so it needs no second frame.
    draw(studio);
    check(waits_for_blink(studio), "Caret: the Command Palette's field did not wait for its caret blink");
    studio.workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    // The frame that takes the dismissed palette's result closes it after its placements, so it asks for one more.
    draw(studio);
    check(!studio.workbench.quick_pick_open() && studio.frame_needed(),
        "Caret: closing the palette did not ask for the frame that shows the workbench without it");
    draw(studio);
    check(idles(studio), "Caret: the closed palette left an update to wait for");

    // The document is empty again for the steps that follow.
    check(actions.invoke("edit.undo") && studio.document.objects().empty(), "Idle: undo did not remove cube-1");
    // The undo empties the selection, and the frame's tick publishes the new selection count after the frame recorded
    // what it shows, so it asks for one more frame.
    settles_in_two_frames(studio, "Idle: the frame after the undo did not ask for one more frame");
    check(idles(studio), "Idle: the frames after the undo left another frame to draw");
}

// Toolbar keys. A title bar control whose enablement reads a context key that present() sets follows the key, so the
// loop never idles on the control's state from before present() synced the keys.
void check_toolbar_keys(Studio& studio) {
    auto& actions = studio.actions;
    constexpr auto toggle = "studio.toggle-secondary-side-bar";
    const auto described = actions.describe(toggle);
    check(described.has_value(), "Toolbar keys: the secondary side bar toggle is not registered");
    const auto definition = described->definition;
    const auto invoke = [&studio] {
        studio.layout.set_collapsed(ViewArea::SecondarySideBar, !studio.layout.collapsed(ViewArea::SecondarySideBar));
    };
    const auto disabled = [&] {
        auto* button = workbench_document().GetElementById(title_bar_control(toggle));
        check(button != nullptr, "Toolbar keys: the title bar has no secondary side bar toggle");
        return button->HasAttribute("disabled");
    };
    auto keyed = definition;
    keyed.enablement = std::string(ctx_sidebar_visible);
    check(actions.remove(toggle), "Toolbar keys: the toggle was not removed");
    actions.add(keyed, invoke);
    expect_settles(studio, "Toolbar keys: the studio did not idle with the keyed toggle");
    check(!disabled(), "Toolbar keys: the toggle is disabled while the primary side bar shows");
    studio.layout.set_collapsed(ViewArea::PrimarySideBar, true);
    expect_settles(studio, "Toolbar keys: the studio did not idle with the primary side bar hidden");
    check(disabled(), "Toolbar keys: the studio idled with the toggle enabled after present() hid the side bar");
    studio.layout.set_collapsed(ViewArea::PrimarySideBar, false);
    expect_settles(studio, "Toolbar keys: the studio did not idle with the primary side bar shown again");
    check(!disabled(), "Toolbar keys: the studio idled with the toggle disabled after present() showed the side bar");
    check(actions.remove(toggle), "Toolbar keys: the keyed toggle was not removed");
    register_side_bar_toggle(studio, ViewArea::SecondarySideBar);
    expect_settles(studio, "Toolbar keys: the studio did not idle with the toggle restored");
}

// Detach. A refusal of the Outliner that no frame has taken yet goes with the detached inspector. Three rejected
// Properties drafts come first: the frames before the Outliner's Add Cube and the frame that runs it each take one of
// them, so the Add Cube's refusal is still queued when the inspector detaches.
void check_detached_refusals(Studio& studio) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    check(actions.invoke(add_object_operator) && !document.objects().empty(), "Detach: Add Cube did not run");
    studio.selection.select(document.objects().front());
    draw(studio);
    for (int draft = 0; draft < 3; ++draft) {
        auto* location = field(studio, "inspector-location-x");
        check(location != nullptr, "Detach: the Properties pane has no Location X field");
        press_enter(*location, "abc");
    }
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) && document.objects().empty(),
        "Detach: deleting every object did not empty the document");
    const auto token = document.subscribe([](const DocumentChange&) { throw std::runtime_error("Queued"); });
    draw_once(studio);
    const auto add = workbench.bounds(collection_empty_action_id(outliner_view, outliner_view));
    Input pointer{add.x + add.width / 2, add.y + add.height / 2};
    pointer.down = true;
    workbench.input(pointer, &studio.layout);
    draw_once(studio);
    pointer.down = false;
    pointer.up = true;
    workbench.input(pointer, &studio.layout);
    draw_once(studio);
    document.unsubscribe(token);
    check(add.width > 0 && document.objects().size() == 1 && studio.alert == "Enter a finite number.",
        "Detach: the Outliner's Add Cube did not run after the rejected drafts");
    studio.detach(studio.inspector);
    studio.attach(studio.inspector);
    check(!studio.inspector.take_refusal(), "Detach: the attached inspector gave a refusal queued before the detach");
    studio.alert.clear();
    expect_settles(studio, "Detach: the studio did not idle after the inspector came back");
}

} // namespace rmlui_visual::studio_check
