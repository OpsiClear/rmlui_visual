#include "studio.hpp"

#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/status_bar.hpp>
#include <rmlui_visual/workbench_layout.hpp>

#include "studio_stylesheet.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/StyleSheetContainer.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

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

std::string content_markup(const std::string& theme_sheet) {
    return "<rml><head><style>" + theme_sheet + studio_stylesheet + "</style></head>"
        "<body id=\"studio\" style=\"font-family: " + std::string(font_family) + "\"><div id=\"studio-panes\"/>"
        "</body></rml>";
}

// The viewport clears to the editor area's background.
void use_editor_background(Studio& studio) {
    const auto color = studio.workbench.theme_color("editor.background");
    if (!color) return;
    studio.viewport.set_clear_color({color->r / 255, color->g / 255, color->b / 255, 1});
}

// The content document's sheet starts with the workbench's theme sheet, which changes with the theme, the
// customizations and the frame's light and contrast settings. The viewport's background changes with it.
void follow_theme(Studio& studio) {
    const auto& sheet = studio.workbench.theme_stylesheet();
    if (sheet == studio.theme_sheet) return;
    use_editor_background(studio);
    auto styles = Rml::Factory::InstanceStyleSheetString(sheet + studio_stylesheet);
    if (!styles) throw std::runtime_error("The studio content style sheet did not load");
    studio.context.content->GetOwnerDocument()->SetStyleSheetContainer(std::move(styles));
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

// Installed before the input router, which calls the focus callback it replaces.
void install_window_wakes(Studio& studio) {
    auto* window = studio.window;
    if (!window_wakes().emplace(window, WindowWake{&studio}).second)
        throw std::logic_error("This GLFW window already has a studio");
    auto& wake = window_wakes().at(window);
    wake.refresh = glfwSetWindowRefreshCallback(window, wake_on<&WindowWake::refresh>);
    wake.size = glfwSetWindowSizeCallback(window, wake_on<&WindowWake::size, int, int>);
    wake.framebuffer = glfwSetFramebufferSizeCallback(window, wake_on<&WindowWake::framebuffer, int, int>);
    wake.scale = glfwSetWindowContentScaleCallback(window, wake_on<&WindowWake::scale, float, float>);
    wake.focus = glfwSetWindowFocusCallback(window, wake_on<&WindowWake::focus, int>);
    // A close request that Windows sends as a message does not end a wait by itself.
    wake.close = glfwSetWindowCloseCallback(window, wake_on<&WindowWake::close>);
}

void remove_window_wakes(Studio& studio) {
    const auto found = window_wakes().find(studio.window);
    if (found == window_wakes().end() || found->second.studio != &studio) return;
    const auto& wake = found->second;
    glfwSetWindowRefreshCallback(studio.window, wake.refresh);
    glfwSetWindowSizeCallback(studio.window, wake.size);
    glfwSetFramebufferSizeCallback(studio.window, wake.framebuffer);
    glfwSetWindowContentScaleCallback(studio.window, wake.scale);
    glfwSetWindowFocusCallback(studio.window, wake.focus);
    glfwSetWindowCloseCallback(studio.window, wake.close);
    window_wakes().erase(found);
}

// What the parts placed before a frame's dispatch would show now.
StudioShown shown_now(const Studio& studio) {
    StudioShown shown;
    shown.revision = studio.document.revision();
    shown.undo_state = studio.undo.state();
    shown.keys = studio.keys.revision();
    shown.reports = studio.reports;
    shown.quick_pick = studio.workbench.quick_pick_open() ? studio.workbench.quick_pick_session() : 0;
    shown.selection = studio.selection;
    shown.alert = studio.alert;
    shown.layout = studio.layout.serialize();
    shown.pending_focus = studio.controller.pending_focus();
    shown.light = studio.frame.light;
    shown.scale = studio.frame.scale;
    shown.contrast = studio.frame.contrast;
    return shown;
}

bool same(const StudioShown& a, const StudioShown& b) {
    return a.revision == b.revision && a.undo_state == b.undo_state && a.keys == b.keys && a.reports == b.reports &&
        a.quick_pick == b.quick_pick && a.selection == b.selection && a.alert == b.alert && a.layout == b.layout &&
        a.pending_focus == b.pending_focus && a.light == b.light && a.scale == b.scale && a.contrast == b.contrast;
}

// Seconds before a frame that the window surface could not take is tried again.
constexpr double redraw_retry = .05;

// Seconds until the workbench's or the content's RmlUi context needs an update, counted from its last update.
double update_delay(const Studio& studio) {
    const double content = studio.content ? studio.content->GetNextUpdateDelay() :
        std::numeric_limits<double>::infinity();
    return std::min(studio.workbench.next_update_delay(), content);
}

// The input router goes first, then the window callbacks, then the modules in reverse order of attachment, then the
// content context.
void shut_down(Studio& studio) {
    studio.input.reset();
    remove_window_wakes(studio);
    studio.operators.set_prompt({});
    while (!studio.attached.empty()) studio.detach(*studio.attached.back());
    studio.context.content = nullptr;
    if (studio.content) Rml::RemoveContext(content_name);
    studio.content = nullptr;
}

// The studio's own actions: Exit in the File menu, and the Command Palette, the side bar toggles and Viewport in the
// View menu. The title bar also shows the toggles as layout controls. Viewport is also in the palette, and opens the
// viewport's tab again after it was closed, or selects and focuses it.
void add_studio_actions(Studio& studio) {
    auto& actions = studio.actions;
    const auto text = [&studio](std::string_view english) {
        const auto* translate = studio.context.translate;
        return translate && *translate ? (*translate)(english) : std::string(english);
    };
    actions.add({exit_action, "Exit", "File", "", "", {{"menubar.file", 9, 0}}},
        [&studio] { glfwSetWindowShouldClose(studio.window, GLFW_TRUE); });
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
}

// The last operator, and the alert of the last refusal while there is one. A click on the alert dismisses it.
StatusBarSnapshot status_bar(const UndoStack& undo, const std::string& alert) {
    StatusItem item;
    item.id = last_operator_item;
    item.label = undo.can_undo() ? std::string(undo.undo_label()) : "No changes";
    if (undo.can_undo()) item.description = "Undo";
    item.target = undo_action;
    item.enabled = undo.can_undo();
    StatusBarSnapshot snapshot{"studio/status", "Status Bar", {std::move(item)}};
    if (alert.empty()) return snapshot;
    StatusItem warning;
    warning.id = alert_item;
    // A reason's own $( is text, so it is escaped before the warning icon goes in front.
    std::string escaped;
    for (std::size_t at = 0; at < alert.size(); ++at) {
        if (alert.compare(at, 2, "$(") == 0) escaped += '\\';
        escaped += alert[at];
    }
    warning.label = "$(warning) " + escaped;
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

// Runs an action from a shortcut, the toolbar or the status bar through the prompt's guard, so an exception from it or
// from a document listener becomes the alert instead of reaching the frame loop. An action that is not available, as
// Undo is with nothing to undo, does nothing, as its key does in VS Code.
void run_action(Studio& studio, std::string_view id) {
    const auto status = studio.actions.status(id);
    if (!status.visible || !status.enabled) return;
    if (const auto target = studio.actions.capture_action(id))
        report(studio, studio.prompt.invoke(studio.actions, *target));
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

TitleBarContent title_bar() {
    TitleBarContent title;
    title.app_icon = "$(deployed_code)";
    title.labels = {"Search", "Search", "Command Palette", "Commands"};
    for (const auto& control : toolbar_controls)
        if (control.layout) title.layout_controls.push_back(control.id);
    title.menus = menu_bar();
    return title;
}

// Places the open Quick Pick: the prompt's question or the Command Palette over the command center, or a menu below
// its title. A menu groups its actions by placement group, which it draws as separators. The collapsed menu bar's
// menu lists the menus. The editor tab menu is the controller's to place.
void place_pick(Studio& studio) {
    auto& workbench = studio.workbench;
    follow_prompt(studio);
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
        target.item = studio.selection.primary;
        studio.offered = studio.actions.capture_actions(request.surface, target);
    }
    if (studio.workbench.open_menu_bar_menu(request, {"Menu", "No commands."})) studio.menu = request;
    else studio.offered.clear();
}

// Runs what the frame's input asked for, after run_commands() has run the toolbar's and the title bar's commands and
// the controller has dispatched the views. The status bar's undo, the refusals of the inspector and the viewport, one
// of each per frame so that each shows in turn, and palette and menu runs, which go through the prompt's invoke(),
// become the alert. The menu bar's request is taken
// before the open Quick Pick's result, so the result closes a menu before the menu that replaces it opens. A result of
// the prompt's question answers it, and the next question opens in its place.
void dispatch(Studio& studio) {
    auto& workbench = studio.workbench;
    for (const auto& event : workbench.take_status_actions()) {
        if (event.id == last_operator_item && event.target == undo_action) run_action(studio, undo_action);
        else if (event.id == alert_item) studio.alert.clear();
    }
    if (const auto refusal = studio.inspector.take_refusal()) report(studio, *refusal);
    if (const auto refusal = studio.viewport.take_refusal()) report(studio, *refusal);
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
            report(studio, studio.prompt.invoke(studio.actions, *target));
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

}

Studio::Studio(GLFWwindow* window, const std::vector<unsigned char>& font, StudioOptions options)
    : window(window), gpu(GpuDeviceOptions{options.offscreen ? nullptr : window}),
      workbench(window, workbench_options(font, std::move(options.log)), dawn_backend(gpu, backend)) {
    jobs.set_wake([this] {
        woken = true;
        glfwPostEmptyEvent();
    });
    layout.set_activity_bar_position(ActivityBarPosition::Hidden);
    // Actions' when and enablement clauses, such as Clear Selection's, read the studio's context keys.
    actions.use_context_keys(&keys);
    add_studio_actions(*this);
    operators.set_prompt([this](std::string_view id, const ActionContext& at) { begin_prompt(*this, id, at); });
    content = Rml::CreateContext(content_name, {1, 1});
    if (!content) throw std::runtime_error("The studio content context was not created");
    try {
        theme_sheet = workbench.theme_stylesheet();
        auto* body = content->LoadDocumentFromMemory(content_markup(theme_sheet));
        if (!body) throw std::runtime_error("The studio content document did not load");
        body->Show();
        context.content = body->GetElementById("studio-panes");
        install_window_wakes(*this);
        attach(scene);
        attach(inspector);
        attach(viewport);
        use_editor_background(*this);
        GlfwInputOptions routing;
        routing.key = [this](int key, int action, int mods) { return shortcut(key, action, mods); };
        routing.layout = [this]() -> const ViewLayout* { return &layout; };
        input = std::make_unique<GlfwInput>(window, workbench, *content, std::move(routing));
    } catch (...) {
        shut_down(*this);
        throw;
    }
}

Studio::~Studio() { shut_down(*this); }

bool Studio::draw_frame(int width, int height, int framebuffer_width, int framebuffer_height) {
    woken = false;
    jobs.drain();
    if (width <= 0 || height <= 0 || framebuffer_width <= 0 || framebuffer_height <= 0) return false;
    if (!gpu.begin_frame(framebuffer_width, framebuffer_height)) return false;
    delay_was_invalid = !(update_delay(*this) >= 0);
    frame.width = width;
    frame.height = height;
    frame.framebuffer_scale = static_cast<float>(framebuffer_width) / static_cast<float>(width);
    content->SetDimensions({framebuffer_width, framebuffer_height});
    // Like the workbench, the content document is in framebuffer pixels, so a dp is the scale times the framebuffer
    // scale.
    const auto ratio = frame.scale * frame.framebuffer_scale;
    if (content->GetDensityIndependentPixelRatio() != ratio) {
        content->SetDensityIndependentPixelRatio(ratio);
        refresh_design_metrics(*context.content->GetOwnerDocument());
    }

    // The buttons show their actions' titles and availability. Layout controls are hidden in the toolbar.
    std::vector<std::optional<ActionPresentation>> tools;
    for (const auto& control : toolbar_controls) tools.push_back(actions.describe(control.id));
    std::vector<ControlState> states;
    for (std::size_t i = 0; i < tools.size(); ++i) {
        const auto& tool = tools[i];
        ControlState state;
        if (tool) state.label = tool->definition.title;
        state.enabled = tool && tool->status.enabled;
        state.visible = !toolbar_controls[i].layout;
        states.push_back(state);
    }
    workbench.update(frame, states);
    follow_theme(*this);
    workbench.take_accessibility_requests();
    title_height = workbench.place_title_bar(title_bar());
    const auto geometry = controller.present(workbench, frame, {title_height, 0, status_bar_height * frame.scale},
        {}, true, true);

    const auto& editor = geometry.editor;
    const auto toolbar = workbench.place_toolbar(editor.x, editor.y, editor.width);
    view_bounds = {editor.x, editor.y + toolbar, editor.width, std::max(0.f, editor.height - toolbar)};

    // A change of the undo state, such as a later edit or an undo, outdates the alert.
    if (!alert.empty() && undo.state() != alert_state) alert.clear();
    // The parts placed before the dispatch show this, and frame_needed() asks for another frame when it changes. It is
    // taken after present() synced the context keys and after the outdated alert went, which this frame shows.
    shown = shown_now(*this);
    workbench.place_status_bar(geometry.status_bar, status_bar(undo, alert));

    run_commands(*this);
    controller.dispatch(workbench);
    dispatch(*this);
    frame_requested = false;
    // A copy, so a tick that attaches or detaches a module does not invalidate the loop.
    const auto ticked = attached;
    bool render_requested = false;
    for (Module* module : ticked) {
        const bool requested = module->tick(context);
        if (module == &viewport) render_requested = requested;
        else frame_requested = requested || frame_requested;
    }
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
    // The Outliner highlights the selection that this frame's input and ticks left, in the frame that changed it.
    workbench.select_collection_rows(selection.primary,
        [this](std::string_view id) { return selection.contains(id); }, outliner_view);
    place_pick(*this);

    content->Update();
    workbench.publish_accessibility();
    workbench.render(framebuffer_width, framebuffer_height, *content);
    workbench.render_quick_pick(framebuffer_width, framebuffer_height);
    gpu.end_frame();
    return true;
}

double loop_wait(bool frame_needed, double delay, bool delay_was_invalid) {
    if (frame_needed) return 0;
    if (std::isnan(delay) || delay < 0) return delay_was_invalid ? std::numeric_limits<double>::infinity() : 0;
    return delay;
}

bool Studio::frame_needed() const { return idle_timeout() == 0; }

double Studio::idle_timeout() const {
    const bool changed = frame_requested || woken || !same(shown, shown_now(*this));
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
    return false;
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
    attached.push_back(&module);
}

void Studio::detach(Module& module) {
    const auto found = std::find(attached.begin(), attached.end(), &module);
    if (found == attached.end()) return;
    attached.erase(found);
    module.detach(context);
}

void Studio::open_palette() {
    ActionContext target;
    target.item = selection.primary;
    menu.reset();
    offered = actions.capture_actions(palette_surface, target);
    workbench.open_quick_pick({"Search commands", "No matching commands."});
}

}
