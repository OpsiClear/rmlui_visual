#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace rmlui_visual {

struct Studio;
struct StudioWebBridgeOptions;

// Mirrors Studio state to browser clients over Session's headless Layer 1 WebBridge on the UI thread.
class StudioWebBridge {
public:
    StudioWebBridge(Studio& studio, const StudioWebBridgeOptions& options);
    ~StudioWebBridge();
    StudioWebBridge(const StudioWebBridge&) = delete;
    StudioWebBridge& operator=(const StudioWebBridge&) = delete;

    void start();
    void stop();
    std::uint16_t port() const;
    void poll();
    void sync();

private:
    Studio& studio_;
    std::string host_;
    std::uint16_t port_ = 0;
    std::filesystem::path static_dir_;
    std::string auth_token_;
    std::string theme_sheet_;
    std::string layout_snapshot_;
};

}
