#pragma once

#include <rmlui_visual/web_bridge.hpp>

#include "http_ws_server.hpp"
#include "web_bridge_codec.hpp"
#include "web_bridge_http.hpp"

#include <rmlui_visual/protocol_contract.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

class WebBridge::Impl {
public:
    using Json = web_bridge_detail::Json;
    using Bytes = web_bridge_detail::Bytes;
    using BlobStore = web_bridge_detail::BlobStore;
    using HttpWsServer = web_bridge_detail::HttpWsServer;
    using WsEvent = web_bridge_detail::WsEvent;

    struct HistoryEntry {
        std::uint64_t generation = 0;
        Bytes payload;
    };

    struct DialogRequest {
        std::string id;
        std::uint64_t revision;
        std::function<void(const DialogResponse&)> respond;
    };

    Impl(WebBridgeOptions options, WebBridgeHost host, std::optional<std::string> config_text);

    WebBridgeHost host;
    const bool share_agent;
    const bool share_agent_tools;
    const std::function<bool(std::string_view)> allow_action;
    const Json config_message;
    const ColorTheme default_theme;
    Json theme = {{"type", protocol::msg_theme_tokens}};
    std::shared_ptr<BlobStore> blobs;
    HttpWsServer server;
    std::uint64_t runtime_epoch = 0;
    std::uint64_t generation = 1;
    bool ever_replayed = false;
    std::size_t subscription = 0;
    // Only clients that have queued their initial replay or resume can receive incremental broadcasts.
    std::vector<std::uint64_t> ready;
    std::optional<std::uint64_t> current_client;
    std::uint64_t dialog_revision = 0;
    std::map<std::uint64_t, DialogRequest> dialog_requests;
    std::deque<HistoryEntry> history;
    std::size_t history_bytes = 0;
    std::uint64_t resume_floor = 1;
    // A streamed transcript supersedes all its previous revisions; retain only the latest for resume.
    std::uint64_t agent_generation = 0;
    std::uint64_t stream_generation = 0;
    Json agent_state;
    std::map<std::string, Json, std::less<>> collections, panels, tables, jobs, viewports;
    Json selection_state, timeline_state, status_bar_state, stream_state, dialog;
    Json action_states_state, context_keys_state, editor_state;
    std::string layout_state;
    std::string session_id;
    std::map<std::string, std::string, std::less<>> parents;
    std::vector<Json> patches;
    std::size_t patches_bytes = 0;

    void set_theme(const ColorTheme* value, const ColorCustomizations& customizations) {
        const auto& resolved = value ? *value : default_theme;
        web_bridge_detail::set_theme_tokens(theme, resolved, customizations);
        server.set_light_color_scheme(resolved.type == ColorThemeType::Light ||
            resolved.type == ColorThemeType::HighContrastLight);
    }

    bool start(std::string* error);
    void reset_runtime();
    void stop();
    void poll();
    void record_patch(const DocumentChange& change);
    void reset_parents();
    void flush_patches();
    void replay(std::uint64_t client);
    void connect_client(std::uint64_t client, std::string_view query);
    void notify_disconnect(std::uint64_t client) noexcept;
    const Json* collection_snapshot(const std::string& view_id) const;
    void dispatch(const WsEvent& event);
    void dispatch_command(const WsEvent& event, const Json& message, std::string_view type);
    void dispatch_agent(std::uint64_t client, const Json& message);
    void dispatch_agent_tool(std::uint64_t client, const Json& message);
    void send_direct(std::uint64_t client, Json message);
    Bytes pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay = std::nullopt);
    void record_history(std::uint64_t batch_generation, const Bytes& bytes);
    void broadcast(Json messages, std::optional<std::uint64_t> except = {});
    template<class Message>
    void publish(Message&& message, std::optional<std::uint64_t> except = {});
    void send_operator_result(std::uint64_t client, std::string_view request_id, std::string_view id, bool done,
        std::string_view reason, std::string_view error, const std::vector<std::string>& created);
    void publish_layout(std::string snapshot, std::string_view request_id = {});
    void layout_changed(std::string_view request_id = {}, std::string snapshot = {});
};

template<class Message>
void WebBridge::Impl::publish(Message&& message, std::optional<std::uint64_t> except) {
    flush_patches();
    if (!ever_replayed && ready.empty()) return;
    auto messages = Json::array();
    messages.push_back(std::forward<Message>(message));
    broadcast(std::move(messages), except);
}

} // namespace rmlui_visual
