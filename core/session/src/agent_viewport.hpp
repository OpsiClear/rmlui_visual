#pragma once

#include <rmlui_visual/agent_viewport.hpp>

#include <nlohmann/json_fwd.hpp>

namespace rmlui_visual::detail {

std::string agent_viewport_schema(AgentViewportKind kind);
std::string agent_viewport_description(AgentViewportKind kind);
AgentViewportCommand parse_agent_viewport_command(AgentViewportKind kind, const nlohmann::json& args);

} // namespace rmlui_visual::detail
