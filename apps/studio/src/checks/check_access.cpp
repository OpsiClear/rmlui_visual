#include "check_harness.hpp"

#include <utility>

namespace rmlui_visual::studio_check {
namespace {

const AccessibleControl& reader_focus(Studio& studio, AccessibleRole role, std::string_view name) {
    draw_once(studio);
    const auto& frame = studio.accessibility;
    const auto focused = std::find_if(frame.controls.begin(), frame.controls.end(),
        [&](const auto& item) { return item.id == frame.focused; });
    check(frame.modal && focused != frame.controls.end() && focused->role == role && focused->name == name &&
        focused->focusable && focused->bounds.width > 0 && focused->bounds.height > 0,
        "Accessibility: focus did not reach the visible reader control");
    return *focused;
}

const std::string& reader_text(Studio& studio, std::string_view title) {
    const auto& control = reader_focus(studio, AccessibleRole::Edit, title);
    check(control.read_only && control.multiline && !control.value.empty() &&
        !studio.route_accessibility({AccessibleAction::SetValue, control.id, "replace"}),
        "Accessibility: the reader did not expose a read-only multiline value");
    return control.value;
}

void keyboard_regions(Studio& studio) {
    auto& layout = studio.layout;
    auto& workbench = studio.workbench;
    workbench.clear_focus();
    studio.viewport.view()->focus();
    auto* invoker = studio.viewport.view()->element();
    const auto rail = layout.activity_bar_position();
    layout.set_activity_bar_position(ActivityBarPosition::Side);
    constexpr std::array docks{ViewArea::PrimarySideBar, ViewArea::SecondarySideBar, ViewArea::Panel};
    std::array<bool, docks.size()> collapsed{};
    for (std::size_t i = 0; i < docks.size(); ++i) {
        collapsed[i] = layout.collapsed(docks[i]);
        layout.set_collapsed(docks[i], true);
    }
    studio.preferences.set(&StudioPreferenceValues::hidden_tools, {command_center_item});
    draw_once(studio);
    const auto next = [&] {
        press_key(studio.window, GLFW_KEY_F6);
        draw_once(studio);
    };
    next();
    check(workbench.activity_focused(), "F6: a visible Activity Bar was skipped");
    next();
    check(workbench.toolbar_focused(), "F6: a collapsed primary side bar took focus");
    next();
    check(workbench.editor_header_focused(), "F6: collapsed docks hid the editor tabs");
    next();
    check(workbench.status_bar_focused(), "F6: a collapsed secondary side bar or panel took focus");
    next();
    check(!workbench.keyboard_active() && focused(studio, invoker),
        "F6: a hidden Command Center prevented return to the viewport");

    for (std::size_t i = 0; i < docks.size(); ++i) layout.set_collapsed(docks[i], collapsed[i]);
    check(studio.actions.invoke("studio.ui.zen"), "F6: could not enter Zen");
    draw_once(studio);
    next();
    check(workbench.editor_header_focused(), "F6: Zen exposed hidden chrome before the editor tabs");
    next();
    check(!workbench.keyboard_active() && focused(studio, invoker),
        "F6: Zen did not return straight from editor tabs to content");
    check(studio.actions.invoke("studio.ui.zen"), "F6: could not leave Zen");
    layout.set_activity_bar_position(rail);
    studio.preferences.set(&StudioPreferenceValues::hidden_tools, {});
    draw_once(studio);
}

void keyboard_help(Studio& studio) {
    auto& workbench = studio.workbench;
    const auto help = [&](const char* region, const char* navigation, const char* action) {
        const std::string target(workbench.focused_control());
        press_key(studio.window, GLFW_KEY_F1, GLFW_MOD_ALT);
        const auto& text = reader_text(studio, "Accessibility Help");
        for (const auto* expected : {region, navigation, action, "F6"})
            if (text.find(expected) == std::string::npos)
                throw std::runtime_error("Accessibility Help for " + target + ": missing " + expected + " in " + text);
        press_key(studio.window, GLFW_KEY_F6);
        check(studio.access.open() && workbench.focused_control() == target,
            "Accessibility Help: F6 moved focus behind the reader");
        press_key(studio.window, GLFW_KEY_ESCAPE);
        draw_once(studio);
        check(!studio.access.open() && !target.empty() && workbench.focused_control() == target,
            "Accessibility Help: Escape did not return to its invoking control");
    };
    check(workbench.focus_section(Section::Toolbar), "Accessibility Help: toolbar is unreachable");
    help("Toolbar", "Tab", "More Actions");
    check(workbench.focus_status_bar(), "Accessibility Help: status bar is unreachable");
    help("Status Bar", "Left/Right", "Show Notifications");

    press_key(studio.window, GLFW_KEY_P, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw_once(studio);
    workbench.input_quick_pick({{}, U"Accessibility"});
    draw_once(studio);
    const auto session = workbench.quick_pick_session();
    press_key(studio.window, GLFW_KEY_F6, GLFW_MOD_SHIFT);
    check(workbench.quick_pick_open() && workbench.status_bar_focused(),
        "Accessibility Help: Shift+F6 moved focus behind the picker");
    press_key(studio.window, GLFW_KEY_F1, GLFW_MOD_ALT);
    const auto& text = reader_text(studio, "Accessibility Help");
    check(text.find("Quick Input") != std::string::npos && text.find("Up/Down") != std::string::npos &&
        text.find("Escape") != std::string::npos, "Accessibility Help: the open picker got workbench help");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(!studio.access.open() && workbench.quick_pick_open() && workbench.quick_pick_session() == session &&
        workbench.quick_pick_query() == ">Accessibility", "Accessibility Help: the picker lost its session or query");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(!workbench.quick_pick_open(), "Accessibility Help: the picker did not regain keyboard input");
}

void locked_hover(Studio& studio) {
    auto& workbench = studio.workbench;
    check(workbench.focus_section(Section::Toolbar), "Locked Hover: toolbar is unreachable");
    const std::string target(workbench.focused_control());
    workbench.input({-1, -1});
    AccessibilityFrame frame;
    workbench.describe_accessibility(frame);
    const auto tooltip = std::find_if(frame.controls.begin(), frame.controls.end(),
        [](const auto& item) { return item.id == "tooltip"; });
    check(tooltip != frame.controls.end() && !tooltip->name.empty(), "Locked Hover: the tooltip has no readable name");
    press_key(studio.window, GLFW_KEY_H, GLFW_MOD_CONTROL | GLFW_MOD_ALT);
    check(reader_text(studio, "Locked Hover") == tooltip->name, "Locked Hover: keyboard focus lost the tooltip text");
    const auto move = installed(studio.window, glfwSetCursorPosCallback);
    move(studio.window, 1, 1);
    press_key(studio.window, GLFW_KEY_TAB);
    const auto& action = reader_focus(studio, AccessibleRole::Button, "Open Accessible View");
    const auto old = action.id;
    check(action.invokable, "Locked Hover: the reader action cannot be invoked");
    press_key(studio.window, GLFW_KEY_ENTER);
    check(reader_text(studio, "Accessible View") == tooltip->name &&
        !studio.route_accessibility({AccessibleAction::Invoke, old, {}}),
        "Locked Hover: Enter lost the original content or a stale action remained live");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    reader_focus(studio, AccessibleRole::Button, "Open Accessible View");
    press_key(studio.window, GLFW_KEY_TAB, GLFW_MOD_SHIFT);
    reader_text(studio, "Locked Hover");
    press_key(studio.window, GLFW_KEY_ESCAPE);
    draw_once(studio);
    check(!studio.access.open() && workbench.focused_control() == target,
        "Locked Hover: dismissal did not restore keyboard focus to the original tool");
}

void read_message(Studio& studio) {
    studio.workbench.clear_focus();
    studio.viewport.view()->focus();
    draw_once(studio);
    auto* invoker = studio.viewport.view()->element();
    check(invoker && studio.content->GetFocusElement() == invoker, "Accessible View: no focused viewport");
    studio.preferences.set(&StudioPreferenceValues::do_not_disturb, true);
    std::string message = "<angle> & $(literal)\n";
    for (int i = 1; i <= 64; ++i) message += "Read line " + std::to_string(i) + "\n";
    notify(studio, message);
    press_key(studio.window, GLFW_KEY_F2, GLFW_MOD_ALT);
    const auto& text = reader_text(studio, "Accessible View");
    auto* context = Rml::GetContext("studio-reader");
    auto* body = context ? context->GetFocusElement() : nullptr;
    check(body && text.find(message) != std::string::npos && shown_text(*body).find(message) != std::string::npos,
        "Accessible View: the muted message was clipped, interpreted as markup or did not receive real focus");
    notify(studio, "Newer notification");
    press_key(studio.window, GLFW_KEY_PAGE_DOWN);
    draw_once(studio);
    check(body->GetScrollTop() > 0 && shown_text(*body).find(message) != std::string::npos,
        "Accessible View: Page Down failed or a newer message interrupted the reader");
    press_key(studio.window, GLFW_KEY_HOME);
    press_key(studio.window, GLFW_KEY_P, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    draw_once(studio);
    check(body->GetScrollTop() == 0 && !studio.workbench.quick_pick_open(),
        "Accessible View: Home did not rewind or commands leaked through the modal");
    const auto& controls = studio.accessibility.controls;
    const auto close = std::find_if(controls.begin(), controls.end(), [](const auto& c) { return c.name == "Close"; });
    check(close != controls.end() && studio.route_accessibility({AccessibleAction::Focus, close->id, {}}) &&
        studio.route_accessibility({AccessibleAction::Invoke, close->id, {}}),
        "Accessible View: the native Close action is not accessible");
    draw_once(studio);
    check(!studio.access.open() && studio.content->GetFocusElement() == invoker,
        "Accessible View: native dismissal lost the invoking content focus");
    studio.preferences.set(&StudioPreferenceValues::do_not_disturb, false);
    studio.run_ui_action(clear_notifications_action);
}

void check_signals(Studio& studio) {
    TemporaryDirectory temporary(studio);
    std::vector<StudioSignal> heard;
    auto player = std::exchange(studio.access.play, [&](StudioSignal signal) { heard.push_back(signal); });
    const auto open_missing = [&] {
        JobGate hold(studio.jobs);
        check(studio.open(temporary.path / "missing.rvis-project"), "Accessibility signals: Open did not start");
        draw_once(studio);
        const auto& controls = studio.accessibility.controls;
        check(std::any_of(controls.begin(), controls.end(), [](const auto& node) {
            return node.role == AccessibleRole::Status && node.live && node.name.find("Opening") != std::string::npos;
        }), "Accessibility signals: no readable live progress");
        press_key(studio.window, GLFW_KEY_F2, GLFW_MOD_ALT);
        check(reader_text(studio, "Accessible View").find("Opening") != std::string::npos,
            "Accessibility signals: Accessible View omitted progress");
        press_key(studio.window, GLFW_KEY_ESCAPE);
        hold.release();
        finish_file_job(studio, "Accessibility signals: Open did not finish");
        press_key(studio.window, GLFW_KEY_F2, GLFW_MOD_ALT);
        check(!studio.alert.empty() && reader_text(studio, "Accessible View").find(studio.alert) != std::string::npos,
            "Accessibility signals: Accessible View omitted the failed operation");
        press_key(studio.window, GLFW_KEY_ESCAPE);
        studio.run_ui_action(dismiss_alert_action);
        studio.run_ui_action(clear_notifications_action);
    };
    open_missing();
    check(heard.empty(), "Accessibility signals: unrequested sounds played");
    run_from_palette(studio, U"Toggle Accessibility Signals");
    open_missing();
    check(heard == std::vector<StudioSignal>{StudioSignal::Progress, StudioSignal::Error},
        "Accessibility signals: opening and failing did not sound exactly once each");
    run_from_palette(studio, U"Toggle Accessibility Signals");
    notify(studio, "Muted failure", true);
    check(heard.size() == 2, "Accessibility signals: muting did not silence errors");
    studio.access.play = std::move(player);
    studio.run_ui_action(clear_notifications_action);
}

}

void check_access(Studio& studio) {
    auto preferences = std::exchange(studio.preferences, StudioPreferences({}, studio.actions));
    auto saved = std::exchange(studio.chrome, StudioChrome(studio.chrome.clock));
    studio.workbench.hide_overlay(notification_overlay);
    auto alert = std::exchange(studio.alert, {});
    const auto state = studio.alert_state;
    draw_once(studio);
    keyboard_regions(studio);
    keyboard_help(studio);
    locked_hover(studio);
    read_message(studio);
    check_signals(studio);
    studio.preferences = std::move(preferences);
    studio.chrome = std::move(saved);
    studio.alert = std::move(alert);
    studio.alert_state = state;
    draw_once(studio);
}

}
