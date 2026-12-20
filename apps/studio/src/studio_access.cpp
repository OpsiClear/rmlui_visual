#include "studio_access.hpp"
#include "studio_host.hpp"
#include "studio_reader.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#else
#include <cstdio>
#include <dlfcn.h>
#endif

#include <algorithm>
#include <limits>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto help_action = "studio.ui.accessibility-help";
constexpr auto view_action = "studio.ui.accessible-view";
constexpr auto hover_action = "studio.ui.focus-hover";
constexpr auto signals_action = "studio.ui.toggle-signals";

#if !defined(_WIN32) && !defined(__APPLE__)
// Desktop event sounds are optional on Unix. Load them only on the first unmuted event.
struct ca_context;
class DesktopSounds {
    using Create = int (*)(ca_context**);
    using Destroy = int (*)(ca_context*);
    using Play = int (*)(ca_context*, std::uint32_t, ...);
    void* library_ = dlopen("libcanberra.so.0", RTLD_LAZY | RTLD_LOCAL);
    ca_context* context_ = nullptr;
    Destroy destroy_ = nullptr;
    Play play_ = nullptr;

public:
    DesktopSounds() {
        if (!library_) return;
        const auto create = reinterpret_cast<Create>(dlsym(library_, "ca_context_create"));
        destroy_ = reinterpret_cast<Destroy>(dlsym(library_, "ca_context_destroy"));
        play_ = reinterpret_cast<Play>(dlsym(library_, "ca_context_play"));
        if (create && destroy_ && play_ && create(&context_) < 0) context_ = nullptr;
    }
    ~DesktopSounds() {
        if (context_) destroy_(context_);
        if (library_) dlclose(library_);
    }
    void play(StudioSignal signal) {
        const auto id = signal == StudioSignal::Error ? "dialog-error" : "message";
        if (!context_ || play_(context_, 0, "event.id", id, static_cast<const char*>(nullptr)) < 0)
            std::fputc('\a', stderr);
    }
};
#endif

void system_signal(StudioSignal signal) {
#ifdef _WIN32
    MessageBeep(signal == StudioSignal::Error ? MB_ICONERROR : MB_ICONASTERISK);
#elif defined(__APPLE__)
    AudioServicesPlaySystemSound(kSystemSoundID_UserPreferredAlert);
#else
    static DesktopSounds sounds;
    sounds.play(signal);
#endif
}

const AccessibleControl* control(const AccessibilityFrame& frame, std::string_view id) {
    if (id.empty()) return nullptr;
    const auto found = std::find_if(frame.controls.begin(), frame.controls.end(),
        [id](const auto& node) { return node.id == id; });
    return found == frame.controls.end() ? nullptr : &*found;
}

std::string description(const AccessibleControl& node) {
    if (node.help.empty()) return node.name;
    if (node.help.compare(0, node.name.size(), node.name) == 0) return node.help;
    return node.name + " — " + node.help;
}

struct Reading {
    std::string label, navigation;
    Rect anchor;
};

Reading content_reading(StudioHost& studio) {
    auto* element = studio.content->GetFocusElement();
    if (element == studio.content_parked.get() && studio.content_return) element = studio.content_return.get();
    const auto inside = [element](const char* name) {
        for (auto* node = element; node; node = node->GetParentNode())
            if (node->IsClassSet(name)) return true;
        return false;
    };
    Reading reading;
    if (element) {
        const auto ratio = studio.frame.framebuffer_scale;
        const auto origin = element->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
        reading.anchor = {origin.x / ratio, origin.y / ratio, size.x / ratio, size.y / ratio};
        reading.label = element->GetAttribute<Rml::String>("aria-label", "");
        const auto title = element->GetAttribute<Rml::String>("title", "");
        if (!title.empty() && title != reading.label) {
            if (!reading.label.empty()) reading.label += " — ";
            reading.label += title;
        }
    }
    if (inside("rv-table")) {
        reading.navigation = "Table\nTab between the filter, column headers and rows. On a header use Left/Right to "
            "resize by 8, Shift+Left/Right for 1 or Home to reset. Enter sorts a sortable column. "
            "In rows, Up/Down selects; hold Shift to extend the selection. Left/Right scrolls columns. "
            "Ctrl+Left or Ctrl+Right jumps to the first or last column.";
    } else if (inside("rv-agent")) {
        reading.navigation = "Assistant\nTab between the conversation, message and provider controls. Enter sends "
            "a message, Shift+Enter starts a new line and Escape stops a request. Turn on Selection to include "
            "the current selection in your next message.";
    } else if (inside("property") || inside("controls-pane")) {
        reading.navigation = "Inspector\nTab and Shift+Tab move between fields and buttons. Enter applies an edit "
            "or runs a button. Use arrow keys to change a choice.";
    } else if (inside("timeline")) {
        reading.navigation = "Timeline\nTab between transport controls and the timeline. In the rows, Ctrl+arrows "
            "move between items. Enter selects, Shift+F10 opens actions, Space plays or pauses, Left/Right steps "
            "frames and Escape cancels a gesture or clears the selection.";
    } else if (element && element->GetTagName() == "viewport-view") {
        reading.navigation = "Viewport\nUse the arrow keys to orbit and + or - to zoom the camera. "
            "B starts box selection and Escape cancels it.";
    } else {
        reading.navigation = "Studio\nUse Tab and Shift+Tab to reach controls. Enter or Space runs a focused button. "
            "Alt opens the menu bar. Use Left/Right to move and Down to open a menu.";
    }
    return reading;
}

Reading current_reading(StudioHost& studio, const AccessibilityFrame& frame) {
    const auto* focus = control(frame, frame.focused);
    if (studio.workbench.quick_pick_open()) {
        const bool menu = !frame.controls.empty() && frame.controls.front().role == AccessibleRole::Menu;
        const auto selected = std::find_if(frame.controls.begin(), frame.controls.end(),
            [](const auto& item) { return item.selected.value_or(false) && item.role == AccessibleRole::ListItem; });
        if (selected != frame.controls.end() && (!focus || focus->role == AccessibleRole::Edit)) focus = &*selected;
        Reading reading;
        if (focus) {
            reading.label = description(*focus);
            reading.anchor = focus->bounds;
        }
        if (menu) reading.navigation = "Menu\nUp/Down moves between available commands. Home/End goes to the first "
            "or last. Enter runs the selection; Escape closes the menu.";
        else {
            reading.navigation = "Quick Input\nType to filter. Use Up/Down to move, Tab to reach extra controls, "
                "Enter to accept and Escape to cancel without changing the selection.";
            if (std::any_of(frame.controls.begin(), frame.controls.end(), [](const auto& n) { return n.multiple; }))
                reading.navigation += " Ctrl+Space toggles a choice.";
        }
        return reading;
    }
    if (!focus) return content_reading(studio);
    Reading reading{description(*focus), {}, focus->bounds};
    const auto* parent = control(frame, focus->parent);
    const auto role = parent ? parent->role : AccessibleRole::Group;
    if (role == AccessibleRole::Tree || role == AccessibleRole::List) {
        reading.navigation = parent->name + "\nUp/Down moves between rows. Home/End goes to the first or last. "
            "Enter selects the focused row.";
        if (role == AccessibleRole::Tree)
            reading.navigation += " Left/Right collapses or expands a branch or moves to its parent or child.";
    } else if (role == AccessibleRole::Toolbar) {
        reading.navigation = "Toolbar\nTab and Shift+Tab move between buttons. Enter or Space runs a command. "
            "More Actions includes commands not shown on the toolbar.";
    } else if (role == AccessibleRole::Status) {
        reading.navigation = "Status Bar\nLeft/Right moves between actions. Home/End moves to the first or last. "
            "Enter runs the focused action. "
            "Show Notifications opens the history. Customize Status Bar changes which items are visible.";
    } else if (role == AccessibleRole::MenuBar) {
        reading.navigation = "Menu Bar\nLeft/Right moves between menus. Down or Enter opens the selected menu. "
            "Escape returns to the previous control.";
    } else if (role == AccessibleRole::TabList && parent->id == "activity") {
        reading.navigation = "Activity Bar\nUse Up/Down on a side rail or Left/Right on a horizontal bar. "
            "Home/End goes to the first or last destination. Enter or Space opens the focused destination.";
    } else if (role == AccessibleRole::TabList && parent->name == "Editor tabs") {
        reading.navigation = "Editor Tabs\nTab and Shift+Tab move focus. Enter selects the focused editor. "
            "Shift+F10 opens tab actions including moving and splitting.";
        const auto recent = studio.preferences.shortcut("studio.ui.recent-editor");
        if (!recent.empty()) reading.navigation += " " + std::string(recent) + " switches recent editors.";
    } else if (role == AccessibleRole::TabList) {
        reading.navigation = parent->name + "\nTab and Shift+Tab move between destinations. Enter or Space "
            "selects the focused view.";
    } else {
        reading.navigation = parent && !parent->name.empty() ? parent->name : "Workbench";
        reading.navigation += "\nTab and Shift+Tab move between controls. Enter or Space runs the focused action.";
    }
    return reading;
}

void paragraph(std::string& message, std::string_view heading, std::string_view text) {
    if (text.empty()) return;
    if (!message.empty()) message += "\n\n";
    message += heading;
    message += text;
}

}

StudioAccess::StudioAccess() : play(system_signal) {}
StudioAccess::~StudioAccess() = default;

void StudioAccess::install(StudioHost& studio, GlfwInputOptions& routing) {
    const auto add = [&](const char* id, const char* title, const char* shortcut) {
        studio.add_ui_action(id, title, [this, &studio, id] { show(studio, id); }, {}, shortcut, 9);
    };
    add(view_action, "Open Accessible View", "Alt+F2");
    add(help_action, "Accessibility Help", "Alt+F1");
    add(hover_action, "Lock and Focus Hover", "Ctrl+Alt+H");
    studio.add_ui_action(signals_action, std::string("Toggle ") + contract::signals.title, [&studio] {
        studio.preferences.set(&StudioPreferenceValues::signals, !studio.preferences.values().signals);
        ++studio.ui_revision;
    }, [&studio] {
        ActionStatus status;
        status.checked = studio.preferences.values().signals;
        return status;
    }, {}, 9);
    routing.popup_context = [this] { return reader_ ? reader_->active_context() : nullptr; };
    routing.picker_key = [this, &studio, before = std::move(routing.picker_key)](int key, int action, int mods) {
        if (before && before(key, action, mods)) return true;
        for (const auto* id : {help_action, view_action, hover_action}) {
            if (!studio.preferences.matches(id, key, mods)) continue;
            if (action == GLFW_PRESS) show(studio, id);
            return true;
        }
        return false;
    };
}

void StudioAccess::show(StudioHost& studio, std::string_view command) {
    if (open()) return;
    AccessibilityFrame frame;
    studio.workbench.describe_accessibility(frame);
    const auto mode = command == help_action ? ReaderMode::Help :
        command == hover_action ? ReaderMode::Hover : ReaderMode::View;
    const auto* tooltip = mode == ReaderMode::Help ? nullptr : control(frame, "tooltip");
    auto reading = tooltip ? Reading{} : current_reading(studio, frame);
    std::string message;
    if (mode == ReaderMode::Help) {
        message = std::move(reading.navigation);
        paragraph(message, "Focused: ", reading.label);
        if (const auto* focus = control(frame, frame.focused)) {
            if (focus->selected) paragraph(message, "State: ", *focus->selected ? "Selected" : "Not selected");
            if (focus->checked) paragraph(message, "State: ", *focus->checked ? "Checked" : "Not checked");
            if (focus->expanded) paragraph(message, "State: ", *focus->expanded ? "Expanded" : "Collapsed");
        }
        if (!studio.workbench.quick_pick_open())
            message += "\n\nF6 and Shift+F6 leave this region for the next or previous one.";
        const auto shortcut = [&](const char* id, const char* label) {
            const auto key = studio.preferences.shortcut(id);
            if (!key.empty()) paragraph(message, std::string(key) + ": ", label);
        };
        shortcut(view_action, "Read recent messages and the current hover in Accessible View.");
        shortcut(hover_action, "Lock the hover. Tab to its action, then press Enter.");
        message += "\n\nUse Toggle ";
        message += contract::signals.title;
        message += " to enable or mute progress and error sounds.";
    } else {
        if (mode == ReaderMode::View) {
            if (studio.file_operation != FileOperation::None) paragraph(message, "Progress: ", progress_);
            const auto history = studio.notification_history();
            if (!studio.alert.empty() && std::none_of(history.begin(), history.end(), [&](const auto& item) {
                    return item.error && item.message == studio.alert;
                })) paragraph(message, "Error: ", studio.alert);
            for (const auto& item : history)
                paragraph(message, item.error ? "Error: " : "Notification: ", item.message);
            static const auto toast = std::string("overlay/") + notification_overlay;
            for (const auto& node : frame.controls) {
                if (!node.live || node.parent == toast || (!studio.alert.empty() && node.name == studio.alert)) continue;
                if (node.range) {
                    const auto* parent = control(frame, node.parent);
                    std::string text = parent ? parent->name : node.name;
                    if (!text.empty()) text += " — ";
                    text += std::to_string(static_cast<std::uint64_t>(node.range->value)) + " of " +
                        std::to_string(static_cast<std::uint64_t>(node.range->maximum));
                    paragraph(message, "Progress: ", text);
                } else paragraph(message, "", node.name);
            }
        }
        if (tooltip) {
            paragraph(message, mode == ReaderMode::View ? "Hover: " : "", tooltip->name);
            reading.anchor = tooltip->bounds;
            reading.anchor.height = 0;
        } else paragraph(message, "", reading.label);
        if (message.empty()) message = std::move(reading.navigation);
    }
    // The snapshot stays readable when a toast expires, the pointer moves or a job finishes.
    if (!reader_) reader_ = std::make_unique<StudioReader>(studio);
    reader_->open(mode, std::move(message), reading.anchor);
}

void StudioAccess::notify(StudioHost& studio, std::string_view message, bool error) {
    if (error && !message.empty() && studio.preferences.values().signals) play(StudioSignal::Error);
}

void StudioAccess::progress(StudioHost& studio, std::string_view message) {
    progress_ = message;
    const auto& values = studio.preferences.values();
    if (values.signals && !values.do_not_disturb) play(StudioSignal::Progress);
}

bool StudioAccess::open() const { return reader_ && reader_->active_context(); }

double StudioAccess::next_update_delay() const {
    return open() ? reader_->active_context()->GetNextUpdateDelay() : std::numeric_limits<double>::infinity();
}

void StudioAccess::describe(StudioHost& studio, AccessibilityFrame& frame) {
    if (studio.file_operation == FileOperation::None) progress_.clear();
    if (open()) return reader_->describe(frame);
    if (!progress_.empty()) {
        const auto box = studio.workbench.bounds(status_control_id(file_job_item));
        auto& status = frame.controls.emplace_back("host/studio/progress", "", progress_, AccessibleRole::Status, box);
        status.live = !studio.preferences.values().do_not_disturb;
    }
}

bool StudioAccess::route(const AccessibilityRequest& request) { return open() && reader_->route(request); }

void StudioAccess::render(StudioHost& studio, int width, int height) {
    if (open()) reader_->render(*studio.backend, width, height);
}

}
