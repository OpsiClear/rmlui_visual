#include "check_harness.hpp"

#include <rmlui_visual/dialog_overlay.hpp>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ScrollTypes.h>

#include <fstream>

namespace rmlui_visual::studio_check {
namespace {

using Values = StudioPreferenceValues;
constexpr auto user = SettingScope::User, workspace = SettingScope::Workspace;
constexpr auto zoom_in = "studio.ui.zoom-in", zoom_out = "studio.ui.zoom-out";

void check_workspace_profiles(Studio& studio, const std::filesystem::path& file) {
    StudioPreferences prefs(file, studio.actions);
    prefs.set_workspace("models");
    check(prefs.set(&Values::theme, "light") && prefs.set(&Values::zoom, 1.3f) &&
        prefs.edit(user, true, zoom_in, "Ctrl+Shift+F11").empty() &&
        prefs.edit(workspace, false, scale_setting, "110%").empty() &&
        prefs.edit(workspace, true, zoom_out, "Ctrl+Alt+F12").empty(),
        "Profiles: workspace or profile edits were rejected");
    check(!prefs.set(&Values::zoom, 1.105f) && !prefs.set(&Values::text_size, 1.4f) &&
        !prefs.edit(workspace, false, scale_setting, 1.25).empty() &&
        !prefs.edit(user, false, theme_setting, "system").empty() &&
        !prefs.edit(user, false, signals_setting, "yes").empty() &&
        prefs.values().zoom == 1.1f && prefs.values().theme == "light" && !prefs.values().signals,
        "Profiles: unsupported appearance choices changed a saved setting");
    check(prefs.create_profile("Review \"B\"") && !prefs.create_profile("Review \"B\"") &&
        prefs.values().zoom == 1.1f && prefs.shortcut(zoom_out) == "Ctrl+Alt+F12" &&
        prefs.shortcut(zoom_in) == "Ctrl+=", "Profiles: creating a new profile lost the workspace or copied user keys");
    check(prefs.edit(user, false, scale_setting, "90%").empty() && prefs.set(&Values::theme, "hc-light") &&
        prefs.edit(user, true, zoom_in, "Ctrl+Shift+F12").empty(), "Profiles: could not edit the second profile");
    StudioPreferences reopened(file, studio.actions);
    reopened.set_workspace("models");
    check(reopened.profile() == "Review \"B\"" && reopened.values().theme == "hc-light" &&
        reopened.values().zoom == 1.1f && reopened.shortcut(zoom_in) == "Ctrl+Shift+F12" &&
        reopened.shortcut(zoom_out) == "Ctrl+Alt+F12", "Profiles: reopening lost the active profile or workspace");
    reopened.set_workspace("shots");
    check(reopened.values().zoom == .9f && reopened.shortcut(zoom_out) == "Ctrl+-" &&
        reopened.edit(workspace, true, zoom_out, "Ctrl+Shift+F11").empty() && reopened.switch_profile("Default") &&
        reopened.values().theme == "light" && reopened.values().zoom == 1.3f && reopened.shortcut(zoom_in).empty() &&
        reopened.shortcut(zoom_out) == "Ctrl+Shift+F11", "Profiles: a colliding user key displaced a workspace binding");
    reopened.set_workspace("models");
    check(reopened.values().zoom == 1.1f && reopened.shortcut(zoom_in) == "Ctrl+Shift+F11" &&
        reopened.edit(workspace, false, scale_setting, {}).empty() && reopened.values().zoom == 1.3f &&
        reopened.edit(workspace, true, zoom_out, {}).empty() && reopened.shortcut(zoom_out) == "Ctrl+-",
        "Profiles: workspace reset did not re-expose the selected user's values");
    check(!reopened.edit(user, true, zoom_in, "Shift+F6").empty() &&
        reopened.edit(user, true, "studio.ui.editor-back", "").empty() &&
        reopened.edit(user, true, zoom_in, "Alt+Left").empty() &&
        reopened.matches(zoom_in, GLFW_KEY_LEFT, GLFW_MOD_ALT) &&
        !reopened.matches("studio.ui.editor-back", GLFW_KEY_LEFT, GLFW_MOD_ALT),
        "Profiles: a reserved focus key was taken or a released navigation shortcut could not be reassigned");
}

void check_transfer(Studio& studio, const std::filesystem::path& directory) {
    using Command = PreferenceCommand;
    const auto source = directory / "exported profiles.json";
    const auto destination = directory / "destination";
    std::ofstream(destination) << "studio-preferences-v1 \"Default\"\nuser \"Default\" \"\" \"\" 1 \"toolbar.local\" 0\n";
    StudioPreferences local(destination, studio.actions), remote({}, studio.actions);
    check(local.values().hidden_tools == StudioPreferences::Ids{"toolbar.local"} &&
        local.edit(workspace, false, scale_setting, "90%").empty() && remote.create_profile("Portable") &&
        remote.set(&Values::centered_layout, true) && remote.set(&Values::status_bar_visible, false) &&
        remote.set(&Values::enable_preview, false) && remote.set(&Values::zoom, 1.3f) &&
        remote.set(&Values::theme, "quiet-light") && local.edit(workspace, false, theme_setting, "abyss").empty() &&
        remote.edit(user, true, zoom_in, "Ctrl+Shift+F11").empty() &&
        remote.edit(workspace, false, scale_setting, "150%").empty(), "Transfer: could not prepare local and remote profiles");
    remote.manage(Command::Export, source.u8string());
    local.manage(Command::Import, source.u8string());
    StudioPreferences reopened(destination, studio.actions);
    check(reopened.profile() == "Portable" && reopened.values().zoom == .9f && reopened.values().centered_layout &&
        reopened.values().theme_override == BuiltinTheme::Abyss &&
        !reopened.values().status_bar_visible && !reopened.values().enable_preview &&
        reopened.shortcut(zoom_in) == "Ctrl+Shift+F11", "Transfer: import lost tabs, layout, shortcuts or the active workspace");
    reopened.set_workspace("other");
    check(reopened.values().zoom == 1.3f && reopened.values().theme_override == BuiltinTheme::QuietLight,
        "Transfer: the imported theme or zoom was lost under a local workspace override");
    local.manage(Command::Restore);
    check(local.profile() == "Default" && local.values().hidden_tools == StudioPreferences::Ids{"toolbar.local"} &&
        local.values().theme_override == BuiltinTheme::Abyss &&
        local.values().zoom == .9f && local.shortcut(zoom_in) == "Ctrl+=",
        "Transfer: restore failed to recover a migrated legacy profile without changing the workspace");
    PortablePreferences conflict;
    conflict.current().bindings[zoom_in] = "Ctrl+-";
    const auto bad = directory / "shortcut-conflict.json";
    std::ofstream(bad) << write_portable_preferences(conflict);
    bool refused = false;
    try { local.manage(Command::Import, bad.u8string()); }
    catch (const std::invalid_argument&) { refused = true; }
    check(refused && local.shortcut(zoom_in) == "Ctrl+=" &&
        StudioPreferences(destination, studio.actions).values().hidden_tools == StudioPreferences::Ids{"toolbar.local"},
        "Transfer: conflicting imported shortcuts partially replaced the local profile");
}

void check_profile_controls(Studio& studio, const std::filesystem::path& directory) {
    const auto path = directory / "keyboard backup.json";
    run_from_palette(studio, U"Profiles and Settings Sync");
    answer(studio, U"Export Settings");
    answer(studio, path.u32string().c_str());
    check(std::filesystem::is_regular_file(path), "Transfer: keyboard export did not create the chosen file");
    answer(studio, U"Create Profile");
    answer(studio, U"Keyboard");
    check(studio.preferences.profile() == "Keyboard", "Transfer: a typed name did not select a new profile");
    answer(studio, U"Import Settings");
    answer(studio, path.u32string().c_str());
    check(studio.preferences.profile() == "Keyboard", "Transfer: selecting a file applied it before confirmation");
    choose(studio, ":confirm");
    check(studio.preferences.profile() == "Default", "Transfer: explicit import did not activate the saved profile");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
}

void check_recording(Studio& studio) {
    auto& prefs = studio.preferences;
    run_from_palette(studio, U"Keyboard Shortcuts");
    answer(studio, U"Zoom In");
    choose(studio, ":record");
    const auto record = [&](int key, int mods) {
        press_key(studio.window, key, mods);
        draw_once(studio);
        choose(studio, ":apply");
    };
    record(GLFW_KEY_O, GLFW_MOD_CONTROL);
    check(studio.workbench.quick_pick_bounds(":apply").height > 0 && prefs.shortcut(zoom_in) == "Ctrl+=" &&
        !studio.prompt.active(), "Profiles: recording a conflicting key ran Open or overwrote its binding");
    record(GLFW_KEY_F11, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    press_key(studio.window, GLFW_KEY_EQUAL, GLFW_MOD_CONTROL);
    check(prefs.values().zoom == 1 && prefs.shortcut(zoom_in) == "Ctrl+Shift+F11",
        "Profiles: an overridden default shortcut still invoked its command");
    press_key(studio.window, GLFW_KEY_F11, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw_once(studio);
    draw_once(studio);
    check(prefs.values().zoom == 1.1f && studio.frame.scale == 1.1f,
        "Profiles: the recorded key did not zoom once or zoom compounded on redraw");

    run_from_palette(studio, U"Keyboard Shortcuts");
    answer(studio, U"Quick Open Help");
    choose(studio, ":record");
    record(GLFW_KEY_SLASH, GLFW_MOD_CONTROL);
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    press_key(studio.window, GLFW_KEY_SLASH, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw_once(studio);
    check(!studio.workbench.quick_pick_open(), "Quick Open Help: the released slash shortcut still ran");
    press_key(studio.window, GLFW_KEY_SLASH, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(studio.workbench.quick_pick_open() && studio.workbench.quick_pick_query() == "?" &&
        studio.workbench.quick_pick_bounds("?@").height > 0, "Quick Open Help: recorded Ctrl+/ did not open the provider list");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    constexpr auto help = "studio.ui.search-providers";
    check(!prefs.edit(user, true, help, "Shift+/").empty() && !prefs.edit(user, true, help, "/").empty() &&
        prefs.edit(user, true, help, {}).empty() && prefs.matches(help, GLFW_KEY_SLASH, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT),
        "Quick Open Help: reset failed or a plain text character was accepted as a global shortcut");
}

void check_appearance(Studio& studio, const std::filesystem::path& file) {
    auto& prefs = studio.preferences;
    auto& workbench = studio.workbench;
    studio.run_ui_action("studio.viewport");
    draw_once(studio);
    auto* view = studio.viewport.view();
    check(view && view->shown(), "Appearance: the viewport was not visible");
    const auto camera = view->camera();
    const auto control = [&] { return workbench.bounds(add_object_operator).height; };
    const auto tab = [&] { return workbench.bounds(editor_tab(studio, viewport_view)).height; };
    const auto row = [&] {
        studio.run_ui_action("studio.ui.color-theme");
        draw_once(studio);
        const auto height = workbench.quick_pick_bounds("light").height;
        press_key(studio.window, GLFW_KEY_ESCAPE);
        draw_once(studio);
        return height;
    };
    const auto initial_control = control(), initial_tab = tab(), initial_row = row();
    run_from_palette(studio, U"Workbench Density");
    answer(studio, U"Compact");
    draw_once(studio);
    const auto compact_control = control(), compact_tab = tab(), compact_row = row();
    check(compact_control > 0 && compact_control < initial_control && compact_tab > 0 && compact_tab < initial_tab &&
        compact_row > 0 && compact_row < initial_row, "Density: toolbar, editor tab and picker row did not shrink together");
    const auto initial_font = content_document(studio).GetComputedValues().font_size();
    studio.run_ui_action("studio.ui.text-size");
    draw_once(studio);
    answer(studio, U"130%");
    draw_once(studio);
    const auto font = content_document(studio).GetComputedValues().font_size();
    auto* button = workbench_document().GetElementById(add_object_operator);
    auto* icon = button ? button->QuerySelector(".icon") : nullptr;
    check(font > initial_font && font == workbench_document().GetComputedValues().font_size() &&
        studio.frame.scale == 1 && control() > compact_control && tab() > compact_tab && row() > compact_row &&
        icon && icon->GetBox().GetSize(Rml::BoxArea::Border).y <= control(),
        "Text size: the documents diverged, the icon was clipped or enlarging text changed window scale");
    const auto center = [](Rml::Element* element) {
        return element->GetAbsoluteOffset(Rml::BoxArea::Border).y + element->GetBox().GetSize(Rml::BoxArea::Border).y / 2;
    };
    check(std::abs(center(icon) - center(button)) <= 1, "Text size: toolbar icon is no longer centered");
    for (float size : contract::text_size_levels) {
        prefs.set(&Values::text_size, size);
        draw_once(studio);
        auto* title = workbench_document().GetElementById(menu_bar_title("view"));
        check(title && title->GetLineHeight() >= title->GetComputedValues().font_size() &&
            title->GetLineHeight() <= title->GetBox().GetSize(Rml::BoxArea::Border).y &&
            std::abs(content_document(studio).GetComputedValues().font_size() - initial_font * size) <= .51f,
            "Text size: a supported setting clipped a menu label or scaled only one document");
    }
    check_recording(studio);
    studio.window_content_scale = 1.5f;
    draw_once(studio, 920, 600, 2);
    check(std::abs(studio.content->GetDensityIndependentPixelRatio() - 1.65f) < .001f &&
        std::abs(workbench_document().GetContext()->GetDensityIndependentPixelRatio() - 1.65f) < .001f &&
        std::abs(studio.frame.scale - .825f) < .001f, "Zoom: DPI and framebuffer scaling were double-counted");
    studio.window_content_scale.reset();
    studio.frame.scale = 1;
    draw_once(studio);
    studio.run_ui_action("studio.ui.settings");
    draw_once(studio);
    answer(studio, U"Color Theme");
    choose(studio, ":value/4");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(workbench.theme_label() == "Dark+" && prefs.values().theme == "dark-plus",
        "Settings: selecting Dark+ lost its identity before opening the Color Theme picker");
    run_from_palette(studio, U"Color Theme");
    answer(studio, U"Tomorrow Night Blue");
    draw_once(studio);
    check(workbench.theme_type() == ColorThemeType::Dark && workbench.theme_label() == "Tomorrow Night Blue" &&
        theme_color(studio, "editor.background") == *parse_theme_color("#002451") &&
        StudioPreferences(file, studio.actions).values().theme_override == BuiltinTheme::TomorrowNightBlue,
        "Profiles: selecting another dark palette did not update and persist its own colors");
    studio.run_ui_action("studio.ui.color-theme");
    draw_once(studio);
    choose(studio, "hc-dark");
    draw_once(studio);
    check(workbench.theme_type() == ColorThemeType::HighContrastDark && content_document(studio).IsClassSet("hc-black"),
        "Profiles: choosing a theme did not update both native documents");
    run_from_palette(studio, U"Create Profile");
    answer(studio, U"Review");
    draw_once(studio);
    check(prefs.profile() == "Review" && workbench.theme_type() == ColorThemeType::Dark && control() == initial_control &&
        prefs.values().text_size == 1 && prefs.shortcut(zoom_in) == "Ctrl+=", "Profiles: the new profile leaked user settings");
    run_from_palette(studio, U"Switch Profile");
    answer(studio, U"Default");
    draw_once(studio);
    StudioPreferences reopened(file, studio.actions);
    check(prefs.values().density == "compact" && prefs.values().text_size == 1.3f && studio.frame.scale == 1.1f &&
        workbench.theme_type() == ColorThemeType::HighContrastDark && reopened.values().zoom == 1.1f &&
        reopened.values().text_size == 1.3f && reopened.shortcut(zoom_in) == "Ctrl+Shift+F11",
        "Profiles: switching back or reopening lost customizations");
    press_key(studio.window, GLFW_KEY_MINUS, GLFW_MOD_CONTROL);
    press_key(studio.window, GLFW_KEY_MINUS, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(studio.frame.scale == .9f, "Zoom: zooming out did not cross 100%");
    press_key(studio.window, GLFW_KEY_0, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(studio.frame.scale == 1 && view->camera() == camera && prefs.values().text_size == 1.3f,
        "Zoom: reset changed the camera or independent text size");
}

void instant_scroll(Rml::Element* list, const char* failure) {
    check(list && list->GetScrollHeight() - list->GetClientHeight() > 16, failure);
    list->SetScrollTop(0);
    list->ScrollTo({0, 16}, Rml::ScrollBehavior::Auto);
    check(list->GetScrollTop() == 16, failure);
}

void check_reduced_motion(Studio& studio) {
    run_from_palette(studio, U"Toggle Reduced Motion");
    draw_once(studio);
    auto& workbench = studio.workbench;
    click(studio, workbench.bounds(menu_bar_title("view")));
    draw_once(studio, check_width, 360);
    auto* picker = Rml::GetContext("rmlui-visual-quick-pick");
    check(workbench.quick_pick_open() && picker, "Motion: the View menu did not open");
    instant_scroll(picker->GetDocument(0)->GetElementById("quick-pick-results"), "Motion: the menu still scrolls over time");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);

    CollectionSnapshot jobs{"jobs", "Rendering", CollectionState::Ready};
    for (int i = 0; i < 16; ++i) jobs.rows.push_back({std::to_string(i), "Rendering"});
    const auto display = [&](std::uint64_t completed) {
        jobs.rows.front().progress = CollectionProgress{completed, 4};
        workbench.place_collection(jobs, {0, 0, 300, 120}, "motion");
        auto* fill = workbench_document().QuerySelector(".collection-progress span");
        check(fill && fill->IsVisible(true), "Motion: progress disappeared");
        return fill->GetBox().GetSize(Rml::BoxArea::Border).x;
    };
    const auto first = display(1);
    check(first > 0 && std::abs(display(3) - 3 * first) <= 2, "Motion: determinate progress stopped tracking completion");
    auto* list = workbench_document().QuerySelector(".collection-progress");
    while (list && !list->IsClassSet("workbench-collection")) list = list->GetParentNode();
    instant_scroll(list, "Motion: workbench rows still scroll over time");
    workbench.hide_collection("motion");
    workbench.place_overlay({"motion", "Rendering", "Export complete", {{"show", "Show", true}}}, {0, 0, 800, 600});
    check(workbench.bounds(overlay_control_id("motion", "show")).height > 0,
        "Motion: the notification action was not immediately available");
    workbench.hide_overlay("motion");

    DialogState state{"review", DialogKind::Confirm, "Review changes"};
    state.open = true;
    for (int i = 0; i < 128; ++i) state.message += "Updated object\n";
    bool cancelled = false;
    DialogOverlay dialog(content_document(studio), [&](const DialogResponse& response) { cancelled = response.cancelled; });
    dialog.update(state);
    studio.content->Update();
    instant_scroll(content_document(studio).QuerySelector(".rv-dialog"), "Motion: the dialog still scrolls over time");
    studio.content->ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    studio.content->ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
    check(cancelled, "Motion: the dialog no longer reports keyboard cancellation");
    dialog.update({});
}

} // namespace

void check_preferences(Studio& studio) {
    TemporaryDirectory directory(studio);
    check_workspace_profiles(studio, directory.path / "profiles");
    check_transfer(studio, directory.path);
    auto original = std::move(studio.preferences);
    const auto file = directory.path / "preferences";
    studio.preferences = StudioPreferences(file, studio.actions);
    check_profile_controls(studio, directory.path);
    studio.frame.scale = 1;
    check_appearance(studio, file);
    check_reduced_motion(studio);
    studio.preferences = std::move(original);
    studio.workbench.set_color_theme({});
    draw_once(studio);
}

} // namespace rmlui_visual::studio_check
