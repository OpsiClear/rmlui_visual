#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual::web_bridge_detail {

struct WsEvent {
    enum Kind { Connected, Disconnected, BinaryMessage };
    Kind kind;
    std::uint64_t client_id;
    std::vector<std::uint8_t> payload;
};

class HttpWsServer {
public:
    struct Config {
        std::string host;
        std::uint16_t port = 0;
        std::filesystem::path static_dir;
        // Invoked on the I/O thread.
        std::function<std::optional<std::string>()> ui_config_json;
    };

    explicit HttpWsServer(Config config);
    ~HttpWsServer();
    bool start(std::string* error = nullptr);
    void stop();
    bool running() const;
    std::uint16_t bound_port() const;
    std::size_t client_count() const;

    std::vector<WsEvent> drain_events();
    void send_binary(std::uint64_t client_id, std::vector<std::uint8_t> payload);
    void broadcast_binary(const std::vector<std::uint8_t>& payload);
    void broadcast_binary_to(const std::vector<std::uint64_t>& clients, const std::vector<std::uint8_t>& payload);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}
