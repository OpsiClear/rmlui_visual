#include "studio_chrome.hpp"
#include "studio_host.hpp"

#include <rmlui_visual/icon_names.hpp>

#include <algorithm>
#include <chrono>
#include <limits>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto reset_status_action = "studio.ui.reset-status-bar";
constexpr std::size_t history_limit = 100;
constexpr double toast_seconds = 6;

bool contains(const std::vector<std::string>& ids, std::string_view id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

void toggle_item(StudioHost& studio, bool status, std::string_view id) {
    auto hidden = studio.preferences.hidden(status);
    const auto at = std::find(hidden.begin(), hidden.end(), id);
    if (at == hidden.end()) hidden.emplace_back(id);
    else hidden.erase(at);
    studio.preferences.set_hidden(status, std::move(hidden));
}

void append_action(const StudioHost& studio, std::vector<StudioPickItem>& items, ActionPresentation&& action,
        std::string group = {}, std::string_view glyph = {}) {
    auto& definition = action.definition;
    auto& status = action.status;
    const auto shortcut = studio.preferences.shortcut(definition.id, definition.shortcut);
    definition.title = display_text(std::move(definition.title));
    if (!glyph.empty()) {
        definition.title.reserve(glyph.size() + 1 + definition.title.size());
        definition.title.insert(0, " ").insert(0, glyph);
    }
    items.push_back({std::move(definition.id), std::move(definition.title),
        display_text(std::move(status.disabled_reason)), std::string(shortcut), status.enabled, status.checked,
        std::move(group)});
}

void append_action(const StudioHost& studio, std::vector<StudioPickItem>& items, std::string_view id,
        std::string group = {}, std::string_view glyph = {}, const char* label = nullptr) {
    auto action = studio.actions.describe(id);
    if (!action || !action->status.visible) return;
    if (label) action->definition.title = label;
    append_action(studio, items, std::move(*action), std::move(group), glyph);
}

void open_view(StudioHost& studio) {
    constexpr std::pair<ViewArea, const char*> docks[] = {{ViewArea::PrimarySideBar, message("Primary Side Bar")},
        {ViewArea::SecondarySideBar, message("Secondary Side Bar")}, {ViewArea::Panel, message("Panel")}};
    const auto& layout = studio.layout;
    std::vector<StudioPickItem> items;
    std::vector<std::uint64_t> offered;
    for (const auto& [area, region] : docks) {
        for (const auto container : layout.containers(area)) {
            const auto members = layout.views(container);
            const auto label = layout.container_title(container);
            const auto group = label == container ? std::string{} : strip_icons(localize(label));
            for (const auto id : members) {
                if (layout.host_managed(id)) continue;
                const auto registration = studio.controller.available_view_registration(id);
                if (!registration) continue;
                const auto title = layout.view_title(id);
                const bool named_by_group = title == id ? members.size() == 1 : title == strip_icons(label);
                auto name = title != id ? std::string(localize(title)) : members.size() == 1 && !group.empty()
                    ? group : localize("View {number}", {{"number", std::to_string(items.size() + 1)}});
                std::string detail(localize(region));
                if (!group.empty() && !named_by_group) detail += " · " + group;
                items.push_back({std::string(id), std::move(name), std::move(detail)});
                offered.push_back(*registration);
            }
        }
    }
    studio.open_picker(localize("Open View"), std::move(items),
        [&studio, generation = studio.generation, offered = std::move(offered)](std::string_view id) {
            const auto current = studio.controller.available_view_registration(id);
            if (generation != studio.generation || !current || studio.layout.host_managed(id) ||
                    std::find(offered.begin(), offered.end(), *current) == offered.end()) return;
            studio.exit_zen();
            studio.layout.reveal(id);
            studio.controller.request_focus(id);
        }, {}, QuickPickPresentation::Search);
}

void open_toolbar_menu(StudioHost& studio, std::string_view title, std::vector<StudioPickItem> items,
        std::function<void(std::string_view)> accept) {
    auto& workbench = studio.workbench;
    // Once the menu owns input the toolbar no longer receives pointer-leave events.
    workbench.input({-1, -1}, &studio.layout);
    const auto focus = workbench.focused_control();
    const bool context = workbench.toolbar_focused() || workbench.view_header_focused(command_center_mount) ||
        focus.rfind(title_bar_id, 0) == 0;
    studio.open_picker(title, std::move(items), std::move(accept), {}, QuickPickPresentation::Menu,
        context && !focus.empty() ? focus : toolbar_overflow_id);
}

std::string with_glyph(std::string_view glyph, std::string_view label) {
    std::string text;
    text.reserve(glyph.size() + 1 + label.size());
    text += glyph;
    text += ' ';
    text += label;
    return text;
}

void append_back(std::vector<StudioPickItem>& items) {
    items.push_back({more_actions, with_glyph("$(arrow_back)", localize("Back to More Actions")), {}, {}, true, false,
        "back"});
}

void show_more_actions(StudioHost& studio, StudioChrome& chrome) {
    std::vector<StudioPickItem> items;
    const auto& overflow = studio.workbench.toolbar_overflow();
    const bool toolbar = studio.toolbar_enabled();
    for (const auto& control : toolbar_controls) {
        if (std::string_view(control.id) == customize_layout_action) continue;
        if (toolbar_visible(studio, control.id) && (control.layout || (toolbar && !contains(overflow, control.id))))
            continue;
        const auto dock = control.dock_position(studio.layout);
        append_action(studio, items, control.id, control.layout ? "layout" : "tools",
            dock ? dock_glyph(*dock) : control.glyph);
    }
    if (!toolbar_visible(studio, command_center_item) ||
            studio.workbench.view_header_bounds(command_center_mount).width <= 0) {
        append_action(studio, items, "studio.ui.quick-open", "navigation", "$(search)");
        append_action(studio, items, "studio.commands", "navigation", "$(chevron_right)");
    }
    if (!studio.actions.actions_at("viewport.tools").empty())
        items.push_back({"viewport.tools", with_glyph("$(view_in_ar)", localize("Viewport Tools...")), {}, {}, true,
            false, "viewport"});
    append_action(studio, items, customize_layout_action, "customize", "$(tune)");
    append_action(studio, items, customize_toolbar_action, "customize", "$(more_horiz)");
    append_action(studio, items, customize_status_item, "customize", "$(dock_to_bottom)");
    if (!studio.preferences.hidden(false).empty())
        append_action(studio, items, reset_toolbar_action, "customize", "$(restart_alt)");
    items.push_back({"preferences", with_glyph("$(settings)", localize("Preferences...")), {}, {}, true, false,
        "preferences"});
    append_action(studio, items, "studio.ui.accessibility-help", "preferences", "$(info)");
    append_action(studio, items, notification_item, "preferences", "$(notifications)",
        message("Show Notification Center"));
    open_toolbar_menu(studio, localize("More Actions"), std::move(items), [&studio, &chrome](std::string_view id) {
        std::vector<StudioPickItem> choices;
        if (id == "viewport.tools") {
            for (auto& action : studio.actions.actions_at(id)) {
                const auto& definition = action.definition;
                const bool choice = definition.toolbar.role == ToolbarRole::Choice;
                auto group = choice ? definition.toolbar.group : std::to_string(action.group);
                std::string_view glyph;
                if (choice && action.status.checked) glyph = "$(check_circle)";
                else if (definition.id == "viewport.resetView") glyph = "$(restart_alt)";
                else if (definition.id == save_image_action) glyph = "$(image)";
                append_action(studio, choices, std::move(action), std::move(group), glyph);
            }
        } else if (id == "preferences") {
            append_action(studio, choices, "studio.ui.settings", "preferences", "$(settings)");
            append_action(studio, choices, "studio.ui.color-theme", "preferences", "$(palette)");
            append_action(studio, choices, "studio.ui.keyboard-shortcuts", "preferences", "$(keyboard)");
            append_action(studio, choices, "studio.ui.switch-profile", "preferences", "$(layers)");
        } else {
            return studio.run_ui_action(id);
        }
        append_back(choices);
        open_toolbar_menu(studio, id == "viewport.tools" ? localize("Viewport Tools") : localize("Preferences"),
            std::move(choices),
            [&studio](std::string_view command) { studio.run_ui_action(command); });
    });
}

void customize_toolbar(StudioHost& studio, StudioChrome& chrome) {
    std::vector<StudioPickItem> items;
    const auto choice = [&](const char* id, std::string_view title) {
        auto label = toolbar_visible(studio, id) ?
            with_glyph("$(visibility_off)", localize("Hide {tool}", {{"tool", localize(title)}})) :
            with_glyph("$(visibility)", localize("Show {tool}", {{"tool", localize(title)}}));
        items.push_back({id, std::move(label), {}, {}, true, false, "tools"});
    };
    for (const auto& control : toolbar_controls) {
        if (control.layout) continue;
        if (const auto action = studio.actions.describe(control.id)) choice(control.id, action->definition.title);
    }
    choice(customize_layout_action, message("Customize Layout"));
    choice(primary_side_bar_action, message("Primary Side Bar Button"));
    choice(panel_toggle_action, message("Panel Button"));
    choice(secondary_side_bar_action, message("Secondary Side Bar Button"));
    choice(command_center_item, message("Command Center"));
    append_action(studio, items, reset_toolbar_action, "tools", "$(restart_alt)");
    append_back(items);
    open_toolbar_menu(studio, localize("Customize Toolbar"), std::move(items), [&studio, &chrome](std::string_view id) {
        if (id == more_actions) return show_more_actions(studio, chrome);
        auto& workbench = studio.workbench;
        const auto origin = workbench.focus_origin();
        if (!workbench.focus_control(toolbar_overflow_id, origin) &&
                !workbench.focus_control(menu_bar_title("view"), origin))
            workbench.focus_control(application_menu_id, origin);
        if (id == reset_toolbar_action) studio.run_ui_action(id);
        else toggle_item(studio, false, id);
        show_more_actions(studio, chrome);
    });
}

void customize_status(StudioHost& studio) {
    // Keep conditional items configurable even when there is no alert or file job.
    constexpr std::pair<const char*, const char*> choices[] = {{last_operator_item, message("Last Operation")},
        {file_job_item, message("File Progress")}, {alert_item, message("Alerts")},
        {notification_item, message("Notifications")}};
    std::vector<StudioPickItem> items;
    for (const auto& [id, title] : choices) {
        const bool visible = !contains(studio.preferences.hidden(true), id);
        items.push_back({id, visible ? localize("Hide {tool}", {{"tool", localize(title)}}) :
            localize("Show {tool}", {{"tool", localize(title)}})});
    }
    append_action(studio, items, reset_status_action);
    studio.open_picker(localize("Customize Status Bar"), std::move(items), [&studio](std::string_view id) {
        studio.workbench.focus_control(status_control_id(customize_status_item), studio.workbench.focus_origin());
        if (id == reset_status_action) studio.run_ui_action(id);
        else toggle_item(studio, true, id);
        customize_status(studio);
    });
}

void dismiss_toast(StudioHost& studio, StudioChrome& chrome) {
    if (!chrome.toast) return;
    studio.workbench.hide_overlay(notification_overlay);
    chrome.toast.reset();
    chrome.placed = chrome.paused = false;
}

// Overlay texts are shown as given, so the toast is written again when the language changes.
void write_toast(StudioChrome& chrome) {
    auto& toast = *chrome.toast;
    toast.title = toast.severity == OverlaySeverity::Error ? localize("Error") : "Studio";
    toast.message = localize(chrome.toast_message);
    toast.actions.front().label = localize("Show Notifications");
    chrome.toast_language = language_revision();
}

void show_notifications(StudioHost& studio, StudioChrome& chrome);

auto find_notification(StudioChrome& chrome, std::string_view id) {
    auto& entries = chrome.notifications;
    return std::find_if(entries.begin(), entries.end(), [id](const auto& entry) { return entry.id == id; });
}

void show_notification(StudioHost& studio, StudioChrome& chrome, std::string_view id) {
    const auto entry = find_notification(chrome, id);
    if (entry == chrome.notifications.end()) return show_notifications(studio, chrome);
    std::vector<StudioPickItem> items{{"message", std::string(entry->error ? localize("Error") : localize("Information")),
        std::string(localize(entry->message)), {}, false}};
    if (!entry->action.empty() && entry->generation == studio.generation) append_action(studio, items, entry->action);
    items.push_back({"clear", std::string(localize("Clear Notification"))});
    items.push_back({"back", std::string(localize("Back to Notifications"))});
    // A completion may arrive while either picker is open. Never clear or invoke an entry by its row number.
    studio.open_picker(localize("Notification Actions"), std::move(items),
            [&studio, &chrome, key = entry->id](std::string_view command) {
        auto& entries = chrome.notifications;
        const auto current = find_notification(chrome, key);
        if (current != entries.end()) {
            if (command == "clear") {
                if (current->error && current->report == studio.reports && current->message == studio.alert)
                    studio.alert.clear();
                entries.erase(current);
                ++studio.ui_revision;
            } else if (command == current->action && current->generation == studio.generation) {
                studio.run_ui_action(command);
                return;
            }
        }
        show_notifications(studio, chrome);
    });
}

void show_notifications(StudioHost& studio, StudioChrome& chrome) {
    dismiss_toast(studio, chrome);
    std::vector<StudioPickItem> items;
    const auto& entries = chrome.notifications;
    items.reserve(entries.size() + 3);
    if (entries.empty()) items.push_back({"empty", std::string(localize("No notifications")), {}, {}, false});
    for (const auto& entry : entries) {
        const auto text = escape_icons(localize(entry.message));
        items.push_back({entry.id, entry.error ? with_glyph("$(error)", localize("Error: {message}", {{"message", text}})) :
            with_glyph("$(info)", text)});
    }
    const bool quiet = studio.preferences.on(do_not_disturb_setting);
    items.push_back({do_not_disturb_action, std::string(quiet ? localize("Turn Off Do Not Disturb Mode") :
        localize("Turn On Do Not Disturb Mode")), {},
        std::string(studio.preferences.shortcut(do_not_disturb_action))});
    append_action(studio, items, clear_notifications_action);
    studio.open_picker(localize("Notification Center"), std::move(items), [&studio, &chrome](std::string_view id) {
        if (id != clear_notifications_action && id != do_not_disturb_action) return show_notification(studio, chrome, id);
        studio.run_ui_action(id);
        show_notifications(studio, chrome);
    });
}

}

StudioChrome::StudioChrome(std::function<double()> now) : clock(std::move(now)) {
    if (!clock) clock = [] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    };
}

double StudioChrome::toast_delay() const {
    return !toast || paused ? std::numeric_limits<double>::infinity() : std::max(0., expires - clock());
}

void notify(StudioHost& studio, StudioChrome& chrome, std::string message, bool error, std::string action) {
    auto& entries = chrome.notifications;
    const bool alert = error && !studio.alert.empty() && studio.alert == message;
    entries.push_front({"notice-" + std::to_string(++chrome.serial), std::move(message), error, std::move(action),
        studio.generation, alert ? studio.reports : 0});
    if (entries.size() > history_limit) entries.pop_back();
    ++studio.ui_revision;
    studio.notify_accessibility(entries.front().message, error);
    if (!error && studio.preferences.on(do_not_disturb_setting)) return;
    chrome.toast = OverlayWidgetSpec{notification_overlay, {}, {}, {OverlayAction{notification_item, {}}},
        OverlayAnchor::BottomRight, {}, error ? OverlaySeverity::Error : OverlaySeverity::Info};
    chrome.toast_message = entries.front().message;
    write_toast(chrome);
    chrome.expires = chrome.clock() + toast_seconds;
    chrome.placed = chrome.paused = false;
    chrome.alert_toast = alert;
}

void place_notifications(StudioHost& studio, StudioChrome& chrome, float bottom) {
    auto& workbench = studio.workbench;
    const auto event = workbench.take_overlay_event();
    if (!chrome.toast) return;
    if (event && event->overlay_id == notification_overlay && chrome.placed) {
        dismiss_toast(studio, chrome);
        if (event->action_id == notification_item) studio.run_ui_action(notification_item);
        return;
    }
    if ((chrome.alert_toast && studio.alert.empty()) ||
            (studio.preferences.on(do_not_disturb_setting) && chrome.toast->severity != OverlaySeverity::Error))
        return dismiss_toast(studio, chrome);
    static const auto close = overlay_control_id(notification_overlay);
    static const auto open = overlay_control_id(notification_overlay, notification_item);
    const auto focus = workbench.focused_control();
    const bool focused = focus == close || focus == open;
    if (chrome.paused && !focused) chrome.expires = chrome.clock() + toast_seconds;
    chrome.paused = focused;
    if (chrome.toast_delay() == 0) return dismiss_toast(studio, chrome);
    if (chrome.toast_language != language_revision()) write_toast(chrome);
    workbench.place_overlay(*chrome.toast, {0, studio.title_height, static_cast<float>(studio.frame.width),
        bottom - studio.title_height});
    chrome.placed = true;
}

bool toolbar_visible(const StudioHost& studio, std::string_view id) {
    return !contains(studio.preferences.hidden(false), id);
}

StatusBarSnapshot chrome_status_bar(const StudioHost& studio, const StudioChrome& chrome, std::string_view file_job) {
    const bool quiet = studio.preferences.on(do_not_disturb_setting);
    const auto visible = [&](std::string_view id) { return !contains(studio.preferences.hidden(true), id); };
    StatusBarSnapshot snapshot{"studio/status", std::string(localize("Status Bar")), {}};
    auto& items = snapshot.items;
    items.reserve(5);
    // Fit right-aligned actions before a long alert. StatusBarView still tabs from the visual left.
    const bool bell = visible(notification_item);
    if (bell) {
        const auto count = chrome.notifications.size();
        auto& item = items.emplace_back();
        item.id = item.target = notification_item;
        item.label = with_glyph("$(notifications)",
            quiet ? localize("Do Not Disturb") : localize("Notifications"));
        if (count) item.label += " (" + std::to_string(count) + ")";
        item.description = localize("Show Notifications");
        item.compact_label = quiet ? with_glyph("$(notifications)", localize("DND")) : "$(notifications)";
        item.alignment = StatusAlignment::Right;
    }
    auto& customize = items.emplace_back();
    customize.id = customize.target = customize_status_item;
    customize.label = "$(tune)";
    customize.description = localize("Customize Status Bar");
    customize.alignment = StatusAlignment::Right;
    if (!bell && quiet) {
        customize.label = with_glyph("$(tune)", localize("Customize Status Bar"));
        customize.label += " · ";
        customize.label += localize("Do Not Disturb");
        customize.compact_label = with_glyph("$(tune)", localize("DND"));
    }
    if (visible(last_operator_item)) {
        auto& item = items.emplace_back();
        item.id = last_operator_item;
        item.enabled = studio.undo.can_undo();
        item.action = item.enabled;
        item.label = item.enabled ? localize(studio.undo.undo_label()) : localize("No changes");
        if (item.enabled) item.description = localize("Undo");
        if (item.enabled) item.target = undo_action;
    }
    if (!file_job.empty() && visible(file_job_item)) {
        auto& job = items.emplace_back();
        job.id = file_job_item;
        job.label = escape_icons(file_job);
        job.action = false;
    }
    if (!studio.alert.empty() && visible(alert_item)) {
        auto& warning = items.emplace_back();
        warning.id = alert_item;
        warning.label = with_glyph("$(warning)", escape_icons(localize(studio.alert)));
        warning.description = localize("Dismiss");
        warning.alert = true;
    }
    return snapshot;
}

void add_chrome_actions(StudioHost& studio, StudioChrome& chrome) {
    studio.add_ui_action("studio.ui.open-view", message("Open View..."), [&studio] { open_view(studio); }, {}, {}, 0);
    studio.add_ui_action(more_actions, message("More Actions"),
        [&studio, &chrome] { show_more_actions(studio, chrome); });
    studio.add_ui_action(customize_toolbar_action, message("Customize Toolbar..."),
        [&studio, &chrome] { customize_toolbar(studio, chrome); }, {}, {}, 3);
    studio.add_ui_action(reset_toolbar_action, message("Reset Toolbar"), [&studio] {
        studio.preferences.set_hidden(false, {});
    }, [&studio] {
        ActionStatus status;
        status.enabled = !studio.preferences.hidden(false).empty();
        return status;
    });
    studio.add_ui_action(customize_status_item, message("Customize Status Bar..."),
        [&studio] { customize_status(studio); }, {}, {}, 3);
    studio.add_ui_action(reset_status_action, message("Reset Status Bar"), [&studio] {
        studio.preferences.set_hidden(true, {});
    }, [&studio] {
        ActionStatus status;
        status.enabled = !studio.preferences.hidden(true).empty();
        return status;
    });
    studio.add_ui_action(notification_item, message("Show Notifications"),
        [&studio, &chrome] { show_notifications(studio, chrome); }, {}, {}, 8);
    studio.add_ui_action(clear_notifications_action, message("Clear All Notifications"), [&studio, &chrome] {
        dismiss_toast(studio, chrome);
        chrome.notifications.clear();
        studio.alert.clear();
        ++studio.ui_revision;
    }, [&chrome] {
        ActionStatus status;
        status.enabled = !chrome.notifications.empty();
        return status;
    });
    studio.add_ui_action(do_not_disturb_action, message("Toggle Do Not Disturb Mode"), [&studio] {
        studio.preferences.toggle(do_not_disturb_setting);
    }, [&studio] {
        ActionStatus status;
        status.checked = studio.preferences.on(do_not_disturb_setting);
        return status;
    }, {}, 8);
}

}
