#pragma once

#include <rmlui_visual/agent_tools.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// One catalog per assistant, on the action registry's thread. Only the latest page can be invoked.
// Clear it between turns and when changing surfaces. Supply the host's context and eligibility policy,
// never fields from the provider. A successful action invocation need not have completed a job.
class AgentActionCatalog {
    struct Command {
        ActionTarget target;
        bool parameterized;
    };
    const ActionRegistry* actions_ = nullptr;
    const OperatorRegistry* operators_ = nullptr;
    std::vector<Command> commands_;

public:
    // Definitions only: bind execute or register as deferred tools on the owning host.
    static AgentTool list_tool();
    static AgentTool run_tool();

    void clear();
    std::string list(const ActionRegistry& actions, std::string_view arguments, const ActionContext& context = {},
        const OperatorRegistry* operators = nullptr,
        const std::function<bool(const ActionPresentation&)>& include = {});
    std::string invoke(const ActionRegistry& actions, std::string_view arguments, OperatorRegistry* operators = nullptr,
        const std::function<bool(const ActionPresentation&)>& include = {});
};

} // namespace rmlui_visual
