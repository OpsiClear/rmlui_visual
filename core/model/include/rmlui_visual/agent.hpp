#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual {

inline constexpr const char* agent_view = "workbench.agent";

struct AgentMessage {
    std::string role, text;
    int images = 0;
};

struct AgentConversation {
    std::string id, title;
};

struct AgentApproval {
    std::string id, name, arguments;
};

struct AgentProvider {
    std::string id, label;
    bool login = true;
};

// The ID belongs to this registration, not its name. Rules live only in this assistant session.
struct AgentToolInfo {
    std::string id, name, description, source, rule, effective;
    bool always_ask = false;   // No individual session grant. Check effective for the current review requirement.
};

// An attachment's bytes are input to one turn only, never part of replay or history.
struct AgentSnapshot {
    std::uint64_t revision = 0;
    std::string conversation, provider = "codex", model, phase = "idle", status, account;
    bool connected = false, can_undo = false;
    std::vector<std::string> models;
    std::vector<AgentConversation> conversations;
    std::vector<AgentMessage> messages;
    std::optional<AgentApproval> approval;
    std::vector<AgentProvider> providers;
    std::string access = "standard";
    std::vector<AgentToolInfo> tools;
    bool dangerous_available = false;
};

struct AgentCommand {
    std::string op, text, provider, model, conversation, approval;
    bool selection = false;
    std::vector<std::string> images;
    std::string access, tool, rule;   // permission targets AgentToolInfo::id.
};

} // namespace rmlui_visual
