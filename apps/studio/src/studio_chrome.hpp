#pragma once

#include <rmlui_visual/status_bar.hpp>
#include <rmlui_visual/widgets.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

struct Studio;
struct StudioHost;

struct StudioNotification {
    std::string id, message;
    bool error = false;
    std::string action;
    std::uint64_t generation = 0, report = 0;
};

struct StudioChrome {
    explicit StudioChrome(std::function<double()> clock = {});
    const StudioNotification* latest() const { return notifications.empty() ? nullptr : &notifications.front(); }
    double toast_delay() const;

    std::function<double()> clock;
    std::deque<StudioNotification> notifications;
    std::uint64_t serial = 0;
    std::optional<OverlayWidgetSpec> toast;
    // The toast's untranslated message, and the language that its texts were written in.
    std::string toast_message;
    std::uint64_t toast_language = 0;
    double expires = 0;
    bool placed = false, paused = false, alert_toast = false;
};

void add_chrome_actions(StudioHost& studio, StudioChrome& chrome);
bool toolbar_visible(const StudioHost& studio, std::string_view id);
StatusBarSnapshot chrome_status_bar(const StudioHost& studio, const StudioChrome& chrome, std::string_view file_job);
void notify(StudioHost& studio, StudioChrome& chrome, std::string message, bool error = false, std::string action = {});
void place_notifications(StudioHost& studio, StudioChrome& chrome, float bottom);

namespace studio_check {
void check_chrome(Studio& studio, double& seconds);
}

}
