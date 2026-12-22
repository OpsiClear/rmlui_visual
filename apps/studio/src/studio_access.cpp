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

std::string guide(std::string_view heading, std::string_view text) {
    std::string result;
    result.reserve(heading.size() + 1 + text.size());
    result += heading;
    result += '\n';
    result += text;
    return result;
}

void add_sentence(std::string& text, std::string_view sentence) {
    text += ' ';
    text += sentence;
}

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
        reading.navigation = guide(localize("Table"), localize(
            "Tab between the filter, column headers and rows. On a header use Left/Right to "
            "resize by 8, Shift+Left/Right for 1 or Home to reset. Enter sorts a sortable column. "
            "In rows, Up/Down selects; hold Shift to extend the selection. Left/Right scrolls columns. "
            "Ctrl+Left or Ctrl+Right jumps to the first or last column."));
    } else if (inside("rv-agent")) {
        reading.navigation = guide(localize("Assistant"), localize(
            "Tab between the conversation, message and provider controls. Enter sends "
            "a message, Shift+Enter starts a new line and Escape stops a request. Turn on Selection to include "
            "the current selection in your next message."));
    } else if (inside("property") || inside("controls-pane")) {
        reading.navigation = guide(localize("Inspector"), localize(
            "Tab and Shift+Tab move between fields and buttons. Enter applies an edit "
            "or runs a button. Use arrow keys to change a choice."));
    } else if (inside("timeline")) {
        reading.navigation = guide(localize("Timeline"), localize(
            "Tab between transport controls and the timeline. In the rows, Ctrl+arrows "
            "move between items. Enter selects, Shift+F10 opens actions, Space plays or pauses, Left/Right steps "
            "frames and Escape cancels a gesture or clears the selection."));
    } else if (element && element->GetTagName() == "viewport-view") {
        reading.navigation = guide(localize("Viewport"), localize(
            "Use the arrow keys to orbit and + or - to zoom the camera. "
            "B starts box selection and Escape cancels it."));
    } else {
        reading.navigation = guide("Studio", localize(
            "Use Tab and Shift+Tab to reach controls. Enter or Space runs a focused button. "
            "Alt opens the menu bar. Use Left/Right to move and Down to open a menu."));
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
        if (menu) reading.navigation = guide(localize("Menu"), localize(
            "Up/Down moves between available commands. Home/End goes to the first "
            "or last. Enter runs the selection; Escape closes the menu."));
        else {
            reading.navigation = guide(localize("Quick Input"), localize(
                "Type to filter. Use Up/Down to move, Tab to reach extra controls, "
                "Enter to accept and Escape to cancel without changing the selection."));
            if (std::any_of(frame.controls.begin(), frame.controls.end(), [](const auto& n) { return n.multiple; }))
                add_sentence(reading.navigation, localize("Ctrl+Space toggles a choice."));
        }
        return reading;
    }
    if (!focus) return content_reading(studio);
    Reading reading{description(*focus), {}, focus->bounds};
    const auto* parent = control(frame, focus->parent);
    const auto role = parent ? parent->role : AccessibleRole::Group;
    if (role == AccessibleRole::Tree || role == AccessibleRole::List) {
        reading.navigation = guide(parent->name, localize(
            "Up/Down moves between rows. Home/End goes to the first or last. "
            "Enter selects the focused row."));
        if (role == AccessibleRole::Tree)
            add_sentence(reading.navigation,
                localize("Left/Right collapses or expands a branch or moves to its parent or child."));
    } else if (role == AccessibleRole::Toolbar) {
        reading.navigation = guide(localize("Toolbar"), localize(
            "Tab and Shift+Tab move between buttons. Enter or Space runs a command. "
            "More Actions includes commands not shown on the toolbar."));
    } else if (role == AccessibleRole::Status) {
        reading.navigation = guide(localize("Status Bar"), localize(
            "Left/Right moves between actions. Home/End moves to the first or last. "
            "Enter runs the focused action. "
            "Show Notifications opens the history. Customize Status Bar changes which items are visible."));
    } else if (role == AccessibleRole::MenuBar) {
        reading.navigation = guide(localize("Menu Bar"), localize(
            "Left/Right moves between menus. Down or Enter opens the selected menu. "
            "Escape returns to the previous control."));
    } else if (role == AccessibleRole::TabList && parent->id == "activity") {
        reading.navigation = guide(localize("Activity Bar"), localize(
            "Use Up/Down on a side rail or Left/Right on a horizontal bar. "
            "Home/End goes to the first or last destination. Enter or Space opens the focused destination."));
    } else if (role == AccessibleRole::TabList && parent->id.rfind("header/workbench.editors.", 0) == 0) {
        reading.navigation = guide(localize("Editor Tabs"), localize(
            "Tab and Shift+Tab move focus. Enter selects the focused editor. "
            "Shift+F10 opens tab actions including moving and splitting."));
        const auto recent = studio.preferences.shortcut("studio.ui.recent-editor");
        if (!recent.empty()) add_sentence(reading.navigation,
            localize("{shortcut} switches recent editors.", {{"shortcut", recent}}));
    } else if (role == AccessibleRole::TabList) {
        reading.navigation = guide(parent->name, localize(
            "Tab and Shift+Tab move between destinations. Enter or Space "
            "selects the focused view."));
    } else {
        const auto heading = parent && !parent->name.empty() ? std::string_view(parent->name) : localize("Workbench");
        reading.navigation = guide(heading, localize(
            "Tab and Shift+Tab move between controls. Enter or Space runs the focused action."));
    }
    return reading;
}

void paragraph(std::string& text, std::string_view added) {
    if (added.empty()) return;
    if (!text.empty()) text += "\n\n";
    text += added;
}

}

StudioAccess::StudioAccess() : play(system_signal) {}
StudioAccess::~StudioAccess() = default;

void StudioAccess::install(StudioHost& studio, GlfwInputOptions& routing) {
    const auto add = [&](const char* id, const char* title, const char* shortcut) {
        studio.add_ui_action(id, title, [this, &studio, id] { show(studio, id); }, {}, shortcut, 9);
    };
    add(view_action, message("Open Accessible View"), "Alt+F2");
    add(help_action, message("Accessibility Help"), "Alt+F1");
    add(hover_action, message("Lock and Focus Hover"), "Ctrl+Alt+H");
    studio.add_ui_action(signals_action, message("Toggle Accessibility Signals"), [&studio] {
        studio.preferences.toggle(signals_setting);
        ++studio.ui_revision;
    }, [&studio] {
        ActionStatus status;
        status.checked = studio.preferences.on(signals_setting);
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
    std::string text;
    const auto add_error = [&text](std::string_view error) {
        paragraph(text, localize("Error: {message}", {{"message", localize(error)}}));
    };
    const auto add_progress = [&text](std::string_view shown) {
        if (!shown.empty()) paragraph(text, localize("Progress: {message}", {{"message", shown}}));
    };
    if (mode == ReaderMode::Help) {
        text = std::move(reading.navigation);
        if (!reading.label.empty())
            paragraph(text, localize("Focused: {control}", {{"control", reading.label}}));
        if (const auto* focus = control(frame, frame.focused)) {
            const auto state = [&text](std::string_view value) {
                paragraph(text, localize("State: {state}", {{"state", value}}));
            };
            if (focus->selected) state(*focus->selected ? localize("Selected") : localize("Not selected"));
            if (focus->checked) state(*focus->checked ? localize("Checked") : localize("Not checked"));
            if (focus->expanded) state(*focus->expanded ? localize("Expanded") : localize("Collapsed"));
        }
        if (!studio.workbench.modal_open())
            paragraph(text, localize("F6 and Shift+F6 leave this region for the next or previous one."));
        const auto shortcut = [&](const char* id, std::string_view label) {
            const auto key = studio.preferences.shortcut(id);
            if (!key.empty()) paragraph(text, std::string(key).append(": ").append(label));
        };
        shortcut(view_action, localize("Read recent messages and the current hover in Accessible View."));
        shortcut(hover_action, localize("Lock the hover. Tab to its action, then press Enter."));
        paragraph(text, localize("Use {command} to enable or mute progress and error sounds.",
            {{"command", localize("Toggle Accessibility Signals")}}));
    } else {
        if (mode == ReaderMode::View) {
            if (studio.file_operation != FileOperation::None) add_progress(localize(progress_));
            const auto history = studio.notification_history();
            if (!studio.alert.empty() && std::none_of(history.begin(), history.end(), [&](const auto& item) {
                    return item.error && item.message == studio.alert;
                })) add_error(studio.alert);
            for (const auto& item : history) {
                if (item.error) add_error(item.message);
                else paragraph(text, localize("Notification: {message}", {{"message", localize(item.message)}}));
            }
            static const auto toast = std::string("overlay/") + notification_overlay;
            static const auto alert = std::string("studio/status/") + alert_item;
            for (const auto& node : frame.controls) {
                if (!node.live || node.parent == toast || node.id == alert) continue;
                if (node.range) {
                    const auto* parent = control(frame, node.parent);
                    std::string amount = parent ? parent->name : node.name;
                    if (!amount.empty()) amount += " — ";
                    amount += localize("{value} of {total}", {
                        {"value", std::to_string(static_cast<std::uint64_t>(node.range->value))},
                        {"total", std::to_string(static_cast<std::uint64_t>(node.range->maximum))}});
                    add_progress(amount);
                } else paragraph(text, node.name);
            }
        }
        if (tooltip) {
            if (mode == ReaderMode::View && !tooltip->name.empty())
                paragraph(text, localize("Hover: {text}", {{"text", tooltip->name}}));
            else paragraph(text, tooltip->name);
            reading.anchor = tooltip->bounds;
            reading.anchor.height = 0;
        } else paragraph(text, reading.label);
        if (text.empty()) text = std::move(reading.navigation);
    }
    // The snapshot stays readable when a toast expires, the pointer moves or a job finishes.
    if (!reader_) reader_ = std::make_unique<StudioReader>(studio);
    reader_->open(mode, std::move(text), reading.anchor);
}

void StudioAccess::notify(StudioHost& studio, std::string_view message, bool error) {
    if (error && !message.empty() && studio.preferences.on(signals_setting)) play(StudioSignal::Error);
}

void StudioAccess::progress(StudioHost& studio, std::string_view message) {
    progress_ = message;
    const auto& preferences = studio.preferences;
    if (preferences.on(signals_setting) && !preferences.on(do_not_disturb_setting)) play(StudioSignal::Progress);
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
        auto& status = frame.controls.emplace_back("host/studio/progress", "", std::string(localize(progress_)),
            AccessibleRole::Status, box);
        status.live = !studio.preferences.on(do_not_disturb_setting);
    }
}

bool StudioAccess::route(const AccessibilityRequest& request) { return open() && reader_->route(request); }

void StudioAccess::render(StudioHost& studio, int width, int height) {
    if (open()) reader_->render(*studio.backend, width, height);
}

}
