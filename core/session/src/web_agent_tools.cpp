#include <rmlui_visual/session.hpp>

#include "agent_history.hpp"

#include <rmlui_visual/protocol_contract.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using SendAgentTool = std::function<void(std::uint64_t, std::string_view)>;

struct Registration {
    std::uint64_t client;
    std::string id, name;
};

class WebAgentTools : public std::enable_shared_from_this<WebAgentTools> {
public:
    WebAgentTools(AgentSession& agent, SendAgentTool send) : agent_(agent), send_(std::move(send)) {}
    ~WebAgentTools() { disconnect(); }

    void disconnect(std::optional<std::uint64_t> client = {}) {
        for (const auto& entry : registrations_) {
            const auto tool = entry.lock();
            if (tool && (!client || tool->client == *client)) agent_.unregister_tool(tool->name);
        }
    }

    void command(std::uint64_t client, bool begin) {
        // Close the original scope even if the command interrupted its call or re-entered dispatch.
        if (!command_.empty()) {
            agent_.end_tool_command(command_);
            command_.clear();
        }
        if (!begin) return;
        const auto owner = active_.lock();
        if (owner && owner->client == client && agent_.begin_tool_command(call_)) command_ = call_;
    }

    void receive(std::uint64_t client, std::string_view source) {
        static constexpr int max_tool_json_depth = 64;
        struct DepthExceeded {};
        const Json::parser_callback_t depth_guard = [](int depth, Json::parse_event_t, Json&) {
            if (depth > max_tool_json_depth) throw DepthExceeded{};
            return true;
        };
        Json message;
        try {
            message = Json::parse(source, depth_guard, true);
        } catch (const DepthExceeded&) {
            return;
        } catch (const Json::exception&) {
            return;
        }
        if (!message.is_object()) return;
        if (!message.contains("op") || !message.contains("id")) return;
        const auto& op = message["op"];
        const auto* key = message["id"].get_ptr<const std::string*>();
        const std::string_view id = key && key->size() <= 64 ? std::string_view(*key) : "";
        if (op == "result") {
            const auto owner = active_.lock();
            if (!owner || owner->client != client || owner->id != id || message["callId"] != call_) return;
            active_.reset();
            auto call = std::exchange(call_, {});
            auto* text = message["text"].get_ptr<std::string*>();
            if (!text || !message["ok"].is_boolean() || message.size() != 6)
                agent_.complete_tool(call, false, "Invalid assistant tool result");
            else agent_.complete_tool(call, message["ok"].get<bool>(), std::move(*text));
            return;
        }
        const bool remove = op == "unregister";
        if (!remove && op != "register") return;
        const auto reply = [&](std::string_view error) {
            send_(client, Json{{"type", protocol::msg_agent_tool}, {"op", remove ? "unregistered" : "registered"},
                {"id", id}, {"ok", error.empty()}, {"text", error}}.dump());
        };
        if (!detail::valid_agent_id(id) || id.find('.') != std::string_view::npos)
            return reply("Invalid assistant tool ID");
        if (message.size() != (remove ? 3 : 7)) return reply("Invalid assistant tool request");
        const auto tool = find(client, id);
        try {
            if (remove) {
                if (tool) agent_.unregister_tool(tool->name);
            } else {
                if (tool) return reply("Assistant tool ID already registered");
                const auto take = [&](const char* field) { return std::move(message.at(field).get_ref<std::string&>()); };
                add(client, id, {take("name"), take("description"), take("schema"), message.at("approval").get<bool>()});
            }
        } catch (const Json::exception&) {
            return reply("Invalid assistant tool request");
        } catch (const std::invalid_argument& error) {
            return reply(error.what());
        }
        reply("");
    }

private:
    AgentSession& agent_;
    SendAgentTool send_;
    // The catalog callbacks own each registration. If the host removes one directly, a later disconnect
    // must never unregister a different tool that has since taken the same name.
    std::vector<std::weak_ptr<Registration>> registrations_;
    std::weak_ptr<Registration> active_;
    std::string call_, command_;

    std::shared_ptr<Registration> find(std::uint64_t client, std::string_view id) const {
        for (const auto& entry : registrations_) {
            auto tool = entry.lock();
            if (tool && tool->client == client && tool->id == id) return tool;
        }
        return {};
    }

    void add(std::uint64_t client, std::string_view id, AgentTool definition) {
        registrations_.erase(std::remove_if(registrations_.begin(), registrations_.end(),
            [](const auto& entry) { return entry.expired(); }), registrations_.end());
        auto tool = std::make_shared<Registration>(Registration{client, std::string(id), definition.name});
        const auto notify = [owner = weak_from_this(), tool](std::string_view call,
                std::optional<std::string_view> arguments) {
            const auto channel = owner.lock();
            if (!channel) return;
            Json message{{"type", protocol::msg_agent_tool}, {"op", arguments ? "call" : "cancel"},
                {"id", tool->id}, {"callId", call}};
            if (arguments) {
                channel->active_ = tool;
                channel->call_ = call;
                message["arguments"] = *arguments;
            } else {
                channel->active_.reset();
                channel->call_.clear();
            }
            channel->send_(tool->client, message.dump());
        };
        definition.source = "remote";
        agent_.register_deferred_tool(std::move(definition), notify,
            [notify](std::string_view call) { notify(call, std::nullopt); });
        registrations_.emplace_back(tool);
    }
};

} // namespace

void attach_web_agent_tools(WebBridgeHost& host, AgentSession& agent, SendAgentTool send) {
    auto tools = std::make_shared<WebAgentTools>(agent, std::move(send));
    host.on_agent_tool = [tools](std::uint64_t client, std::string_view message) { tools->receive(client, message); };
    host.on_disconnect = [tools](std::uint64_t client) { tools->disconnect(client); };
    host.on_client_command = [tools](std::uint64_t client, bool begin) { tools->command(client, begin); };
}

} // namespace rmlui_visual
