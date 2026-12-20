#include "check.hpp"

#include <rmlui_visual/agent_session.hpp>
#include <rmlui_visual/agent_tools.hpp>
#include <rmlui_visual/session.hpp>

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace rmlui_visual;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr auto sample_png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8A"
                            "AQUBAScY42YAAAAASUVORK5CYII=";

AgentCommand decision(std::string_view op, const std::string& id) {
    AgentCommand command;
    command.op = op;
    command.approval = id;
    return command;
}

AgentCommand permission(std::string_view id, std::string_view rule) {
    AgentCommand command{"permission"};
    command.tool = id;
    command.rule = rule;
    return command;
}

struct Host {
    Session session{SessionOptions{{}, {}, 1}};
    AgentSession& agent;

    explicit Host(AgentOptions options) : agent(session.enable_agent(std::move(options))) {}
    explicit Host(const fs::path& driver, const fs::path& history = {}) : Host(AgentOptions{history, driver}) {}

    template<class Ready>
    void until(Ready ready) {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        for (;;) {
            session.tick();
            const auto& state = agent.snapshot();
            if (ready(state)) return;
            if (state.phase == "error" || std::chrono::steady_clock::now() >= deadline)
                throw std::runtime_error("Unexpected agent state: " + state.phase + ": " + state.status);
            std::this_thread::sleep_for(1ms);
        }
    }

    const std::string& answer() {
        until([](const AgentSnapshot& state) { return state.phase == "idle"; });
        const auto& messages = agent.snapshot().messages;
        check(!messages.empty() && messages.back().role == "assistant", "missing assistant response");
        return messages.back().text;
    }

    void expect_invalid(const AgentCommand& command) {
        try {
            agent.dispatch(command);
        } catch (const std::invalid_argument&) {
            return;
        }
        throw std::runtime_error("Accepted invalid command: " + command.op);
    }

    const AgentToolInfo& tool(std::string_view name) const {
        for (const auto& item : agent.snapshot().tools)
            if (item.name == name) return item;
        throw std::runtime_error("Missing assistant tool: " + std::string(name));
    }

    std::string viewport_call() const {
        const auto* command = agent.pending_viewport_command();
        check(command && !command->call_id.empty(), "missing authorized viewport command");
        return command->call_id;
    }

    std::string request_edit() {
        const auto revision = session.document().revision();
        agent.dispatch({"send", "Create a marker"});
        until([](const AgentSnapshot& state) { return state.phase == "approval"; });
        const auto& approval = agent.snapshot().approval;
        check(approval && !approval->id.empty() && approval->name == "add_cube" &&
            nlohmann::json::parse(approval->arguments).at("name") == "Marker", "wrong edit preview");
        check(session.document().revision() == revision, "edit applied before approval");
        return approval->id;
    }

    std::string add_by_user() {
        const auto result = session.operators().run(add_object_operator, {{"name", std::string("Private sample")}});
        check(result && result.created.size() == 1, "failed to add sample");
        return result.created.front();
    }
};

// A synchronous event queue lets a provider disconnect between the last tick and the approval click.
struct EventBackend : AgentBackend {
    using Json = nlohmann::json;
    Json last;
    std::vector<std::string> events;
    bool disconnected = false;

    void send(std::string line) override { last = Json::parse(line); }
    std::vector<std::string> drain() override {
        // A pipe delivers its final complete lines before the next read reports EOF.
        if (events.empty() && disconnected) throw std::runtime_error("Provider disconnected");
        return std::exchange(events, {});
    }
    void stop() noexcept override {
        events.clear();
        disconnected = false;
    }

    void emit(Json event) {
        event["id"] = last.at("id");
        events.push_back(event.dump());
    }

    void tool(std::string_view name, Json args = Json::object(), std::string_view id = {}) {
        emit({{"event", "tool"}, {"name", name}, {"callId", id.empty() ? name : id}, {"args", std::move(args)}});
    }

    const Json* schema(std::string_view name) const {
        for (const auto& item : last.at("tools"))
            if (item.at("name").get_ref<const std::string&>() == name) return &item.at("schema");
        return nullptr;
    }

    void expect_refused(Host& host, std::string_view name, Json args, std::string_view id) {
        tool(name, std::move(args), id);
        host.session.tick();
        check(!host.agent.snapshot().approval && !host.agent.pending_viewport_command() &&
            host.agent.pending_project_render().empty() && !host.agent.project_render_overlays() &&
            last.at("op") == "result" && last.at("callId").get_ref<const std::string&>() == id &&
            last.at("ok") == false,
            "invalid viewport operation reached review, execution or the wrong result");
    }

    std::string edit(Host& host) {
        tool("add_cube", {{"name", "Marker"}});
        host.session.tick();
        return host.agent.snapshot().approval.value().id;
    }
};

EventBackend& use_event_backend(Host& host) {
    auto backend = std::make_unique<EventBackend>();
    auto& events = *backend;
    host.agent.register_backend({"events", "Local events", false}, std::move(backend));
    host.agent.dispatch({"configure", {}, "events"});
    return events;
}

void permission_wire() {
    for (const auto* invalid : {
            R"({"op":"access"})",
            R"({"op":"access","access":"allow"})",
            R"({"op":"access","access":"dangerous"})",
            R"({"op":"dangerouslySkipPermissions","access":"dangerous"})",
            R"({"op":"dangerouslySkipPermissions","selection":false})",
            R"({"op":"dangerouslySkipPermissions","approval":"a1"})",
            R"({"op":"access","access":"off","rule":""})",
            R"({"op":"permission","rule":"allow"})",
            R"({"op":"permission","tool":"bad id","rule":"allow"})",
            R"({"op":"permission","tool":"t1","rule":true})",
            R"({"op":"permission","tool":"t1","rule":"off"})",
            R"({"op":"permission","tool":"t1","rule":"ask","access":"standard"})",
            R"({"op":"resetPermissions","selection":false})",
            R"({"op":"allow","approval":""})",
            R"({"op":"allow","approval":"a1","tool":"t1"})",
            R"({"op":"approve","approval":"a1","rule":"allow"})",
            R"({"op":"send","text":"Hello","access":"off"})"}) {
        try {
            parse_agent_command_json(invalid);
        } catch (const std::invalid_argument&) {
            continue;
        }
        throw std::runtime_error(std::string("Accepted invalid assistant command: ") + invalid);
    }
}

void tool_access(const fs::path& driver) {
    int calls = 0;
    Host host(driver);
    auto& events = use_event_backend(host);
    host.agent.register_tool({"lookup", "Look up", R"({"type":"object"})", false,
        [&](std::string_view) { ++calls; return std::string("Found"); }, {}});
    const auto& state = host.agent.snapshot();
    const auto lookup = host.tool("lookup").id;
    const auto edit = host.tool("add_cube").id;
    host.expect_invalid({"dangerouslySkipPermissions"});
    check(!state.dangerous_available && state.access == "standard", "a default host exposed dangerous access");
    check(host.tool("lookup").source == "host" && host.tool("add_cube").source == "builtin",
        "host and built-in registrations were indistinguishable");
    host.expect_invalid(permission("lookup", "deny"));
    host.agent.dispatch(permission(lookup, "deny"));
    host.agent.dispatch(permission(edit, "allow"));
    host.agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"ask"})"));
    check(events.last.is_null() && state.messages.empty() && host.tool("lookup").effective == "deny" &&
        host.tool("add_cube").effective == "ask" && host.tool("numeric_statistics").effective == "ask",
        "ask mode loosened a block, missed a grant or sent settings to the provider");

    host.agent.dispatch({"send", "Inspect and edit"});
    bool offered_edit = false;
    for (const auto& tool : events.last.at("tools")) {
        check(tool.at("name") != "lookup" && !tool.contains("rule") && !tool.contains("id") &&
            !tool.contains("effective"), "provider received a blocked tool or private permission metadata");
        if (tool.at("name") == "add_cube") offered_edit = true;
    }
    check(offered_edit, "ask mode hid an available tool");
    host.expect_invalid({"resetPermissions"});
    events.tool("lookup");
    host.session.tick();
    check(!calls && !state.approval && events.last.at("ok") == false, "forged call bypassed a tool block");
    const auto pending = events.edit(host);
    host.expect_invalid(decision("allow", pending));
    host.expect_invalid(permission(edit, "deny"));
    host.expect_invalid(parse_agent_command_json(R"({"op":"access","access":"standard"})"));
    host.agent.dispatch(decision("reject", pending));

    host.agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"standard"})"));
    check(host.tool("add_cube").effective == "allow" && host.tool("lookup").effective == "deny",
        "leaving ask mode lost session rules");
    host.agent.dispatch(permission(lookup, "ask"));
    host.agent.dispatch({"send", "Look up"});
    events.tool("lookup");
    host.session.tick();
    check(!calls && state.approval && state.approval->name == "lookup",
        "an explicit ask rule did not gate a trusted callback");
    host.agent.dispatch(decision("approve", state.approval->id));
    check(calls == 1 && events.last.at("ok") == true, "one-time approval did not run the callback");
    events.emit({{"event", "done"}});
    host.session.tick();

    host.agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"off"})"));
    host.agent.dispatch({"send", "Chat only"});
    check(events.last.at("tools").empty() && host.tool("add_cube").effective == "deny",
        "chat-only mode exposed a granted tool");
    events.tool("add_cube", {{"name", "Forbidden"}});
    host.session.tick();
    check(!state.approval && !host.session.document().size() && events.last.at("ok") == false,
        "a forged call used a grant in chat-only mode");
    events.emit({{"event", "done"}});
    host.session.tick();

    host.agent.dispatch(parse_agent_command_json(R"({"op":"resetPermissions"})"));
    check(state.access == "standard" && host.tool("add_cube").rule == "default" &&
        host.tool("add_cube").effective == "ask" && host.tool("lookup").effective == "allow",
        "reset did not restore both consent defaults");
    host.agent.dispatch({"send", "Look up again"});
    events.tool("lookup");
    host.session.tick();
    check(calls == 2 && events.last.at("ok") == true, "reset left a trusted callback gated");
}

void host_tool_policy(const fs::path& driver) {
    AgentOptions options{{}, driver};
    options.dangerous_access = AgentDangerousAccess::Available;
    options.render_project = true;
    options.viewport = AgentViewportKind::Scene3D;
    options.tool_policy = [](std::string_view name, std::string_view source) {
        if ((source == "builtin" && (name == "document_summary" || name == "project_state" ||
                name == "render_project" || name == "control_viewport")) ||
                (source == "host" && name == "private_lookup"))
            return AgentToolPolicy::Deny;
        if ((source == "builtin" && (name == "numeric_statistics" || name == "run_command")) ||
                (source == "host" && name == "lookup"))
            return AgentToolPolicy::RequireApproval;
        return AgentToolPolicy::Inherit;
    };
    std::string call, cancelled;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    bool refused = false;
    try {
        host.agent.register_tool({"private_lookup", "Private lookup", R"({"type":"object"})", false,
            [](std::string_view) { return std::string("Private sample"); }, {}});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    check(refused, "host policy accepted a forbidden custom registration");
    host.agent.register_deferred_tool({"lookup", "Look up", R"({"type":"object"})", false},
        [&](std::string_view id, std::string_view) { call = id; },
        [&](std::string_view id) { cancelled = id; });
    const auto lookup = host.tool("lookup").id;
    host.agent.dispatch(permission(lookup, "deny"));
    host.agent.dispatch({"resetPermissions"});
    const auto& state = host.agent.snapshot();
    for (const auto& tool : state.tools)
        check(tool.name != "document_summary" && tool.name != "private_lookup" && tool.name != "project_state" &&
            tool.name != "render_project" && tool.name != "control_viewport", "host-denied tool in settings");
    check(host.tool("lookup").always_ask && host.tool("lookup").effective == "ask" &&
        host.tool("numeric_statistics").always_ask, "reset weakened the host's consent requirement");
    host.expect_invalid(permission(lookup, "allow"));
    host.expect_invalid(permission(host.tool("numeric_statistics").id, "allow"));
    host.agent.dispatch({"dangerouslySkipPermissions"});
    check(host.tool("run_command").effective == "ask", "dangerous access bypassed host-mandated command review");

    host.agent.dispatch({"send", "Inspect the sample"});
    for (const auto& tool : events.last.at("tools"))
        check(tool.at("name") != "document_summary" && tool.at("name") != "private_lookup" &&
            tool.at("name") != "control_viewport", "a forbidden tool reached the provider");
    events.expect_refused(host, "control_viewport", {{"action", "fit"}}, "forged");
    events.tool("document_summary");
    host.session.tick();
    check(!state.approval && events.last.at("ok") == false, "a forged call reached a disabled built-in");
    events.tool("render_project");
    host.session.tick();
    check(!state.approval && host.agent.pending_project_render().empty() && events.last.at("ok") == false,
        "dangerous access resurrected host-disabled rendering");
    events.tool("lookup");
    host.session.tick();
    check(call.empty() && state.approval && state.approval->name == "lookup",
        "registration approval=false bypassed host review");
    const auto pending = state.approval->id;
    host.expect_invalid(decision("allow", pending));
    host.agent.dispatch(decision("approve", pending));
    check(!call.empty() && !host.agent.begin_tool_command(call),
        "host review elevated a read-only callback to an edit-authorized call");
    host.agent.complete_tool(call, true, "Found");
    check(cancelled.empty() && events.last.at("text") == "Found", "host-reviewed callback failed to complete");
    events.tool("numeric_statistics", {{"values", {1, 3}}});
    host.session.tick();
    check(state.approval && state.approval->name == "numeric_statistics",
        "a worker built-in bypassed mandatory host review");
    host.agent.dispatch(decision("reject", state.approval->id));
}

void dangerous_access(const fs::path& driver) {
    int commands = 0, callbacks = 0;
    std::string read_call;
    bool visible = true;
    AgentOptions options{{}, driver};
    options.dangerous_access = AgentDangerousAccess::Available;
    options.command_filter = [&](const ActionPresentation& action) {
        return action.definition.id != "extension.preset" || visible;
    };
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    const auto& state = host.agent.snapshot();
    check(state.dangerous_available && state.access == "standard" && host.tool("add_cube").effective == "ask",
        "offering the dangerous option enabled it implicitly");
    AgentCommand shortcut{"access"};
    shortcut.access = "dangerous";
    host.expect_invalid(shortcut);
    host.agent.dispatch({"send", "/dangerouslySkipPermissions"});
    check(state.access == "standard" && events.last.at("op") == "run", "chat text changed tool access");
    host.expect_invalid({"dangerouslySkipPermissions"});
    host.agent.dispatch({"cancel"});

    host.agent.dispatch(permission(host.tool("document_summary").id, "deny"));
    host.agent.dispatch(permission(host.tool("numeric_statistics").id, "ask"));
    host.agent.dispatch(parse_agent_command_json(R"({"op":"dangerouslySkipPermissions"})"));
    check(state.access == "dangerous" && host.tool("add_cube").effective == "allow" &&
        host.tool("document_summary").effective == "deny" && host.tool("numeric_statistics").effective == "ask",
        "dangerous mode erased explicit blocks or review rules");
    host.expect_invalid(permission(host.tool("run_command").id, "allow"));
    host.agent.dispatch({"send", "Inspect the sample"});
    events.tool("document_summary");
    host.session.tick();
    check(events.last.at("ok") == false && !state.approval, "dangerous mode bypassed an explicit block");
    events.tool("numeric_statistics", {{"values", {1, 2}}});
    host.session.tick();
    const auto review = state.approval.value().id;
    host.expect_invalid(decision("allow", review));
    host.agent.dispatch(decision("reject", review));

    AgentTool late{"apply_preset", "Apply a preset", R"({"type":"object"})", true,
        [&](std::string_view) { ++callbacks; return std::string("Applied"); }};
    late.no_session_grant = true;
    host.agent.register_tool(std::move(late));
    host.expect_invalid(permission(host.tool("apply_preset").id, "allow"));
    AgentTool inspect{"inspect_preset", "Read preset details", R"({"type":"object"})"};
    inspect.read_only = true;
    host.agent.register_deferred_tool(std::move(inspect),
        [&](std::string_view id, std::string_view) { read_call = id; }, [&](std::string_view) { read_call.clear(); });
    host.session.actions().add({"extension.preset", "Preset", "Tools", {}, {}, {{"palette"}}}, [&] { ++commands; });
    host.agent.dispatch({"send", "Apply a preset"});
    events.tool("inspect_preset");
    host.session.tick();
    check(host.agent.tool_context_current(read_call) && !host.agent.begin_tool_command(read_call),
        "automatic read authorization granted edit ownership");
    host.agent.complete_tool(read_call, true, "Ready");
    check(!host.agent.tool_context_current(read_call) && events.last.at("text") == "Ready",
        "the read scope survived deferred completion");
    events.tool("apply_preset", {{"data", std::string(65536, 'x')}});
    host.session.tick();
    check(!callbacks && events.last.at("ok") == false, "automatic review widened the argument limit");
    events.tool("apply_preset", EventBackend::Json::object(), "valid");
    host.session.tick();
    check(callbacks == 1 && events.last.at("ok") == true, "a later registration did not inherit dangerous mode");
    events.tool("list_commands", {{"query", "extension.preset"}});
    host.session.tick();
    events.tool("run_command", {{"id", "extension.preset"}});
    host.session.tick();
    check(commands == 1 && events.last.at("ok") == true, "dangerous mode still prompted for an ordinary command");
    visible = false;
    events.tool("run_command", {{"id", "extension.preset"}}, "revoked");
    host.session.tick();
    check(commands == 1 && events.last.at("ok") == false, "automatic dispatch bypassed a changed command filter");
    events.tool("add_cube", {{"name", "Marker"}});
    host.session.tick();
    check(events.last.at("ok") == true, "an automatic edit did not reach the provider");
    events.emit({{"event", "done"}});
    host.session.tick();
    check(state.can_undo && host.session.document().size() == 1, "automatic edits lost undo ownership");
    host.agent.dispatch({"undo"});
    host.agent.dispatch({"send", "Edit again"});
    host.add_by_user();
    events.tool("add_cube", {{"name", "Stale"}});
    host.session.tick();
    check(events.last.at("ok") == false && host.session.document().size() == 1,
        "dangerous mode skipped a document revision check");
    events.emit({{"event", "done"}});
    host.session.tick();

    host.agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"standard"})"));
    check(host.tool("apply_preset").effective == "ask" && host.tool("run_command").effective == "ask" &&
        host.tool("document_summary").effective == "deny", "restoring approvals leaked grants or cleared blocks");
    host.agent.dispatch({"dangerouslySkipPermissions"});
    host.agent.dispatch({"resetPermissions"});
    check(state.access == "standard" && host.tool("add_cube").effective == "ask" &&
        host.tool("numeric_statistics").effective == "allow" && host.tool("document_summary").rule == "default",
        "reset failed to disable dangerous mode and restore registration defaults");
}

void session_grant(const fs::path& driver) {
    Host host(driver);
    auto& events = use_event_backend(host);
    const auto& state = host.agent.snapshot();
    host.session.selection().select(host.add_by_user());
    host.agent.dispatch({"send", "Edit the selection"});
    const auto stale = events.edit(host);
    host.session.selection().clear();
    host.agent.dispatch(decision("allow", stale));
    check(events.last.at("ok") == false && host.session.document().size() == 1 &&
        host.tool("add_cube").rule == "default", "a stale selection installed a grant or ran the edit");
    events.emit({{"event", "done"}});
    host.session.tick();

    host.agent.dispatch({"send", "Add two markers"});
    const auto current = events.edit(host);
    host.expect_invalid(decision("allow", stale));
    host.agent.dispatch(parse_agent_command_json(nlohmann::json{{"op", "allow"}, {"approval", current}}.dump()));
    check(events.last.at("ok") == true && host.session.document().size() == 2 &&
        host.tool("add_cube").rule == "allow", "the reviewed edit did not run and grant access");
    events.tool("add_cube", {{"name", "Second"}}, "second");
    host.session.tick();
    check(events.last.at("callId") == "second" && events.last.at("ok") == true,
        "a repeated grant lost the edit baseline");
    events.emit({{"event", "done"}});
    host.session.tick();
    check(state.can_undo && host.session.document().size() == 3, "a repeated grant lost edit ownership");
    host.agent.dispatch({"undo"});
    check(host.session.document().size() == 2, "undo merged two separately authorized calls");

    host.agent.dispatch({"send", "Add another marker"});
    events.tool("add_cube", {{"name", "Third"}});
    host.session.tick();
    check(!state.approval && events.last.at("ok") == true && host.session.document().size() == 3,
        "a session grant expired at the end of the turn");
    host.add_by_user();
    events.emit({{"event", "tool"}, {"name", "add_cube"}, {"callId", "late"}, {"args", {{"name", "Late"}}}});
    host.session.tick();
    check(events.last.at("callId") == "late" && events.last.at("ok") == false &&
        host.session.document().size() == 4, "an automatic grant bypassed a changed document");
}

void always_ask(const fs::path& driver) {
    int calls = 0;
    AgentOptions options{{}, driver};
    options.dangerous_access = AgentDangerousAccess::Available;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    host.agent.register_tool({"dispatch", "Run an application command", R"({"type":"object"})", true,
        [&](std::string_view) { ++calls; return std::string("Done"); }, {}, true});
    const auto& guarded = host.tool("dispatch");
    check(guarded.always_ask, "mandatory review missing from the tool list");
    host.expect_invalid(permission(guarded.id, "allow"));
    host.expect_invalid(permission(host.tool("run_command").id, "allow"));
    host.agent.dispatch({"send", "Run a command"});
    events.tool("dispatch");
    host.session.tick();
    const auto pending = host.agent.snapshot().approval.value().id;
    host.expect_invalid(decision("allow", pending));
    host.agent.dispatch(decision("approve", pending));
    events.emit({{"event", "done"}});
    host.session.tick();
    host.agent.dispatch({"dangerouslySkipPermissions"});
    host.agent.dispatch({"send", "Run it again"});
    events.tool("dispatch");
    host.session.tick();
    check(calls == 1 && host.agent.snapshot().approval && host.agent.snapshot().approval->id != pending,
        "one-time approval bypassed mandatory review on the next call");
}

void host_selection(const fs::path& driver) {
    int reads = 0;
    std::string context = R"({"ids":["custom-id"]})";
    AgentOptions options{{}, driver};
    options.document_tools = false;
    options.selection_context = [&] {
        ++reads;
        return context;
    };
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    AgentCommand prompt{"send", "Statistics"};
    host.agent.dispatch(prompt);
    check(!reads && events.last.at("messages").back().at("text") == prompt.text,
        "read host selection without an explicit attachment");
    bool statistics = false;
    for (const auto& tool : events.last.at("tools")) {
        const auto& name = tool.at("name");
        check(name != "document_summary" && name != "add_cube" && name != "rename_object" &&
            name != "list_commands" && name != "run_command" && name != "project_state" && name != "render_project",
            "document tools advertised after opt-out");
        if (name == "numeric_statistics") statistics = true;
    }
    check(statistics, "disabling document tools hid statistics");
    events.tool("document_summary");
    host.session.tick();
    check(events.last.at("op") == "result" && events.last.at("ok") == false,
        "an unadvertised document tool was still callable");
    events.tool("numeric_statistics", {{"values", {2, 4}}});
    host.until([&](const AgentSnapshot&) { return events.last.at("callId") == "numeric_statistics"; });
    const auto& result = events.last.at("text").get_ref<const std::string&>();
    check(events.last.at("ok") == true && nlohmann::json::parse(result).at("mean") == 3,
        "statistics failed without document tools");
    events.emit({{"event", "done"}});
    host.session.tick();

    prompt.selection = true;
    host.agent.dispatch(prompt);
    const auto attached = prompt.text + "\n\nCurrent selection (JSON):\n" + context;
    check(reads == 1 && events.last.at("messages").back().at("text") == attached,
        "explicit attachment did not use the host selection");
    events.emit({{"event", "done"}});
    host.session.tick();

    context.clear();
    host.session.selection().select(host.add_by_user());
    host.agent.dispatch(prompt);
    const auto& messages = events.last.at("messages");
    check(reads == 2 && messages.back().at("text") == prompt.text &&
        messages.dump().find("custom-id") == std::string::npos,
        "empty host selection attached native metadata or replayed earlier context");
}

void invalid_host_selection(const fs::path& driver) {
    std::string context(65537, ' ');
    context[0] = '0';
    AgentOptions options{{}, driver};
    options.selection_context = [&] {
        if (context.empty()) throw 42;
        return context;
    };
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    AgentCommand prompt{"send", "Describe"};
    prompt.selection = true;
    host.expect_invalid(prompt);
    context = "invalid JSON";
    host.expect_invalid(prompt);
    context.clear();
    host.agent.dispatch(prompt);
    check(events.last.is_null() && host.agent.snapshot().phase == "error" && host.agent.snapshot().messages.empty(),
        "failed selection lookup sent or recorded a partial prompt");
    prompt.selection = false;
    host.agent.dispatch(prompt);
    check(events.last.at("op") == "run", "selection callback failure blocked a later turn");
}

void terminated_approval(const fs::path& driver) {
    Host host(driver);
    auto& events = use_event_backend(host);
    for (const auto terminal : {"error", "cancelled"}) {
        for (const auto op : {"approve", "allow"}) {
            host.agent.dispatch({"send", "Create a marker"});
            const auto approval = events.edit(host);
            events.emit({{"event", terminal}, {"text", "Disconnected"}});
            host.expect_invalid(decision(op, approval));
            const auto& snapshot = host.agent.snapshot();
            check(!snapshot.approval && snapshot.phase == terminal && !host.session.document().size() &&
                !host.session.undo().can_undo() && host.tool("add_cube").rule == "default",
                "a queued terminal event did not block a late approval or grant");
        }
    }
    host.agent.dispatch({"send", "Create a marker"});
    const auto cancelled = events.edit(host);
    host.agent.dispatch({"cancel"});
    host.agent.dispatch({"send", "Try again"});
    const auto current = events.edit(host);
    host.expect_invalid(decision("allow", cancelled));
    check(host.agent.snapshot().approval.value().id == current && host.tool("add_cube").rule == "default" &&
        !host.session.document().size(), "an earlier cancelled call granted or displaced a later approval");
}

void terminated_automatic_calls(const fs::path& driver) {
    for (bool dangerous : {false, true}) {
        int starts = 0, cancellations = 0;
        AgentOptions options{{}, driver};
        if (dangerous) options.dangerous_access = AgentDangerousAccess::Enabled;
        Host host(std::move(options));
        auto& events = use_event_backend(host);
        host.agent.register_deferred_tool({"annotate", "Annotate", R"({"type":"object"})"},
            [&](std::string_view, std::string_view) { ++starts; }, [&](std::string_view) { ++cancellations; });
        if (!dangerous) {
            host.agent.dispatch(permission(host.tool("add_cube").id, "allow"));
            host.agent.dispatch(permission(host.tool("annotate").id, "allow"));
        }
        const auto& state = host.agent.snapshot();
        for (std::string_view terminal : {"cancelled", "error", "eof"}) {
            for (std::string_view name : {"add_cube", "annotate"}) {
                host.agent.dispatch({"send", "Add a marker"});
                events.tool(name, {{"name", "Marker"}});
                if (terminal == "eof") events.disconnected = true;
                else events.emit({{"event", terminal}, {"text", "Disconnected"}});
                host.session.tick();
                check(state.phase == (terminal == "cancelled" ? "cancelled" : "error") && !state.approval &&
                    !host.session.document().size() && !host.session.undo().can_undo() && !starts && !cancellations &&
                    events.last.at("op") == "run", "a terminated provider triggered an unattended edit or callback");
            }
        }
        host.agent.dispatch({"send", "Reconnect"});
        events.emit({{"event", "delta"}, {"text", "Ready"}});
        events.emit({{"event", "done"}});
        check(host.answer() == "Ready" && !host.session.document().size() && !starts,
            "a terminated tool call resumed on the next turn");
    }
}

void control_history(const fs::path& driver) {
    Host host(driver);
    host.add_by_user();
    auto& events = use_event_backend(host);
    host.agent.dispatch({"send", "Create a marker"});
    host.agent.dispatch(decision("reject", events.edit(host)));

    host.agent.dispatch({"send", "Inspect and edit"});
    events.tool("document_summary");
    host.session.tick();
    host.agent.dispatch(decision("approve", host.agent.snapshot().approval.value().id));
    check(events.last.at("text").get<std::string>().find("Private sample") != std::string::npos,
        "approved summary did not reach its original turn");
    host.agent.dispatch(decision("approve", events.edit(host)));
    events.emit({{"event", "delta"}, {"text", "Created a marker"}});
    events.emit({{"event", "done"}});
    host.session.tick();
    host.agent.dispatch({"undo"});

    host.agent.dispatch({"send", "What remains?"});
    const auto& messages = events.last.at("messages");
    const auto context = messages.dump();
    check(context.find("Rejected by the user") < context.find("Inspect and edit") &&
        context.find("Created a marker") < context.find("Undid the last assistant edit") &&
        context.find("Undid the last assistant edit") < context.find("What remains?") &&
        context.find("Private sample") == std::string::npos, "history lost a decision or disclosed tool data");
}

void callback_recovery(const fs::path& driver) {
    Host host(driver);
    auto& events = use_event_backend(host);
    host.agent.register_tool({"process", "Process input", R"({"type":"object"})", false,
        [](std::string_view) -> std::string { throw 42; }, {}});
    host.agent.dispatch({"send", "Process this"});
    events.tool("process");
    host.session.tick();
    check(host.agent.snapshot().phase == "error", "an unknown callback failure left the request active");
    host.agent.dispatch({"send", "Try something else"});
    events.emit({{"event", "delta"}, {"text", "Recovered"}});
    events.emit({{"event", "done"}});
    check(host.answer() == "Recovered", "failed callback blocked later requests");
}

void deferred_registration(const fs::path& driver) {
    std::string call;
    bool cancelled = false;
    Host host(driver);
    auto& events = use_event_backend(host);
    const auto add = [&](std::string description) {
        host.agent.register_deferred_tool({"lookup", std::move(description), R"({"type":"object"})", false},
            [&](std::string_view id, std::string_view) { call = id; },
            [&](std::string_view) { cancelled = true; });
    };
    // UTF-8 NBSP, em space and ideographic space, independent of the compiler's execution code page.
    for (const auto* blank : {"   ", "\t\n\r", "\xc2\xa0\xe2\x80\x83\xe3\x80\x80"}) {
        try {
            add(blank);
        } catch (const std::invalid_argument&) {
            continue;
        }
        throw std::runtime_error("accepted a blank tool description");
    }
    add("Look up");
    host.agent.dispatch({"send", "Look up"});
    events.tool("lookup");
    host.session.tick();
    check(!call.empty() && !host.agent.begin_tool_command(call),
        "a tool without approval could advance the edit baseline");
    host.agent.complete_project_render(call, sample_png);
    check(events.last.at("op") == "run", "an ordinary deferred call accepted an image completion");
    host.agent.complete_viewport_command(call, "{}");
    check(events.last.at("op") == "run", "an ordinary deferred call accepted a camera completion");
    host.agent.complete_tool(call, true, "Found");
    check(!cancelled && events.last.at("text") == "Found", "invalid registration blocked a later valid tool");
}

void deferred_approval(const fs::path& driver) {
    std::string call, arguments;
    int cancelled = 0;
    Host host(driver);
    auto& events = use_event_backend(host);
    host.agent.register_deferred_tool({"annotate", "Annotate", R"({"type":"object"})"},
        [&](std::string_view id, std::string_view input) { call = id; arguments = input; },
        [&](std::string_view) { ++cancelled; });
    const auto request = [&] {
        host.agent.dispatch({"send", "Annotate this"});
        events.tool("annotate", {{"label", "Cell"}});
        host.session.tick();
        check(call.empty() && host.agent.snapshot().phase == "approval", "deferred tool ran before approval");
        return host.agent.snapshot().approval.value().id;
    };
    host.agent.dispatch(decision("reject", request()));
    check(call.empty() && events.last.at("op") == "cancel", "rejected tool was started");
    const auto stale = request();
    host.add_by_user();
    host.agent.dispatch(decision("approve", stale));
    check(call.empty() && events.last.at("ok") == false, "a stale approval started the callback");
    events.emit({{"event", "done"}});
    host.session.tick();

    const auto stale_grant = request();
    host.add_by_user();
    host.agent.dispatch(decision("allow", stale_grant));
    check(call.empty() && events.last.at("ok") == false && host.tool("annotate").rule == "default",
        "a document change did not invalidate the deferred grant");
    events.emit({{"event", "done"}});
    host.session.tick();

    host.agent.dispatch(decision("approve", request()));
    check(!call.empty() && call != "annotate" && arguments == R"({"label":"Cell"})" &&
        host.agent.snapshot().phase == "running", "approved callback received wrong arguments or identity");
    host.agent.complete_tool(call, true, "Cell labelled");
    host.agent.complete_tool(call, true, "duplicate");
    check(events.last.at("op") == "result" && events.last.at("callId") == "annotate" &&
        events.last.at("ok") == true && events.last.at("text") == "Cell labelled" &&
        host.agent.snapshot().messages.back().text == "Annotate: Cell labelled", "wrong deferred result");
    events.emit({{"event", "done"}});
    host.session.tick();

    call.clear();
    const auto removed = request();
    host.agent.unregister_tool("annotate");
    host.expect_invalid(decision("approve", removed));
    check(host.agent.snapshot().phase == "cancelled" && events.last.at("op") == "cancel" &&
        call.empty() && !cancelled, "unloading a pending approval ran or retained the callback");
}

void deferred_owner_edits(const fs::path& driver, bool automatic) {
    std::string call;
    int cancelled = 0;
    AgentOptions options{{}, driver};
    if (automatic) options.dangerous_access = AgentDangerousAccess::Enabled;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    host.agent.register_deferred_tool({"annotate", "Annotate", R"({"type":"object"})"},
        [&](std::string_view id, std::string_view) { call = id; },
        [&](std::string_view) { ++cancelled; });
    const auto approve = [&](std::string_view id) {
        events.tool("annotate", EventBackend::Json::object(), id);
        host.session.tick();
        const auto& state = host.agent.snapshot();
        if (automatic) check(state.access == "dangerous" && !state.approval, "enabled mode required confirmation");
        else host.agent.dispatch(decision("approve", state.approval.value().id));
    };

    host.agent.dispatch({"send", "Annotate twice"});
    approve("first");
    const auto first = call;
    check(!host.agent.begin_tool_command("wrong") && host.agent.begin_tool_command(first),
        "owner command did not require the approved call ID");
    host.session.selection().select(host.add_by_user());
    host.agent.end_tool_command(first);
    host.agent.complete_tool(first, true, "Created a marker");
    approve("second");
    check(call != first && !host.agent.begin_tool_command(first) && host.agent.begin_tool_command(call),
        "a prior callback's own edits invalidated the next approval");
    host.session.selection().select(host.add_by_user());
    host.agent.end_tool_command(call);

    host.session.selection().clear();
    check(!host.agent.tool_context_current(call) && !host.agent.begin_tool_command(call),
        "owner command absorbed an unrelated selection change");
    host.agent.complete_tool(call, true, "Created another marker");
    approve("third");
    check(events.last.at("callId") == "third" && events.last.at("ok") == false && !cancelled,
        "completion accepted an unrelated selection change");
}

void deferred_interruptions(const fs::path& driver) {
    std::vector<std::string> started, cancelled;
    {
        Host host(driver);
        auto& events = use_event_backend(host);
        host.agent.register_deferred_tool({"lookup", "Look up", R"({"type":"object"})", false},
            [&](std::string_view id, std::string_view) { started.emplace_back(id); },
            [&](std::string_view id) {
                cancelled.emplace_back(id);
                host.agent.complete_tool(id, true, "late during cancellation");
                throw std::runtime_error("notification failed");
            });
        const auto request = [&] {
            host.agent.dispatch({"send", "Look up"});
            events.tool("lookup");
            host.session.tick();
        };
        request();
        host.agent.dispatch({"cancel"});
        check(cancelled == started && cancelled.size() == 1, "stopping did not cancel the deferred call");
        request();
        host.agent.complete_tool(started.front(), true, "stale reply");
        check(started.size() == 2 && started.front() != started.back() && events.last.at("op") == "run",
            "an earlier turn completed a later call with the same provider ID");
        events.emit({{"event", "cancelled"}});
        host.agent.complete_tool(started.back(), true, "late reply");
        check(cancelled == started && host.agent.snapshot().phase == "cancelled" && events.last.at("op") == "run",
            "a reply won over a queued cancellation");
        request();
        host.agent.complete_tool(started.back(), true, std::string(65537, 'x'));
        check(events.last.at("ok") == false && events.last.at("text") == "Tool result exceeds 64 KiB",
            "oversized deferred result reached the provider");
        events.emit({{"event", "done"}});
        host.session.tick();
        request();
        host.agent.unregister_tool("lookup");
        check(events.last.at("op") == "cancel" && host.agent.snapshot().phase == "cancelled" &&
            cancelled.size() == 3 && cancelled.back() == started.back(), "active unload missed cancellation");
        host.agent.register_deferred_tool({"lookup", "New lookup", R"({"type":"object"})", false},
            [&](std::string_view id, std::string_view) { started.emplace_back(id); },
            [&](std::string_view id) { cancelled.emplace_back(id); });
        request();
    }
    check(cancelled.size() == 4 && cancelled.back() == started.back(), "shutdown left a deferred call running");
}

void deferred_timeout(const fs::path& driver) {
    std::string started, cancelled;
    Host host(AgentOptions{{}, driver, {}, 1ms});
    auto& events = use_event_backend(host);
    host.agent.register_deferred_tool({"lookup", "Look up", R"({"type":"object"})", false},
        [&](std::string_view id, std::string_view) { started = id; },
        [&](std::string_view id) { cancelled = id; });
    host.agent.dispatch({"send", "Look up"});
    events.tool("lookup");
    host.until([&](const AgentSnapshot&) { return events.last.at("op") == "result"; });
    host.agent.complete_tool(started, true, "late reply");
    check(!started.empty() && cancelled == started && events.last.at("ok") == false &&
        events.last.at("text") == "Tool request timed out", "timeout did not settle and cancel exactly that call");
}

void callback_unload(const fs::path& driver) {
    int cancelled = 0;
    Host host(driver);
    auto& events = use_event_backend(host);
    host.agent.register_tool({"remove_me", "Remove", R"({"type":"object"})", false,
        [&](std::string_view) {
            host.agent.unregister_tool("remove_me");
            return std::string("retired");
        }, {}});
    host.agent.register_deferred_tool({"inline", "Inline", R"({"type":"object"})", false},
        [&](std::string_view id, std::string_view) {
            host.agent.complete_tool(id, true, "first");
            host.agent.complete_tool(id, false, "duplicate");
        }, [&](std::string_view) { ++cancelled; });
    host.agent.register_deferred_tool({"throws", "Fail to start", R"({"type":"object"})", false},
        [](std::string_view, std::string_view) { throw std::runtime_error("private callback details"); },
        [&](std::string_view) { ++cancelled; });
    host.agent.dispatch({"send", "Remove"});
    events.tool("remove_me");
    host.session.tick();
    check(host.agent.snapshot().phase == "cancelled" && events.last.at("op") == "cancel" &&
        host.agent.snapshot().messages.back().role == "user", "a retired callback delivered its result");
    host.agent.unregister_tool("remove_me");
    host.agent.unregister_tool("document_summary");
    host.agent.dispatch({"send", "Use remaining tools"});
    bool summary = false;
    for (const auto& tool : events.last.at("tools")) {
        check(tool.at("name") != "remove_me", "removed tool remained in the catalog");
        if (tool.at("name") == "document_summary") summary = true;
    }
    check(summary, "a built-in tool was unloaded");
    events.tool("inline");
    host.session.tick();
    check(!cancelled && events.last.at("ok") == true && events.last.at("text") == "first",
        "an inline reply was lost or replaced by a duplicate");
    events.tool("throws");
    host.session.tick();
    check(cancelled == 1 && events.last.at("ok") == false && events.last.at("text") == "Tool callback failed" &&
        agent_snapshot_json(host.agent.snapshot()).find("private callback details") == std::string::npos,
        "a failed start exposed callback details or left a call pending");
    events.tool("document_summary");
    host.session.tick();
    const auto approval = host.agent.snapshot().approval.value().id;
    host.agent.unregister_tool("inline");
    host.agent.dispatch(decision("approve", approval));
    check(events.last.at("ok") == true && events.last.at("callId") == "document_summary",
        "unrelated unload interrupted the pending approval");
}

void offline_commands(const fs::path& driver) {
    // No entry point can exist under the driver file. Local commands must work even without Node.
    Host host(driver / "offline.mjs");
    host.agent.dispatch({"send", "/help"});
    const auto& state = host.agent.snapshot();
    check(state.phase == "idle" && state.messages.empty() && state.status.find("/new") != std::string::npos,
        "offline help missing or recorded as a chat turn");
    const auto original = state.conversation;
    host.agent.dispatch({"send", "/new"});
    check(state.phase == "idle" && state.conversation != original && state.messages.empty(),
        "local new conversation required a provider");
}

void stale_approval(const fs::path& driver) {
    Host host(driver);
    const auto sample = host.add_by_user();
    host.session.selection().select(sample);
    const auto revision = host.session.document().revision();
    const auto old = host.request_edit();
    host.agent.dispatch(decision("reject", old));
    const auto& rejected = host.agent.snapshot();
    check(rejected.phase == "idle" && rejected.status.empty() && !rejected.approval &&
        rejected.messages.size() == 2 && rejected.messages.back().role == "tool" &&
        rejected.messages.back().text == "Rejected by the user" && host.session.document().revision() == revision,
        "rejection should end the turn once without an error or edit");

    const auto current = host.request_edit();
    host.expect_invalid(decision("approve", old));
    check(host.agent.snapshot().approval && host.agent.snapshot().approval->id == current,
        "stale approval displaced current request");
    host.session.selection().clear();
    host.agent.dispatch(decision("approve", current));
    check(host.answer() == "Declined: add_cube" && host.session.document().revision() == revision,
        "edit survived a selection change");

    const auto pending = host.request_edit();
    check(host.session.operators().run(rename_object_operator, {{"object", sample}, {"name", std::string("Mine")}}).done,
        "failed to rename sample");
    const auto renamed = host.session.undo().state();
    host.agent.dispatch(decision("approve", pending));
    check(host.answer() == "Declined: add_cube" && !host.agent.snapshot().approval &&
        host.session.document().size() == 1 && host.session.undo().state() == renamed,
        "edit survived a document change");
}

void undo_only_own_edit(const fs::path& driver) {
    Host host(driver);
    const auto sample = host.add_by_user();
    const auto before = host.session.undo().state();
    host.agent.dispatch(decision("approve", host.request_edit()));
    const auto& answer = host.answer();
    const auto& document = host.session.document();
    check(document.size() == 2 && host.agent.snapshot().can_undo, "approved edit not undoable");
    const auto marker = document.roots().back();
    const auto* name = std::get_if<std::string>(document.get(marker, object_name_property));
    check(name && *name == "Marker" && answer == "Created " + marker, "provider received wrong edit result");
    const auto& messages = host.agent.snapshot().messages;
    check(messages.size() >= 2 && messages[messages.size() - 2].text.find("\nCreated: " + marker) != std::string::npos,
        "edit summary lost the created object ID");
    host.agent.dispatch({"undo"});
    host.expect_invalid({"undo"});
    check(!document.contains(marker) && document.contains(sample) && host.session.undo().state() == before,
        "agent undo crossed the previous user edit");

    host.agent.dispatch(decision("approve", host.request_edit()));
    host.answer();
    const auto after = host.session.undo().state();
    const auto user_edit = host.add_by_user();
    host.expect_invalid({"undo"});
    host.session.tick();
    check(!host.agent.snapshot().can_undo && document.contains(user_edit), "stale undo removed the user's edit");
    check(host.session.undo().undo() && !document.contains(user_edit) && host.session.undo().state() == after,
        "the user's undo history was damaged");
}

void cancel_processing(const fs::path& driver) {
    std::atomic<bool> cancelled{false};
    Host host(driver);
    std::promise<void> release;
    const auto owner = std::this_thread::get_id();
    host.agent.register_tool({"process_batch", "Process a batch", R"({"type":"object","properties":{}})", false, {},
        [owner, &cancelled, gate = release.get_future().share()](std::string_view, JobProgress& progress) {
            check(std::this_thread::get_id() != owner, "processing blocked the session thread");
            progress.report(0.5, "Windowing");
            check(gate.wait_for(5s) == std::future_status::ready, "worker release timed out");
            cancelled = progress.cancelled();
            return std::string("late batch result");
        }});
    host.agent.dispatch({"send", "Process batch"});
    host.until([](const AgentSnapshot& state) {
        return state.phase == "running" && state.status.find("Windowing") != std::string::npos;
    });
    host.agent.dispatch({"cancel"});
    host.until([](const AgentSnapshot& state) { return state.phase == "cancelled"; });

    // The old completion arrives during a fresh run on the same one-worker queue.
    host.agent.dispatch({"send", "Statistics"});
    release.set_value();
    check(host.answer() == "4 values, span 16, mean 2, sd 5.92", "wrong processing result after cancellation");
    const auto& messages = host.agent.snapshot().messages;
    const auto& report = messages.at(messages.size() - 2);
    check(report.role == "tool" && report.text.find("Numeric statistics\n") == 0 &&
        report.text.find("\nMean: 2\n") != std::string::npos && report.text.find("\nMin: -7\n") != std::string::npos,
        "numeric fields should be readable in the transcript without changing the provider result");
    check(cancelled && agent_snapshot_json(host.agent.snapshot()).find("late batch result") == std::string::npos,
        "cancelled work leaked a result");
}

struct History {
    fs::path directory = fs::temp_directory_path() /
        ("rmlui_visual_agent_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path file = directory / "history.json";
    History() { check(fs::create_directory(directory), "failed to isolate history"); }
    ~History() {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }
};

void project_state(const fs::path& driver) {
    Host host(driver);
    auto& events = use_event_backend(host);
    const auto parent = host.add_by_user();
    const auto child = host.add_by_user();
    host.session.selection().replace({child, parent}, parent);
    check(host.session.operators().run(set_parent_operator).done, "could not prepare a project hierarchy");
    host.session.selection().select(child);
    host.agent.dispatch({"send", "Describe the project"});
    for (const auto& tool : events.last.at("tools"))
        check(tool.at("name") != "render_project", "a headless session advertised a renderer");
    events.tool("project_state");
    host.session.tick();
    const auto& pending = host.agent.snapshot().approval.value();
    check(pending.name == "project_state" && events.last.at("op") == "run", "project metadata escaped before review");
    host.agent.dispatch(decision("approve", pending.id));
    const auto& text = events.last.at("text").get_ref<const std::string&>();
    const auto data = nlohmann::json::parse(text);
    const auto& rows = data.at("objects");
    check(data.at("revision") == host.session.document().revision() && data.at("count") == 2 &&
        data.at("rootCount") == 1 && data.at("modified") == true && data.at("canUndo") == true &&
        data.at("selection").at("primary") == child && rows.at(0).at("id") == parent &&
        rows.at(0).at("childCount") == 1 && rows.at(1).at("id") == child && rows.at(1).at("parent") == parent &&
        rows.at(1).at("selected") == true && text.find("Private sample") == std::string::npos,
        "approved project state lost hierarchy, selection or undo, or exposed object names");

    Change more;
    more.create("/private-locator/file", cube_object_type, {{"uri", std::string("private-property")}});
    for (int i = 0; i < 70; ++i) more.create("item-" + std::to_string(i), cube_object_type);
    host.session.document().apply(more);
    host.session.selection().select("/private-locator/file");
    const auto bounded = agent_project_state(host.session);
    const auto page = nlohmann::json::parse(bounded);
    check(bounded.size() <= 65536 && page.at("count") == host.session.document().size() &&
        page.at("truncated") == true && page.at("objects").size() <= 64 &&
        page.at("objects").at(2).at("id") == "item-0" && page.at("selection").at("truncated") == true &&
        bounded.find("private-locator") == std::string::npos && bounded.find("private-property") == std::string::npos,
        "large project metadata leaked private values or returned an unbounded, incomplete view");
}

void custom_project_state(const fs::path& driver) {
    int reads = 0;
    std::string context = R"({"frame":17,"camera":{"center":[10,20]}})";
    AgentOptions options{{}, driver};
    options.document_tools = false;
    options.project_state = [&] {
        ++reads;
        if (context.empty()) throw std::runtime_error("private project path");
        return context;
    };
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    host.agent.dispatch({"send", "Which frame?"});
    events.tool("project_state");
    host.session.tick();
    check(!reads && host.tool("project_state").source == "builtin", "host context was read before consent");
    host.agent.dispatch(decision("allow", host.agent.snapshot().approval.value().id));
    check(reads == 1 && events.last.at("ok") == true && events.last.at("text") == context,
        "the provider did not receive the full approved project metadata");
    check(host.agent.snapshot().messages.back().text == "Project state: Inspected current project",
        "project metadata was displayed in chat instead of a receipt");
    events.tool("project_state", {{"path", "another"}}, "extra");
    host.session.tick();
    check(reads == 1 && events.last.at("ok") == false, "project state accepted a model-selected input");
    for (const auto& bad : {std::string("[]"), std::string("not JSON"),
            "{\"data\":\"" + std::string(65536, 'x') + "\"}"}) {
        context = bad;
        events.tool("project_state", EventBackend::Json::object(), std::to_string(reads));
        host.session.tick();
        check(events.last.at("ok") == false && events.last.at("text") != bad, "invalid host state reached the provider");
    }
    check(reads == 4, "a failed project query prevented subsequent calls");
    context.clear();
    events.tool("project_state", EventBackend::Json::object(), "failed");
    host.session.tick();
    check(events.last.at("ok") == false && events.last.dump().find("private project path") == std::string::npos,
        "a project state failure exposed host diagnostics");
}

void project_render(const fs::path& driver) {
    History history;
    AgentOptions options{history.file, driver};
    options.render_project = true;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    const auto request = [&] {
        host.agent.dispatch({"send", "Show the viewport"});
        events.tool("render_project");
        host.session.tick();
        const auto& approval = host.agent.snapshot().approval;
        check(host.agent.pending_project_render().empty() && approval && approval->name == "render_project",
            "a renderer was asked to capture before approval");
        return approval->id;
    };
    host.agent.dispatch(decision("reject", request()));
    check(host.agent.pending_project_render().empty(), "rejected render remained pending");
    host.agent.dispatch({"send", "Inspect the view"});
    const auto* render = events.schema("render_project");
    check(render && !render->at("properties").contains("overlays") && !events.schema("control_viewport"),
        "a raw renderer advertised overlays or camera controls");
    events.expect_refused(host, "control_viewport", {{"action", "fit"}}, "camera");
    events.expect_refused(host, "render_project", {{"overlays", true}}, "layers");
    events.expect_refused(host, "render_project", {{"overlays", false}}, "raw");
    events.emit({{"event", "done"}});
    host.session.tick();
    host.agent.dispatch(decision("allow", request()));
    const std::string call(host.agent.pending_project_render());
    check(!call.empty() && call != "render_project" && !host.agent.begin_tool_command(call) &&
        !host.agent.project_render_overlays() && !host.agent.pending_viewport_command(),
        "the project renderer did not receive an isolated read-only call ID");
    host.agent.complete_tool(call, true, "not an image");
    host.agent.complete_project_render("wrong", sample_png);
    check(host.agent.pending_project_render() == call && events.last.at("op") == "run",
        "an unrelated or text-only completion settled a project render");
    host.agent.complete_project_render(call, sample_png);
    host.agent.fail_project_render(call, "late");
    check(host.agent.pending_project_render().empty() && events.last.at("op") == "result" &&
        events.last.at("callId") == "render_project" && events.last.at("ok") == true &&
        events.last.at("image") == sample_png && events.last.at("text") == "Project viewport captured",
        "the viewport was not delivered exactly once as a provider image");
    events.emit({{"event", "done"}});
    host.session.tick();
    std::ifstream file(history.file, std::ios::binary);
    const std::string saved{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    file.close();
    check(saved.find("Project viewport captured") != std::string::npos && saved.find("iVBORw0KGgo") == std::string::npos &&
        agent_snapshot_json(host.agent.snapshot()).find("iVBORw0KGgo") == std::string::npos,
        "render bytes leaked into a snapshot or saved history");
    host.agent.dispatch({"send", "What next?"});
    check(events.last.dump().find("iVBORw0KGgo") == std::string::npos, "a later turn replayed the viewport");
    events.tool("render_project", {{"view", "desktop"}});
    host.session.tick();
    check(host.agent.pending_project_render().empty() && events.last.at("ok") == false,
        "the model selected an arbitrary capture target");
}

void render_interruptions(const fs::path& driver) {
    AgentOptions options{{}, driver};
    options.render_project = true;
    options.dangerous_access = AgentDangerousAccess::Enabled;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    const auto request = [&](AgentCommand prompt = {"send", "Render"}) {
        host.agent.dispatch(prompt);
        events.tool("render_project");
        host.session.tick();
        std::string id(host.agent.pending_project_render());
        check(!id.empty() && !host.agent.snapshot().approval, "automatic rendering did not reach the host");
        return id;
    };
    const auto failed = [&] {
        check(host.agent.pending_project_render().empty() && events.last.at("op") == "result" &&
            events.last.at("ok") == false && !events.last.contains("image"), "a failed render sent bytes or stayed active");
        events.emit({{"event", "done"}});
        host.session.tick();
    };
    const auto cancelled = request();
    host.agent.dispatch({"cancel"});
    const auto current = request();
    host.agent.complete_project_render(cancelled, sample_png);
    check(current != cancelled && host.agent.pending_project_render() == current,
        "a cancelled render completed a later call with the same provider ID");
    host.agent.fail_project_render(current, "Viewport unavailable");
    failed();
    const auto disconnected = request();
    events.emit({{"event", "cancelled"}});
    host.agent.complete_project_render(disconnected, sample_png);
    check(host.agent.snapshot().phase == "cancelled" && host.agent.pending_project_render().empty() &&
        events.last.at("op") == "run", "a queued cancellation lost to a late viewport image");

    const auto stale = request();
    const auto sample = host.add_by_user();
    check(host.agent.pending_project_render().empty(), "host was asked to capture a different document");
    host.agent.complete_project_render(stale, sample_png);
    host.session.tick();
    failed();
    host.session.selection().select(sample);
    request();
    host.session.selection().clear();
    host.session.tick();
    failed();
    for (const auto* invalid : {"file:///viewport.png", "data:image/png;base64,SGVsbG8=",
            "data:image/jpeg;base64,/9j/AB=="}) {
        host.agent.complete_project_render(request(), invalid);
        failed();
    }

    AgentCommand attached{"send", "Compare images"};
    attached.images.assign(3, sample_png);
    host.agent.complete_project_render(request(attached), sample_png);
    check(events.last.at("ok") == true, "the fourth image in a turn was refused");
    events.tool("render_project", EventBackend::Json::object(), "fifth");
    host.session.tick();
    failed();

    // A valid JPEG prefix and whole base64 triples just under the per-turn cap, plus one attached image.
    attached.images.resize(1);
    std::string large = "data:image/jpeg;base64,/9j/";
    large.append((8 * 1024 * 1024 / 3 - 1) * 4, 'A');
    host.agent.complete_project_render(request(attached), std::move(large));
    failed();
}

void render_overlays(const fs::path& driver) {
    AgentOptions options{{}, driver};
    options.document_tools = false;
    options.render_project = true;
    options.render_overlays = true;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    host.agent.dispatch({"send", "Compare the marked and original images"});
    const auto* render = events.schema("render_project");
    check(render && render->at("properties").at("overlays").at("type") == "boolean",
        "the provider could not discover how to request an unmarked image");
    events.expect_refused(host, "render_project", {{"overlays", 1}}, "number");
    events.expect_refused(host, "render_project", {{"overlays", "false"}}, "string");
    events.expect_refused(host, "render_project", {{"overlays", nullptr}}, "null");
    events.expect_refused(host, "render_project", {{"overlays", true}, {"labels", true}}, "extra");

    const auto request = [&](const EventBackend::Json& args, std::string_view id, bool overlays) {
        events.tool("render_project", args, id);
        host.session.tick();
        const auto& approval = host.agent.snapshot().approval.value();
        check(approval.name == "render_project" && nlohmann::json::parse(approval.arguments) == args &&
            !host.agent.project_render_overlays() && host.agent.pending_project_render().empty(),
            "the render mode was misrepresented or exposed before approval");
        host.agent.dispatch(decision("approve", approval.id));
        const std::string call(host.agent.pending_project_render());
        check(!call.empty() && host.agent.project_render_overlays() == overlays,
            "the renderer received the wrong capture mode");
        host.agent.complete_viewport_command(call, "{}");
        check(host.agent.pending_project_render() == call, "a camera reply settled a capture");
        return call;
    };
    for (const bool overlays : {true, false}) {
        const auto* id = overlays ? "marked" : "raw";
        host.agent.complete_project_render(request({{"overlays", overlays}}, id, overlays), sample_png);
        check(events.last.at("callId") == id && events.last.at("ok") == true && events.last.at("image") == sample_png &&
            !host.agent.project_render_overlays(), "an explicit capture mode leaked into the next operation");
        check(events.last.at("text") == "Project viewport captured" && host.agent.snapshot().messages.back().text ==
            (overlays ? "Render project: Captured with overlays" : "Render project: Captured without overlays"),
            "capture receipts lost the approved mode or replaced the provider result");
    }
    const auto stale = request(EventBackend::Json::object(), "default", true);
    host.add_by_user();
    check(!host.agent.project_render_overlays(), "an invalidated render still requested overlays");
    host.agent.complete_project_render(stale, sample_png);
    check(events.last.at("callId") == "default" && events.last.at("ok") == false && !events.last.contains("image"),
        "a stale annotated image reached the provider");
}

void viewport_control(const fs::path& driver) {
    AgentOptions options{{}, driver};
    options.document_tools = false;
    options.viewport = AgentViewportKind::Image2D;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    const auto& state = host.agent.snapshot();
    const auto& tool = host.tool("control_viewport");
    check(tool.source == "builtin" && tool.effective == "ask", "camera control bypassed ordinary built-in consent");
    host.session.selection().select(host.add_by_user());
    const EventBackend::Json frame{{"action", "frame"}, {"x", 1.5}, {"y", 8}, {"width", 30}, {"height", 25}};
    const auto request = [&] {
        host.agent.dispatch({"send", "Frame a region"});
        events.tool("control_viewport", frame, "region");
        host.session.tick();
        check(!host.agent.pending_viewport_command() && state.approval && state.approval->name == "control_viewport" &&
            nlohmann::json::parse(state.approval->arguments) == frame, "camera moved before an accurate preview");
        return state.approval->id;
    };
    host.agent.dispatch(decision("reject", request()));
    check(!host.agent.pending_viewport_command() && events.last.at("op") == "cancel",
        "a rejected camera operation survived its turn");
    const auto stale = request();
    host.session.selection().clear();
    host.agent.dispatch(decision("allow", stale));
    check(!host.agent.pending_viewport_command() && events.last.at("ok") == false && tool.effective == "ask",
        "a stale camera approval moved the view or granted future access");
    events.emit({{"event", "done"}});
    host.session.tick();

    const auto revision = host.session.document().revision();
    const auto undo = host.session.undo().state();
    host.agent.dispatch(decision("allow", request()));
    const auto call = host.viewport_call();
    const auto* command = host.agent.pending_viewport_command();
    check(call != "region" && command->action == "frame" && command->x == 1.5 && command->y == 8 &&
        command->width == 30 && command->height == 25 && !host.agent.begin_tool_command(call) &&
        !host.agent.tool_context_current(call) && host.agent.pending_project_render().empty(),
        "camera arguments, call identity or edit authority were not isolated");
    host.expect_invalid({"send", "Interrupt"});
    host.expect_invalid(permission(tool.id, "deny"));
    host.agent.complete_tool(call, true, "{}");
    host.agent.complete_project_render(call, sample_png);
    host.agent.complete_viewport_command("region", "{}");
    check(host.viewport_call() == call && events.last.at("op") == "run", "an unrelated completion moved the camera");
    const auto* camera = R"({"center":[16.5,20.5],"zoom":2})";
    host.agent.complete_viewport_command(call, camera);
    host.agent.fail_viewport_command(call, "late");
    check(!host.agent.pending_viewport_command() && events.last.at("op") == "result" &&
        events.last.at("callId") == "region" && events.last.at("ok") == true && !events.last.contains("image") &&
        nlohmann::json::parse(events.last.at("text").get_ref<const std::string&>()) == nlohmann::json::parse(camera),
        "approved camera state was lost or replaced by a duplicate completion");
    check(state.messages.back().text == "Control viewport: Framed region",
        "the navigation receipt showed camera state instead of the approved action");

    events.tool("control_viewport", {{"action", "zoom"}, {"factor", 0.5}}, "zoom");
    host.session.tick();
    const auto zoom = host.viewport_call();
    check(!state.approval && host.agent.pending_viewport_command()->factor == 0.5,
        "a camera session grant failed to deliver the next zoom");
    host.agent.fail_viewport_command(zoom, "View closed");
    check(events.last.at("callId") == "zoom" && events.last.at("ok") == false && events.last.at("text") == "View closed",
        "a host camera failure was not returned to the provider");
    check(state.messages.back().text == "Control viewport: View closed", "a failed movement got a success receipt");
    events.emit({{"event", "done"}});
    host.session.tick();
    check(!state.can_undo && host.session.undo().state() == undo && host.session.document().revision() == revision,
        "camera control created an edit or took ownership of a user undo step");
    host.expect_invalid({"undo"});
}

void viewport_arguments(const fs::path& driver) {
    for (const auto kind : {AgentViewportKind::Image2D, AgentViewportKind::Scene3D}) {
        AgentOptions options{{}, driver};
        options.viewport = kind;
        options.document_tools = false;
        Host host(std::move(options));
        auto& events = use_event_backend(host);
        host.agent.dispatch({"send", "Move the camera"});
        check(events.schema("control_viewport") && !events.schema("render_project"),
            "the provider could not discover camera controls independently of image capture");
        events.expect_refused(host, "render_project", EventBackend::Json::object(), "capture");
        const auto refuse = [&](std::string_view id, EventBackend::Json args) {
            events.expect_refused(host, "control_viewport", std::move(args), id);
        };
        refuse("empty", EventBackend::Json::object());
        refuse("unknown", {{"action", "rotate"}});
        refuse("extra", {{"action", "fit"}, {"target", "desktop"}});
        refuse("missing", {{"action", "pan"}, {"x", 4}});
        refuse("mixed", {{"action", "pan"}, {"x", 4}, {"y", 2}, {"factor", 3}});
        refuse("boolean", {{"action", "pan"}, {"x", true}, {"y", 1}});
        refuse("overflow", {{"action", "pan"}, {"x", 1e300}, {"y", 1}});
        refuse("string", {{"action", "zoom"}, {"factor", "2"}});
        refuse("small", {{"action", "zoom"}, {"factor", 0.009}});
        refuse("large", {{"action", "zoom"}, {"factor", 101}});
        const bool image = kind == AgentViewportKind::Image2D;
        if (image) {
            refuse("orbit", {{"action", "orbit"}, {"x", 5}, {"y", 6}});
            refuse("flat", {{"action", "frame"}, {"x", 5}, {"y", 6}, {"width", 0}, {"height", 5}});
            refuse("partial", {{"action", "frame"}, {"x", 5}, {"y", 6}, {"width", 4}});
        } else {
            refuse("center", {{"action", "center"}, {"x", 5}, {"y", 6}});
            refuse("frame", {{"action", "frame"}, {"x", 5}, {"y", 6}, {"width", 4}, {"height", 5}});
        }

        const auto* action = image ? "center" : "orbit";
        events.tool("control_viewport", {{"action", action}, {"x", 5.5}, {"y", -2}});
        host.session.tick();
        host.agent.dispatch(decision("allow", host.agent.snapshot().approval.value().id));
        const auto call = host.viewport_call();
        const auto* command = host.agent.pending_viewport_command();
        check(command->action == action && command->x == 5.5 && command->y == -2,
            "a mode-specific camera request lost its signed coordinates");
        host.agent.complete_viewport_command(call, R"({"target":[5.5,-2]})");
        check(events.last.at("ok") == true, "valid camera state was refused");
        check(host.agent.snapshot().messages.back().text ==
            (image ? "Control viewport: Centered view" : "Control viewport: Orbited"),
            "the same camera metadata hid which navigation action succeeded");
        int index = 0;
        for (const auto& invalid : {std::string("[]"), std::string("not JSON"),
                "{\"data\":\"" + std::string(65536, 'x') + "\"}"}) {
            const auto id = std::to_string(++index);
            events.tool("control_viewport", {{"action", "fit"}}, id);
            host.session.tick();
            host.agent.complete_viewport_command(host.viewport_call(), invalid);
            check(events.last.at("callId") == id && events.last.at("ok") == false && events.last.at("text") != invalid,
                "invalid host camera metadata reached the provider");
        }
    }
}

void viewport_interruptions(const fs::path& driver) {
    AgentOptions options{{}, driver};
    options.viewport = AgentViewportKind::Scene3D;
    options.dangerous_access = AgentDangerousAccess::Enabled;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    const auto request = [&] {
        host.agent.dispatch({"send", "Pan the scene"});
        events.tool("control_viewport", {{"action", "pan"}, {"x", -10}, {"y", 4.5}});
        host.session.tick();
        const auto* command = host.agent.pending_viewport_command();
        check(command && command->action == "pan" && command->x == -10 && command->y == 4.5,
            "automatic camera access failed to deliver a signed pan");
        return command->call_id;
    };
    const auto cancelled = request();
    host.agent.dispatch({"cancel"});
    const auto current = request();
    host.agent.complete_viewport_command(cancelled, R"({"zoom":5})");
    check(current != cancelled && host.viewport_call() == current,
        "a cancelled camera reply settled a reused provider ID");
    events.emit({{"event", "cancelled"}});
    host.agent.complete_viewport_command(current, R"({"zoom":2})");
    check(host.agent.snapshot().phase == "cancelled" && !host.agent.pending_viewport_command() &&
        events.last.at("op") == "run", "a camera completion outran a queued provider cancellation");

    const auto stale = request();
    const auto sample = host.add_by_user();
    check(!host.agent.pending_viewport_command(), "a camera operation targeted a different document");
    host.agent.complete_viewport_command(stale, R"({"zoom":3})");
    check(events.last.at("callId") == "control_viewport" && events.last.at("ok") == false,
        "a stale camera reply reached the provider as current");
    events.tool("add_cube", {{"name", "Marker"}});
    host.session.tick();
    check(events.last.at("callId") == "add_cube" && events.last.at("ok") == false && host.session.document().size() == 1,
        "camera completion advanced the document edit baseline");
    events.emit({{"event", "done"}});
    host.session.tick();

    host.session.selection().select(sample);
    request();
    host.session.selection().clear();
    check(!host.agent.pending_viewport_command(), "a camera operation followed a changed selection");
    host.session.tick();
    check(events.last.at("op") == "result" && events.last.at("ok") == false,
        "an invalidated camera command kept waiting for the host");
}

void viewport_timeout(const fs::path& driver) {
    AgentOptions options{{}, driver, {}, 1ms};
    options.viewport = AgentViewportKind::Image2D;
    Host host(std::move(options));
    auto& events = use_event_backend(host);
    host.agent.dispatch({"send", "Fit the image"});
    events.tool("control_viewport", {{"action", "fit"}});
    host.session.tick();
    host.agent.dispatch(decision("approve", host.agent.snapshot().approval.value().id));
    host.until([&](const AgentSnapshot&) { return events.last.at("op") == "result"; });
    check(!host.agent.pending_viewport_command() && events.last.at("ok") == false &&
        events.last.at("callId") == "control_viewport", "a camera timeout did not retire the authorized command");
}

void image_attachments() {
    History files;
    const auto image = files.directory / "attachment.png";
    const auto reject = [](const fs::path& path) {
        try {
            read_agent_image(path);
        } catch (const std::invalid_argument&) {
            return;
        }
        throw std::runtime_error("Accepted an invalid image attachment");
    };
    reject(files.directory);
    std::ofstream(image, std::ios::binary) << "\xff\xd8";
    reject(image);
    std::ofstream(image, std::ios::binary) << "\x89PNG\r\n\x1a!";
    reject(image);
    std::ofstream(image, std::ios::binary) << "\x89PNG\r\n\x1a\n";
    check(read_agent_image(image) == "data:image/png;base64,iVBORw0KGgo=", "wrong PNG encoding or padding");
    check(encode_agent_image("\x89PNG\r\n\x1a\n") == "data:image/png;base64,iVBORw0KGgo=" &&
        encode_agent_image(std::string_view("\xff\xd8\xff\0\1", 5)) == "data:image/jpeg;base64,/9j/AAE=",
        "in-memory image encoding lost binary data or selected the wrong MIME type");
    const auto reject_bytes = [](std::string_view bytes) {
        try {
            encode_agent_image(bytes);
        } catch (const std::invalid_argument&) {
            return;
        }
        throw std::runtime_error("Accepted invalid render bytes");
    };
    reject_bytes("\x89PNG\r\n\x1a!");
    reject_bytes("\xff\xd8");
    std::string oversized(8 * 1024 * 1024 + 1, '\0');
    oversized.replace(0, 3, "\xff\xd8\xff");
    reject_bytes(oversized);

    // A JPEG in a misnamed file with one byte in the final block must have padding only at the end.
    std::ofstream(image, std::ios::binary) << "\xff\xd8\xff" << std::string(4095 * 3, '\0') << '\x01';
    check(read_agent_image(image) == "data:image/jpeg;base64,/9j/" + std::string(4095 * 4, 'A') + "AQ==",
        "wrong JPEG type or encoding across a block boundary");
    fs::resize_file(image, 8 * 1024 * 1024 + 1);
    reject(image);
}

void private_branch_history(const fs::path& driver) {
    History history;
    std::string original, branch;
    AgentCommand select;
    select.op = "switch";
    {
        Host host(driver, history.file);
        host.session.selection().select(host.add_by_user());
        AgentCommand prompt{"send", "Dimensions?"};
        prompt.images = {"file:///private.png"};
        host.expect_invalid(prompt);
        prompt.images = {"data:image/png;base64,SGVsbG8="};
        host.expect_invalid(prompt);
        prompt.images = {sample_png};
        host.agent.dispatch(prompt);
        check(agent_snapshot_json(host.agent.snapshot()).find("iVBORw0KGgo") == std::string::npos,
            "live snapshot exposed image bytes");
        check(host.answer() == "1 x 1", "wrong image dimensions");
        original = host.agent.snapshot().conversation;
        host.agent.dispatch({"branch"});
        branch = host.agent.snapshot().conversation;
        check(branch != original, "branch reused original conversation");
        AgentCommand follow_up{"send", "Double the width"};
        follow_up.selection = true;
        host.agent.dispatch(follow_up);
        check(host.answer() == "2 x 1", "follow-up lost branch context");
        select.conversation = original;
        host.agent.dispatch(select);
        const auto& messages = host.agent.snapshot().messages;
        check(messages.size() == 2 && messages.back().text == "1 x 1", "branch changed the original");
    }
    std::ifstream file(history.file, std::ios::binary);
    const std::string saved{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(!saved.empty() && saved.find("iVBORw0KGgo") == std::string::npos, "saved history missing or exposed image bytes");
    file.close();
    Host restored(driver, history.file);
    select.conversation = branch;
    restored.agent.dispatch(select);
    const auto& messages = restored.agent.snapshot().messages;
    check(messages.size() == 4 && messages.front().images == 1 && messages.back().text == "2 x 1",
        "reopened branch lost its transcript or image count");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    const auto driver = fs::absolute(argv[1]);
    return run_cases("agent_test.cpp", {
        {"offline commands", [&] { offline_commands(driver); }},
        {"permission wire", permission_wire},
        {"tool access", [&] { tool_access(driver); }},
        {"host tool policy", [&] { host_tool_policy(driver); }},
        {"dangerous access", [&] { dangerous_access(driver); }},
        {"session grant", [&] { session_grant(driver); }},
        {"mandatory review", [&] { always_ask(driver); }},
        {"host selection", [&] { host_selection(driver); }},
        {"invalid host selection", [&] { invalid_host_selection(driver); }},
        {"stale approval", [&] { stale_approval(driver); }},
        {"terminated approval", [&] { terminated_approval(driver); }},
        {"terminated automatic calls", [&] { terminated_automatic_calls(driver); }},
        {"control history", [&] { control_history(driver); }},
        {"callback recovery", [&] { callback_recovery(driver); }},
        {"deferred registration", [&] { deferred_registration(driver); }},
        {"deferred approval", [&] { deferred_approval(driver); }},
        {"deferred owner edits", [&] { deferred_owner_edits(driver, false); }},
        {"automatic owner edits", [&] { deferred_owner_edits(driver, true); }},
        {"deferred interruptions", [&] { deferred_interruptions(driver); }},
        {"deferred timeout", [&] { deferred_timeout(driver); }},
        {"callback unload", [&] { callback_unload(driver); }},
        {"undo only own edit", [&] { undo_only_own_edit(driver); }},
        {"cancel processing", [&] { cancel_processing(driver); }},
        {"project state", [&] { project_state(driver); }},
        {"custom project state", [&] { custom_project_state(driver); }},
        {"project render", [&] { project_render(driver); }},
        {"render interruptions", [&] { render_interruptions(driver); }},
        {"render overlays", [&] { render_overlays(driver); }},
        {"viewport control", [&] { viewport_control(driver); }},
        {"viewport arguments", [&] { viewport_arguments(driver); }},
        {"viewport interruptions", [&] { viewport_interruptions(driver); }},
        {"viewport timeout", [&] { viewport_timeout(driver); }},
        {"image attachments", image_attachments},
        {"private branch history", [&] { private_branch_history(driver); }},
    });
}
