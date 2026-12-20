#pragma once

#include <rmlui_visual/agent.hpp>

#include <nlohmann/json_fwd.hpp>

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual::detail {

inline constexpr std::size_t agent_prompt_bytes = 64 * 1024;
inline constexpr std::size_t agent_reply_bytes = 256 * 1024;
inline constexpr std::size_t agent_tool_preview_bytes = 4096;
inline constexpr int agent_image_count = 4;

std::string agent_id();
bool valid_agent_id(std::string_view id);
bool valid_agent_model(std::string_view model);
std::string_view agent_prefix(std::string_view text, std::size_t limit);
std::string agent_line(std::string_view text, std::size_t limit = 512);
nlohmann::json agent_messages_json(const std::vector<AgentMessage>& messages);

// The active conversation lives in the snapshot, not in a second copy of the streaming transcript.
class AgentHistory {
public:
    AgentHistory(AgentSnapshot& state, std::filesystem::path path);
    void create(bool branch);
    void select(const std::string& id);
    void append(AgentMessage message);
    void delta(std::string&& text);
    void save();

private:
    AgentSnapshot& state_;
    std::filesystem::path path_;
    std::string saved_digest_;   // Empty until a history file has been loaded or saved.
    std::map<std::string, std::vector<AgentMessage>> inactive_;
    std::size_t active_bytes_ = 0;

    bool load();
    void trim();
};

} // namespace rmlui_visual::detail
