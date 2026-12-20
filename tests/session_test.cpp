#include <rmlui_visual/agent_actions.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/session.hpp>

#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace rmlui_visual;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(double a, double b, double tolerance = 1e-6) { return std::abs(a - b) <= tolerance; }

void scene_and_undo() {
    Session session;
    const auto add = session.operators().run(add_object_operator);
    check(add && add.created.size() == 1, "object.add created one cube");
    const auto cube = add.created.front();
    session.selection().select(cube);

    check(session.operators().run(rename_object_operator, {{"object", cube}, {"name", "Hero"}}).done, "rename");
    const auto outliner = session.outliner();
    check(outliner && outliner->rows.size() == 1 && outliner->rows.front().title == "Hero", "outliner title");

    Transform moved;
    moved.translation = {3.0, -2.0, 5.0};
    check(session.operators().run(set_transform_operator, {{"object", cube}, {"transform", moved}}).done,
        "set transform");
    const auto* evaluated = std::get_if<Transform>(session.evaluated().get(cube, object_transform_property));
    check(evaluated && near(evaluated->translation.x, 3.0) && near(evaluated->translation.z, 5.0),
        "evaluated transform");

    const auto child = session.operators().run(add_object_operator, {{"name", "Child"}}).created.front();
    session.selection().replace({child, cube}, cube);
    check(session.operators().run(set_parent_operator).done, "set parent");
    check(session.document().parent(child) == cube, "child parented under Hero");

    session.selection().select(child);
    check(session.operators().run(clear_parent_operator).done, "clear parent");
    check(session.document().parent(child).empty(), "child cleared parent");

    check(session.undo().undo(), "undo clear parent");
    check(session.document().parent(child) == cube, "undo restored parent");
    check(session.undo().redo(), "redo clear parent");
    check(session.document().parent(child).empty(), "redo cleared parent");

    session.selection().select(child);
    check(session.operators().run(delete_object_operator).done, "delete child");
    check(!session.document().contains(child), "child removed");

    CollectionInteraction interaction;
    interaction.row = cube;
    interaction.action = CollectionAction::Select;
    session.interact_outliner(interaction);
    check(session.selection().primary() == cube, "outliner interaction selected Hero");
}

void inspector_timeline_and_project() {
    double fake_now = 0.0;
    SessionOptions session_options;
    session_options.clock = [&fake_now] { return fake_now; };
    Session session(std::move(session_options));
    const auto cube = session.operators().run(add_object_operator).created.front();
    session.selection().select(cube);

    check(session.commit_inspector_property("inspector-location-x", "4.5").done, "commit inspector location x");
    const auto fields = session.inspector_fields();
    check(fields.size() >= 2 && fields[1].id == "inspector-location" && fields[1].components[0].draft == "4.5",
        "inspector fields reflect committed value");

    check(session.key_inspector_property("inspector-location-x-key").done, "key location x");
    check(!session.timeline().sequence().empty(), "keying created sequence");

    const auto* rate_num = std::get_if<std::int64_t>(
        session.document().get(session.timeline().sequence(), frame_rate_numerator_property));
    const auto* rate_den = std::get_if<std::int64_t>(
        session.document().get(session.timeline().sequence(), frame_rate_denominator_property));
    const FrameRate rate{rate_num ? *rate_num : 24, rate_den ? *rate_den : 1};
    const auto frame11 = *frame_time(11, rate);
    check(session.timeline().seek(frame11, true), "seek frame 11");
    check(session.commit_inspector_property("inspector-location-x", "14.5").done, "commit keyed x at frame 11");

    const auto frame6 = *frame_time(6, rate);
    check(session.timeline().seek(frame6, true), "seek frame 6");
    const auto* mid = std::get_if<Transform>(session.evaluated().get(cube, object_transform_property));
    check(mid && near(mid->translation.x, 9.5, 0.25), "evaluated midpoint interpolated between keys");

    check(session.timeline().set_playing(true), "start playback");
    fake_now = 0.25;
    check(session.tick(), "session tick while playing");
    check(session.timeline().transport().playhead() > frame6, "playhead advanced on deterministic clock");
    check(session.timeline().set_playing(false), "pause playback");

    const auto temp = std::filesystem::temp_directory_path() / ("rmlui_visual_session_test" + std::string(project_extension));
    std::string error;
    check(session.save_project_as(temp, &error), error.c_str());
    check(!session.undo().modified(), "save marked undo stack clean");

    session.new_project();
    check(session.document().roots().empty(), "new project cleared document");
    check(session.open_project(temp, &error), error.c_str());
    check(session.document().contains(cube), "open_project restored cube");
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
}

void canonical_types_and_binary_project() {
    Session session;
    check(session.types().find(mesh_object_type) != nullptr, "mesh type registered");
    check(session.types().find(point_cloud_object_type) != nullptr, "point_cloud type registered");
    check(session.types().find(gaussian_splats_object_type) != nullptr, "gaussian_splats type registered");
    check(session.types().find(frame_object_type) != nullptr, "frame type registered");
    check(session.types().find(grid_object_type) != nullptr, "grid type registered");
    check(session.types().find(light_directional_type) != nullptr, "light_directional type registered");
    check(session.types().find(gui_slider_type) != nullptr, "gui_slider type registered");

    const std::string schema = session.scene_schema_json();
    check(schema.find("\"id\":\"mesh\"") != std::string::npos, "schema JSON includes mesh");
    check(schema.find("\"id\":\"gaussian_splats\"") != std::string::npos, "schema JSON includes gaussian_splats");
    check(schema.find("\"id\":\"gui_slider\"") != std::string::npos, "schema JSON includes gui_slider");
    check(schema.find("\"scene.add_object\"") != std::string::npos, "schema JSON includes scene.add_object");

    const std::vector<float> coords = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    std::vector<std::uint8_t> coord_bytes(coords.size() * sizeof(float));
    std::memcpy(coord_bytes.data(), coords.data(), coord_bytes.size());
    const Blob initial_points = Blob::from_bytes(std::move(coord_bytes), BlobDType::Float32, {2, 3},
        "application/octet-stream");

    const auto add_cloud = session.operators().run(scene_add_object_operator, {
        {"type", std::string(point_cloud_object_type)},
        {"name", std::string("Scan")},
        {"points", initial_points},
    });
    check(add_cloud && add_cloud.created.size() == 1, "scene.add_object created point_cloud");
    const std::string cloud_id = add_cloud.created.front();

    check(session.operators().run(scene_set_property_operator, {
        {"object", cloud_id},
        {"property", std::string("point_size")},
        {"value", std::int64_t{2}},
    }).done, "scene.set_property coerced integer to Real for point_size");
    const auto* ps = std::get_if<double>(session.document().get(cloud_id, "point_size"));
    check(ps && near(*ps, 2.0), "coerced point_size stored as double 2.0");

    const std::vector<float> coords2 = {6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f};
    std::vector<std::uint8_t> coord_bytes2(coords2.size() * sizeof(float));
    std::memcpy(coord_bytes2.data(), coords2.data(), coord_bytes2.size());
    const Blob points = Blob::from_bytes(std::move(coord_bytes2), BlobDType::Float32, {2, 3},
        "application/octet-stream");
    check(session.operators().run(scene_set_property_operator, {
        {"object", cloud_id},
        {"property", std::string("points")},
        {"value", points},
    }).done, "scene.set_property updated points blob");

    const auto add_folder = session.operators().run(scene_add_object_operator, {
        {"type", std::string(gui_folder_type)},
        {"label", std::string("Controls")},
    });
    check(add_folder && add_folder.created.size() == 1, "scene.add_object created gui_folder");
    const std::string folder_id = add_folder.created.front();

    const auto add_slider = session.operators().run(scene_add_object_operator, {
        {"type", std::string(gui_slider_type)},
        {"parent", folder_id},
        {"label", std::string("Gain")},
        {"value", std::int64_t{1}},
    });
    check(add_slider && add_slider.created.size() == 1, "gui_slider parented under gui_folder");

    check(session.operators().run(scene_set_visible_operator, {
        {"object", cloud_id},
        {"visible", false},
    }).done, "scene.set_visible updated visible property");

    check(session.document().contains(cloud_id), "point_cloud object exists");
    const auto* vis = std::get_if<bool>(session.document().get(cloud_id, object_visible_property));
    check(vis && !*vis, "point_cloud hidden");

    const auto temp = std::filesystem::temp_directory_path() /
        ("rmlui_visual_session_v3_test" + std::string(project_extension));
    std::string error;
    check(session.save_project_as(temp, &error), error.c_str());

    std::ifstream in(temp, std::ios::binary);
    char magic[4] = {};
    in.read(magic, 4);
    in.close();
    check(magic[0] == 'R' && magic[1] == 'V' && magic[2] == 'I' && magic[3] == 'S',
        "session saved RVIS v3 binary container for document with Blob");

    session.new_project();
    check(session.document().roots().empty(), "new_project cleared document");
    check(session.open_project(temp, &error), error.c_str());
    check(session.document().contains(cloud_id), "open_project restored point_cloud");
    const auto* reloaded_points = std::get_if<Blob>(session.document().get(cloud_id, "points"));
    check(reloaded_points && *reloaded_points == points && *reloaded_points->data == *points.data,
        "reloaded points blob matches SHA-256 and bytes");

    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
}

void stream_overrides_bypass_undo_and_prune() {
    Session session;
    const auto add = session.operators().run(scene_add_object_operator, {
        {"type", std::string(box_object_type)},
        {"name", std::string("Rig")},
    });
    check(add && add.created.size() == 1, "added rig box");
    const std::string rig = add.created.front();

    session.undo().mark_saved(session.undo().state());
    const auto saved_state = session.undo().state();
    const auto doc_rev = session.document().revision();

    Transform live;
    live.translation = {4.0, 5.0, 6.0};
    session.set_stream_override(rig, object_transform_property, live);
    check(session.stream_revision() == 1, "stream revision incremented");
    check(session.document().revision() == doc_rev, "stream override did not bump document revision");
    check(session.undo().state() == saved_state && !session.undo().modified(),
        "stream override left undo stack and dirty state untouched");

    const auto* effective = std::get_if<Transform>(session.effective_property(rig, object_transform_property));
    check(effective && near(effective->translation.x, 4.0) && near(effective->translation.z, 6.0),
        "effective_property reads streamed transform");

    const auto* stored = std::get_if<Transform>(session.evaluated().get(rig, object_transform_property));
    check(stored && near(stored->translation.x, 0.0), "evaluated view remains untouched");

    check(session.clear_stream_override(rig, object_transform_property), "clear_stream_override returned true");
    check(session.stream_overrides().empty(), "stream_overrides cleared");
    const auto* restored = std::get_if<Transform>(session.effective_property(rig, object_transform_property));
    check(restored && near(restored->translation.x, 0.0), "effective_property fell back to evaluated transform");

    session.set_stream_override(rig, object_transform_property, live);
    check(session.operators().run(delete_object_operator, {{"object", rig}}).done, "remove rigged object");
    check(session.stream_overrides().empty(), "removing object pruned its stream overrides");
}

void standalone_assistant_jobs() {
    using Json = nlohmann::json;
    struct StatisticsBackend final : AgentBackend {
        std::vector<std::string> events;

        void send(std::string line) override {
            const auto request = Json::parse(line);
            const auto& id = request.at("id");
            if (request.at("op") == "run") {
                events.push_back(Json{{"id", id}, {"event", "tool"}, {"callId", "stats"},
                    {"name", "numeric_statistics"}, {"args", {{"values", {2, 3, 7}}}}}.dump());
            } else {
                check(request.at("op") == "result" && request.at("ok") == true, "failed statistics job");
                const auto report = Json::parse(request.at("text").get_ref<const std::string&>());
                events.push_back(Json{{"id", id}, {"event", "delta"}, {"text", report.at("mean").dump()}}.dump());
                events.push_back(Json{{"id", id}, {"event", "done"}}.dump());
            }
        }

        std::vector<std::string> drain() override { return std::exchange(events, {}); }
        void stop() noexcept override { events.clear(); }
    };

    std::promise<void> ready;
    auto notification = ready.get_future();
    Session session(SessionOptions{{}, {}, 1});
    {
        AgentSession assistant(session, {{}, {}, [&] { ready.set_value(); }});
        assistant.register_backend({"test", "Test", false}, std::make_unique<StatisticsBackend>());
        assistant.dispatch({"configure", {}, "test"});
        assistant.dispatch({"send", "Compute the mean"});
        assistant.poll();
        check(notification.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "statistics worker did not finish");
        session.tick();
        assistant.poll();
        assistant.poll();
        const auto& state = assistant.snapshot();
        check(state.phase == "idle" && !state.messages.empty() && state.messages.back().role == "assistant" &&
            near(std::stod(state.messages.back().text), 4.0), "standalone assistant never received the worker result");
    }

    // Without an assistant, the host still chooses when job completions run.
    int completed = 0;
    auto job = session.jobs().submit<int>([](JobProgress&) { return 42; },
        [&](JobResult<int> result) { completed = result.value.value_or(-1); });
    job.wait();
    session.tick();
    check(!completed, "session tick ran host completions after assistant destruction");
    session.jobs().drain();
    check(completed == 42, "host lost a pending completion");
}

using Json = nlohmann::json;

void command_catalog_pages() {
    ActionRegistry actions;
    AgentActionCatalog catalog;
    const ActionContext context{editor_action_view, "editor", "item"};
    ActionContext received;
    ActionStatus status;
    std::string invoked;
    std::set<std::string> remaining;
    for (int i = 0; i < 320; ++i) {
        const auto id = "extension.batch." + std::to_string(i);
        remaining.insert(id);
        const auto title = "Batch " + std::to_string(i) + std::string(200, 'x');
        actions.add_contextual({id, title, "Tools", {}, {}, {{"palette"}}},
            [&, id](const ActionContext& target) { invoked = id; received = target; },
            [&](const ActionContext&) { return status; });
    }
    bool visible = false;
    actions.add({"extension.batch.hidden", "Private", "Tools", {}, {}, {{"palette"}}},
        [&] { invoked = "hidden"; }, [&] { return ActionStatus{visible}; });

    std::size_t offset = 0;
    std::string id;
    for (;;) {
        const auto text = catalog.list(actions, Json{{"query", "batch"}, {"offset", offset}}.dump(), context);
        check(text.size() <= 64 * 1024, "command page exceeds the assistant result limit");
        const auto page = Json::parse(text);
        check(!page.at("commands").empty(), "empty page during command discovery");
        for (const auto& command : page.at("commands")) {
            id = command.at("id").get<std::string>();
            check(remaining.erase(id) == 1, "duplicate or hidden command in catalog");
        }
        if (!page.contains("nextOffset")) break;
        const auto next = page.at("nextOffset").get<std::size_t>();
        check(next > offset, "command discovery cursor did not advance");
        offset = next;
    }
    check(offset && remaining.empty(), "paged discovery missed commands beyond the tool registration limit");

    const auto run = Json{{"id", id}}.dump();
    const auto refuse = [&](std::string_view args) {
        try {
            catalog.invoke(actions, args);
        } catch (const std::runtime_error&) {
            return;
        }
        throw std::runtime_error("command ran against an unavailable or replaced target");
    };
    visible = true;
    refuse(R"({"id":"extension.batch.hidden"})");
    status.enabled = false;
    refuse(run);
    status.enabled = true;
    status.visible = false;
    refuse(run);
    status.visible = true;
    check(invoked.empty(), "hidden or disabled command reached its handler");
    const auto result = Json::parse(catalog.invoke(actions, run));
    check(result.at("invoked") == true && invoked == id && received == context,
        "last page did not invoke the listed command in its captured context");
    actions.remove(id);
    actions.add({id, "Replacement", "Tools", {}, {}, {{"palette"}}}, [&] { invoked = "replacement"; });
    refuse(run);
    check(invoked == id, "a replacement inherited the original command's approval");
}

struct ToolBackend final : AgentBackend {
    Json request;
    std::vector<std::string> events;
    int calls = 0;

    void send(std::string line) override { request = Json::parse(line); }
    std::vector<std::string> drain() override { return std::exchange(events, {}); }
    void stop() noexcept override { events.clear(); }

    void emit(AgentSession& agent, Json event) {
        event["id"] = request.at("id");
        events.push_back(event.dump());
        agent.poll();
    }

    void call(AgentSession& agent, const char* name, const Json& args) {
        emit(agent, {{"event", "tool"}, {"callId", std::to_string(++calls)}, {"name", name}, {"args", args}});
    }

    void expect_result(bool ok) const {
        check(request.at("op") == "result" && request.at("callId") == std::to_string(calls) &&
            request.at("ok") == ok, "unexpected assistant command result");
    }

    static ToolBackend& attach(AgentSession& agent) {
        auto backend = std::make_unique<ToolBackend>();
        auto& provider = *backend;
        agent.register_backend({"local", "Local", false}, std::move(backend));
        agent.dispatch({"configure", {}, "local"});
        return provider;
    }
};

void assistant_commands() {
    bool allow_paint = true;
    AgentOptions options;
    options.command_filter = [&](const ActionPresentation& action) {
        return action.definition.id != set_color_operator || allow_paint;
    };
    Session session(SessionOptions{{}, {}, 1});
    const auto cube = session.operators().run(add_object_operator).created.at(0);
    session.selection().select(cube);
    const auto original = session.undo().state();
    auto& agent = session.enable_agent(std::move(options));
    auto& provider = ToolBackend::attach(agent);
    for (const auto& tool : agent.snapshot().tools) {
        if (tool.name != "add_cube" && tool.name != "rename_object") continue;
        AgentCommand block{"permission"};
        block.tool = tool.id;
        block.rule = "deny";
        agent.dispatch(block);
    }

    const auto approve = [&](bool ok) {
        AgentCommand decision{"approve"};
        decision.approval = agent.snapshot().approval.value().id;
        agent.dispatch(decision);
        provider.expect_result(ok);
    };
    const auto result = [&] { return Json::parse(provider.request.at("text").get_ref<const std::string&>()); };
    const auto list = [&](const char* query) {
        provider.call(agent, "list_commands", {{"query", query}});
        approve(true);
        return result();
    };
    const auto run = [&](const Json& args, bool ok) {
        provider.call(agent, "run_command", args);
        approve(ok);
    };

    agent.dispatch({"send", "Inspect available scene commands"});
    const auto scene = list("scene.");
    bool visibility = false;
    for (const auto& command : scene.at("commands")) {
        check(command.at("id") != scene_add_object_operator && command.at("id") != scene_set_property_operator,
            "unchecked scene operator exposed to the assistant");
        if (command.at("id") == scene_set_visible_operator) visibility = true;
    }
    check(visibility, "declared visibility operator not discoverable");
    provider.call(agent, "run_command", {{"id", scene_set_visible_operator},
        {"params", {{"object", cube}, {"visible", false}}}});
    session.unregister_canonical_scene();
    session.register_canonical_scene();
    approve(false);
    check(session.undo().state() == original, "approval transferred to a reloaded operator");

    const auto objects = list("object.");
    bool color = false;
    for (const auto& command : objects.at("commands")) {
        check(command.at("id") != add_object_operator && command.at("id") != rename_object_operator,
            "blocked built-in exposed under its operator ID");
        if (command.at("id") != set_color_operator) continue;
        for (const auto& field : command.at("parameters"))
            if (field.at("name") == "color" && field.at("type") == "color" && field.at("required") == true)
                color = true;
    }
    check(color, "color command missing its required typed parameter");
    run({{"id", add_object_operator}, {"params", {{"name", "Bypass"}}}}, false);
    run({{"id", rename_object_operator}, {"params", {{"object", cube}, {"name", "Bypass"}}}}, false);
    const Json paint{{"id", set_color_operator}, {"params", {{"object", cube}, {"color", "#00FF00"}}}};
    auto invalid = paint;
    invalid["params"]["color"] = 42;
    run(invalid, false);
    invalid["params"]["color"] = "#00FF00";
    invalid["params"]["extra"] = true;
    run(invalid, false);
    invalid["params"].erase("extra");
    invalid["scope"] = "other";
    run(invalid, false);
    check(session.undo().state() == original, "refused command changed the document");
    provider.emit(agent, {{"event", "done"}});

    agent.dispatch({"send", "Paint the cube green"});
    run(paint, false);
    check(list(set_color_operator).at("commands").at(0).at("id") == set_color_operator,
        "host allowed color command was not listed");
    provider.call(agent, "run_command", paint);
    allow_paint = false;
    approve(false);
    check(session.undo().state() == original, "approval bypassed a newly restrictive host filter");
    check(list(set_color_operator).at("commands").empty(), "host filtered command remained discoverable");
    allow_paint = true;
    list(set_color_operator);
    run(paint, true);
    const auto* painted = std::get_if<DocumentColor>(session.document().get(cube, object_color_property));
    check(result().at("changed") == true && painted && *painted == DocumentColor{0, 1, 0, 1},
        "assistant did not apply the typed color");
    run(paint, true);
    check(result().at("changed") == false, "unchanged operator reported another edit");
    provider.emit(agent, {{"event", "done"}});
    check(agent.snapshot().can_undo, "command edit unavailable for assistant undo");
    agent.dispatch({"undo"});
    const auto* restored = std::get_if<DocumentColor>(session.document().get(cube, object_color_property));
    check(restored && *restored == default_object_color && session.undo().state() == original,
        "assistant undo did not restore just the command edit");
}

void automatic_command_selection() {
    Session session(SessionOptions{{}, {}, 1});
    const auto first = session.operators().run(add_object_operator).created.at(0);
    const auto second = session.operators().run(add_object_operator).created.at(0);
    session.selection().select(second);
    session.tick(); // Publish the selection count for selection.clear's enablement.
    AgentOptions options;
    options.dangerous_access = AgentDangerousAccess::Enabled;
    options.command_filter = [](const ActionPresentation& action) {
        const auto& id = action.definition.id;
        return id == select_all_action || id == clear_selection_action || id == delete_object_operator;
    };
    auto& agent = session.enable_agent(std::move(options));
    auto& provider = ToolBackend::attach(agent);
    agent.dispatch({"send", "Edit the selected cubes"});
    const auto list = [&] {
        provider.call(agent, "list_commands", Json::object());
        provider.expect_result(true);
        if (session.selection().empty()) return;
        const auto page = Json::parse(provider.request.at("text").get_ref<const std::string&>());
        for (const auto& command : page.at("commands"))
            if (command.at("id") == delete_object_operator && command.at("enabled") == true) return;
        throw std::runtime_error("selection delete missing from the selection command page");
    };
    const auto run = [&](const char* id, bool ok) {
        provider.call(agent, "run_command", {{"id", id}});
        provider.expect_result(ok);
    };

    list();
    run(select_all_action, true);
    check(session.selection().size() == 2 && session.selection().primary() == second,
        "select all did not expand the selection around the same primary");
    run(delete_object_operator, false);
    check(session.document().size() == 2, "stale delete expanded to include the newly selected cube");

    list();
    run(clear_selection_action, true);
    check(session.selection().empty(), "automatic command did not clear the selection");
    run(delete_object_operator, false);
    check(session.document().contains(first) && session.document().contains(second),
        "stale delete used a captured item after clearing the selection");

    list();
    run(select_all_action, true);
    list();
    run(delete_object_operator, true);
    check(session.document().size() == 0, "fresh discovery did not enable a legitimate selection edit");
    provider.emit(agent, {{"event", "done"}});
    agent.dispatch({"undo"});
    check(session.document().contains(first) && session.document().contains(second),
        "automatic selection edit was not one reversible assistant step");
}

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
void web_tool_ownership() {
    Session session(SessionOptions{{}, {}, 1});
    auto& agent = session.enable_agent();
    auto& provider = ToolBackend::attach(agent);
    const auto call = [&](const char* name) { provider.call(agent, name, {{"n", 17}}); };

    std::uint64_t recipient = 0;
    Json reply;
    WebBridgeHost host;
    attach_web_agent_tools(host, agent, [&](std::uint64_t client, std::string_view message) {
        recipient = client;
        reply = Json::parse(message);
    });
    const auto receive = [&](std::uint64_t client, Json message) {
        message["type"] = "WorkbenchAgentToolMessage";
        host.on_agent_tool(client, message.dump());
    };
    const auto add = [&](std::uint64_t client, const char* id, const char* name, bool approval = false) {
        reply = nullptr;
        receive(client, {{"op", "register"}, {"id", id}, {"name", name}, {"description", "Measure"},
            {"schema", R"({"type":"object"})"}, {"approval", approval}});
        check(recipient == client && reply.at("op") == "registered" && reply.at("id") == id,
            "missing registration acknowledgement to the requester");
        return reply.at("ok").get<bool>();
    };

    check(!add(1, "bad.id", "measure") && !add(1, "a", "add_cube"), "invalid or built-in tool accepted");
    check(add(1, "a", "measure") && add(1, "b", "second") && add(2, "a", "other"),
        "distinct connection-scoped tool IDs collided");
    check(!add(1, "a", "duplicate") && !add(2, "b", "measure"), "duplicate registration replaced a tool");
    agent.unregister_tool("other");
    agent.register_tool({"other", "New native tool", R"({"type":"object"})", false,
        [](std::string_view) { return "native"; }});
    agent.dispatch({"send", "Measure"});
    call("measure");
    check(recipient == 1 && reply.at("op") == "call" && reply.at("id") == "a" &&
        Json::parse(reply.at("arguments").get_ref<const std::string&>()).at("n") == 17, "wrong tool call");
    Json result{{"op", "result"}, {"id", "a"}, {"callId", reply.at("callId")}, {"ok", true}, {"text", "owner"}};
    receive(2, result);
    result["id"] = "b";
    receive(1, result);
    receive(2, {{"op", "unregister"}, {"id", "a"}});
    host.on_disconnect(2);
    check(provider.request.at("op") == "run", "another peer or tool completed or cancelled the call");
    result["id"] = "a";
    receive(1, result);
    check(provider.request.at("ok") == true && provider.request.at("text") == "owner", "owner result lost");

    call("measure");
    receive(1, result);
    result["callId"] = reply.at("callId");
    result["text"] = 17;
    receive(1, result);
    check(provider.request.at("ok") == false && provider.request.at("callId") == "2",
        "late reply won or malformed result left the call pending");
    call("other");
    check(provider.request.at("text") == "native", "stale remote ownership removed the native replacement");
    call("measure");
    host.on_disconnect(1);
    check(provider.request.at("op") == "cancel" && agent.snapshot().phase == "cancelled",
        "peer disconnect left the assistant waiting");
    check(add(3, "a", "measure", true), "disconnect retained a tool");
    const auto approve = [&] {
        call("measure");
        AgentCommand decision{"approve"};
        decision.approval = agent.snapshot().approval.value().id;
        reply = nullptr;
        agent.dispatch(decision);
    };
    const auto edit = [&](std::uint64_t client) {
        host.on_client_command(client, true);
        const auto added = session.operators().run(add_object_operator);
        check(added.done, "tool edit failed");
        session.selection().select(added.created.at(0));
        host.on_client_command(client, false);
    };
    const auto complete = [&] {
        check(recipient == 3 && reply.at("op") == "call", "approved tool not dispatched to owner");
        receive(3, {{"op", "result"}, {"id", reply.at("id")}, {"callId", reply.at("callId")},
            {"ok", true}, {"text", "Edited"}});
        check(provider.request.at("ok") == true, "approved edit did not reach the provider");
    };
    const auto expect_stale = [&] {
        approve();
        check(reply.is_null() && provider.request.at("op") == "result" && provider.request.at("ok") == false,
            "unrelated edit was attributed to an approved tool");
        agent.dispatch({"cancel"});
    };

    agent.dispatch({"send", "Make two edits"});
    for (int i = 0; i < 2; ++i) {
        approve();
        edit(3);
        complete();
    }
    edit(3); // Same peer, but after completion.
    expect_stale();

    for (bool native : {false, true}) {
        agent.dispatch({"send", "Edit amid unrelated changes"});
        approve();
        edit(3);
        if (native) session.selection().clear();
        else edit(4);
        edit(3); // The next owner command cannot absorb a previous unrelated change.
        complete();
        expect_stale();
    }

    check(add(3, "b", "observe"), "failed to register read-only tool");
    agent.dispatch({"send", "Observe"});
    call("observe");
    edit(3);
    complete();
    expect_stale();

    agent.dispatch({"send", "Measure again"});
    call("measure");
    check(agent.snapshot().approval.has_value(), "tool approval bypassed");
    host = {};
    check(!agent.snapshot().approval && provider.request.at("op") == "cancel",
        "bridge teardown left an approval for a disconnected tool");
}

void web_bridge_lifecycle() {
    Session session;
    const auto cube = session.operators().run(add_object_operator).created.front();
    session.selection().select(cube);

    std::string error;
    WebBridgeOptions options;
    options.host = "127.0.0.1";
    options.port = 0;
    SessionWebHooks hooks;
    hooks.share_agent = true;
    check(!session.start_web(options, hooks, &error) && !error.empty() && !session.web_running(),
        "assistant sharing must fail before accepting unauthenticated clients");
    hooks.share_agent_tools = true;
    check(!session.start_web(options, hooks, &error), "unauthenticated tool registration enabled");
    options.auth_token = "local";
    hooks.share_agent = false;
    check(!session.start_web(options, hooks, &error), "tool registration enabled without a shared assistant");
    hooks.share_agent = true;
    check(session.start_web(options, hooks, &error), error.c_str());
    hooks.share_agent_tools = false;
    check(!session.start_web(options, hooks, &error), "a live bridge silently ignored the tool policy change");
    session.stop_web();
    options.auth_token.clear();
    check(session.start_web(std::move(options), &error), error.c_str());
    check(session.web_running() && session.web_port() > 0, "web bridge started on ephemeral port");
    check(!session.web_url().empty(), "web_url non-empty");
    session.tick();
    session.stop_web();
    check(!session.web_running(), "web bridge stopped cleanly");
}
#endif

} // namespace

int main() {
    try {
        scene_and_undo();
        inspector_timeline_and_project();
        canonical_types_and_binary_project();
        stream_overrides_bypass_undo_and_prune();
        standalone_assistant_jobs();
        command_catalog_pages();
        assistant_commands();
        automatic_command_selection();
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        web_tool_ownership();
        web_bridge_lifecycle();
#endif
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
