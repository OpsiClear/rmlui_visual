#include "check_harness.hpp"

#include <rmlui_visual/dialog_overlay.hpp>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ScrollTypes.h>

#include <fstream>

namespace rmlui_visual::studio_check {
namespace {

constexpr auto user = SettingScope::User, workspace = SettingScope::Workspace;
constexpr auto zoom_in = "studio.ui.zoom-in", zoom_out = "studio.ui.zoom-out";

bool edit(StudioPreferences& prefs, SettingScope scope, std::string_view id, std::string value) {
    return prefs.store().set(id, std::move(value), scope);
}

void check_workspace_profiles(Studio& studio, const std::filesystem::path& file) {
    StudioPreferences prefs(file, studio.actions);
    prefs.set_workspace("models");
    check(prefs.set(theme_setting, "light") && prefs.set(scale_setting, "130%") &&
        prefs.edit_shortcut(user, zoom_in, "Ctrl+Shift+F11").empty() &&
        edit(prefs, workspace, scale_setting, "110%") &&
        prefs.edit_shortcut(workspace, zoom_out, "Ctrl+Alt+F12").empty(),
        "Profiles: workspace or profile edits were rejected");
    check(!prefs.set(scale_setting, "110.5%") && !prefs.set(text_size_setting, "140%") &&
        !prefs.store().set(scale_setting, 1.25, workspace) && !edit(prefs, user, theme_setting, "system") &&
        !edit(prefs, user, signals_setting, "yes") &&
        prefs.zoom() == 1.1f && prefs.value(theme_setting) == "light" && !prefs.on(signals_setting),
        "Profiles: unsupported appearance choices changed a saved setting");
    check(prefs.create_profile("Review \"B\"") && !prefs.create_profile("Review \"B\"") &&
        prefs.zoom() == 1.1f && prefs.shortcut(zoom_out) == "Ctrl+Alt+F12" &&
        prefs.shortcut(zoom_in) == "Ctrl+=", "Profiles: creating a new profile lost the workspace or copied user keys");
    check(edit(prefs, user, scale_setting, "90%") && prefs.set(theme_setting, "hc-light") &&
        prefs.edit_shortcut(user, zoom_in, "Ctrl+Shift+F12").empty(), "Profiles: could not edit the second profile");
    StudioPreferences reopened(file, studio.actions);
    reopened.set_workspace("models");
    check(reopened.profile() == "Review \"B\"" && reopened.value(theme_setting) == "hc-light" &&
        reopened.zoom() == 1.1f && reopened.shortcut(zoom_in) == "Ctrl+Shift+F12" &&
        reopened.shortcut(zoom_out) == "Ctrl+Alt+F12", "Profiles: reopening lost the active profile or workspace");
    reopened.set_workspace("shots");
    check(reopened.zoom() == .9f && reopened.shortcut(zoom_out) == "Ctrl+-" &&
        reopened.edit_shortcut(workspace, zoom_out, "Ctrl+Shift+F11").empty() && reopened.switch_profile("Default") &&
        reopened.value(theme_setting) == "light" && reopened.zoom() == 1.3f && reopened.shortcut(zoom_in).empty() &&
        reopened.shortcut(zoom_out) == "Ctrl+Shift+F11", "Profiles: a colliding user key displaced a workspace binding");
    reopened.set_workspace("models");
    check(reopened.zoom() == 1.1f && reopened.shortcut(zoom_in) == "Ctrl+Shift+F11" &&
        reopened.store().reset(scale_setting, workspace) && reopened.zoom() == 1.3f &&
        reopened.edit_shortcut(workspace, zoom_out, {}).empty() && reopened.shortcut(zoom_out) == "Ctrl+-",
        "Profiles: workspace reset did not re-expose the selected user's values");
    check(!reopened.edit_shortcut(user, zoom_in, "Shift+F6").empty() &&
        reopened.edit_shortcut(user, "studio.ui.editor-back", "").empty() &&
        reopened.edit_shortcut(user, zoom_in, "Alt+Left").empty() &&
        reopened.matches(zoom_in, GLFW_KEY_LEFT, GLFW_MOD_ALT) &&
        !reopened.matches("studio.ui.editor-back", GLFW_KEY_LEFT, GLFW_MOD_ALT),
        "Profiles: a reserved focus key was taken or a released navigation shortcut could not be reassigned");
}

// A value that this version rejects falls back to its default and leaves the folder's other values alone.
void check_invalid_value(Studio& studio, const std::filesystem::path& file) {
    {
        StudioPreferences prefs(file, studio.actions);
        prefs.set_workspace("models");
        check(edit(prefs, workspace, scale_setting, "150%") && edit(prefs, workspace, density_setting, "compact"),
            "Profiles: could not save the workspace values");
    }
    std::ifstream input(file, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(input), {}};
    input.close();
    // The file stores text as hex: "150%" becomes "155%".
    const auto at = text.find("31353025");
    check(at != std::string::npos, "Profiles: the saved file does not name the workspace scale");
    text.replace(at, 8, "31353525");
    std::ofstream(file, std::ios::binary) << text;
    StudioPreferences reopened(file, studio.actions);
    reopened.set_workspace("models");
    check(reopened.zoom() == 1 && reopened.value(density_setting) == "compact",
        "Profiles: one invalid value discarded the rest of its layer");
}

// A user value without a portable field stays in Studio's file, and out of an export.
void check_local_value(Studio& studio, const std::filesystem::path& directory) {
    const auto file = directory / "local value", exported = directory / "local value.json";
    PortablePreferences data;
    data.current().local_user.emplace().emplace("host.setting", std::string("kept"));
    std::ofstream(file, std::ios::binary) << "studio-preferences-v2\n" << write_local_preferences(data) << '\n';
    {
        StudioPreferences prefs(file, studio.actions);
        check(prefs.set(density_setting, "compact"), "Profiles: could not save beside a local value");
        prefs.manage(PreferenceCommand::Export, exported.u8string());
    }
    const auto line = [](const std::filesystem::path& path, int number) {
        std::ifstream input(path, std::ios::binary);
        std::string text;
        for (int i = 0; i < number; ++i) std::getline(input, text);
        return text;
    };
    const auto saved = parse_local_preferences(line(file, 2)).current();
    check(saved.local_user && saved.local_user->count("host.setting") && saved.user.count("density") &&
        line(exported, 1).find("host.setting") == std::string::npos,
        "Profiles: a save lost a local value, or an export contained it");
}

void check_transfer(Studio& studio, const std::filesystem::path& directory) {
    using Command = PreferenceCommand;
    const auto source = directory / "exported profiles.json";
    const auto destination = directory / "destination";
    std::ofstream(destination) << "studio-preferences-v1 \"Default\"\nuser \"Default\" \"\" \"\" 1 \"toolbar.local\" 0\n";
    StudioPreferences local(destination, studio.actions), remote({}, studio.actions);
    check(local.hidden(false) == StudioPreferences::Ids{"toolbar.local"} &&
        edit(local, workspace, scale_setting, "90%") && remote.create_profile("Portable") &&
        remote.set(centered_layout_setting, "on") && remote.set(status_bar_visible_setting, "off") &&
        remote.set(preview_setting, "off") && remote.set(scale_setting, "130%") &&
        remote.set(theme_setting, "quiet-light") && edit(local, workspace, theme_setting, "abyss") &&
        remote.edit_shortcut(user, zoom_in, "Ctrl+Shift+F11").empty() &&
        edit(remote, workspace, scale_setting, "150%"), "Transfer: could not prepare local and remote profiles");
    remote.manage(Command::Export, source.u8string());
    local.manage(Command::Import, source.u8string());
    StudioPreferences reopened(destination, studio.actions);
    check(reopened.profile() == "Portable" && reopened.zoom() == .9f && reopened.on(centered_layout_setting) &&
        reopened.value(theme_setting) == "abyss" &&
        !reopened.on(status_bar_visible_setting) && !reopened.on(preview_setting) &&
        reopened.shortcut(zoom_in) == "Ctrl+Shift+F11", "Transfer: import lost tabs, layout, shortcuts or the active workspace");
    reopened.set_workspace("other");
    check(reopened.zoom() == 1.3f && reopened.value(theme_setting) == "quiet-light",
        "Transfer: the imported theme or zoom was lost under a local workspace override");
    local.manage(Command::Restore);
    check(local.profile() == "Default" && local.hidden(false) == StudioPreferences::Ids{"toolbar.local"} &&
        local.value(theme_setting) == "abyss" && local.zoom() == .9f && local.shortcut(zoom_in) == "Ctrl+=",
        "Transfer: restore failed to recover a migrated legacy profile without changing the workspace");
    PortablePreferences conflict;
    conflict.current().bindings[zoom_in] = "Ctrl+-";
    const auto bad = directory / "shortcut-conflict.json";
    std::ofstream(bad) << write_portable_preferences(conflict);
    bool refused = false;
    try { local.manage(Command::Import, bad.u8string()); }
    catch (const std::invalid_argument&) { refused = true; }
    check(refused && local.shortcut(zoom_in) == "Ctrl+=" &&
        StudioPreferences(destination, studio.actions).hidden(false) == StudioPreferences::Ids{"toolbar.local"},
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
    check(prefs.zoom() == 1 && prefs.shortcut(zoom_in) == "Ctrl+Shift+F11",
        "Profiles: an overridden default shortcut still invoked its command");
    press_key(studio.window, GLFW_KEY_F11, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw_once(studio);
    draw_once(studio);
    check(prefs.zoom() == 1.1f && studio.frame.scale == 1.1f,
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
    check(!prefs.edit_shortcut(user, help, "Shift+/").empty() && !prefs.edit_shortcut(user, help, "/").empty() &&
        prefs.edit_shortcut(user, help, {}).empty() && prefs.matches(help, GLFW_KEY_SLASH, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT),
        "Quick Open Help: reset failed or a plain text character was accepted as a global shortcut");
}

// A control of the workbench or its open Settings panel by the end of its ID, or nothing.
std::optional<AccessibleControl> settings_control(const Studio& studio, std::string_view id) {
    AccessibilityFrame frame;
    studio.workbench.describe_accessibility(frame);
    const auto found = std::find_if(frame.controls.begin(), frame.controls.end(), [id](const auto& node) {
        return node.id.size() > id.size() && node.id.compare(node.id.size() - id.size(), id.size(), id) == 0;
    });
    if (found == frame.controls.end()) return {};
    return *found;
}

void press_setting(Studio& studio, std::string_view id) {
    const auto control = settings_control(studio, id);
    check(control && studio.settings_pane.accessibility_request({AccessibleAction::Invoke, control->id, {}}),
        ("Settings: the panel has no working control " + std::string(id)).c_str());
    draw_once(studio);
}

void check_settings_panel(Studio& studio, const std::filesystem::path& file) {
    auto& prefs = studio.preferences;
    auto& workbench = studio.workbench;
    const auto objects = studio.document.size();
    press_key(studio.window, GLFW_KEY_COMMA, GLFW_MOD_CONTROL);
    check(studio.frame_needed(), "Settings: opening the panel did not ask for its frame");
    draw_once(studio);
    check(studio.settings_pane.is_open() && workbench.modal_open() && !workbench.quick_pick_open(),
        "Settings: Ctrl+, did not open the panel");
    press_key(studio.window, GLFW_KEY_P, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    press_key(studio.window, GLFW_KEY_EQUAL, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(!workbench.quick_pick_open() && prefs.zoom() == 1.1f && studio.document.size() == objects,
        "Settings: a shortcut reached Studio behind the panel");

    const auto preview = "/" + std::string(preview_setting), theme = "/" + std::string(theme_setting);
    check(settings_control(studio, preview)->checked == true && !settings_control(studio, preview + "/reset"),
        "Settings: preview tabs do not start on, or an unmodified row offers Reset");
    press_setting(studio, preview);
    check(!prefs.on(preview_setting) && settings_control(studio, preview)->checked == false &&
        settings_control(studio, preview + "/modified") &&
        !StudioPreferences(file, studio.actions).on(preview_setting) &&
        !studio.actions.status("studio.ui.preview-tabs").checked,
        "Settings: a toggle did not save, or the panel and the command disagree");
    press_setting(studio, preview + "/reset");
    check(prefs.on(preview_setting) && !settings_control(studio, preview + "/reset"),
        "Settings: Reset did not return to the default");
    press_setting(studio, theme);
    press_setting(studio, theme + "/dark-plus");
    check(workbench.theme_label() == "Dark+" && prefs.value(theme_setting) == "dark-plus",
        "Settings: choosing Dark+ in the panel did not apply at once");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(!studio.settings_pane.is_open() && !workbench.modal_open(), "Settings: Escape did not close the panel");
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
    for (std::size_t i = 0; i < contract::text_size_levels.size(); ++i) {
        const float size = contract::text_size_levels[i];
        prefs.set(text_size_setting, text_size_choices.begin()[i]);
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
    check_settings_panel(studio, file);
    run_from_palette(studio, U"Color Theme");
    answer(studio, U"Tomorrow Night Blue");
    draw_once(studio);
    check(workbench.theme_type() == ColorThemeType::Dark && workbench.theme_label() == "Tomorrow Night Blue" &&
        theme_color(studio, "editor.background") == *parse_theme_color("#002451") &&
        StudioPreferences(file, studio.actions).value(theme_setting) == "tomorrow-night-blue",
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
        prefs.value(text_size_setting) == "100%" && prefs.shortcut(zoom_in) == "Ctrl+=",
        "Profiles: the new profile leaked user settings");
    run_from_palette(studio, U"Switch Profile");
    answer(studio, U"Default");
    draw_once(studio);
    StudioPreferences reopened(file, studio.actions);
    check(prefs.value(density_setting) == "compact" && prefs.value(text_size_setting) == "130%" &&
        studio.frame.scale == 1.1f && workbench.theme_type() == ColorThemeType::HighContrastDark &&
        reopened.zoom() == 1.1f && reopened.value(text_size_setting) == "130%" &&
        reopened.shortcut(zoom_in) == "Ctrl+Shift+F11",
        "Profiles: switching back or reopening lost customizations");
    press_key(studio.window, GLFW_KEY_MINUS, GLFW_MOD_CONTROL);
    press_key(studio.window, GLFW_KEY_MINUS, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(studio.frame.scale == .9f, "Zoom: zooming out did not cross 100%");
    press_key(studio.window, GLFW_KEY_0, GLFW_MOD_CONTROL);
    draw_once(studio);
    check(studio.frame.scale == 1 && view->camera() == camera && prefs.value(text_size_setting) == "130%",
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

// The language switches in place, and a question still acts on the choice behind its translated label.
void check_language(Studio& studio) {
    // A host's own rows win, so this does not depend on the shipped translations.
    add_messages(R"({"languages": ["de"], "messages": {"Don't Save": ["Verwerfen"], "Notifications": ["Mitteilungen"],
        "Untitled": ["Ohne Titel"]}})");
    auto& store = studio.preferences.store();
    const auto bell = [&] {
        const auto node = settings_control(studio, "/" + std::string(notification_item));
        return node ? node->name : std::string{};
    };
    check(studio.actions.invoke(new_action) && studio.actions.invoke(add_object_operator),
        "Language: could not start a modified document");
    check(store.set(language_setting, std::string("de"), SettingScope::Session), "Language: German was refused");
    draw_once(studio);
    draw_once(studio);
    check(studio.document_title().find("Ohne Titel") != std::string::npos &&
        studio.shared_title().find("Untitled") != std::string::npos && bell().find("Mitteilungen") == 0,
        "Language: open chrome kept the old language, or browsers got the desktop's");
    check(studio.actions.invoke(new_action), "Language: New was unavailable");
    draw_once(studio);
    choose(studio, "Don't Save");
    check(studio.document.objects().empty() && !studio.prompt.active(),
        "Language: the translated Don't Save did not discard the document");
    check(store.set(language_setting, std::string("en"), SettingScope::Session), "Language: English was refused");
    draw_once(studio);
    draw_once(studio);
    check(studio.document_title() == "Untitled" && bell().find("Notifications") == 0,
        "Language: switching back left translated text");
}

} // namespace

void check_preferences(Studio& studio) {
    TemporaryDirectory directory(studio);
    check_workspace_profiles(studio, directory.path / "profiles");
    check_invalid_value(studio, directory.path / "invalid");
    check_local_value(studio, directory.path);
    check_transfer(studio, directory.path);
    const auto file = directory.path / "preferences";
    studio.preferences.load(file, studio.actions);
    check_profile_controls(studio, directory.path);
    studio.frame.scale = 1;
    check_appearance(studio, file);
    check_reduced_motion(studio);
    studio.preferences.load({}, studio.actions);
    draw_once(studio);
    check_language(studio);
}

} // namespace rmlui_visual::studio_check
