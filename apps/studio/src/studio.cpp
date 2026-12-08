#include "studio.hpp"

#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/status_bar.hpp>
#include <rmlui_visual/timeline_stylesheet.hpp>
#include <rmlui_visual/workbench_layout.hpp>

#include "studio_stylesheet.hpp"
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
#include "studio_web_bridge.hpp"
#endif

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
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
constexpr auto undo_action = "edit.undo";
constexpr auto redo_action = "edit.redo";
constexpr auto palette_surface = "palette";
constexpr auto exit_action = "studio.exit";
constexpr auto commands_action = "studio.commands";
constexpr auto primary_side_bar_action = "studio.toggle-primary-side-bar";
constexpr auto secondary_side_bar_action = "studio.toggle-secondary-side-bar";
constexpr auto viewport_action = "studio.viewport";
constexpr auto last_operator_item = "studio.last-operator";
constexpr auto alert_item = "studio.alert";
constexpr auto file_job_item = "studio.file-job";
constexpr auto unsaved_marker = "● ";
constexpr float status_bar_height = 22;  // dp
constexpr float palette_margin = 12;     // dp beside the palette
constexpr float palette_top = 6;         // dp, over the command center
constexpr float menu_margin = 8;         // dp between a menu and the frame's edges
constexpr float palette_height = .65f;   // of the frame

struct ToolbarControl {
    const char* id;
    const char* glyph;
    // A layout control shows in the title bar only.
    bool layout = false;
};

constexpr ToolbarControl toolbar_controls[] = {{add_object_operator, "$(add)"}, {undo_action, "$(undo)"},
    {redo_action, "$(redo)"}, {primary_side_bar_action, "$(dock_to_left)", true},
    {secondary_side_bar_action, "$(dock_to_right)", true}};

std::vector<MenuBarMenu> menu_bar() {
    return {{"file", "File", "menubar.file"}, {"edit", "Edit", "menubar.edit"}, {"view", "View", "menubar.view"}};
}

Options workbench_options(const std::vector<unsigned char>& font, std::function<void(std::string_view)> log) {
    Options options;
    for (const auto& control : toolbar_controls)
        options.controls.push_back({control.id, Section::Toolbar, 0, control.glyph});
    options.fonts = {{font.data(), font.size(), font_family}};
    options.log = std::move(log);
    options.title_bar = TitleBar::Custom;
    return options;
}

std::unique_ptr<RenderBackend> dawn_backend(GpuDevice& gpu, DawnBackend*& raw) {
    auto backend = std::make_unique<DawnBackend>(gpu);
    raw = backend.get();
    return backend;
}

// The content document's sheet: the workbench's theme sheet, then the studio's and the timeline's.
std::string content_sheet(const std::string& theme_sheet) {
    return theme_sheet + studio_stylesheet + timeline_stylesheet;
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
}

// The content document's sheet starts with the workbench's theme sheet, which changes with the theme, the
// customizations and the frame's light and contrast settings. The viewport's background and the body's theme-type
// class change with it. The timeline's canvases read their colors from the sheet when they draw, so the frame that
// replaces it draws them in the new colors.
void follow_theme(Studio& studio) {
    // The content context holds the one document the studio loaded, whatever element the modules are lent.
    auto* body = studio.content->GetDocument(0);
    use_theme_type(*body, studio.workbench.theme_type());
    const auto& sheet = studio.workbench.theme_stylesheet();
    if (sheet == studio.theme_sheet) return;
    use_editor_background(studio);
    auto styles = Rml::Factory::InstanceStyleSheetString(content_sheet(sheet));
    if (!styles) throw std::runtime_error("The studio content style sheet did not load");
    body->SetStyleSheetContainer(std::move(styles));
    studio.theme_sheet = sheet;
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
    wake.focus = glfwSetWindowFocusCallback(window, wake_on<&WindowWake::focus, int>);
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
    restore_window_callback<wake_on<&WindowWake::focus, int>>(studio.window, glfwSetWindowFocusCallback, wake.focus);
    restore_window_callback<close_requested>(studio.window, glfwSetWindowCloseCallback, wake.close);
    window_wakes().erase(found);
}

// The toolbar's labels and enabled states: the actions' titles and availability, and an unregistered action disabled
// without a label.
std::vector<std::pair<std::string, bool>> toolbar_tools(const Studio& studio) {
    std::vector<std::pair<std::string, bool>> tools;
    for (const auto& control : toolbar_controls) {
        const auto tool = studio.actions.describe(control.id);
        tools.emplace_back(tool ? tool->definition.title : std::string(), tool && tool->status.enabled);
    }
    return tools;
}

// What the parts placed before a frame's dispatch would show now.
StudioShown shown_now(const Studio& studio) {
    StudioShown shown;
    shown.revision = studio.document.revision();
    shown.undo_state = studio.undo.state();
    shown.keys = studio.keys.revision();
    shown.reports = studio.reports;
    shown.quick_pick = studio.workbench.quick_pick_open() ? studio.workbench.quick_pick_session() : 0;
    shown.selection_revision = studio.selection.revision();
    shown.types = studio.context.types ? studio.context.types->revision() : 0;
    shown.evaluated = studio.context.evaluated ? studio.context.evaluated->revision() : 0;
    shown.stream_revision = studio.stream_revision;
    shown.alert = studio.alert;
    shown.layout = studio.layout.serialize();
    shown.pending_focus = studio.controller.pending_focus();
    shown.light = studio.frame.light;
    shown.scale = studio.frame.scale;
    shown.contrast = studio.frame.contrast;
    shown.title = studio.document_title();
    shown.file_operation = studio.file_operation;
    shown.tools = toolbar_tools(studio);
    const auto& editors = studio.controller.editors();
    for (std::size_t group = 0; group < editors.group_count(); ++group)
        shown.editors.emplace_back(editors.group(group).tabs, editors.group(group).selected);
    shown.focused_editor = editors.focused();
    return shown;
}

bool same(const StudioShown& a, const StudioShown& b) {
    return a.revision == b.revision && a.undo_state == b.undo_state && a.keys == b.keys && a.reports == b.reports &&
        a.quick_pick == b.quick_pick && a.selection_revision == b.selection_revision && a.types == b.types &&
        a.evaluated == b.evaluated && a.stream_revision == b.stream_revision && a.alert == b.alert &&
        a.layout == b.layout &&
        a.pending_focus == b.pending_focus && a.light == b.light && a.scale == b.scale && a.contrast == b.contrast &&
        a.title == b.title && a.file_operation == b.file_operation && a.tools == b.tools && a.editors == b.editors &&
        a.focused_editor == b.focused_editor;
}

// Seconds before a frame that the window surface could not take is tried again.
constexpr double redraw_retry = .05;

// Seconds until the workbench's or the content's RmlUi context needs an update, counted from its last update.
double update_delay(const Studio& studio) {
    const double content = studio.content ? studio.content->GetNextUpdateDelay() :
        std::numeric_limits<double>::infinity();
    return std::min(studio.workbench.next_update_delay(), content);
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
    studio.input.reset();
    remove_window_wakes(studio);
    studio.operators.set_prompt({});
    studio.document.unsubscribe(studio.replace_subscription);
    while (!studio.attached.empty()) studio.detach(*studio.attached.back());
    for (const auto& id : studio.canonical_operators) studio.operators.remove(id);
    for (const auto& id : studio.canonical_types) studio.types.remove(id);
    studio.canonical_operators.clear();
    studio.canonical_types.clear();
    studio.stream_overrides.clear();
    studio.content_return.reset();
    studio.content_parked.reset();
    if (studio.context.content)
        studio.context.content->GetOwnerDocument()->RemoveEventListener(Rml::EventId::Mousedown,
            &studio.content_press, true);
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
    const auto text = [&studio](std::string_view english) {
        const auto* translate = studio.context.translate;
        return translate && *translate ? (*translate)(english) : std::string(english);
    };
    actions.add({exit_action, "Exit", "File", "", "", {{"menubar.file", 9, 0}}},
        [&studio] { request_exit(studio); });
    actions.add({commands_action, "Command Palette...", "View", "Ctrl+Shift+P", "", {{"menubar.view", 0, 0}}},
        [&studio] { studio.open_palette(); });
    const auto side_bar = [&](const char* id, const char* title, ViewArea area, int order) {
        actions.add({id, title, "View", "", "", {{"menubar.view", 1, order}}},
            [&studio, area] { studio.layout.set_collapsed(area, !studio.layout.collapsed(area)); },
            [&studio, area] {
                ActionStatus status;
                status.checked = !studio.layout.collapsed(area);
                return status;
            });
    };
    side_bar(primary_side_bar_action, "Toggle Primary Side Bar", ViewArea::PrimarySideBar, 0);
    side_bar(secondary_side_bar_action, "Toggle Secondary Side Bar", ViewArea::SecondarySideBar, 1);
    actions.add({viewport_action, text("Viewport"), text("View"), "", "", {{"menubar.view", 2, 0}, {"palette", 2, 0}}},
        [&studio] {
            if (studio.controller.open_editor(viewport_view)) studio.controller.request_focus(viewport_view);
        },
        [&studio, text] {
            ActionStatus status;
            if (studio.viewport.view()) return status;
            status.enabled = false;
            status.disabled_reason = text("The viewport is not available.");
            return status;
        });
    actions.add({timeline_action, text("Timeline"), text("View"), "", "", {{"menubar.view", 2, 1}, {"palette", 2, 1}}},
        [&studio] {
            studio.layout.reveal(timeline_view);
            studio.controller.request_focus(timeline_view);
        },
        [&studio, text] {
            ActionStatus status;
            if (studio.layout.has_view(timeline_view)) return status;
            status.enabled = false;
            status.disabled_reason = text("The timeline is not available.");
            return status;
        });
    actions.add({dismiss_alert_action, "Dismiss Alert", text("View"), "", "", {}},
        [&studio] { studio.alert.clear(); },
        [&studio] {
            ActionStatus status;
            status.enabled = !studio.alert.empty();
            return status;
        });
}

// A label's text whose own $( shows as text instead of an icon.
std::string escape_icons(std::string_view text) {
    std::string escaped;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text.compare(at, 2, "$(") == 0) escaped += '\\';
        escaped += text[at];
    }
    return escaped;
}

// The last operator, the running file job, and the alert of the last refusal while there is one. A click on the alert
// dismisses it.
StatusBarSnapshot status_bar(const UndoStack& undo, const std::string& alert, const std::string& file_job) {
    StatusItem item;
    item.id = last_operator_item;
    item.label = undo.can_undo() ? std::string(undo.undo_label()) : "No changes";
    if (undo.can_undo()) item.description = "Undo";
    item.target = undo_action;
    item.enabled = undo.can_undo();
    StatusBarSnapshot snapshot{"studio/status", "Status Bar", {std::move(item)}};
    if (!file_job.empty()) {
        StatusItem job;
        job.id = file_job_item;
        job.label = escape_icons(file_job);
        job.action = false;
        snapshot.items.push_back(std::move(job));
    }
    if (alert.empty()) return snapshot;
    StatusItem warning;
    warning.id = alert_item;
    // A reason's own $( is text, so it is escaped before the warning icon goes in front.
    warning.label = "$(warning) " + escape_icons(alert);
    warning.description = "Dismiss";
    warning.alert = true;
    snapshot.items.push_back(std::move(warning));
    return snapshot;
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
}

// Invokes a captured action through the prompt's guard and shows its outcome. An action that ran keeps a refusal that
// it showed itself, as a file command does when a draft or a running job stops it.
void invoke(Studio& studio, const ActionTarget& target) {
    const auto reports = studio.reports;
    const auto result = studio.prompt.invoke(studio.actions, target);
    if (!result || studio.reports == reports) report(studio, result);
}

// Runs an action from a shortcut, the toolbar or the status bar through the prompt's guard, so an exception from it or
// from a document listener becomes the alert instead of reaching the frame loop. An action that is not available, as
// Undo is with nothing to undo, does nothing, as its key does in VS Code.
void run_action(Studio& studio, std::string_view id) {
    const auto status = studio.actions.status(id);
    if (!status.visible || !status.enabled) return;
    if (const auto target = studio.actions.capture_action(id)) invoke(studio, *target);
}

// Runs the toolbar's and the title bar's commands before the controller's dispatch would run them unguarded. A command
// that is no action activates its activity destination, as the controller does.
void run_commands(Studio& studio) {
    for (const auto& command : studio.workbench.take_commands()) {
        if (studio.actions.describe(command)) {
            run_action(studio, command);
            continue;
        }
        const auto view = studio.controller.activity_bar().activate(command, {});
        if (!view.empty()) studio.controller.request_focus(view);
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

std::string translated(const Studio& studio, std::string_view english) {
    const auto* translate = studio.context.translate;
    return translate && *translate ? (*translate)(english) : std::string(english);
}

OperatorResult done() {
    OperatorResult result;
    result.done = true;
    return result;
}

// Fills the {name} fields of a translated pattern in one pass, so a sentence is translated whole and a value that
// holds a field's name is not filled again.
std::string fill(std::string_view pattern,
        std::initializer_list<std::pair<std::string_view, std::string_view>> values) {
    std::string text;
    for (std::size_t at = 0; at < pattern.size();) {
        const auto field = std::find_if(values.begin(), values.end(), [&](const auto& value) {
            return pattern.compare(at, value.first.size() + 2, "{" + std::string(value.first) + "}") == 0;
        });
        if (field == values.end()) {
            text += pattern[at++];
            continue;
        }
        text += field->second;
        at += field->first.size() + 2;
    }
    return text;
}

// Shows a reason as the alert, as a refused run does.
void refuse(Studio& studio, std::string reason) {
    OperatorResult result;
    result.reason = std::move(reason);
    report(studio, result);
}

// Exception messages are fragments, while an alert is a sentence.
std::string sentence(std::string text) {
    if (!text.empty() && text.back() != '.' && text.back() != '!' && text.back() != '?') text += '.';
    return text;
}

bool file_busy(const Studio& studio) { return studio.file_operation != FileOperation::None; }

// New, Open, Save and Save As wait for the running file job, so a stale save can never mark an opened document.
ActionStatus file_status(const Studio& studio) {
    ActionStatus status;
    if (!file_busy(studio)) return status;
    status.enabled = false;
    status.disabled_reason = translated(studio, "A file operation is in progress.");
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

// A path resolved against the working directory, or empty for an empty path or one without a file name.
std::filesystem::path absolute_path(const std::filesystem::path& file) {
    if (file.empty() || file.filename().empty()) return {};
    std::error_code error;
    auto absolute = std::filesystem::absolute(file, error);
    return error ? std::filesystem::path() : absolute;
}

bool has_project_extension(const std::filesystem::path& file) {
    const auto extension = file.extension().u8string();
    const std::string_view wanted = project_extension;
    return extension.size() == wanted.size() && std::equal(extension.begin(), extension.end(), wanted.begin(),
        [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
}

// The file that Save As writes: absolute, with the project extension.
std::filesystem::path project_path(const std::filesystem::path& file) {
    auto target = absolute_path(file);
    if (!target.empty() && !has_project_extension(target)) target += project_extension;
    return target;
}

bool same_file(const std::filesystem::path& a, const std::filesystem::path& b) {
    if (a.empty() || b.empty()) return false;
    std::error_code error;
    return a == b || std::filesystem::equivalent(a, b, error);
}

std::string file_name(const std::filesystem::path& file) { return file.filename().u8string(); }

// The name that a question gives the document: its file's name without the extension, or "Untitled".
std::string document_name(const Studio& studio) {
    return studio.path.empty() ? translated(studio, "Untitled") : studio.path.stem().u8string();
}

// Why a typed path names no file to open, or to save as when save is set, or an empty string. The path question shows
// it on its accept row, so the question stays open.
std::string path_refusal(const Studio& studio, std::string_view text, bool save) {
    const auto target = save ? project_path(typed_path(text)) : absolute_path(typed_path(text));
    if (target.empty()) return translated(studio, "Type a file name.");
    std::error_code error;
    if (std::filesystem::is_directory(target, error))
        return fill(translated(studio, "{file} is a folder."), {{"file", file_name(target)}});
    return {};
}

PromptQuestion path_question(const Studio& studio, std::string description, std::string query, bool save) {
    PromptQuestion question;
    question.parameter = {"path", std::move(description), ParameterType::String, true};
    question.query = std::move(query);
    question.validate = [&studio, save](const DocumentValue& value) {
        return path_refusal(studio, std::get<std::string>(value), save);
    };
    return question;
}

PromptQuestion choice_question(std::string description, std::vector<std::string> choices) {
    PromptQuestion question;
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
    }, studio.context.translate);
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
    }, studio.context.translate);
    if (studio.document.revision() != revision) {
        studio.path = file;
        studio.selection.clear();
    }
    report(studio, result);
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

// Starts a save job, which gets a copy of the document taken now on the UI thread. Its completion marks the state the
// copy had as saved, so edits made while the job runs stay unsaved, and then runs then. A failure shows its reason,
// which the next successful save clears unless another alert replaced it.
bool save_to(Studio& studio, const std::filesystem::path& file, Then then) {
    if (file_busy(studio) || file.empty()) return false;
    const auto snapshot = std::make_shared<const Document>(studio.document);
    const auto state = studio.undo.state();
    const auto generation = studio.generation;
    const auto committed = std::make_shared<std::atomic<bool>>(false);
    studio.file_job = studio.jobs.submit<bool>([snapshot, file, committed](JobProgress&) {
        save_project(*snapshot, file);
        *committed = true;
        return true;
    }, [&studio, file, state, generation, then, committed](JobResult<bool> result) {
        studio.file_operation = FileOperation::None;
        complete(studio, [&] {
            if (!*committed) {
                if (result.cancelled) return;
                studio.file_alert = fill(translated(studio, "Could not save {file}: {reason}"),
                    {{"file", file_name(file)}, {"reason", sentence(result.error)}});
                refuse(studio, studio.file_alert);
                return;
            }
            // File jobs run one at a time, so no load completes while a save runs. This guards against a replace that
            // another path makes.
            if (studio.generation != generation) return;
            studio.path = file;
            studio.undo.mark_saved(state);
            if (!studio.file_alert.empty() && studio.alert == studio.file_alert) studio.alert.clear();
            studio.file_alert.clear();
            if (then && !result.cancelled) then();
        });
        after_file_job(studio);
    });
    studio.file_operation = FileOperation::Save;
    return true;
}

// Saves to a file once a focused field's draft is committed, and runs then after the save succeeded.
void save_now(Studio& studio, const std::filesystem::path& file, Then then) {
    if (file_busy(studio)) return refuse_busy(studio);
    if (!commit_focused_field(studio)) return;
    save_to(studio, file, std::move(then));
}

void ask_replace(Studio& studio, const std::filesystem::path& file, Then then) {
    const auto replace = translated(studio, "Replace"), cancel = translated(studio, "Cancel");
    const auto question = fill(translated(studio, "Do you want to replace {file}?"), {{"file", file_name(file)}});
    put(studio, {choice_question(question, {replace, cancel})}, [&studio, file, then, replace](
            const OperatorParams& answers) {
        if (std::get<std::string>(answers.at("choice")) == replace) save_now(studio, file, then);
    });
}

// Save As asks for a path, starting from the document's own, and asks before it replaces another existing file. The
// path resolves against the working directory when the user answers.
void ask_save_as(Studio& studio, Then then) {
    put(studio, {path_question(studio, translated(studio, "The project file to save to, relative to the working "
        "directory."), studio.path.u8string(), true)}, [&studio, then](const OperatorParams& answers) {
        const auto file = project_path(typed_path(std::get<std::string>(answers.at("path"))));
        std::error_code error;
        if (!same_file(file, studio.path) && std::filesystem::exists(file, error))
            return ask_replace(studio, file, then);
        save_now(studio, file, then);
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
    const auto save = translated(studio, "Save"), dont_save = translated(studio, "Don't Save");
    const auto question = choice_question(fill(translated(studio, "Save changes to {file}?"),
        {{"file", document_name(studio)}}), {save, dont_save, translated(studio, "Cancel")});
    put(studio, {question}, [&studio, save, dont_save, proceed, again, ended](const OperatorParams& answers) {
        if (ended) ended();
        const auto& choice = std::get<std::string>(answers.at("choice"));
        if (choice == save) request_save(studio, again);
        else if (choice == dont_save) proceed();
    }, ended);
}

void new_document(Studio& studio) { replace_document(studio, Document(), {}); }

void request_new(Studio& studio) {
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
    put(studio, {path_question(studio, translated(studio, "The project file to open, relative to the working "
        "directory."), {}, false)}, [&studio](const OperatorParams& answers) {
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
    const auto text = [&studio](std::string_view english) { return translated(studio, english); };
    const auto status = [&studio] { return file_status(studio); };
    const auto file = text("File");
    actions.add({new_action, text("New"), file, "Ctrl+N", "", {{"menubar.file", 0, 0}, {"palette", 3, 0}}},
        [&studio] { request_new(studio); }, status);
    actions.add({open_action, text("Open..."), file, "Ctrl+O", "", {{"menubar.file", 0, 1}, {"palette", 3, 1}}},
        [&studio] { ask_open(studio); }, status);
    actions.add({save_action, text("Save"), file, "Ctrl+S", "", {{"menubar.file", 1, 0}, {"palette", 3, 2}}},
        [&studio] { request_save(studio, {}); }, status);
    actions.add({save_as_action, text("Save As..."), file, "Ctrl+Shift+S", "",
        {{"menubar.file", 1, 1}, {"palette", 3, 3}}}, [&studio] { ask_save_as(studio, {}); }, status);
}

// The command center shows the document title where VS Code shows the workspace name. The compact caption is a glyph,
// so a file name's own $( is escaped there.
TitleBarContent title_bar(std::string_view caption, std::string_view compact_caption) {
    TitleBarContent title;
    title.app_icon = "$(deployed_code)";
    title.labels = {caption, compact_caption, "Command Palette", "Commands"};
    for (const auto& control : toolbar_controls)
        if (control.layout) title.layout_controls.push_back(control.id);
    title.menus = menu_bar();
    return title;
}

void follow_timeline_menu(Studio& studio);

// Places the open Quick Pick: the prompt's question or the Command Palette over the command center, or a menu below
// its title. A menu groups its actions by placement group, which it draws as separators. The collapsed menu bar's
// menu lists the menus. The editor tab menu is the controller's to place.
void place_pick(Studio& studio) {
    auto& workbench = studio.workbench;
    follow_prompt(studio);
    follow_timeline_menu(studio);
    if (!workbench.quick_pick_open() || studio.controller.editor_menu_open()) return;
    const auto& frame = studio.frame;
    const auto margin = palette_margin * frame.scale;
    const Rect palette{margin, palette_top * frame.scale, std::max(1.f, frame.width - 2 * margin),
        frame.height * palette_height};
    if (prompting(studio)) {
        workbench.place_quick_pick(studio.prompt.items(workbench.quick_pick_query()), palette);
        return;
    }
    const auto presented = studio.actions.present(studio.offered);
    std::vector<std::string> groups;
    for (const auto& action : presented) groups.push_back(std::to_string(action.group));
    std::vector<CommandContribution> items;
    for (std::size_t i = 0; i < presented.size(); ++i) {
        const auto& action = presented[i];
        const auto& definition = action.definition;
        const std::string_view category = studio.menu ? std::string_view(groups[i]) : definition.category;
        items.push_back({definition.id, definition.title, category, definition.shortcut, action.status.enabled,
            definition.keywords, action.status.disabled_reason, {}, 0, action.status.checked});
    }
    if (studio.menu) {
        const auto menus = menu_bar();
        if (studio.menu->surface == menu_bar_surface)
            for (const auto& menu : menus) items.push_back({menu.id, menu.title, {}, {}});
        const auto edge = menu_margin * frame.scale;
        workbench.place_view_menu(items, studio.menu->anchor, {edge, edge,
            std::max(1.f, frame.width - 2 * edge), std::max(1.f, frame.height - 2 * edge)});
        return;
    }
    workbench.place_quick_pick(items, palette);
}

// Opens a menu bar request's menu with the actions on its surface, captured with the selected object as their item.
void open_menu(Studio& studio, const MenuBarRequest& request) {
    studio.offered.clear();
    studio.menu.reset();
    if (request.surface != menu_bar_surface) {
        ActionContext target;
        target.item = std::string(studio.selection.primary());
        studio.offered = studio.actions.capture_actions(request.surface, target);
    }
    if (studio.workbench.open_menu_bar_menu(request, {"Menu", "No commands."})) studio.menu = request;
    else studio.offered.clear();
}

// Runs what the frame's input asked for, after run_commands() has run the toolbar's and the title bar's commands and
// the controller has dispatched the views. The status bar's undo and palette and menu runs, which go through the
// prompt's invoke(), become the alert. The menu bar's request is taken before the open Quick Pick's result, so the
// result closes a menu before the menu that replaces it opens. A result of the prompt's question answers it, and the
// next question opens in its place.
void dispatch(Studio& studio) {
    auto& workbench = studio.workbench;
    for (const auto& event : workbench.take_status_actions()) {
        if (event.id == last_operator_item && event.target == undo_action) run_action(studio, undo_action);
        else if (event.id == alert_item) studio.alert.clear();
    }
    follow_prompt(studio);
    auto request = workbench.take_menu_bar_request();
    const bool asking = prompting(studio);
    const std::string query(asking ? workbench.quick_pick_query() : std::string_view());
    if (const auto picked = workbench.take_quick_pick_result(); picked && asking) {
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
    if (request) open_menu(studio, *request);
    if (!workbench.take_command_center_actions().empty()) studio.open_palette();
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
    const auto title = translated(studio, "Timeline"), empty = translated(studio, "No commands.");
    studio.offered = studio.actions.capture_actions(request->surface, request->context);
    studio.menu.reset();
    workbench.open_quick_pick({title, empty, QuickPickPresentation::Menu});
    if (!workbench.quick_pick_open()) {
        studio.offered.clear();
        return;
    }
    studio.menu = MenuBarRequest{{}, request->surface, request->anchor, false};
    studio.menu_generation = studio.generation;
}

// The timeline's menu acts on what its request named, so it closes when the pane hides, the timeline detaches or the
// document is replaced, as the timeline drops a request not yet taken then.
void follow_timeline_menu(Studio& studio) {
    if (!studio.menu || studio.menu->surface != timeline_context_surface) return;
    const auto& attached = studio.attached;
    const bool attached_now = std::find(attached.begin(), attached.end(), &studio.timeline) != attached.end();
    if (attached_now && studio.layout.visible(timeline_view) && studio.menu_generation == studio.generation) return;
    if (studio.workbench.quick_pick_open()) studio.workbench.close_quick_pick();
    studio.offered.clear();
    studio.menu.reset();
}

// RmlUi keeps one focus element per context, so the content keeps its focus while keyboard input goes to the
// workbench, to a focused control or the open Quick Pick. When the workbench takes keyboard input, a content element
// other than a field loses focus, as a click in the workbench takes it, so a canvas reports the loss and stops naming
// itself focused. A field keeps it, so that a command run meanwhile commits the field's draft first. When the
// workbench lets keyboard input go, the element takes focus back unless the content focused something else meanwhile
// or a press reached the content, which ContentPressListener reports.
void follow_keyboard(Studio& studio) {
    auto& workbench = studio.workbench;
    const bool held = workbench.keyboard_active() || workbench.quick_pick_open();
    if (held == std::exchange(studio.workbench_keys, held)) return;
    auto* document = studio.context.content->GetOwnerDocument();
    if (!held) {
        auto* target = studio.content_return.get();
        if (target && studio.content->GetFocusElement() == studio.content_parked.get()) target->Focus();
        studio.content_return.reset();
        studio.content_parked.reset();
        return;
    }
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

void ContentPressListener::ProcessEvent(Rml::Event&) {
    studio_.content_return.reset();
    studio_.content_parked.reset();
}

Studio::Studio(GLFWwindow* window, const std::vector<unsigned char>& font, StudioOptions options)
    : window(window), gpu(GpuDeviceOptions{options.offscreen ? nullptr : window}),
      workbench(window, workbench_options(font, std::move(options.log)), dawn_backend(gpu, backend)),
      timeline(TimelineOptions{std::move(options.clock)}) {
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
    // Actions' when and enablement clauses, such as Clear Selection's, read the studio's context keys.
    actions.use_context_keys(&keys);
    add_studio_actions(*this);
    add_file_actions(*this);
    operators.set_prompt([this](std::string_view id, const ActionContext& at) { begin_prompt(*this, id, at); });
    replace_subscription = document.subscribe([this](const DocumentChange& change) {
        if (change.replaced) {
            if (!stream_overrides.empty()) {
                stream_overrides.clear();
                ++stream_revision;
            }
            ++generation;
            if (!offered.empty()) workbench.close_quick_pick();
            offered.clear();
            menu.reset();
            return;
        }
        bool erased = false;
        for (const auto& entry : change.changes) {
            if (entry.removed && stream_overrides.erase(entry.id) > 0) erased = true;
        }
        if (erased) ++stream_revision;
    });
    content = Rml::CreateContext(content_name, {1, 1});
    if (!content) throw std::runtime_error("The studio content context was not created");
    try {
        theme_sheet = workbench.theme_stylesheet();
        auto* body = content->LoadDocumentFromMemory(content_markup(theme_sheet));
        if (!body) throw std::runtime_error("The studio content document did not load");
        body->Show();
        context.content = body->GetElementById("studio-panes");
        body->AddEventListener(Rml::EventId::Mousedown, &content_press, true);
        install_window_wakes(*this);
        use_theme_type(*body, workbench.theme_type());
        attach(scene);
        canonical_types = register_canonical_scene_types(types, context.translate);
        canonical_operators = register_scene_type_operators(operators, &types, context.translate);
        attach(inspector);
        attach(timeline);
        attach(viewport);
        use_editor_background(*this);
        GlfwInputOptions routing;
        routing.key = [this](int key, int action, int mods) { return shortcut(key, action, mods); };
        routing.layout = [this]() -> const ViewLayout* { return &layout; };
        input = std::make_unique<GlfwInput>(window, workbench, *content, std::move(routing));
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        if (options.web_bridge) {
            web_bridge = std::make_unique<StudioWebBridge>(*this, *options.web_bridge);
            web_bridge->start();
            web_bridge->sync();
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
#endif
    viewport.set_stream_overrides(&stream_overrides, stream_revision);
    if (width <= 0 || height <= 0 || framebuffer_width <= 0 || framebuffer_height <= 0) return false;
    if (!gpu.begin_frame(framebuffer_width, framebuffer_height)) return false;
    delay_was_invalid = !(update_delay(*this) >= 0);
    frame.width = width;
    frame.height = height;
    frame.framebuffer_scale = static_cast<float>(framebuffer_width) / static_cast<float>(width);
    if (window_content_scale) frame.scale = *window_content_scale / frame.framebuffer_scale;
    content->SetDimensions({framebuffer_width, framebuffer_height});
    // Like the workbench, the content document is in framebuffer pixels, so a dp is the scale times the framebuffer
    // scale.
    const auto ratio = frame.scale * frame.framebuffer_scale;
    if (content->GetDensityIndependentPixelRatio() != ratio) {
        content->SetDensityIndependentPixelRatio(ratio);
        refresh_design_metrics(*context.content->GetOwnerDocument());
    }

    // The buttons show their actions' titles and availability. Layout controls are hidden in the toolbar.
    const auto tools = toolbar_tools(*this);
    std::vector<ControlState> states;
    for (std::size_t i = 0; i < tools.size(); ++i) {
        ControlState state;
        state.label = tools[i].first;
        state.enabled = tools[i].second;
        state.visible = !toolbar_controls[i].layout;
        states.push_back(state);
    }
    workbench.update(frame, states);
    follow_theme(*this);
    for (const auto& request : workbench.take_accessibility_requests()) route_accessibility(request);
    // The window title follows the document title, which the command center shows too.
    if (auto title = document_title(); title != caption) {
        glfwSetWindowTitle(window, title.c_str());
        caption = std::move(title);
    }
    title_height = workbench.place_title_bar(title_bar(caption, escape_icons(caption)));
    const auto geometry = controller.present(workbench, frame, {title_height, 0, status_bar_height * frame.scale},
        {}, true, true);

    const auto& editor = geometry.editor;
    const auto toolbar = workbench.place_toolbar(editor.x, editor.y, editor.width);
    view_bounds = {editor.x, editor.y + toolbar, editor.width, std::max(0.f, editor.height - toolbar)};

    // A change of the undo state, such as a later edit or an undo, outdates the alert.
    if (!alert.empty() && undo.state() != alert_state) alert.clear();
    // The parts placed before the dispatch show this, and frame_needed() asks for another frame when it changes. It is
    // taken after present() synced the context keys and after the outdated alert went, which this frame shows. The
    // toolbar shows the states that update() received, before present() synced the keys, so a key that present()
    // changed and an enablement reads asks for the next frame.
    shown = shown_now(*this);
    shown.tools = tools;
    std::string file_job;
    if (file_operation == FileOperation::Save) file_job = translated(*this, "Saving…");
    else if (file_operation == FileOperation::Open) file_job = translated(*this, "Opening…");
    workbench.place_status_bar(geometry.status_bar, status_bar(undo, alert, file_job));

    run_commands(*this);
    controller.dispatch(workbench);
    dispatch(*this);
    follow_keyboard(*this);
    frame_requested = false;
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
        controller.place_editors(workbench, view_bounds);
    } else {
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
    if (web_bridge) web_bridge->sync();
#endif

    content->Update();
    // Update() finds the element under a still pointer with the layout from before it, so content that this frame's
    // ticks built under the pointer would gain its hover state only in a later update, which no frame asks for, and
    // the loop would idle on a frame without it. A second update finds the hover with this frame's layout and styles
    // it in this frame; with nothing new under the pointer it walks clean elements only. It costs nothing when idle.
    content->Update();
    accessibility = {};
    timeline.describe_accessibility(accessibility, frame.framebuffer_scale);
    workbench.publish_accessibility(accessibility);
    workbench.render(framebuffer_width, framebuffer_height, *content);
    workbench.render_quick_pick(framebuffer_width, framebuffer_height);
    gpu.end_frame();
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
        !same(shown, shown_now(*this));
    return loop_wait(changed, update_delay(*this), delay_was_invalid);
}

LoopDecision Studio::next_step(bool drawn, bool empty) const {
    if (glfwWindowShouldClose(window)) return {LoopStep::Close};
    if (!drawn) return empty ? LoopDecision{LoopStep::Wait} : LoopDecision{LoopStep::WaitTimeout, redraw_retry};
    const double wait = idle_timeout();
    if (wait <= 0) return {LoopStep::Poll};
    if (std::isinf(wait)) return {LoopStep::Wait};
    return {LoopStep::WaitTimeout, wait};
}

bool Studio::shortcut(int key, int action, int mods) {
    constexpr int modifiers = GLFW_MOD_SHIFT | GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER;
    const int held = mods & modifiers;
    const bool pressed = action == GLFW_PRESS || action == GLFW_REPEAT;
    // The router parks content focus during F6, before the next frame can observe what lost it.
    if (key == GLFW_KEY_F6 && held == 0 && action == GLFW_PRESS && !workbench.keyboard_active()) {
        auto* focused = content ? content->GetFocusElement() : nullptr;
        auto* document = context.content->GetOwnerDocument();
        if (focused && focused != document && focused->GetOwnerDocument() == document &&
                !dynamic_cast<Rml::ElementFormControl*>(focused)) {
            content_return = focused->GetObserverPtr();
            content_parked = document->GetObserverPtr();
            workbench_keys = true;
        }
    }
    if (key == GLFW_KEY_Z && held == GLFW_MOD_CONTROL) {
        if (pressed) run_action(*this, undo_action);
        return true;
    }
    if (key == GLFW_KEY_Z && held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) {
        if (pressed) run_action(*this, redo_action);
        return true;
    }
    if (key == GLFW_KEY_P && held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) {
        if (action == GLFW_PRESS) open_palette();
        return true;
    }
    // Key Transform, as Blender's I inserts a keyframe, except where the key is typed: a form field in the content, or
    // the workbench's focused control.
    if (key == GLFW_KEY_I && held == 0) {
        auto* focused = content ? content->GetFocusElement() : nullptr;
        if (workbench.keyboard_active() || dynamic_cast<Rml::ElementFormControl*>(focused)) return false;
        if (action == GLFW_PRESS) run_action(*this, key_transform_action);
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
        run_action(*this, command);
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
                    return refuse(*this, fill(translated(*this, "Could not open {file}: {reason}"),
                        {{"file", name}, {"reason", sentence(result.error)}}));
                }
                // Replacing edits made while the file loaded would discard them without a question.
                if (undo.state() != state || document.revision() != revision) {
                    return refuse(*this, fill(translated(*this,
                        "Could not open {file} because the document changed while it was loading."), {{"file", name}}));
                }
                replace_document(*this, std::move(*result.value), target);
            });
            after_file_job(*this);
        });
    file_operation = FileOperation::Open;
    return true;
}

bool Studio::save_as(const std::filesystem::path& file) {
    const auto target = project_path(file);
    if (file_busy(*this) || target.empty() || !commit_focused_field(*this)) return false;
    return save_to(*this, target, {});
}

std::string Studio::document_title() const {
    auto title = document_name(*this);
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
    if (frame.blocked || workbench.quick_pick_open()) return false;
    constexpr std::string_view canvas_controls = "host/canvas/";
    if (request.id.compare(0, canvas_controls.size(), canvas_controls) != 0) return false;
    if (!timeline.handle_accessibility(request)) return false;
    if (request.action != AccessibleAction::Invoke) workbench.clear_focus();
    return true;
}

void Studio::open_palette() {
    ActionContext target;
    target.item = std::string(selection.primary());
    menu.reset();
    offered = actions.capture_actions(palette_surface, target);
    workbench.open_quick_pick({"Search commands", "No matching commands."});
}

bool Studio::set_stream_override(std::string_view object, std::string_view property, DocumentValue value) {
    if (object.empty() || property.empty() || !document.contains(object)) return false;
    auto obj_it = stream_overrides.find(object);
    if (obj_it == stream_overrides.end()) {
        obj_it = stream_overrides.emplace(std::string(object), Properties{}).first;
    }
    auto prop_it = obj_it->second.find(property);
    if (prop_it == obj_it->second.end()) {
        obj_it->second.emplace(std::string(property), std::move(value));
    } else {
        prop_it->second = std::move(value);
    }
    ++stream_revision;
    viewport.set_stream_overrides(&stream_overrides, stream_revision);
    return true;
}

bool Studio::clear_stream_override(std::string_view object, std::string_view property) {
    const auto obj_it = stream_overrides.find(object);
    if (obj_it == stream_overrides.end()) return false;
    const auto prop_it = obj_it->second.find(property);
    if (prop_it == obj_it->second.end()) return false;
    obj_it->second.erase(prop_it);
    if (obj_it->second.empty()) stream_overrides.erase(obj_it);
    ++stream_revision;
    viewport.set_stream_overrides(&stream_overrides, stream_revision);
    return true;
}

void Studio::clear_stream_overrides(std::string_view object) {
    const auto obj_it = stream_overrides.find(object);
    if (obj_it == stream_overrides.end()) return;
    stream_overrides.erase(obj_it);
    ++stream_revision;
    viewport.set_stream_overrides(&stream_overrides, stream_revision);
}

void Studio::clear_all_stream_overrides() {
    if (stream_overrides.empty()) return;
    stream_overrides.clear();
    ++stream_revision;
    viewport.set_stream_overrides(&stream_overrides, stream_revision);
}

}
