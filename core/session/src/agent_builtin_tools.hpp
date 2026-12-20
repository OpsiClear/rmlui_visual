#pragma once

#include <rmlui_visual/agent_actions.hpp>

namespace rmlui_visual::detail {

inline constexpr auto empty_agent_schema = R"({"type":"object","properties":{},"required":[],"additionalProperties":false})";

std::vector<AgentTool> builtin_agent_tools(Session& session, bool document_tools, AgentActionCatalog* commands = nullptr,
    std::function<bool(const ActionPresentation&)> command_filter = {}, std::function<std::string()> project_state = {});

} // namespace rmlui_visual::detail
