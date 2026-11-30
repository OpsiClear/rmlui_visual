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
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto content_name = "studio-content";
constexpr auto font_family = "Studio Sans";
constexpr auto undo_action = "edit.undo";
constexpr auto redo_action = "edit.redo";
constexpr auto palette_surface = "palette";
constexpr auto last_operator_item = "studio.last-operator";
constexpr float command_bar_height = 28;  // dp
constexpr float status_bar_height = 22;   // dp
constexpr float palette_width = 400;      // dp
constexpr float palette_margin = 12;      // dp beside a narrow palette and below the command center
constexpr float palette_height = .65f;    // of the frame

struct ToolbarControl {
    const char* id;
    const char* glyph;
};

constexpr ToolbarControl toolbar_controls[] = {{add_object_operator, "+"}, {undo_action, "U"}, {redo_action, "R"}};

Options workbench_options(const std::vector<unsigned char>& font, std::function<void(std::string_view)> log) {
    Options options;
    for (const auto& control : toolbar_controls)
        options.controls.push_back({control.id, Section::Toolbar, 0, control.glyph});
    options.fonts = {{font.data(), font.size(), font_family}};
    options.log = std::move(log);
    return options;
}

std::unique_ptr<RenderBackend> dawn_backend(GpuDevice& gpu, DawnBackend*& raw) {
    auto backend = std::make_unique<DawnBackend>(gpu);
    raw = backend.get();
    return backend;
}

std::string content_markup() {
    return "<rml><head><style>" + design_tokens_stylesheet() + studio_stylesheet + "</style></head>"
        "<body id=\"studio\" style=\"font-family: " + std::string(font_family) + "\"><div id=\"studio-panes\"/>"
        "</body></rml>";
}

// The input router goes first, then the modules in reverse order of attachment, then the content context. Detaching a
// module that is not attached does nothing.
void shut_down(Studio& studio) {
    studio.input.reset();
    studio.viewport.detach(studio.context);
    studio.inspector.detach(studio.context);
    studio.scene.detach(studio.context);
    studio.context.content = nullptr;
    if (studio.content) Rml::RemoveContext(content_name);
    studio.content = nullptr;
}

StatusBarSnapshot status_bar(const UndoStack& undo) {
    StatusItem item;
    item.id = last_operator_item;
    item.label = undo.can_undo() ? std::string(undo.undo_label()) : "No changes";
    if (undo.can_undo()) item.description = "Undo";
    item.target = undo_action;
    item.enabled = undo.can_undo();
    return {"studio/status", "Status Bar", {std::move(item)}};
}

void place_palette(Studio& studio) {
    auto& workbench = studio.workbench;
    if (!workbench.quick_pick_open()) return;
    const auto presented = studio.actions.present(studio.palette);
    std::vector<CommandContribution> items;
    for (const auto& action : presented) {
        const auto& definition = action.definition;
        items.push_back({definition.id, definition.title, definition.category, definition.shortcut,
            action.status.enabled, definition.keywords, action.status.disabled_reason});
    }
    const auto& frame = studio.frame;
    const auto margin = palette_margin * frame.scale;
    const auto width = std::max(1.f, std::min(palette_width * frame.scale, frame.width - 2 * margin));
    const auto center = workbench.view_header_bounds(command_center_mount);
    workbench.place_quick_pick(items, {(frame.width - width) / 2, center.y + center.height + margin, width,
        frame.height * palette_height});
}

// Runs what the frame's input asked for, after the controller has dispatched the toolbar and the views.
void dispatch(Studio& studio) {
    auto& workbench = studio.workbench;
    for (const auto& event : workbench.take_status_actions())
        if (event.id == last_operator_item && event.target == undo_action) studio.actions.invoke(undo_action);
    if (const auto picked = workbench.take_quick_pick_result()) {
        const auto& targets = studio.palette;
        const auto target = std::find_if(targets.begin(), targets.end(),
            [&](const ActionTarget& candidate) { return candidate.id() == picked->id; });
        if (!picked->dismissed() && target != targets.end()) studio.actions.invoke(*target);
        studio.palette.clear();
    }
    if (!workbench.take_command_center_actions().empty()) {
        studio.open_palette();
        place_palette(studio);
    }
}

}

Studio::Studio(GLFWwindow* window, const std::vector<unsigned char>& font, StudioOptions options)
    : gpu(GpuDeviceOptions{options.offscreen ? nullptr : window}),
      workbench(window, workbench_options(font, std::move(options.log)), dawn_backend(gpu, backend)) {
    layout.set_activity_bar_position(ActivityBarPosition::Hidden);
    content = Rml::CreateContext(content_name, {1, 1});
    if (!content) throw std::runtime_error("The studio content context was not created");
    try {
        auto* body = content->LoadDocumentFromMemory(content_markup());
        if (!body) throw std::runtime_error("The studio content document did not load");
        body->Show();
        context.content = body->GetElementById("studio-panes");
        scene.attach(context);
        inspector.attach(context);
        viewport.attach(context);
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
    if (width <= 0 || height <= 0 || framebuffer_width <= 0 || framebuffer_height <= 0) return false;
    if (!gpu.begin_frame(framebuffer_width, framebuffer_height)) return false;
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

    // The toolbar buttons show their actions' titles and availability.
    std::vector<std::optional<ActionPresentation>> tools;
    for (const auto& control : toolbar_controls) tools.push_back(actions.describe(control.id));
    std::vector<ControlState> states;
    for (const auto& tool : tools) {
        ControlState state;
        if (tool) state.label = tool->definition.title;
        state.enabled = tool && tool->status.enabled;
        states.push_back(state);
    }
    workbench.update(frame, states);
    workbench.take_accessibility_requests();
    const auto geometry = controller.present(workbench, frame,
        {command_bar_height * frame.scale, 0, status_bar_height * frame.scale}, {}, true, true);
    workbench.select_collection_row(selection.object, outliner_view);

    const auto& editor = geometry.editor;
    const auto toolbar = workbench.place_toolbar(editor.x, editor.y, editor.width);
    view_bounds = {editor.x, editor.y + toolbar, editor.width, std::max(0.f, editor.height - toolbar)};
    if (auto* view = viewport.view()) view->place(view_bounds, frame.framebuffer_scale);

    workbench.place_command_center(geometry.command_bar, {"Search", "Search", "Command Palette", "Commands"});
    workbench.place_status_bar(geometry.status_bar, status_bar(undo));
    place_palette(*this);

    controller.dispatch(workbench);
    dispatch(*this);

    content->Update();
    workbench.publish_accessibility();
    workbench.render(framebuffer_width, framebuffer_height, *content);
    workbench.render_quick_pick(framebuffer_width, framebuffer_height);
    gpu.end_frame();
    return true;
}

bool Studio::shortcut(int key, int action, int mods) {
    constexpr int modifiers = GLFW_MOD_SHIFT | GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER;
    const int held = mods & modifiers;
    const bool pressed = action == GLFW_PRESS || action == GLFW_REPEAT;
    if (key == GLFW_KEY_Z && held == GLFW_MOD_CONTROL) {
        if (pressed) actions.invoke(undo_action);
        return true;
    }
    if (key == GLFW_KEY_Z && held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) {
        if (pressed) actions.invoke(redo_action);
        return true;
    }
    if (key == GLFW_KEY_P && held == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) {
        if (action == GLFW_PRESS) open_palette();
        return true;
    }
    return false;
}

void Studio::open_palette() {
    ActionContext target;
    target.item = selection.object;
    palette = actions.capture_actions(palette_surface, target);
    workbench.open_quick_pick({"Search commands", "No matching commands."});
}

}
