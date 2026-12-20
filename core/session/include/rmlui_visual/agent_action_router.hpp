#pragma once

#include <rmlui_visual/actions.hpp>

#include <functional>
#include <memory>
#include <string_view>

namespace rmlui_visual {

class AgentSession;
class OperatorRegistry;

// For hosts whose action registry is usable only inside a live UI frame. Set
// AgentOptions::document_tools to false instead of installing the built-in command pair.
// Construct, drive and destroy on the session thread, before the AgentSession is destroyed.
// Destruction unregisters the router's own tools and cancels any outstanding request.
class AgentActionRouter {
    struct State;
    std::shared_ptr<State> state_;

public:
    explicit AgentActionRouter(AgentSession& agent);
    ~AgentActionRouter();
    AgentActionRouter(const AgentActionRouter&) = delete;
    AgentActionRouter& operator=(const AgentActionRouter&) = delete;

    // Call immediately before each idle send. Keep the sending surface and domain target
    // for the entire turn; an approval may arrive from another client.
    void begin_turn();
    bool pending() const;

    // Pump only in the originating frame, after rechecking the host's editor and selection.
    // A nonempty, provider-safe blocked reason refuses the call without touching the registry.
    // The frame filter can only narrow host policy. Return true for a successful invocation,
    // not for discovery, refusal, or completion of work launched by an action.
    bool pump(const ActionRegistry& actions, const ActionContext& editor = {}, OperatorRegistry* operators = nullptr,
        const std::function<bool(const ActionPresentation&)>& include = {}, std::string_view blocked = {});
};

} // namespace rmlui_visual
