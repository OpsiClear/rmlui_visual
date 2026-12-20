#include <rmlui_visual/agent_action_router.hpp>

#include <rmlui_visual/agent_actions.hpp>
#include <rmlui_visual/agent_session.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace rmlui_visual {

struct AgentActionRouter::State : std::enable_shared_from_this<State> {
    struct Registration {
        std::string name;
        bool invoke;
    };
    struct Request {
        std::string call, arguments;
        bool invoke;
    };

    AgentSession& agent;
    AgentActionCatalog catalog;
    ActionContext listed_editor;
    std::uint64_t listed_turn = 0;
    std::optional<Request> pending;
    std::weak_ptr<Registration> list, run;

    explicit State(AgentSession& owner) : agent(owner) {}

    ~State() {
        // The registered callback alone owns this token. If the host reused the name,
        // leave its replacement alone, including on partial construction failure.
        if (const auto tool = list.lock()) agent.unregister_tool(tool->name);
        if (const auto tool = run.lock()) agent.unregister_tool(tool->name);
    }

    std::weak_ptr<Registration> attach(AgentTool definition, bool invoke) {
        auto tool = std::make_shared<Registration>(Registration{definition.name, invoke});
        const auto owner = weak_from_this();
        agent.register_deferred_tool(std::move(definition),
            [owner, tool](std::string_view call, std::string_view arguments) {
                if (const auto state = owner.lock())
                    state->pending = Request{std::string(call), std::string(arguments), tool->invoke};
            },
            [owner](std::string_view call) {
                if (const auto state = owner.lock(); state && state->pending && state->pending->call == call)
                    state->pending.reset();
            });
        return tool;
    }
};

AgentActionRouter::AgentActionRouter(AgentSession& agent) : state_(std::make_shared<State>(agent)) {
    state_->list = state_->attach(AgentActionCatalog::list_tool(), false);
    state_->run = state_->attach(AgentActionCatalog::run_tool(), true);
}

AgentActionRouter::~AgentActionRouter() = default;

void AgentActionRouter::begin_turn() {
    const auto& phase = state_->agent.snapshot().phase;
    if (phase == "running" || phase == "approval")
        throw std::invalid_argument("Stop the current assistant request first");
    state_->catalog.clear();
    state_->listed_editor = {};
    state_->listed_turn = 0;
}

bool AgentActionRouter::pending() const { return state_->pending.has_value(); }

bool AgentActionRouter::pump(const ActionRegistry& actions, const ActionContext& editor, OperatorRegistry* operators,
        const std::function<bool(const ActionPresentation&)>& include, std::string_view blocked) {
    if (!pending()) return false;
    const auto state = state_;
    auto& agent = state->agent;
    // Cancellation, transport failure and expiry queued since approval win over invocation.
    agent.poll();
    if (!state->pending) return false;
    auto request = std::move(*state->pending);
    state->pending.reset();
    if (request.invoke && (editor != state->listed_editor || state->listed_turn != agent.turn_id())) {
        state->catalog.clear();
        state->listed_editor = {};
        state->listed_turn = 0;
        if (blocked.empty()) blocked = "List commands again in the current editor";
    }
    if (!blocked.empty()) {
        agent.complete_tool(request.call, false, std::string(blocked));
        return false;
    }
    const bool current = request.invoke ? agent.begin_tool_command(request.call) : agent.tool_context_current(request.call);
    if (!current) {
        agent.complete_tool(request.call, false, "The document, selection or command request changed");
        return false;
    }

    // Keep the owner bracket balanced even if a host callback unwinds through the router.
    struct Reply {
        AgentSession& agent;
        const State::Request& request;
        bool ok = false;
        std::string text{};
        ~Reply() {
            if (request.invoke) agent.end_tool_command(request.call);
            agent.complete_tool(request.call, ok, std::move(text));
        }
    } reply{agent, request};
    try {
        const auto allowed = [&](const ActionPresentation& action) {
            return agent.allows_command(action) && (!include || include(action));
        };
        if (request.invoke) reply.text = state->catalog.invoke(actions, request.arguments, operators, allowed);
        else {
            reply.text = state->catalog.list(actions, request.arguments, editor, operators, allowed);
            state->listed_editor = editor;
            state->listed_turn = agent.turn_id();
        }
        reply.ok = true;
    } catch (const std::invalid_argument&) {
        reply.text = "Invalid command arguments";
    } catch (const std::exception&) {
        // Controller exceptions can include private filenames or document data.
        reply.text = request.invoke ? "Command unavailable or disabled; list commands again" : "Cannot list commands";
    }
    return reply.ok && request.invoke;
}

} // namespace rmlui_visual
