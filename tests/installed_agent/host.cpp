#include <rmlui_visual/agent_action_router.hpp>
#include <rmlui_visual/agent_actions.hpp>
#include <rmlui_visual/agent_tools.hpp>
#include <rmlui_visual/agent_viewport.hpp>
#include <rmlui_visual/session.hpp>
#include <rmlui_visual/viewport2d_overlay.hpp>
#ifdef INSTALLED_AGENT_WORKBENCH
#include <rmlui_visual/viewport_image.hpp>
#endif

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace rmlui_visual;

struct ViewBackend final : AgentBackend {
    std::string last;
    std::vector<std::string> events;

    void send(std::string request) override { last = std::move(request); }
    std::vector<std::string> drain() override { return std::exchange(events, {}); }
    void stop() noexcept override { events.clear(); }

    // Only inspect unescaped IDs and base64 URLs, without a JSON dependency in the installed host.
    std::string_view field(std::string_view prefix) const {
        const auto pos = last.find(prefix);
        if (pos == std::string::npos) return {};
        const auto start = pos + prefix.size();
        const auto end = last.find('"', start);
        if (end == std::string::npos) return {};
        return std::string_view(last).substr(start, end - start);
    }

    bool result(std::string_view call, bool ok) const {
        return last.find(R"("op":"result")") != std::string::npos && field(R"("callId":")") == call &&
            last.find(ok ? R"("ok":true)" : R"("ok":false)") != std::string::npos;
    }

    void emit(std::string_view fields) {
        const auto id = field(R"("id":")");
        if (id.empty()) throw std::runtime_error("Missing assistant run ID");
        auto& event = events.emplace_back(R"({"id":")");
        event.append(id).append("\",").append(fields).push_back('}');
    }
};

bool check_viewport(Session& session, AgentSession& agent) {
    auto backend = std::make_unique<ViewBackend>();
    auto& view = *backend;
    agent.register_backend({"local", "Local viewer", false}, std::move(backend));
    agent.dispatch({"configure", {}, "local"});
    const auto undo = session.undo().state();
    const auto revision = session.document().revision();
    const auto& state = agent.snapshot();
    const auto approve = [&](std::string_view name) {
        session.tick();
        if (!state.approval || state.approval->name != name || agent.pending_viewport_command() ||
            !agent.pending_project_render().empty() || agent.project_render_overlays()) return false;
        AgentCommand command{"approve"};
        command.approval = state.approval->id;
        agent.dispatch(command);
        return true;
    };

    agent.dispatch({"send", "Frame the region and inspect its annotations"});
    view.emit(R"("event":"tool","name":"control_viewport","callId":"move",)"
              R"("args":{"action":"frame","x":40,"y":32,"width":16,"height":16})");
    if (!approve("control_viewport")) return false;
    const auto* request = agent.pending_viewport_command();
    if (!request || request->action != "frame") return false;
    constexpr int side = 32;
    const auto camera = agent_viewport_camera(*request, {40, 40, 1}, side, side, {0, 0, 80, 80});
    if (camera.center_x != 48 || camera.center_y != 40 || camera.zoom != 2) return false;
    std::ostringstream result;
    result << "{\"center_x\":" << camera.center_x << ",\"center_y\":" << camera.center_y
           << ",\"zoom\":" << camera.zoom << "}";
    agent.complete_viewport_command(request->call_id, result.str());
    if (agent.pending_viewport_command() || !view.result("move", true) ||
        view.last.find(R"(\"zoom\":2)") == std::string::npos) return false;

    using Pixels = std::vector<std::uint8_t>;
    Pixels rgba;
    Viewport2DOverlays layers;
    layers.rasters.push_back({std::make_shared<const Pixels>(Pixels{0, 255, 0, 255}), 1, 1, {41, 33, 51, 43}});
    auto& annotation = layers.vectors.emplace_back();
    annotation.geometry.kind = Viewport2DGeometryKind::Polygon;
    annotation.geometry.points = {{45, 37}, {55, 37}, {55, 47}, {45, 47}};
    annotation.fill = {0, 0, 255, 255};
    const auto pixel = [&](int x, int y) {
        const auto* p = rgba.data() + 4 * (y * side + x);
        return Rgba8{p[0], p[1], p[2], p[3]};
    };
#ifdef INSTALLED_AGENT_WORKBENCH
    std::string previous_image;
#endif
    for (const bool annotated : {true, false}) {
        view.emit(annotated ? R"("event":"tool","name":"render_project","callId":"capture","args":{})" :
            R"("event":"tool","name":"render_project","callId":"clean","args":{"overlays":false})");
        if (!approve("render_project")) return false;
        const auto capture = agent.pending_project_render();
        const bool overlays = agent.project_render_overlays();
        if (capture.empty() || overlays != annotated) return false;

        rgba.assign(side * side * 4, 255);
        // A magenta source pixel under both layers must reappear in the clean capture.
        rgba[4 * (16 * side + 16) + 1] = 0;
        if (overlays) composite_viewport2d_overlays(rgba, side, side, camera, layers);
        constexpr Rgba8 white{255, 255, 255, 255};
        if (pixel(26, 5) != white || pixel(5, 5) != (annotated ? Rgba8{0, 255, 0, 255} : white) ||
            pixel(16, 16) != (annotated ? annotation.fill : Rgba8{255, 0, 255, 255}) ||
            pixel(26, 26) != (annotated ? annotation.fill : white)) return false;

        const auto* call = annotated ? "capture" : "clean";
#ifdef INSTALLED_AGENT_WORKBENCH
        auto image = encode_agent_image(encode_viewport_png(rgba, side, side));
        agent.complete_project_render(capture, image);
        if (!view.result(call, true) || image.find("data:image/png;base64,iVBORw0KGgo") != 0 ||
            view.field(R"("image":")") != image || image == previous_image) return false;
        previous_image = std::move(image);
#else
        // The headless SDK has no encoder. Never substitute an unrelated image.
        agent.fail_project_render(capture, "Image encoding unavailable");
        if (!view.result(call, false) || view.last.find(R"("image":)") != std::string::npos ||
            view.last.find("Image encoding unavailable") == std::string::npos) return false;
#endif
        if (!agent.pending_project_render().empty() || agent.project_render_overlays()) return false;
    }
    view.emit(R"("event":"done")");
    session.tick();
    return state.phase == "idle" && !state.can_undo && session.undo().state() == undo &&
        session.document().revision() == revision;
}

} // namespace

int check_installed_agent() {
    using namespace std::chrono_literals;
    rmlui_visual::Session session{rmlui_visual::SessionOptions{{}, {}, 1}};
    session.actions().add({"host.create", "Create cube"}, [&] {
        session.operators().run(rmlui_visual::add_object_operator);
    });
    rmlui_visual::AgentOptions options;
    options.document_tools = false;
    options.render_project = true;
    options.render_overlays = true;
    options.viewport = rmlui_visual::AgentViewportKind::Image2D;
    options.command_filter = [](const rmlui_visual::ActionPresentation& action) {
        return action.definition.id == "host.create";
    };
    options.tool_policy = [](std::string_view name, std::string_view source) {
        using Policy = rmlui_visual::AgentToolPolicy;
        if (source == "builtin" && name != "render_project" && name != "control_viewport") return Policy::Deny;
        return name == "create_cube" ? Policy::RequireApproval : Policy::Inherit;
    };

    rmlui_visual::AgentActionCatalog catalog;
    const auto page = catalog.list(session.actions(), "{}", {}, nullptr, options.command_filter);
    if (page.find("\"host.create\"") == std::string::npos || session.document().size() != 0) return 1;
    catalog.invoke(session.actions(), R"({"id":"host.create"})", nullptr, options.command_filter);
    if (session.document().size() != 1) return 1;
    const auto project = rmlui_visual::agent_project_state(session);
    if (project.find('"' + session.document().roots().front() + '"') == std::string::npos) return 1;

    auto& agent = session.enable_agent(std::move(options));
    const auto& tools = agent.snapshot().tools;
    const auto lookup = [&](std::string_view name) -> const rmlui_visual::AgentToolInfo& {
        for (const auto& info : tools)
            if (info.name == name) return info;
        throw std::runtime_error("Missing installed agent tool: " + std::string(name));
    };
    {
        rmlui_visual::AgentActionRouter router(agent);
        if (lookup("list_commands").effective != "ask" || !lookup("run_command").always_ask) return 1;
    }
    if (tools.size() != 2 || lookup("render_project").effective != "ask" ||
        lookup("control_viewport").effective != "ask" || !agent.pending_project_render().empty()) return 1;
    if (!check_viewport(session, agent)) {
        std::cerr << "Installed viewport failed: " << agent.snapshot().status << '\n';
        return 1;
    }

    auto tool = rmlui_visual::agent_action_tool(session, "host.create", "create_cube", "Create cube");
    tool.approval = false;
    agent.register_tool(std::move(tool));
    const auto& create = lookup("create_cube");
    if (!create.always_ask || create.effective != "ask") return 1;
    rmlui_visual::AgentCommand grant{"permission"};
    grant.tool = create.id;
    grant.rule = "allow";
    try {
        agent.dispatch(grant);
        return 1;
    } catch (const std::invalid_argument&) {
        if (lookup("create_cube").effective != "ask") return 1;
    }

    rmlui_visual::AgentCommand configure;
    configure.op = "configure";
    configure.provider = "compatible";
    agent.dispatch(configure);
    agent.dispatch({"status"});

    // The intentionally invalid endpoint must be rejected locally by the bundled provider.
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    const auto& state = agent.snapshot();
    while (state.phase == "running" && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(1ms);
        session.tick();
    }
    if (state.phase == "idle" && !state.connected && state.status.find("RMLUI_VISUAL_AGENT_URL") != std::string::npos)
        return 0;
    std::cerr << state.phase << ": " << state.status << '\n';
    return 1;
}
