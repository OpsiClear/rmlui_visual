#pragma once

#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/operators.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

class Session;

// The provider sees the description and JSON schema before approval. Supply exactly one callback:
// execute runs on the session thread; work must be independent of the session and its document.
// Both validate the JSON arguments and return text for the provider or throw on refusal.
struct AgentTool {
    std::string name, description, schema;
    bool approval = true;
    std::function<std::string(std::string_view)> execute;
    std::function<std::string(std::string_view, JobProgress&)> work;
    bool always_ask = false;   // Require review even when the host permits skipping ordinary approvals.
    std::string source = "host";   // Set by the host adapter, never by the schema.
    bool no_session_grant = false;   // No per-tool grant; only explicit dangerous access may skip review.
    // The callback only observes state. It neither opens an assistant undo group nor owns edits.
    bool read_only = false;
};

// Bind one existing command, never an ID chosen by the provider. The session must outlive the tool.
// Both helpers ask by default. Use the action helper for commands that need no further input.
AgentTool agent_action_tool(Session& session, std::string_view action_id, std::string_view name,
    std::string_view description, const ActionContext& context = {});
// Supply schema and decode together, or omit both for an empty argument object. The decoder must
// reject unexpected arguments and map only inputs the host intends to expose to the operator.
AgentTool agent_operator_tool(Session& session, std::string_view operator_id, std::string_view name,
    std::string_view description, std::string_view schema = {},
    std::function<OperatorParams(std::string_view)> decode = {}, const ActionContext& context = {});

std::vector<AgentTool> default_agent_tools(Session& session);
// On the session thread, summarize revision, undo state, selection and timeline, with up to 64
// outliner-visible objects. Omit paths, names, arbitrary properties and nonportable identifiers.
std::string agent_project_state(const Session& session);
// Bounded metadata for the selected objects only. Attach only on the user's explicit request.
std::string agent_selection_context(const Session& session);
// Encode an in-memory PNG or JPEG (at most 8 MiB) for a project render or attachment. Safe on a worker.
std::string encode_agent_image(std::string_view bytes);
// Read a PNG or JPEG of at most 8 MiB as an inline data URL for AgentCommand::images. Safe on a worker.
std::string read_agent_image(const std::filesystem::path& path);

} // namespace rmlui_visual
