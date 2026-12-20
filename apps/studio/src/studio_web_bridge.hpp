#pragma once

#include <rmlui_visual/color_theme.hpp>

#include <cstdint>
#include <filesystem>
#include <string>

namespace rmlui_visual {

struct StudioHost;
struct StudioWebBridgeOptions;
class Workbench;

bool update_studio_web_theme(ColorTheme& published, const Workbench& workbench);

// Mirrors Studio state to browser clients over Session's headless Layer 1 WebBridge on the UI thread.
class StudioWebBridge {
public:
    StudioWebBridge(StudioHost& studio, const StudioWebBridgeOptions& options);
    ~StudioWebBridge();
    StudioWebBridge(const StudioWebBridge&) = delete;
    StudioWebBridge& operator=(const StudioWebBridge&) = delete;

    void start();
    void stop();
    std::uint16_t port() const;
    void poll();
    void sync(bool style_changed);
    bool request_new(bool (*prepare)(StudioHost&), void (*create)(StudioHost&));

private:
    StudioHost& studio_;
    std::string host_;
    std::uint16_t port_ = 0;
    std::filesystem::path static_dir_;
    std::string auth_token_;
    bool share_agent_ = false;
    bool share_agent_tools_ = false;
    ColorTheme published_theme_;
    std::filesystem::path title_path_;
    bool search_published_ = false;
    std::uint64_t search_revision_ = 0, search_types_ = 0, search_generation_ = 0;
};

}
