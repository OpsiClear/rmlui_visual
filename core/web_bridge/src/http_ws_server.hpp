#pragma once

#include <rmlui_visual/web_bridge.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual::web_bridge_detail {

bool valid_utf8(const std::uint8_t* bytes, std::size_t size);

struct WsEvent {
    enum Kind { Connected, Disconnected, BinaryMessage };
    Kind kind;
    std::uint64_t client_id;
    std::vector<std::uint8_t> payload;
    std::string query;
};

class HttpWsServer {
public:
    struct Config {
        std::string host;
        std::uint16_t port = 0;
        std::filesystem::path static_dir;
        std::optional<std::string> ui_config_json;
        std::function<void()> on_wake;
        std::string auth_token;
        std::function<std::optional<WebHttpResponse>(const WebHttpRequest&)> on_http_request;
    };

    explicit HttpWsServer(Config config);
    ~HttpWsServer();
    bool start(std::string* error = nullptr);
    void stop();
    bool running() const;
    std::uint16_t bound_port() const;
    std::size_t client_count() const;
    void set_light_color_scheme(bool light);

    std::vector<WsEvent> drain_events();
    void send_binary(std::uint64_t client_id, std::vector<std::uint8_t> payload);
    void broadcast_binary_to(const std::vector<std::uint64_t>& clients, const std::vector<std::uint8_t>& payload);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rmlui_visual::web_bridge_detail
