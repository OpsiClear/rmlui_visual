#include "studio_agent.hpp"
#include "studio_host.hpp"

#include <rmlui_visual/agent_tools.hpp>
#include <rmlui_visual/viewport_image.hpp>

#include <nlohmann/json.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <cstdint>
#include <exception>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;

ViewportView* active_view(StudioHost& studio) {
    auto* view = studio.viewport.find_view(studio.controller.editors().active());
    if (!view || !view->shown() || !view->texture() || view->texture_width() <= 1 || view->texture_height() <= 1 ||
            studio.frame.blocked || studio.workbench.modal_open() || studio.reader_open() ||
            studio.file_operation == FileOperation::Open || glfwGetWindowAttrib(studio.window, GLFW_ICONIFIED))
        return nullptr;
    return view;
}

Json viewport_state(ViewportView& view, double scale) {
    const auto& camera = view.camera();
    return {{"kind", "scene3d"}, {"source", "native"},
        {"width", view.texture_width() / scale}, {"height", view.texture_height() / scale},
        {"target", {camera.target.x, camera.target.y, camera.target.z}}, {"distance", camera.distance},
        {"yawDegrees", camera.yaw_degrees}, {"pitchDegrees", camera.pitch_degrees},
        {"fovYDegrees", camera.fov_y_degrees}, {"overlays", Json::array({"selection"})}, {"labels", false}};
}

}

bool StudioAgent::visible() const {
    const auto& layout = studio_.layout;
    return !studio_.in_zen_mode() && layout.open(agent_view) && !layout.view_collapsed(agent_view) &&
        layout.selected(layout.area(agent_view)) == agent_view;
}

// Open history only on the first local reveal or explicit, authenticated web sharing. The native pane itself is lazy.
void StudioAgent::enable() {
    if (studio_.layout.has_view(agent_view)) return;
    AgentOptions options;
    options.dangerous_access = dangerous_access_;
    // Shared chat also operates on Studio's native editor, not the browser's independent camera.
    if (studio_.viewport.renderer()) {
        options.viewport = AgentViewportKind::Scene3D;
        options.render_project = true;
        options.render_overlays = true;
        options.project_state = [&studio = studio_] {
            auto state = Json::parse(agent_project_state(studio.session));
            auto* view = active_view(studio);
            state["viewport"] = view ? viewport_state(*view, studio.frame.framebuffer_scale) : Json(nullptr);
            return state.dump();
        };
    }
    if (auto folder = studio_.preferences.user_folder(); folder.is_absolute())
        options.history = folder / "studio.agent.json";
    options.wake = [&studio = studio_] {
        studio.woken = true;
        glfwPostEmptyEvent();
    };
    options.command_filter = [](const ActionPresentation& action) {
        const std::string_view id = action.definition.id;
        return id != new_action && id != open_action && id != save_action && id != save_as_action && id != save_image_action &&
            id.rfind("studio.ui.close-", 0) != 0 && id != "studio.ui.keyboard-shortcuts" && id != "studio.ui.settings-sync" &&
            id != "studio.ui.switch-profile" && id != "studio.ui.create-profile" && id.rfind("studio.ui.float-", 0) != 0;
    };
    studio_.session.enable_agent(std::move(options));

    // A closed but available container would leave a disabled tab next to Properties. Keep its membership private
    // so hiding that tab never hides another view dragged into it.
    studio_.controller.register_container({agent_view, message("Assistant"), {}, ViewArea::SecondarySideBar,
        {false, true}, false, false});
    ViewPaneDescriptor descriptor;
    descriptor.id = agent_view;
    descriptor.title = message("Assistant");
    descriptor.default_area = ViewArea::SecondarySideBar;
    descriptor.open_by_default = false;
    descriptor.fixed_container = true;
    descriptor.on_layout = [this](const Rect& bounds) { place(bounds); };
    descriptor.on_focus = [this] {
        focus_ = placed_;
        return focus_;
    };
    studio_.controller.register_view(std::move(descriptor));
    studio_.layout.set_container_available(agent_view, false);
}

void StudioAgent::toggle() {
    auto& layout = studio_.layout;
    if (visible()) {
        const auto area = layout.area(agent_view);
        layout.close(agent_view);
        layout.set_container_available(agent_view, false);
        if (area == previous_area_) {
            if (layout.open(previous_view_) && layout.area(previous_view_) == area) layout.prefer(previous_view_);
            if (collapsed_) layout.set_collapsed(area, true);
        }
        studio_.controller.request_focus(studio_.controller.editors().active());
        return;
    }
    enable();
    studio_.exit_zen();
    previous_area_ = layout.area(agent_view);
    collapsed_ = layout.collapsed(previous_area_);
    previous_view_ = layout.preferred(previous_area_);
    layout.set_container_available(agent_view, true);
    layout.reveal(agent_view);
    studio_.controller.request_focus(agent_view);
}

// Another client can switch conversations between the last presentation and the next native input event.
const std::string& StudioAgent::draft_conversation() const {
    const auto& current = studio_.session.agent()->snapshot().conversation;
    if (pane_->conversation() != current)
        throw std::invalid_argument(std::string(localize("Conversation changed. Review your draft")));
    return current;
}

void StudioAgent::place(const Rect& bounds) {
    if (!pane_) {
        pane_ = std::make_unique<AgentPane>(*studio_.context.content, [this](const AgentCommand& command) {
            if (command.op == "send") {
                draft_conversation();
                if (attaching_) throw std::invalid_argument(std::string(localize("Wait for the image to attach")));
            }
            studio_.session.agent()->dispatch(command);
        }, [this] { pick_image(); });
    }
    pane_->set_visible(true);
    pane_->place(bounds, studio_.frame.framebuffer_scale);
    pane_->update(studio_.session.agent()->snapshot());
    placed_ = true;
}

void StudioAgent::update() {
    if (!pane_) return;
    // Focus after RmlUi has laid out the composer. A collapsed view body can lose placement without losing its tab.
    if (!std::exchange(placed_, false)) pane_->set_visible(false);
    else if (std::exchange(focus_, false)) pane_->focus();
}

void StudioAgent::service_viewport(bool frame_ready) {
    auto* agent = studio_.session.agent();
    if (!agent) return;
    const auto call = agent->pending_project_render();
    if (render_ && render_->call != call) {
        // Keep at most one readback in flight, even across cancellation and a new turn.
        if (render_->result) render_.reset();
        else {
            render_->job.cancel();
            if (!call.empty()) return;
        }
    }
    const auto* command = agent->pending_viewport_command();
    if (!command && call.empty()) return;

    auto* view = frame_ready ? active_view(studio_) : nullptr;
    if (!view || view->needs_render()) {
        constexpr auto reason = "Activate a visible Studio viewport and try again";
        if (command) return agent->fail_viewport_command(command->call_id, reason);
        if (render_) render_->job.cancel();
        return agent->fail_project_render(call, reason);
    }
    if (command) {
        auto& camera = view->camera();
        const double scale = studio_.frame.framebuffer_scale;
        if (command->action == "fit") camera = ViewportCamera{};
        else if (command->action == "orbit") camera.orbit(command->x, command->y);
        else if (command->action == "pan") camera.pan_pixels(command->x, command->y, view->texture_height() / scale);
        else if (command->action == "zoom") camera.zoom_by(command->factor);
        else return agent->fail_viewport_command(command->call_id, "Unsupported Studio camera action");
        // Editor placement has already run. Draw this camera before another capture can borrow its pixels.
        if (view->needs_render()) studio_.frame_requested = true;
        return agent->complete_viewport_command(command->call_id, viewport_state(*view, scale).dump());
    }
    if (render_) {
        // The ID can survive a camera change or be reused by a new split. Only release the exact frame captured.
        if (render_->revision != view->render_revision()) {
            render_->job.cancel();
            return agent->fail_project_render(call, "Studio viewport changed during capture. Try again");
        }
        if (!render_->result) return;
        auto image = std::move(render_->result->value);
        render_.reset();
        if (!image) return agent->fail_project_render(call, "Could not encode the Studio viewport");
        return agent->complete_project_render(call, std::move(*image));
    }

    const int width = view->texture_width(), height = view->texture_height();
    if (width > viewport_image_max_dimension || height > viewport_image_max_dimension ||
            width * height > viewport_image_max_pixels)
        return agent->fail_project_render(call, "Reduce the Studio viewport size and try again");

    // Only read the scene, never the composited window.
    try {
        auto pixels = std::make_shared<std::vector<std::uint8_t>>(
            studio_.viewport.capture(studio_.controller.editors().active(), agent->project_render_overlays()));
        auto& pending = render_.emplace();
        pending.call = call;
        pending.revision = view->render_revision();
        pending.job = studio_.jobs.submit<std::string>(
            [pixels = std::move(pixels), width, height](JobProgress&) {
                return encode_agent_image(encode_viewport_png(*pixels, width, height));
            },
            [this](JobResult<std::string> result) { render_->result.emplace(std::move(result)); });
    } catch (const std::exception&) {
        render_.reset();
        agent->fail_project_render(call, "Could not capture the Studio viewport");
    }
}

void StudioAgent::shutdown() {
    if (render_) render_->job.cancel();
    studio_.controller.unregister_view(agent_view);
    pane_.reset();
}

} // namespace rmlui_visual
