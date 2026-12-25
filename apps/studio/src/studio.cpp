#include "studio.hpp"

#include <rmlui_visual/agent_tools.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/inspector_stylesheet.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/timeline_stylesheet.hpp>
#include <rmlui_visual/viewport_image.hpp>
#include <rmlui_visual/workbench_layout.hpp>

#include "studio_editors.hpp"
#include "studio_search.hpp"
#include "studio_stylesheet.hpp"
#include "studio_table.hpp"
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
#include "studio_web_bridge.hpp"
#endif

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/StyleSheetContainer.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr auto content_name = "studio-content";
constexpr auto font_family = "Studio Sans";
constexpr auto palette_surface = "palette";
constexpr auto exit_action = "studio.exit";
constexpr auto commands_action = "studio.commands";
constexpr auto clear_command_history = "studio.ui.clear-command-history";
constexpr auto viewport_action = "studio.viewport";
constexpr auto unsaved_marker = "• ";
constexpr float menu_margin = 8;  // dp between a menu and the frame's edges

std::vector<MenuBarMenu> menu_bar() {
    return {{"file", std::string(localize("File")), "menubar.file"},
        {"edit", std::string(localize("Edit")), "menubar.edit"},
        {"view", std::string(localize("View")), "menubar.view"}};
}

Options workbench_options(const std::vector<unsigned char>& font,
        const std::vector<unsigned char>* bold_font, TitleBar title_bar,
        std::function<void(std::string_view)> log) {
    Options options;
    for (const auto& control : toolbar_controls) {
        options.controls.push_back({control.id, Section::Toolbar, 0, control.glyph});
        if (control.layout && std::string_view(control.id) != customize_layout_action)
            options.controls.back().toolbar.role = ToolbarRole::Toggle;
    }
    options.fonts = {{font.data(), font.size(), font_family}};
    if (bold_font && !bold_font->empty())
        options.fonts.push_back({bold_font->data(), bold_font->size(), font_family, false, true});
    options.log = std::move(log);
    options.title_bar = title_bar;
    options.toolbar_context_command = more_actions;
    options.status_context_command = customize_status_item;
    return options;
}

std::unique_ptr<RenderBackend> dawn_backend(GpuDevice& gpu, DawnBackend*& raw) {
    auto backend = std::make_unique<DawnBackend>(gpu);
    raw = backend.get();
    return backend;
}

// The content document's sheet: the workbench's theme sheet, then the studio's, the inspector's and the timeline's.
std::string content_sheet(const std::string& theme_sheet) {
    return theme_sheet + studio_stylesheet + workbench_views_stylesheet + inspector_stylesheet + timeline_stylesheet;
}

std::string content_markup(const std::string& theme_sheet) {
    return "<rml><head><style>" + content_sheet(theme_sheet) + "</style></head>"
        "<body id=\"studio\" style=\"font-family: " + std::string(font_family) + "\"><div id=\"studio-panes\"/>"
        "</body></rml>";
}

// The viewport clears to the editor area's background.
void use_editor_background(Studio& studio) {
    const auto color = studio.workbench.theme_color("editor.background");
    if (!color) return;
    studio.viewport.set_clear_color({color->r / 255, color->g / 255, color->b / 255, 1});
}

// The content document's body carries VS Code's theme-type class, as the workbench document's does.
void use_theme_type(Rml::Element& body, ColorThemeType type) {
    body.SetClass("vs", type == ColorThemeType::Light);
    body.SetClass("vs-dark", type == ColorThemeType::Dark);
    body.SetClass("hc-black", type == ColorThemeType::HighContrastDark);
    body.SetClass("hc-light", type == ColorThemeType::HighContrastLight);
    body.SetClass("contrast", type == ColorThemeType::HighContrastDark || type == ColorThemeType::HighContrastLight);
}

// The content document's sheet starts with the workbench's theme sheet, which changes with the theme, the
// customizations and the frame's light and contrast settings. The viewport's background and the body's theme-type
// class change with it. The timeline's canvases read their colors from the sheet when they draw, so the frame that
// replaces it draws them in the new colors.
bool follow_theme(Studio& studio) {
    // The content context holds the one document the studio loaded, whatever element the modules are lent.
    auto* body = studio.content->GetDocument(0);
    use_theme_type(*body, studio.workbench.theme_type());
    const auto& sheet = studio.workbench.theme_stylesheet();
    if (sheet == studio.theme_sheet) return false;
    use_editor_background(studio);
    auto styles = Rml::Factory::InstanceStyleSheetString(content_sheet(sheet));
    if (!styles) throw std::runtime_error("The studio content style sheet did not load");
    body->SetStyleSheetContainer(std::move(styles));
    body->UpdateDocument();
    studio.theme_sheet = sheet;
    return true;
}

// The window callbacks of a studio, and the callbacks they replaced, which they call after their own.
struct WindowWake {
    Studio* studio = nullptr;
    GLFWwindowrefreshfun refresh = nullptr;
    GLFWwindowsizefun size = nullptr;
    GLFWframebuffersizefun framebuffer = nullptr;
    GLFWwindowcontentscalefun scale = nullptr;
    GLFWwindowfocusfun focus = nullptr;
    GLFWwindowclosefun close = nullptr;
};

std::unordered_map<GLFWwindow*, WindowWake>& window_wakes() {
    static std::unordered_map<GLFWwindow*, WindowWake> wakes;
    return wakes;
}

void request_exit(Studio& studio);
void close_requested(GLFWwindow* window);

// A window event asks for a frame and posts an empty event, so a loop that waits for events returns and draws it even
// when GLFW reports the event from inside the wait.
template <auto Previous, class... Args>
void wake_on(GLFWwindow* window, Args... args) {
    const auto found = window_wakes().find(window);
    if (found == window_wakes().end()) return;
    found->second.studio->woken = true;
    glfwPostEmptyEvent();
    if (const auto previous = found->second.*Previous) previous(window, args...);
}

void content_scale_changed(GLFWwindow* window, float x, float y) {
    const auto found = window_wakes().find(window);
    if (found == window_wakes().end()) return;
    auto& scale = found->second.studio->window_content_scale;
    if (scale && std::isfinite(x) && x > 0) scale = x;
    wake_on<&WindowWake::scale>(window, x, y);
}

void indicate_viewport_focus(Rml::Element* target, bool visible) {
    if (target && target->GetTagName() == "viewport-view") target->SetPseudoClass("focus-visible", visible);
}

void window_focus_changed(GLFWwindow* window, int focused) {
    // GLFW deactivation leaves RmlUi's focus in place. Hide the ring without discarding the keyboard target.
    if (!focused) {
        const auto found = window_wakes().find(window);
        if (found == window_wakes().end()) return;
        indicate_viewport_focus(found->second.studio->content->GetFocusElement(), false);
    }
    wake_on<&WindowWake::focus>(window, focused);
}

// Installed before the input router, which calls the focus callback it replaces.
void install_window_wakes(Studio& studio) {
    auto* window = studio.window;
    if (!window_wakes().emplace(window, WindowWake{&studio}).second)
        throw std::logic_error("This GLFW window already has a studio");
    auto& wake = window_wakes().at(window);
    wake.refresh = glfwSetWindowRefreshCallback(window, wake_on<&WindowWake::refresh>);
    wake.size = glfwSetWindowSizeCallback(window, wake_on<&WindowWake::size, int, int>);
    wake.framebuffer = glfwSetFramebufferSizeCallback(window, wake_on<&WindowWake::framebuffer, int, int>);
    wake.scale = glfwSetWindowContentScaleCallback(window, content_scale_changed);
    wake.focus = glfwSetWindowFocusCallback(window, window_focus_changed);
    // A close request that Windows sends as a message does not end a wait by itself.
    wake.close = glfwSetWindowCloseCallback(window, close_requested);
}

template <auto Installed, class Callback>
void restore_window_callback(GLFWwindow* window, Callback (*set)(GLFWwindow*, Callback), Callback previous) {
    const auto current = set(window, previous);
    if (current != Installed) set(window, current);
}

void remove_window_wakes(Studio& studio) {
    const auto found = window_wakes().find(studio.window);
    if (found == window_wakes().end() || found->second.studio != &studio) return;
    const auto& wake = found->second;
    restore_window_callback<wake_on<&WindowWake::refresh>>(studio.window, glfwSetWindowRefreshCallback, wake.refresh);
    restore_window_callback<wake_on<&WindowWake::size, int, int>>(studio.window, glfwSetWindowSizeCallback, wake.size);
    restore_window_callback<wake_on<&WindowWake::framebuffer, int, int>>(studio.window,
        glfwSetFramebufferSizeCallback, wake.framebuffer);
    restore_window_callback<content_scale_changed>(studio.window, glfwSetWindowContentScaleCallback, wake.scale);
    restore_window_callback<window_focus_changed>(studio.window, glfwSetWindowFocusCallback, wake.focus);
    restore_window_callback<close_requested>(studio.window, glfwSetWindowCloseCallback, wake.close);
    window_wakes().erase(found);
}

std::vector<StudioTool> toolbar_tools(const Studio& studio) {
    std::vector<StudioTool> tools;
    tools.reserve(std::size(toolbar_controls));
    for (const auto& control : toolbar_controls) {
        auto& shown = tools.emplace_back();
        auto tool = studio.actions.describe(control.id);
        if (!tool) continue;
        shown.label = display_text(std::move(tool->definition.title));
        shown.enabled = tool->status.enabled;
        if (!control.layout) continue;
        shown.checked = tool->status.checked;
        const auto shortcut = studio.preferences.shortcut(control.id, tool->definition.shortcut);
        if (!shortcut.empty()) shown.help = shown.label + " (" + std::string(shortcut) + ")";
        if (!tool->status.disabled_reason.empty()) {
            if (shown.help.empty()) shown.help = shown.label;
            shown.help += ": ";
            shown.help += localize(tool->status.disabled_reason);
        }
    }
    return tools;
}

// What the parts placed before a frame's dispatch would show now.
StudioShown shown_now(const Studio& studio, std::vector<StudioTool> tools) {
    StudioShown shown;
    shown.revision = studio.document.revision();
    shown.undo_state = studio.undo.state();
    shown.keys = studio.keys.revision();
    shown.reports = studio.reports;
    shown.preferences = studio.preferences.revision();
    shown.ui_revision = studio.ui_revision;
    shown.language = language_revision();
    shown.quick_pick = studio.workbench.quick_pick_open() ? studio.workbench.quick_pick_session() : 0;
    shown.settings_open = studio.settings_pane.is_open();
    shown.selection_revision = studio.selection.revision();
    shown.types = studio.context.types ? studio.context.types->revision() : 0;
    shown.evaluated = studio.context.evaluated ? studio.context.evaluated->revision() : 0;
    shown.stream_revision = studio.session.stream_revision();
    if (const auto* agent = studio.session.agent()) shown.agent_revision = agent->snapshot().revision;
    shown.alert = studio.alert;
    shown.layout = studio.layout.serialize();
    shown.sidebar_preference = studio.controller.layout_state().sidebar_preference();
    shown.pending_focus = studio.controller.pending_focus();
    shown.light = studio.frame.light;
    shown.scale = studio.frame.scale;
    shown.contrast = studio.frame.contrast;
    shown.title = studio.document_title();
    shown.file_operation = studio.file_operation;
    shown.tools = std::move(tools);
    const auto& editors = studio.controller.editors();
    for (std::size_t group = 0; group < editors.group_count(); ++group)
        shown.editors.emplace_back(editors.group(group).tabs, editors.group(group).selected);
    shown.focused_editor = editors.focused();
    shown.editor_revision = editors.decoration_revision();
    return shown;
}

bool same(const StudioShown& a, const StudioShown& b) {
    return a.revision == b.revision && a.undo_state == b.undo_state && a.keys == b.keys && a.reports == b.reports &&
        a.quick_pick == b.quick_pick && a.settings_open == b.settings_open &&
        a.selection_revision == b.selection_revision && a.types == b.types &&
        a.evaluated == b.evaluated && a.stream_revision == b.stream_revision && a.alert == b.alert &&
        a.agent_revision == b.agent_revision && a.layout == b.layout && a.sidebar_preference == b.sidebar_preference &&
        a.pending_focus == b.pending_focus && a.light == b.light && a.scale == b.scale && a.contrast == b.contrast &&
        a.title == b.title && a.file_operation == b.file_operation && a.tools == b.tools && a.editors == b.editors &&
        a.focused_editor == b.focused_editor && a.editor_revision == b.editor_revision &&
        a.preferences == b.preferences && a.ui_revision == b.ui_revision && a.language == b.language;
}

// Seconds before a frame that the window surface could not take is tried again.
constexpr double redraw_retry = .05;

// The earliest deadline across the primary window and any open popup or detached editor.
double update_delay(const Studio& studio) {
    const double content = studio.content ? studio.content->GetNextUpdateDelay() :
        std::numeric_limits<double>::infinity();
    return std::min({studio.workbench.next_update_delay(), content, studio.access.next_update_delay(),
        studio.floating.next_update_delay()});
}

// The bridge stops first, then the input router, then the window callbacks, then the modules in reverse order of
// attachment, then the content press listener and the content context.
void shut_down(Studio& studio) {
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    if (studio.web_bridge) {
        studio.web_bridge->stop();
        studio.web_bridge.reset();
    }
#endif
    studio.floating.shutdown(studio);
    studio.input.reset();
    remove_window_wakes(studio);
    studio.assistant.shutdown();
    studio.objects.reset();
    studio.operators.set_prompt({});
    studio.document.unsubscribe(studio.replace_subscription);
    while (!studio.attached.empty()) studio.detach(*studio.attached.back());
    studio.session.unregister_canonical_scene();
    studio.session.clear_all_stream_overrides();
    studio.content_return.reset();
    studio.content_parked.reset();
    if (studio.context.content) {
        auto* body = studio.content->GetDocument(0);
        body->RemoveEventListener(Rml::EventId::Mousedown, &studio.content_focus, true);
        body->RemoveEventListener(Rml::EventId::Focus, &studio.content_focus, true);
    }
    studio.context.content = nullptr;
    if (studio.content) Rml::RemoveContext(content_name);
    studio.content = nullptr;
}

// The studio's own actions: Exit in the File menu, and the Command Palette, the side bar toggles, Viewport and Timeline
// in the View menu. The title bar also shows the toggles as layout controls. Viewport and Timeline are also in the
// palette. Viewport opens its tab again after it was closed, or selects and focuses it; Timeline reveals the timeline
// in the panel, expanding the panel, and focuses its rows.
void add_studio_actions(Studio& studio) {
    auto& actions = studio.actions;
    constexpr auto view = message("View");
    actions.add({exit_action, message("Exit"), message("File"), "", "", {{"menubar.file", 9, 0}}},
        [&studio] { request_exit(studio); });
    actions.add({commands_action, message("Command Palette..."), view, "Ctrl+Shift+P", "", {{"menubar.view", 0, 0}}},
        [&studio] { studio.open_palette(); });
    studio.add_ui_action(clear_command_history, message("Clear Command History"), [&studio] {
        studio.command_history.clear();
    }, [&studio] {
        const bool available = !studio.command_history.empty();
        return ActionStatus{available, available};
    });
    register_side_bar_toggle(studio, ViewArea::PrimarySideBar);
    register_side_bar_toggle(studio, ViewArea::SecondarySideBar);
    actions.add({viewport_action, message("Viewport"), view, "", "", {{"menubar.view", 2, 0}, {"palette", 2, 0}}},
        [&studio] {
            if (studio.controller.editor_detached(viewport_view)) return studio.floating.dock_containing(viewport_view);
            if (studio.controller.open_editor(viewport_view)) studio.controller.request_focus(viewport_view);
        },
        [&studio] {
            ActionStatus status;
            if (studio.viewport.view()) return status;
            status.enabled = false;
            status.disabled_reason = message("The viewport is not available.");
            return status;
        });
    actions.add({timeline_action, message("Timeline"), view, "", "", {{"menubar.view", 2, 1}, {"palette", 2, 1}}},
        [&studio] {
            exit_studio_zen(studio);
            studio.layout.reveal(timeline_view);
            studio.controller.request_focus(timeline_view);
        },
        [&studio] {
            ActionStatus status;
            if (studio.layout.has_view(timeline_view)) return status;
            status.enabled = false;
            status.disabled_reason = message("The timeline is not available.");
            return status;
        });
    actions.add({controls_action, message("Controls"), view, "", "", {{"menubar.view", 2, 2}, {"palette", 2, 2}}},
        [&studio] {
            exit_studio_zen(studio);
            studio.layout.reveal(controls_view);
            studio.controller.request_focus(controls_view);
        },
        [&studio] {
            ActionStatus status;
            if (studio.layout.has_view(controls_view)) return status;
            status.enabled = false;
            status.disabled_reason = message("Controls are not available.");
            return status;
        });
    actions.add({agent_toggle_action, message("Assistant"), view, "Ctrl+Shift+I", "",
        {{"menubar.view", 2, 3}, {"palette", 2, 3}}},
        [&studio] { studio.assistant.toggle(); },
        [&studio] { return ActionStatus{true, true, studio.assistant.visible()}; });
    actions.add({dismiss_alert_action, message("Dismiss Alert"), view, "", "", {}},
        [&studio] { studio.alert.clear(); },
        [&studio] {
            ActionStatus status;
            status.enabled = !studio.alert.empty();
            return status;
        });
}

// Shows the outcome of a run from the palette, a menu, a prompt, a shortcut, the toolbar, the status bar, a Properties
// commit, the Outliner or a viewport: a refusal becomes the alert, and a run that applies dismisses the alert. The
// message of an exception that a guard caught goes to the log as an error.
void report(Studio& studio, const OperatorResult& result) {
    if (result) {
        studio.alert.clear();
        return;
    }
    if (!result.error.empty()) Rml::Log::Message(Rml::Log::LT_ERROR, "A command failed: %s", result.error.c_str());
    studio.alert = result.reason;
    studio.alert_state = studio.undo.state();
    ++studio.reports;
    notify(studio, studio.alert, true);
}

ActionContext selection_context(const Studio& studio) {
    ActionContext target;
    target.item = studio.selection.primary();
    return target;
}

// Invokes a captured action through the prompt's guard and shows its outcome. An action that ran keeps a refusal that
// it showed itself, as a file command does when a draft or a running job stops it.
bool invoke(Studio& studio, const ActionTarget& target) {
    const auto reports = studio.reports;
    const auto* previous = studio.content->GetFocusElement();
    const auto result = studio.prompt.invoke(studio.actions, target);
    // Navigation and reading a message must not dismiss the alert or remove its focus target.
    if (!result || (studio.reports == reports && target.id().rfind("studio.ui.", 0) != 0)) report(studio, result);
    if (!result || studio.reports != reports) return false;
    // A viewport tool focuses its surface in the content context. The controller must also release chrome's keys.
    const auto* focused = studio.content->GetFocusElement();
    if (focused && focused != previous && studio.workbench.keyboard_active()) {
        const auto& editor = studio.controller.editors().active();
        if (const auto* view = studio.viewport.find_view(editor); view && view->element() == focused)
            studio.controller.request_focus(editor);
    }
    return true;
}

// Runs the toolbar's and the title bar's commands before the controller's dispatch would run them unguarded. A command
// that is no action activates its activity destination, as the controller does.
void run_commands(Studio& studio) {
    for (const auto& command : studio.workbench.take_commands()) {
        if (command == toolbar_overflow_id) {
            // An assistive Invoke need not focus the button. Context gestures already focused their own trigger.
            studio.workbench.focus_control(toolbar_overflow_id, studio.workbench.focus_origin());
            studio.run_ui_action(more_actions);
            continue;
        }
        if (studio.actions.describe(command)) {
            studio.run_ui_action(command);
            continue;
        }
        studio.controller.activate_activity(command);
    }
}

// Whether the open Quick Pick shows the prompt's question.
bool prompting(const Studio& studio) {
    const auto& workbench = studio.workbench;
    return studio.prompt.active() && studio.prompt_session && workbench.quick_pick_open() &&
        workbench.quick_pick_session() == *studio.prompt_session;
}

// A prompt whose Quick Pick closed or another picker replaced is dropped without taking that picker's result. A
// question whose prompt ended, as a Document::replace() ends it, is closed.
void follow_prompt(Studio& studio) {
    if (prompting(studio)) return;
    auto& workbench = studio.workbench;
    const auto& session = studio.prompt_session;
    if (session && workbench.quick_pick_open() && workbench.quick_pick_session() == *session)
        workbench.close_quick_pick();
    studio.prompt.cancel();
    studio.prompt_session.reset();
}

// Opens the prompt's current question in the Quick Pick in place of the palette or menu.
void ask(Studio& studio) {
    auto& workbench = studio.workbench;
    studio.offered.clear();
    studio.menu.reset();
    workbench.open_quick_pick(studio.prompt.prompt());
    if (workbench.quick_pick_open()) {
        if (const auto query = studio.prompt.query(); !query.empty())
            workbench.update_quick_pick(studio.prompt.prompt(), {}, query);
        studio.prompt_session = workbench.quick_pick_session();
    } else {
        studio.prompt.cancel();
        studio.prompt_session.reset();
    }
}

// The registry's prompt: an operator run without a parameter it needs asks for it.
void begin_prompt(Studio& studio, std::string_view id, const ActionContext& context) {
    if (studio.prompt.begin(id, context)) ask(studio);
}

OperatorResult done() {
    OperatorResult result;
    result.done = true;
    return result;
}

// Shows a reason as the alert, as a refused run does. A reason without values stays English, and the alert translates
// it where it shows.
void refuse(Studio& studio, std::string reason) {
    OperatorResult result;
    result.reason = std::move(reason);
    report(studio, result);
}

// Exception messages are fragments, while an alert is a sentence. A catalog holds whole sentences for them.
std::string sentence(std::string text) {
    if (const auto shown = localize(text); shown != text) return std::string(shown);
    if (!text.empty() && text.back() != '.' && text.back() != '!' && text.back() != '?') text += '.';
    return text;
}

bool file_busy(const Studio& studio) { return studio.file_operation != FileOperation::None; }

// New, Open, Save and Save As wait for the running file job, so a stale save can never mark an opened document.
ActionStatus file_status(const Studio& studio) {
    ActionStatus status;
    if (!file_busy(studio)) return status;
    status.enabled = false;
    status.disabled_reason = message("A file operation is in progress.");
    return status;
}

void refuse_busy(Studio& studio) { refuse(studio, file_status(studio).disabled_reason); }

// The path that a question's UTF-8 answer names. Blanks around it and one pair of double quotes, as a copied Windows
// path has, are dropped.
std::filesystem::path typed_path(std::string_view text) {
    constexpr std::string_view blanks = " \t\r\n";
    const auto first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos) return {};
    text = text.substr(first, text.find_last_not_of(blanks) - first + 1);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
    return std::filesystem::u8path(text);
}

// Resolve against the working directory and append a missing output extension before validating or confirming.
std::filesystem::path absolute_path(const std::filesystem::path& file, std::string_view extension = {}) {
    if (file.empty() || file.filename().empty()) return {};
    std::error_code error;
    auto absolute = std::filesystem::absolute(file, error);
    if (error) return {};
    if (!extension.empty()) {
        const auto current = absolute.extension().u8string();
        if (current.size() != extension.size() || !std::equal(current.begin(), current.end(), extension.begin(),
                [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; }))
            absolute += extension;
    }
    return absolute;
}

bool same_file(const std::filesystem::path& a, const std::filesystem::path& b) {
    if (a.empty() || b.empty()) return false;
    std::error_code error;
    return a == b || std::filesystem::equivalent(a, b, error);
}

std::string file_name(const std::filesystem::path& file) { return file.filename().u8string(); }

// The name that a question gives the document: its file's name without the extension, or "Untitled".
std::string document_name(const Studio& studio) {
    return studio.path.empty() ? std::string(localize("Untitled")) : studio.path.stem().u8string();
}

// The path question shows a refusal on its accept row, so the question stays open.
std::string path_refusal(std::string_view text, std::string_view extension) {
    const auto target = absolute_path(typed_path(text), extension);
    if (target.empty()) return std::string(localize("Type a file name."));
    std::error_code error;
    if (std::filesystem::is_directory(target, error))
        return localize("{file} is a folder.", {{"file", file_name(target)}});
    return {};
}

PromptQuestion path_question(std::string_view description, std::string query, std::string_view extension = {}) {
    PromptQuestion question;
    question.parameter = {"path", std::string(description), ParameterType::String, true};
    question.query = std::move(query);
    question.validate = [extension](const DocumentValue& value) {
        return path_refusal(std::get<std::string>(value), extension);
    };
    return question;
}

constexpr auto save_choice = message("Save");
constexpr auto dont_save_choice = message("Don't Save");
constexpr auto replace_choice = message("Replace");
constexpr auto cancel_choice = message("Cancel");

// The answer is the English choice, whatever language the rows show.
PromptQuestion choice_question(std::string description, std::vector<std::string> choices) {
    PromptQuestion question;
    question.labels.reserve(choices.size());
    for (const auto& choice : choices) question.labels.emplace_back(localize(choice));
    question.parameter = {"choice", std::move(description), ParameterType::String, true, std::nullopt,
        std::move(choices)};
    return question;
}

// Asks questions in the Quick Pick in place of the palette or a menu. The answers go to accept, and cancel runs when
// the question ends without them, as when Escape or another picker ends it.
void put(Studio& studio, std::vector<PromptQuestion> questions, std::function<void(const OperatorParams&)> accept,
        std::function<void()> cancel = {}) {
    if (studio.prompt.ask(std::move(questions), std::move(accept), std::move(cancel))) ask(studio);
}

// Runs a file job's completion inside drain(), which no exception may leave: one becomes the alert and the log.
void complete(Studio& studio, const std::function<void()>& completion) {
    const auto result = run_guarded(studio.operators, [&] {
        completion();
        return done();
    });
    if (!result) report(studio, result);
}

// After a file job's completion, a close requested while the job ran is made again.
void after_file_job(Studio& studio) {
    if (std::exchange(studio.close_pending, false)) complete(studio, [&] { request_exit(studio); });
}

// Replaces the document, as New and a completed load do. The new document's objects can reuse the IDs of the old
// one, so the selection is cleared rather than pruned. A listener that throws leaves the document replaced, which the
// new path and the cleared selection follow, and its exception shows as the alert and goes to the log.
void replace_document(Studio& studio, Document&& next, const std::filesystem::path& file) {
    const auto revision = studio.document.revision();
    auto result = run_guarded(studio.operators, [&] {
        studio.document.replace(std::move(next));
        return done();
    });
    if (studio.document.revision() != revision) {
        studio.path = file;
        studio.selection.clear();
    }
    report(studio, result);
    if (result && !file.empty())
        notify(studio, localize("Opened {file}", {{"file", file_name(file)}}), false, viewport_action);
}

// Commits the draft of a focused field in the content, such as a Properties field, as leaving the field does, so a
// save holds what the field shows, and New, Open and Exit count a typed draft as an unsaved change. The timeline's key
// strip commits in its next tick, so its pending draft, focused or queued by a blur, commits through commit_draft()
// first. Returns false, with the reason shown as the alert, when a draft was refused. A Properties refusal that was
// queued before and not shown yet aborts the command too.
bool commit_focused_field(Studio& studio) {
    if (auto refusal = studio.timeline.commit_draft(); !refusal.empty()) {
        refuse(studio, std::move(refusal));
        return false;
    }
    auto* focused = studio.content ? studio.content->GetFocusElement() : nullptr;
    if (dynamic_cast<Rml::ElementFormControl*>(focused)) focused->Blur();
    const auto refusal = studio.inspector.take_refusal();
    if (!refusal) return true;
    report(studio, *refusal);
    return false;
}

using Then = std::function<void()>;

// A worker names its failure in English, and the UI thread translates it.
struct FileWrite {
    bool written = false;
    const char* failure = nullptr;
    int code = 0;
};

// Cancellation after the write but before drain() still has to reconcile a committed file.
template <class Write, class Saved>
void start_save(Studio& studio, const std::filesystem::path& file, Write write, Saved saved) {
    const auto committed = std::make_shared<std::atomic<bool>>(false);
    studio.file_job = studio.jobs.submit<FileWrite>([file, write = std::move(write), committed](JobProgress& progress) {
        const FileWrite result = write(file, progress);
        *committed = result.written;
        return result;
    }, [&studio, file, saved = std::move(saved), committed](JobResult<FileWrite> result) {
        studio.file_operation = FileOperation::None;
        complete(studio, [&] {
            if (!*committed) {
                if (result.cancelled) return;
                const auto reason = result.value && result.value->failure ?
                    localize(result.value->failure, {{"code", std::to_string(result.value->code)}}) :
                    sentence(result.error);
                studio.file_alert = localize("Could not save {file}: {reason}",
                    {{"file", file_name(file)}, {"reason", reason}});
                refuse(studio, studio.file_alert);
                return;
            }
            saved(file, result.cancelled);
        });
        after_file_job(studio);
    });
    studio.file_operation = FileOperation::Save;
    studio.access.progress(studio, message("Saving…"));
}

void report_saved(Studio& studio, const std::filesystem::path& file, std::string action = {}) {
    if (!studio.file_alert.empty() && studio.alert == studio.file_alert) studio.alert.clear();
    studio.file_alert.clear();
    notify(studio, localize("Saved {file}", {{"file", file_name(file)}}), false, std::move(action));
}

// Only a project save marks the state copied on the UI thread. Later edits must stay unsaved.
bool save_to(Studio& studio, const std::filesystem::path& file, Then then) {
    if (file_busy(studio) || file.empty()) return false;
    const auto snapshot = std::make_shared<const Document>(studio.document);
    const auto state = studio.undo.state();
    const auto generation = studio.generation;
    start_save(studio, file, [snapshot](const auto& target, JobProgress&) {
        save_project(*snapshot, target);
        return FileWrite{true};
    }, [&studio, state, generation, then = std::move(then)](const auto& target, bool cancelled) {
        if (studio.generation != generation) return;
        studio.path = target;
        studio.undo.mark_saved(state);
        report_saved(studio, target, save_as_action);
        if (then && !cancelled) then();
    });
    return true;
}

// Saves to a file once a focused field's draft is committed, and runs then after the save succeeded.
void save_now(Studio& studio, const std::filesystem::path& file, Then then) {
    if (file_busy(studio)) return refuse_busy(studio);
    if (!commit_focused_field(studio)) return;
    save_to(studio, file, std::move(then));
}

void ask_replace(Studio& studio, const std::filesystem::path& file, Then confirmed) {
    auto question = localize("Do you want to replace {file}?", {{"file", file_name(file)}});
    put(studio, {choice_question(std::move(question), {replace_choice, cancel_choice})},
        [confirmed = std::move(confirmed)](const OperatorParams& answers) {
            if (std::get<std::string>(answers.at("choice")) == replace_choice) confirmed();
        });
}

// Save As asks for a path, starting from the document's own, and asks before it replaces another existing file. The
// path resolves against the working directory when the user answers.
void ask_save_as(Studio& studio, Then then) {
    put(studio, {path_question(localize("The project file to save to, relative to the working "
        "directory."), studio.path.u8string(), project_extension)}, [&studio, then](const OperatorParams& answers) {
        const auto file = absolute_path(typed_path(std::get<std::string>(answers.at("path"))), project_extension);
        std::error_code error;
        if (!same_file(file, studio.path) && std::filesystem::exists(file, error))
            return ask_replace(studio, file, [&studio, file, then] { save_now(studio, file, then); });
        save_now(studio, file, then);
    });
}

void ask_save_image(Studio& studio, const ViewportView& view) {
    // Snapshot the displayed texture, including its guides, before the picker opens. A split can be closed or
    // moved to another window while the user chooses a path; neither the prompt nor the worker borrows the view.
    const int width = view.texture_width(), height = view.texture_height();
    auto pixels = std::make_shared<const std::vector<std::uint8_t>>(
        studio.gpu.read_pixels(view.texture(), 0, 0, width, height));
    auto save = [&studio, pixels = std::move(pixels), width, height](const std::filesystem::path& file, bool replace) {
        if (file_busy(studio)) return refuse_busy(studio);
        start_save(studio, file, [pixels, width, height, replace](const auto& target, JobProgress& progress) {
            const auto png = encode_full_viewport_png(*pixels, width, height);
            if (progress.cancelled()) return FileWrite{};
            const auto error = replace ? save_file_atomically(target, png) : create_file_atomically(target, png);
            if (error == std::errc::file_exists)
                return FileWrite{false, message("A file appeared at this path. Save again to confirm replacement.")};
            if (error) return FileWrite{false, message("Cannot write the PNG file (error {code})."), error.value()};
            return FileWrite{true};
        }, [&studio](const auto& target, bool) { report_saved(studio, target); });
    };
    put(studio, {path_question(localize("Save the viewport image as PNG, relative to the working "
        "directory."), "render.png", ".png")}, [&studio, save = std::move(save)](const OperatorParams& answers) {
        const auto file = absolute_path(typed_path(std::get<std::string>(answers.at("path"))), ".png");
        std::error_code error;
        if (std::filesystem::exists(std::filesystem::symlink_status(file, error)))
            return ask_replace(studio, file, [save, file] { save(file, true); });
        save(file, false);
    });
}

// Save writes the document's file even without changes, and asks for a path as Save As does for an untitled one.
void request_save(Studio& studio, Then then) {
    if (studio.path.empty()) return ask_save_as(studio, std::move(then));
    save_now(studio, studio.path, std::move(then));
}

// Asks Save, Don't Save or Cancel about the document's changes before proceed replaces or closes the document. Save
// runs again after the save succeeded, which asks again when the document changed meanwhile. ended runs first
// whenever the question ends, answered or not.
void ask_unsaved(Studio& studio, Then proceed, Then again, Then ended = {}) {
    const auto question = choice_question(localize("Save changes to {file}?", {{"file", document_name(studio)}}),
        {save_choice, dont_save_choice, cancel_choice});
    put(studio, {question}, [&studio, proceed, again, ended](const OperatorParams& answers) {
        if (ended) ended();
        const auto& choice = std::get<std::string>(answers.at("choice"));
        if (choice == save_choice) request_save(studio, again);
        else if (choice == dont_save_choice) proceed();
    }, ended);
}

void new_document(Studio& studio) { replace_document(studio, Document(), {}); }

void request_new(Studio& studio) {
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    if (studio.web_bridge && studio.web_bridge->request_new([](StudioHost& host) {
            auto& target = static_cast<Studio&>(host);
            // A remote request must not blur a desktop field or dismiss a local prompt.
            auto* focused = target.content ? target.content->GetFocusElement() : nullptr;
            return !file_busy(target) && !target.workbench.modal_open() && !target.prompt.active() &&
                !dynamic_cast<Rml::ElementFormControl*>(focused) && commit_focused_field(target);
        }, [](StudioHost& host) { new_document(static_cast<Studio&>(host)); })) return;
#endif
    if (!commit_focused_field(studio)) return;
    if (!studio.undo.modified()) return new_document(studio);
    ask_unsaved(studio, [&studio] { new_document(studio); }, [&studio] { request_new(studio); });
}

void start_open(Studio& studio, const std::filesystem::path& file) {
    if (!studio.open(file)) refuse_busy(studio);
}

void request_open(Studio& studio, const std::filesystem::path& file) {
    if (!commit_focused_field(studio)) return;
    if (!studio.undo.modified()) return start_open(studio, file);
    ask_unsaved(studio, [&studio, file] { start_open(studio, file); }, [&studio, file] { request_open(studio, file); });
}

// Open asks for a path, which resolves against the working directory when the user answers, and then asks about
// unsaved changes.
void ask_open(Studio& studio) {
    put(studio, {path_question(localize("The project file to open, relative to the working "
        "directory."), {})}, [&studio](const OperatorParams& answers) {
        request_open(studio, absolute_path(typed_path(std::get<std::string>(answers.at("path")))));
    });
}

// Exit and a request to close the window. A focused field's draft commits first, and a refused one keeps the window
// open with its reason. An unmodified document then closes at once. Unsaved changes ask Save, Don't Save or Cancel,
// once while the question is open: Save closes after the save succeeded, Don't Save closes, and Cancel or Escape keeps
// the window open. A request made while a file job runs waits for the job's completion.
void request_exit(Studio& studio) {
    if (studio.exit_question) return;
    if (file_busy(studio)) {
        studio.close_pending = true;
        return;
    }
    if (!commit_focused_field(studio)) return;
    const auto close = [&studio] {
        studio.exit_approved = true;
        glfwSetWindowShouldClose(studio.window, GLFW_TRUE);
    };
    if (!studio.undo.modified()) return close();
    studio.exit_question = true;
    ask_unsaved(studio, close,
        [&studio] { request_exit(studio); }, [&studio] { studio.exit_question = false; });
}

// A close request wakes the loop. While the document has unsaved changes or a file job runs, the window stays open and
// the request goes on as Exit does. GLFW sets the close flag before it calls this.
void close_requested(GLFWwindow* window) {
    const auto found = window_wakes().find(window);
    if (found == window_wakes().end()) return;
    auto& studio = *found->second.studio;
    studio.woken = true;
    glfwPostEmptyEvent();
    if (const auto previous = found->second.close) previous(window);
    if (!glfwWindowShouldClose(window)) return;
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    // An exception must not leave GLFW's callback, so it shows as the alert.
    complete(studio, [&] { request_exit(studio); });
}

// The custom window control sets the flag without GLFW's close callback. Check it before the loop can exit.
void follow_close(Studio& studio) {
    if (!glfwWindowShouldClose(studio.window)) studio.exit_approved = false;
    else if (!studio.exit_approved) close_requested(studio.window);
}

// The studio's file commands, which are actions only: nothing they do is an operator, and their questions keep what
// follows an answer in their own callbacks.
void add_file_actions(Studio& studio) {
    auto& actions = studio.actions;
    const auto status = [&studio] { return file_status(studio); };
    constexpr auto file = message("File");
    actions.add({new_action, message("New"), file, "Ctrl+N", "", {{"menubar.file", 0, 0}, {"palette", 3, 0}}},
        [&studio] { request_new(studio); }, status);
    actions.add({open_action, message("Open..."), file, "Ctrl+O", "", {{"menubar.file", 0, 1}, {"palette", 3, 1}}},
        [&studio] { ask_open(studio); }, status);
    actions.add({save_action, message("Save"), file, "Ctrl+S", "", {{"menubar.file", 1, 0}, {"palette", 3, 2}}},
        [&studio] { request_save(studio, {}); }, status);
    actions.add({save_as_action, message("Save As..."), file, "Ctrl+Shift+S", "",
        {{"menubar.file", 1, 1}, {"palette", 3, 3}}}, [&studio] { ask_save_as(studio, {}); }, status);
    const auto active = [&studio] { return studio.viewport.find_view(studio.controller.editors().active()); };
    actions.add({save_image_action, message("Save Image as PNG"), message("Viewport"), "",
        message("screenshot capture"),
        {{"palette", 4, 9}, {"viewport.tools", 2, 1}}, {}, {}, {ToolbarRole::Command}},
        [&studio, active] { ask_save_image(studio, *active()); }, [&studio, active] {
            const auto* view = active();
            if (!view || !view->shown() || !view->texture() || view->texture_width() <= 1 || view->texture_height() <= 1 ||
                    studio.frame.blocked || glfwGetWindowAttrib(studio.window, GLFW_ICONIFIED))
                return ActionStatus{false, false};
            if (!valid_viewport_image_dimensions(view->texture_width(), view->texture_height()))
                return ActionStatus{true, false, false, message("Reduce the viewport size and try again.")};
            return file_status(studio);
        });
}

// The command center shows the document title where VS Code shows the workspace name. The compact caption is a glyph,
// so a file name's own $( is escaped there.
TitleBarContent title_bar(const Studio& studio, std::string_view caption, std::string_view compact_caption) {
    TitleBarContent title;
    title.app_icon = "$(deployed_code)";
    title.labels = {caption, compact_caption, localize("Command Palette"), localize("Commands")};
    title.command_center_visible = toolbar_visible(studio, command_center_item);
    for (const auto& control : toolbar_controls)
        if (control.layout && toolbar_visible(studio, control.id)) title.layout_controls.push_back(control.id);
    title.menus = menu_bar();
    return title;
}

void follow_timeline_menu(Studio& studio);

// Release ownership before the callback: a selected item may open the next picker immediately.
void finish_picker(Studio& studio, std::string_view id = {}) {
    auto picker = std::exchange(studio.picker, std::nullopt);
    if (!picker) return;
    if (!id.empty()) complete(studio, [&] { picker->accept(id); });
    else if (picker->cancel) complete(studio, picker->cancel);
}

void follow_picker(Studio& studio) {
    const auto& workbench = studio.workbench;
    if (studio.picker && (!workbench.quick_pick_open() || studio.picker->session != workbench.quick_pick_session()))
        finish_picker(studio);
    if (studio.menu && (!workbench.quick_pick_open() || studio.menu_session != workbench.quick_pick_session())) {
        studio.offered.clear();
        studio.menu.reset();
    }
}

Rect menu_limits(const Frame& frame) {
    const auto edge = menu_margin * frame.scale;
    return {edge, edge, std::max(1.f, frame.width - 2 * edge), std::max(1.f, frame.height - 2 * edge)};
}

void place_toolbar_menu(Studio& studio, const StudioPicker& picker) {
    auto& workbench = studio.workbench;
    auto anchor = workbench.bounds(picker.menu_anchor);
    const auto missing = [&] { return anchor.width <= 0 || anchor.height <= 0; };
    if (missing() && picker.menu_anchor != toolbar_overflow_id) anchor = workbench.bounds(toolbar_overflow_id);
    if (missing()) anchor = workbench.bounds(menu_bar_title("view"));
    if (missing()) anchor = workbench.bounds(application_menu_id);
    const auto pixel = 1 / studio.frame.framebuffer_scale;
    if (missing()) anchor = {studio.view_bounds.x, studio.title_height, pixel, pixel};

    const auto metric = [&](const char* token) {
        return design_metric(*studio.content->GetDocument(0), token) * studio.frame.scale;
    };
    // Toolbar menus meet the button on either side, without a view menu's normal gap.
    const auto inset = std::min(metric("--space-2"), std::max(0.f, (anchor.height - pixel) * .5f));
    anchor.y += inset;
    anchor.height -= 2 * inset;
    auto limits = menu_limits(studio.frame);
    // View menus normally end at the button. Start at its leading edge when there is room for the whole popup.
    const auto right = limits.x + limits.width;
    if (anchor.x > limits.x && anchor.x + metric("--size-popup-max") <= right) {
        limits.x = anchor.x;
        limits.width = right - anchor.x;
        anchor.width = pixel;  // The Command Center can itself be wider than the popup.
    }
    workbench.place_view_menu(picker.rows, anchor, limits);
}

// The collapsed menu bar lists its menus. The editor tab menu is the controller's to place.
void place_pick(Studio& studio) {
    auto& workbench = studio.workbench;
    follow_prompt(studio);
    follow_picker(studio);
    follow_timeline_menu(studio);
    if (!workbench.quick_pick_open() || studio.controller.editor_menu_open()) return;
    const auto& frame = studio.frame;
    const auto palette = studio_picker_limits(studio);
    if (present_preferences(studio, palette)) return;
    if (studio.picker) {
        auto& picker = *studio.picker;
        if (!picker.menu_anchor.empty()) return place_toolbar_menu(studio, picker);
        if (picker.search) {
            const auto mode = picker.search->query().prefix;
            if (mode == ">" || picker.document_revision != studio.document.revision() ||
                    picker.type_revision != studio.types.revision() || picker.selection_revision != studio.selection.revision())
                picker.search->invalidate();
            picker.document_revision = studio.document.revision();
            picker.type_revision = studio.types.revision();
            picker.selection_revision = studio.selection.revision();
        }
        workbench.place_quick_pick(picker.rows, palette);
        return;
    }
    if (prompting(studio)) {
        workbench.place_quick_pick(studio.prompt.items(workbench.quick_pick_query()), palette);
        return;
    }
    if (!studio.menu) return;
    const auto presented = studio.actions.present(studio.offered);
    std::vector<std::string> groups;
    groups.reserve(presented.size());
    for (const auto& action : presented) groups.push_back(std::to_string(action.group));
    std::vector<CommandContribution> items;
    items.reserve(presented.size());
    for (std::size_t i = 0; i < presented.size(); ++i) {
        const auto& action = presented[i];
        const auto& definition = action.definition;
        const auto shortcut = studio.preferences.shortcut(definition.id, definition.shortcut);
        items.push_back(localized_command({definition.id, definition.title, groups[i], shortcut, action.status.enabled,
            definition.keywords, action.status.disabled_reason, {}, 0, action.status.checked}));
    }
    const auto menus = menu_bar();
    if (studio.menu->surface == menu_bar_surface)
        for (const auto& menu : menus) items.push_back({menu.id, menu.title, {}, {}});
    workbench.place_view_menu(items, studio.menu->anchor, menu_limits(frame));
}

// Cancel the displaced palette before capturing the menu's targets: both use offered.
void adopt_menu(Studio& studio, MenuBarRequest request, const ActionContext& target) {
    follow_picker(studio);
    if (request.surface != menu_bar_surface)
        studio.offered = studio.actions.capture_actions(request.surface, target);
    studio.menu_session = studio.workbench.quick_pick_session();
    studio.menu = std::move(request);
}

// Runs what the frame's input asked for, after run_commands() has run the toolbar's and the title bar's commands and
// the controller has dispatched the views. The status bar's undo and palette and menu runs, which go through the
// prompt's invoke(), become the alert. The menu bar's request is taken before the open Quick Pick's result, so the
// result closes a menu before the menu that replaces it opens. A result of the prompt's question answers it, and the
// next question opens in its place.
void dispatch(Studio& studio) {
    auto& workbench = studio.workbench;
    for (const auto& event : workbench.take_status_actions()) {
        if (event.id == last_operator_item && event.target == undo_action) studio.run_ui_action(undo_action);
        else if (event.id == alert_item) studio.alert.clear();
        else if (event.id == notification_item || event.id == customize_status_item) studio.run_ui_action(event.target);
    }
    follow_prompt(studio);
    follow_picker(studio);
    if (dispatch_preferences(studio)) return;
    auto request = workbench.take_menu_bar_request();
    const bool asking = prompting(studio);
    const std::string query(asking ? workbench.quick_pick_query() : std::string_view());
    if (const auto picked = workbench.take_quick_pick_result(); picked && studio.picker) {
        finish_picker(studio, picked->id);
    } else if (picked && asking) {
        if (const auto result = studio.prompt.accept(*picked, query)) report(studio, *result);
        if (studio.prompt.active()) ask(studio);
        else studio.prompt_session.reset();
    } else if (picked) {
        const auto targets = std::exchange(studio.offered, {});
        const auto menu = std::exchange(studio.menu, std::nullopt);
        const auto target = std::find_if(targets.begin(), targets.end(),
            [&](const ActionTarget& candidate) { return candidate.id() == picked->id; });
        const auto menus = menu_bar();
        const auto chosen = std::find_if(menus.begin(), menus.end(),
            [&](const MenuBarMenu& candidate) { return candidate.id == picked->id; });
        if (!picked->dismissed() && target != targets.end()) {
            invoke(studio, *target);
        } else if (!picked->dismissed() && !request && menu && menu->surface == menu_bar_surface &&
                chosen != menus.end()) {
            // The collapsed menu bar opens the chosen menu in its place.
            request = MenuBarRequest{chosen->id, chosen->surface, menu->anchor, menu->keyboard};
        }
    }
    if (request && workbench.open_menu_bar_menu(*request, {localize("Menu"), localize("No commands.")}))
        adopt_menu(studio, std::move(*request), selection_context(studio));
    for (const auto action : workbench.take_command_center_actions()) {
        if (action == CommandCenterAction::QuickOpen) studio.run_ui_action("studio.ui.quick-open");
        else studio.open_palette();
    }
    if (!workbench.quick_pick_open()) {
        studio.offered.clear();
        studio.menu.reset();
    }
}

// Opens the menu that the timeline's input asked for, as a menu bar menu opens, with the actions on its surface
// captured with the request's context, so the timeline acts on the item the menu was opened on. The request's anchor
// is in the content context's pixels over the framebuffer scale, and the content context covers the window from its
// origin, so it is already in the window's logical coordinates that the workbench places menus in. A pointer's anchor
// is an empty rectangle, and a menu needs an anchor with an area, so it grows to one framebuffer pixel at the pointer.
void open_timeline_menu(Studio& studio) {
    auto request = studio.timeline.take_menu_request();
    if (!request) return;
    const float pixel = 1 / studio.frame.framebuffer_scale;
    auto& anchor = request->anchor;
    if (!std::isfinite(anchor.x) || !std::isfinite(anchor.y)) return;
    anchor.width = std::isfinite(anchor.width) ? std::max(anchor.width, pixel) : pixel;
    anchor.height = std::isfinite(anchor.height) ? std::max(anchor.height, pixel) : pixel;
    auto& workbench = studio.workbench;
    follow_prompt(studio);
    workbench.open_quick_pick({localize("Timeline"), localize("No commands."), QuickPickPresentation::Menu});
    if (workbench.quick_pick_open())
        adopt_menu(studio, {{}, request->surface, request->anchor, false}, request->context);
}

// The timeline's menu acts on what its request named, so it closes when the pane hides, the timeline detaches or the
// document is replaced, as the timeline drops a request not yet taken then.
void follow_timeline_menu(Studio& studio) {
    if (!studio.menu || studio.menu->surface != timeline_context_surface) return;
    const auto& attached = studio.attached;
    const bool attached_now = std::find(attached.begin(), attached.end(), &studio.timeline) != attached.end();
    if (attached_now && studio.layout.visible(timeline_view)) return;
    if (studio.workbench.quick_pick_open()) studio.workbench.close_quick_pick();
    studio.offered.clear();
    studio.menu.reset();
}

// RmlUi keeps one focus element per context, so the content keeps its focus while keyboard input goes to the
// workbench, to a focused control, the open Quick Pick or the Settings panel. When the workbench takes keyboard
// input, a content element other than a field loses focus, as a click there takes it, so a canvas reports it and stops naming
// itself focused. A field keeps it, so that a command run meanwhile commits the field's draft first. When the
// workbench lets keyboard input go, the element takes focus back unless the content focused something else meanwhile
// or a press reached the content, which ContentFocusListener reports.
void follow_keyboard(Studio& studio) {
    auto& workbench = studio.workbench;
    const bool held = workbench.keyboard_active() || workbench.modal_open();
    if (held == std::exchange(studio.workbench_keys, held)) return;
    if (!held) {
        auto* target = studio.content_return.get();
        if (target && studio.content->GetFocusElement() == studio.content_parked.get())
            target->Focus(workbench.focus_origin() == FocusOrigin::Keyboard);
        studio.content_return.reset();
        studio.content_parked.reset();
        return;
    }
    auto* document = studio.content->GetDocument(0);
    auto* focused = studio.content->GetFocusElement();
    if (!focused || focused == document || focused->GetOwnerDocument() != document ||
            dynamic_cast<Rml::ElementFormControl*>(focused))
        return;
    document->Focus();
    studio.content_return = focused->GetObserverPtr();
    auto* parked = studio.content->GetFocusElement();
    studio.content_parked = parked ? parked->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>{};
}

}

void ContentFocusListener::ProcessEvent(Rml::Event& event) {
    if (event.GetId() == Rml::EventId::Focus) {
        // Restoring parked input precedes the controller's pending editor focus. Don't select the old group again.
        if (!studio_.workbench_keys && studio_.content_return) return;
        auto* pane = event.GetTargetElement();
        // A tab click and a keyboard command both reach the editor through the same controller focus request.
        if (studio_.workbench.focus_origin() == FocusOrigin::Keyboard) indicate_viewport_focus(pane, true);
        while (pane && !pane->HasAttribute("data-editor")) pane = pane->GetParentNode();
        if (!pane || studio_.frame.blocked || !pane->IsVisible(true)) return;
        // Focus can arrive before layout, while the pane still has its old split or floating-window coordinates.
        const auto id = pane->GetAttribute<Rml::String>("data-editor", "");
        const auto& editors = studio_.controller.editors();
        if (id == editors.active()) return;
        const auto group = editors.location(id);
        if (group && editors.group(*group).selected == id) studio_.controller.open_editor(id);
        return;
    }
    studio_.content_return.reset();
    studio_.content_parked.reset();
    studio_.controller.activate_editor_at(event.GetParameter<float>("mouse_x", -1.f) / studio_.frame.framebuffer_scale,
        event.GetParameter<float>("mouse_y", -1.f) / studio_.frame.framebuffer_scale);
}

void Studio::add_ui_action(std::string id, std::string title, std::function<void()> run,
        std::function<ActionStatus()> status, std::string shortcut, int view_group) {
    ActionDefinition definition{std::move(id), std::move(title), message("View"), std::move(shortcut), "",
        {{"palette", 4}}};
    if (view_group >= 0) definition.placements.push_back({"menubar.view", view_group});
    actions.add(std::move(definition), std::move(run), std::move(status));
}

void Studio::run_ui_action(std::string_view id) {
    const auto selected = selection_context(*this);
    const auto status = actions.status(id, selected);
    if (!status.visible || !status.enabled) return;
    if (const auto target = actions.capture_action(id, selected)) invoke(*this, *target);
}

void Studio::open_picker(std::string_view title, std::vector<StudioPickItem> items,
        std::function<void(std::string_view)> accept, std::function<void()> cancel, QuickPickPresentation presentation,
        std::string_view menu_anchor) {
    if (picker) finish_picker(*this);
    offered.clear();
    menu.reset();
    workbench.open_quick_pick({title, localize("No matching items."), presentation});
    if (!workbench.quick_pick_open()) {
        if (cancel) complete(*this, cancel);
        return;
    }
    auto& owner = picker.emplace();
    owner.session = workbench.quick_pick_session();
    owner.items = std::move(items);
    owner.menu_anchor = menu_anchor;
    owner.accept = std::move(accept);
    owner.cancel = std::move(cancel);
    owner.rows.reserve(owner.items.size());
    for (const auto& item : owner.items) {
        owner.rows.push_back({item.id, item.title, item.menu_group, item.shortcut, item.enabled, {}, {}, item.detail,
            owner.items.size() - owner.rows.size(), item.checked});
    }
}

void StudioAgent::pick_image() {
    if (attaching_) throw std::invalid_argument(std::string(localize("Wait for the image to attach")));
    const auto conversation = draft_conversation();
    auto& studio = static_cast<Studio&>(studio_);
    studio.ask_ui(path_question(localize("Path to a PNG or JPEG image (up to 8 MiB)"), {}),
        [this, &studio, conversation](const OperatorParams& answers) {
            const auto file = absolute_path(typed_path(std::get<std::string>(answers.at("path"))));
            studio.jobs.submit<std::string>([file](JobProgress&) { return read_agent_image(file); },
                [this, &studio, conversation](JobResult<std::string> result) {
                    attaching_ = false;
                    if (result.cancelled) return;
                    if (!result.value) return refuse(studio, sentence(std::move(result.error)));
                    if (studio.session.agent()->snapshot().conversation != conversation ||
                            pane_->conversation() != conversation)
                        return refuse(studio, message("Conversation changed. Choose the image again."));
                    pane_->attach_image(std::move(*result.value));
                });
            attaching_ = true;
        });
}

void Studio::ask_ui(PromptQuestion question, std::function<void(const OperatorParams&)> accept) {
    std::vector<PromptQuestion> questions;
    questions.push_back(std::move(question));
    put(*this, std::move(questions), std::move(accept));
}

StudioHost::StudioHost(GLFWwindow* window, const std::vector<unsigned char>& font, const StudioOptions& options)
    : window(window),
      session(SessionOptions{{}, {}, 1, 256, false}),
      gpu(GpuDeviceOptions{options.offscreen ? nullptr : window}),
      workbench(window, workbench_options(font, options.bold_font, options.title_bar, options.log), dawn_backend(gpu, backend)),
      timeline(TimelineOptions{options.clock,
          [this](std::string_view id) { return preferences.uses_default_shortcut(id); }}),
      viewport([this](std::string_view id) { return preferences.uses_default_shortcut(id); }) {}

Studio::Studio(GLFWwindow* window, const std::vector<unsigned char>& font, StudioOptions options)
    : StudioHost(window, font, options),
      chrome(options.clock),
      assistant(*this, options.dangerous_access) {
    if (!options.offscreen) {
        float x = 1, y = 1;
        glfwGetWindowContentScale(window, &x, &y);
        if (std::isfinite(x) && x > 0) window_content_scale = x;
    }
    jobs.set_wake([this] {
        woken = true;
        glfwPostEmptyEvent();
    });
    layout.set_activity_bar_position(ActivityBarPosition::Hidden);
    // Give the canvas most of the work area, with extra space for property values.
    layout.extent(ViewArea::PrimarySideBar).fraction = .19f;
    layout.extent(ViewArea::SecondarySideBar).fraction = .22f;
    // Actions' when and enablement clauses, such as Clear Selection's, read the studio's context keys.
    actions.use_context_keys(&keys);
    add_studio_actions(*this);
    add_file_actions(*this);
    add_chrome_actions(*this);
    operators.set_prompt([this](std::string_view id, const ActionContext& at) { begin_prompt(*this, id, at); });
    replace_subscription = document.subscribe([this](const DocumentChange& change) {
        if (!change.replaced) return;
        ++generation;
        controller.clear_closed_editors();
        const auto pick_session = workbench.quick_pick_session();
        if ((menu && menu_session == pick_session) || (picker && picker->session == pick_session))
            workbench.close_quick_pick();
        offered.clear();
        menu.reset();
    });
    content = Rml::CreateContext(content_name, {1, 1});
    if (!content) throw std::runtime_error("The studio content context was not created");
    try {
        theme_sheet = workbench.theme_stylesheet();
        auto* body = content->LoadDocumentFromMemory(content_markup(theme_sheet));
        if (!body) throw std::runtime_error("The studio content document did not load");
        body->Show();
        context.content = body->GetElementById("studio-panes");
        body->AddEventListener(Rml::EventId::Mousedown, &content_focus, true);
        body->AddEventListener(Rml::EventId::Focus, &content_focus, true);
        install_window_wakes(*this);
        use_theme_type(*body, workbench.theme_type());
        attach(scene);
        session.register_canonical_scene();
        attach(inspector);
        attach(timeline);
        attach(viewport);
        use_editor_background(*this);
        register_editor_actions(*this);
        register_objects_table(*this);
        floating.register_actions(*this);
        register_studio_layout(*this);
        GlfwInputOptions routing;
        routing.modal_open = [this] { return frame.blocked; };
        routing.key = [this](int key, int action, int mods) { return shortcut(key, action, mods); };
        routing.cycle_focus = [this](int step) {
            const auto current = controller.focus_region(workbench);
            controller.cycle_focus(workbench, step, [this, current, step](WorkbenchRegion next) {
                // The content gets a turn just before the controller would wrap in either direction.
                if (current == WorkbenchRegion::None || (step > 0 ? next > current : next < current)) return false;
                workbench.clear_focus();
                return true;
            });
            follow_keyboard(*this);
        };
        routing.layout = [this]() -> const ViewLayout* { return &layout; };
        routing.picker_key = [this](int key, int action, int mods) {
            return preference_shortcut(*this, key, action, mods);
        };
        access.install(*this, routing);
        const bool load_preferences = !options.offscreen && options.load_preferences;
        register_preference_actions(*this, load_preferences);
        input = std::make_unique<GlfwInput>(window, workbench, *content, std::move(routing));
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        if (options.web_bridge) {
            // The bridge can serve the page before the first frame applies the saved theme.
            if (load_preferences) apply_preferences(*this);
            web_bridge = std::make_unique<StudioWebBridge>(*this, *options.web_bridge);
            web_bridge->start();
            web_bridge->sync(true);
        }
#endif
    } catch (...) {
        shut_down(*this);
        throw;
    }
}

Studio::~Studio() { shut_down(*this); }

std::uint16_t Studio::web_bridge_port() const {
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    return web_bridge ? web_bridge->port() : 0;
#else
    return 0;
#endif
}

bool Studio::draw_frame(int width, int height, int framebuffer_width, int framebuffer_height) {
    woken = false;
    follow_close(*this);
    jobs.drain();
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    if (web_bridge) web_bridge->poll();
    else
#endif
    if (auto* agent = session.agent()) agent->poll();
    viewport.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    inspector.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    if (width <= 0 || height <= 0 || framebuffer_width <= 0 || framebuffer_height <= 0 ||
            !gpu.begin_frame(framebuffer_width, framebuffer_height)) {
        delay_was_invalid = !(floating.next_update_delay() >= 0);
        floating.draw_without_main(*this);
        assistant.service_viewport(false);
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        if (web_bridge) session.sync_web();
#endif
        return false;
    }
    delay_was_invalid = !(update_delay(*this) >= 0);
    frame.width = width;
    frame.height = height;
    frame.framebuffer_scale = static_cast<float>(framebuffer_width) / static_cast<float>(width);
    apply_preferences(*this);
    content->SetDimensions({framebuffer_width, framebuffer_height});
    // Like the workbench, the content document is in framebuffer pixels, so a dp is the scale times the framebuffer
    // scale.
    const auto ratio = frame.scale * frame.framebuffer_scale;
    auto& body = *content->GetDocument(0);
    if (content->GetDensityIndependentPixelRatio() != ratio) {
        content->SetDensityIndependentPixelRatio(ratio);
        refresh_design_metrics(body);
    }

    // The buttons show their actions' titles and availability. Layout controls are hidden in the toolbar.
    auto tools = toolbar_tools(*this);
    std::vector<ControlState> states;
    states.reserve(tools.size());
    for (std::size_t i = 0; i < tools.size(); ++i) {
        ControlState state;
        state.label = tools[i].label;
        state.help = tools[i].help;
        state.enabled = tools[i].enabled;
        state.selected = tools[i].checked;
        state.visible = !toolbar_controls[i].layout && toolbar_visible(*this, toolbar_controls[i].id);
        state.title_dock = toolbar_controls[i].dock_position(layout);
        states.push_back(state);
    }
    workbench.update(frame, states);
    settings_pane.present(frame);
    [[maybe_unused]] const bool style_changed = follow_theme(*this);
    for (const auto& request : workbench.take_accessibility_requests()) route_accessibility(request);
    // The window title follows the document title, which the command center shows too.
    if (auto title = document_title(); title != caption) {
        glfwSetWindowTitle(window, title.c_str());
        caption = std::move(title);
    }
    title_height = workbench.place_title_bar(title_bar(*this, caption, escape_icons(caption)));
    const auto status_height = design_metric(body, "--size-divided-row") * frame.scale;
    const auto geometry = present_studio_layout(*this, status_height);

    const auto& editor = geometry.editor;
    float toolbar = 0;
    if (layout_ui.zen || !layout_ui.toolbar_visible) workbench.set_toolbar_visible(false);
    else toolbar = workbench.place_toolbar(editor.x, editor.y, editor.width, {}, localize("More Actions"), true);
    view_bounds = {editor.x, editor.y + toolbar, editor.width, std::max(0.f, editor.height - toolbar)};

    // A change of the undo state, such as a later edit or an undo, outdates the alert.
    if (!alert.empty() && undo.state() != alert_state) alert.clear();
    // The parts placed before the dispatch show this, and frame_needed() asks for another frame when it changes. It is
    // taken after present() synced the context keys and after the outdated alert went, which this frame shows. The
    // toolbar shows the states that update() received, before present() synced the keys, so a key that present()
    // changed and an enablement reads asks for the next frame.
    shown = shown_now(*this, std::move(tools));
    std::string_view job;
    if (file_operation == FileOperation::Save) job = localize("Saving…");
    else if (file_operation == FileOperation::Open) job = localize("Opening…");
    workbench.place_status_bar(geometry.status_bar, chrome_status_bar(*this, job));
    const bool bottom_rail = geometry.activity_position == ActivityBarPosition::Bottom && geometry.activity_bar.height > 0;
    const auto bottom = geometry.status_bar.height > 0 ? geometry.status_bar.y : frame.height;
    place_notifications(*this, bottom_rail ? geometry.activity_bar.y : bottom);

    run_commands(*this);
    controller.dispatch(workbench);
    dispatch(*this);
    follow_keyboard(*this);
    frame_requested = false;
    floating.update(*this);
    // A registration stays eligible only until it detaches, even if the same module attaches again during a tick.
    std::vector<std::pair<Module*, std::uint64_t>> ticked;
    for (auto* module : attached) ticked.emplace_back(module, attachment_ids.at(module));
    bool render_requested = false;
    for (const auto& [module, id] : ticked) {
        const auto live = attachment_ids.find(module);
        if (live == attachment_ids.end() || live->second != id) continue;
        const bool requested = module->tick(context);
        if (module == &viewport) render_requested = requested;
        else frame_requested = requested || frame_requested;
        // Properties shows the lent view as the inspector's tick left it, after the ticks that move the time or edit
        // the document, so only a later change of the view asks for another frame.
        if (module == &inspector) shown.evaluated = context.evaluated ? context.evaluated->revision() : 0;
    }
    // The refusals of the inspector, the viewport and the timeline become the alert, one per frame so that each
    // shows in turn. They are taken after the ticks, which queue refusals of their own, such as a timeline drag's
    // release, so each frame takes what its input and its ticks refused, and the changed alert asks for the frame that
    // shows it.
    if (const auto refusal = inspector.take_refusal()) report(*this, *refusal);
    else if (const auto refusal = viewport.take_refusal()) report(*this, *refusal);
    else if (const auto refusal = timeline.take_refusal()) report(*this, *refusal);
    // The editor groups go after the input and the ticks, so the viewports render what they changed in this frame,
    // which is what the viewport's tick asked for. The controller handles the tab gestures and the tab menu of the
    // groups that the last frame placed. Without the editors no view shows.
    if (present_editors) {
        apply_editor_preferences(*this);
        // Dirty and preview decorations are rendered now, not by the earlier chrome pass.
        shown.editor_revision = controller.editors().decoration_revision();
        controller.place_editors(workbench, view_bounds);
        // Editor placement flushes focus requests. Retire the parked target before another menu can take focus.
        follow_keyboard(*this);
    } else {
        if (objects) objects->update_main(false);
        for (auto* view : viewport.views()) view->hide();
        // The controller closes the tab menu it holds in the next dispatch, which learns that no editors were placed.
        frame_requested = frame_requested || controller.editor_menu_open();
    }
    const auto views = viewport.views();
    render_requested = render_requested && std::any_of(views.begin(), views.end(),
        [](const ViewportView* view) { return view->shown() && view->needs_render(); });
    frame_requested = frame_requested || render_requested;
    // The timeline's ticks raise its menu, which opens in this frame, before the Quick Pick is placed.
    open_timeline_menu(*this);
    // The Outliner highlights the selection that this frame's input and ticks left, in the frame that changed it.
    workbench.select_collection_rows(selection.primary(),
        [this](std::string_view id) { return selection.contains(id); }, outliner_view);
    place_pick(*this);
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    if (web_bridge) web_bridge->sync(style_changed);
#endif

    content->Update();
    if (objects && present_editors) objects->update_main(true);
    assistant.update();
    restore_layout_focus(*this);
    // Update() finds the element under a still pointer with the layout from before it, so content that this frame's
    // ticks built under the pointer would gain its hover state only in a later update, which no frame asks for, and
    // the loop would idle on a frame without it. A second update finds the hover with this frame's layout and styles
    // it in this frame; with nothing new under the pointer it walks clean elements only. It costs nothing when idle.
    content->Update();
    accessibility = {};
    timeline.describe_accessibility(accessibility, frame.framebuffer_scale);
    if (objects) objects->describe_accessibility(accessibility, frame.framebuffer_scale);
    if (auto* pane = assistant.pane()) pane->describe_accessibility(accessibility, frame.framebuffer_scale);
    access.describe(*this, accessibility);
    workbench.publish_accessibility(accessibility);
    workbench.render(framebuffer_width, framebuffer_height, *content);
    workbench.render_quick_pick(framebuffer_width, framebuffer_height);
    access.render(*this, framebuffer_width, framebuffer_height);
    gpu.end_frame();
    assistant.service_viewport(true);
    floating.render(*this);
    follow_close(*this);
    return true;
}

double loop_wait(bool frame_needed, double delay, bool delay_was_invalid) {
    if (frame_needed) return 0;
    if (std::isnan(delay) || delay < 0) return delay_was_invalid ? std::numeric_limits<double>::infinity() : 0;
    return delay;
}

bool Studio::frame_needed() const { return idle_timeout() == 0; }

double Studio::idle_timeout() const {
    const bool changed = frame_requested || woken || theme_sheet != workbench.theme_stylesheet() ||
        !same(shown, shown_now(*this, toolbar_tools(*this)));
    return loop_wait(changed, update_delay(*this), delay_was_invalid);
}

LoopDecision Studio::next_step(bool drawn, bool empty) const {
    if (glfwWindowShouldClose(window)) return {LoopStep::Close};
    double wait = drawn ? std::min(idle_timeout(), chrome.toast_delay()) :
        (empty ? loop_wait(false, floating.next_update_delay(), delay_was_invalid) : redraw_retry);
    if (const auto* agent = session.agent(); agent && agent->snapshot().phase == "running")
        wait = std::min(wait, .25);
    if (wait <= 0) return {LoopStep::Poll};
    if (std::isinf(wait)) return {LoopStep::Wait};
    return {LoopStep::WaitTimeout, wait};
}

bool Studio::shortcut(int key, int action, int mods) {
    constexpr int modifiers = GLFW_MOD_SHIFT | GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER;
    const int held = mods & modifiers;
    const bool pressed = action == GLFW_PRESS || action == GLFW_REPEAT;
    if (action == GLFW_RELEASE && (key == GLFW_KEY_LEFT_CONTROL || key == GLFW_KEY_RIGHT_CONTROL))
        editor_cycle_end(*this);
    if (preference_shortcut(*this, key, action, mods)) return true;
    if (action == GLFW_REPEAT && key == GLFW_KEY_W && held == GLFW_MOD_CONTROL) return true;
    if (pressed && editor_shortcut(*this, key, held)) return true;
    if (!workbench.view_drag_active() && layout_shortcut(*this, key, action, held)) return true;
    if (action == GLFW_PRESS) {
        if (key == GLFW_KEY_F1 && held == GLFW_MOD_ALT) {
            run_ui_action("studio.ui.accessibility-help");
            return true;
        }
        if (key == GLFW_KEY_F2 && held == GLFW_MOD_ALT) {
            run_ui_action("studio.ui.accessible-view");
            return true;
        }
        if (key == GLFW_KEY_H && held == (GLFW_MOD_CONTROL | GLFW_MOD_ALT)) {
            run_ui_action("studio.ui.focus-hover");
            return true;
        }
    }
    if (key == GLFW_KEY_Z && held == GLFW_MOD_CONTROL) {
        if (pressed) run_ui_action(undo_action);
        return true;
    }
    if (key == GLFW_KEY_Z && held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) {
        if (pressed) run_ui_action(redo_action);
        return true;
    }
    if ((key == GLFW_KEY_P && held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) || (key == GLFW_KEY_F1 && !held)) {
        if (action == GLFW_PRESS) open_palette();
        return true;
    }
    if (key == GLFW_KEY_I && held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) {
        if (action == GLFW_PRESS) run_ui_action(agent_toggle_action);
        return true;
    }
    // Key Transform, as Blender's I inserts a keyframe, except where the key is typed: a form field in the content, or
    // the workbench's focused control.
    if (key == GLFW_KEY_I && held == 0 && preferences.uses_default_shortcut(key_transform_action)) {
        auto* focused = content ? content->GetFocusElement() : nullptr;
        if (workbench.keyboard_active() || dynamic_cast<Rml::ElementFormControl*>(focused)) return false;
        if (action == GLFW_PRESS) run_ui_action(key_transform_action);
        return true;
    }
    // A held key does not repeat a file command.
    const char* command = nullptr;
    if (held == GLFW_MOD_CONTROL && key == GLFW_KEY_N) command = new_action;
    else if (held == GLFW_MOD_CONTROL && key == GLFW_KEY_O) command = open_action;
    else if (held == GLFW_MOD_CONTROL && key == GLFW_KEY_S) command = save_action;
    else if (held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && key == GLFW_KEY_S) command = save_as_action;
    if (!command) return false;
    if (action != GLFW_PRESS) return true;
    // A file command that waits for the running file job says so, where an unavailable Undo does nothing.
    if (const auto status = actions.status(command); !status.enabled && !status.disabled_reason.empty())
        refuse(*this, status.disabled_reason);
    else
        run_ui_action(command);
    return true;
}

bool Studio::open(const std::filesystem::path& file) {
    const auto target = absolute_path(file);
    if (file_busy(*this) || target.empty()) return false;
    const auto state = undo.state();
    const auto revision = document.revision();
    file_job = jobs.submit<Document>([target](JobProgress&) { return load_project(target); },
        [this, target, state, revision](JobResult<Document> result) {
            file_operation = FileOperation::None;
            complete(*this, [&] {
                if (result.cancelled) return;
                const auto name = file_name(target);
                if (!result.value) {
                    file_alert = localize("Could not open {file}: {reason}",
                        {{"file", name}, {"reason", sentence(result.error)}});
                    return refuse(*this, file_alert);
                }
                // Replacing edits made while the file loaded would discard them without a question.
                if (undo.state() != state || document.revision() != revision) {
                    return refuse(*this, localize(
                        "Could not open {file} because the document changed while it was loading.", {{"file", name}}));
                }
                if (!file_alert.empty() && alert == file_alert) alert.clear();
                file_alert.clear();
                replace_document(*this, std::move(*result.value), target);
            });
            after_file_job(*this);
        });
    file_operation = FileOperation::Open;
    access.progress(*this, message("Opening…"));
    return true;
}

bool Studio::save_as(const std::filesystem::path& file) {
    const auto target = absolute_path(file, project_extension);
    if (file_busy(*this) || target.empty() || !commit_focused_field(*this)) return false;
    return save_to(*this, target, {});
}

std::string Studio::document_title() const {
    auto title = document_name(*this);
    return undo.modified() ? unsaved_marker + title : title;
}

std::string Studio::shared_title() const {
    auto title = path.empty() ? std::string(message("Untitled")) : path.stem().u8string();
    return undo.modified() ? unsaved_marker + title : title;
}

void Studio::attach(Module& module) {
    if (std::find(attached.begin(), attached.end(), &module) != attached.end())
        throw std::invalid_argument("Module is already attached: " + std::string(module.id()));
    // A module whose attach() throws partway may have registered some of its contributions, so it is detached at
    // once, which removes them.
    try {
        module.attach(context);
    } catch (...) {
        module.detach(context);
        throw;
    }
    // The studio's own modules tick in their order whenever each attached: the timeline sets the time before the
    // viewport draws it and keys what a drag records at it, and the inspector shows both in the same frame.
    const Module* const order[] = {&scene, &timeline, &viewport, &inspector};
    const auto rank = [&](const Module* candidate) {
        return static_cast<std::size_t>(std::find(std::begin(order), std::end(order), candidate) - std::begin(order));
    };
    const auto later = std::find_if(attached.begin(), attached.end(),
        [&](const Module* other) { return rank(other) > rank(&module); });
    attached.insert(later, &module);
    attachment_ids.emplace(&module, ++next_attachment_id);
}

void Studio::detach(Module& module) {
    const auto found = std::find(attached.begin(), attached.end(), &module);
    if (found == attached.end()) return;
    attached.erase(found);
    attachment_ids.erase(&module);
    module.detach(context);
}

bool Studio::route_accessibility(const AccessibilityRequest& request) {
    if (access.open()) return access.route(request);
    if (frame.blocked || workbench.modal_open()) return false;
    if ((assistant.pane() && assistant.pane()->accessibility_request(request)) ||
            (objects && objects->accessibility_request(request))) {
        if (request.action == AccessibleAction::Focus) workbench.clear_focus();
        return true;
    }
    constexpr std::string_view canvas_controls = "host/canvas/";
    if (request.id.compare(0, canvas_controls.size(), canvas_controls) != 0) return false;
    if (!timeline.handle_accessibility(request)) return false;
    if (request.action != AccessibleAction::Invoke) workbench.clear_focus();
    return true;
}

void Studio::open_palette(std::string_view prefix) {
    if (picker) finish_picker(*this);
    controller.end_editor_cycle();
    menu.reset();
    offered = actions.capture_actions(palette_surface, selection_context(*this));
    auto input = studio_search::create(*this, prefix);
    const auto title = prefix == ">" ? localize("Search commands") :
        prefix.empty() ? localize("Quick Open: search open editors") :
        prefix == "?" ? localize("Search Quick Open providers") : prefix == "@" ? localize("Go to Object") :
        prefix == "#" ? localize("Search Workspace") : localize("Go to Location");
    workbench.open_quick_pick({title, input->no_matches, QuickPickPresentation::Search, {}, input});
    if (!workbench.quick_pick_open()) {
        offered.clear();
        return;
    }
    auto& owner = picker.emplace();
    owner.session = workbench.quick_pick_session();
    owner.search = input;
    owner.cancel = [this] { offered.clear(); };
    owner.accept = [this, input](std::string_view id) {
        const auto targets = std::exchange(offered, {});
        if (input->query().prefix != ">") return studio_search::navigate(*this, *input, id);
        const auto target = std::find_if(targets.begin(), targets.end(),
            [id](const auto& candidate) { return candidate.id() == id; });
        if (target == targets.end() || !invoke(*this, *target) || id == clear_command_history) return;
        const auto previous = std::find(command_history.begin(), command_history.end(), id);
        if (previous != command_history.end()) {
            std::rotate(command_history.begin(), previous, previous + 1);
        } else {
            if (command_history.size() == 5) command_history.pop_back();
            command_history.emplace(command_history.begin(), id);
        }
    };
}

bool Studio::set_stream_override(std::string_view object, std::string_view property, DocumentValue value) {
    if (!session.set_stream_override(object, property, std::move(value))) return false;
    viewport.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    inspector.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    return true;
}

bool Studio::clear_stream_override(std::string_view object, std::string_view property) {
    if (!session.clear_stream_override(object, property)) return false;
    viewport.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    inspector.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    return true;
}

void Studio::clear_stream_overrides(std::string_view object) {
    session.clear_stream_overrides(object);
    viewport.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    inspector.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
}

void Studio::clear_all_stream_overrides() {
    session.clear_all_stream_overrides();
    viewport.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
    inspector.set_stream_overrides(&session.stream_overrides(), session.stream_revision());
}

std::vector<StudioNotificationSummary> Studio::notification_history() const {
    std::vector<StudioNotificationSummary> summary;
    summary.reserve(chrome.notifications.size());
    for (const auto& entry : chrome.notifications) summary.push_back({entry.message, entry.error});
    return summary;
}

StudioObjectTable* Studio::find_object_table(std::string_view id) {
    return objects ? objects->find(id) : nullptr;
}

StudioObjectTable& Studio::ensure_object_table() {
    if (!objects) objects = std::make_unique<StudioObjectTable>(*this);
    return *objects;
}

}
