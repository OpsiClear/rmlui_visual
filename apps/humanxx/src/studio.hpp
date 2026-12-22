#pragma once

#include <nlohmann/json.hpp>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Rml {
class Context;
class Element;
}

namespace rmlui_visual { enum class ColorThemeType; }

namespace hx {
using Json = nlohmann::json;

struct Reply {
    Json metadata;
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;
};

// Shutdown only: disconnecting abandons the reply, not the server operation.
Reply request(unsigned short port, const std::string& path, const Json& body, const std::atomic_bool& cancelled);

enum class Intent { Explore, Scan, Compare, Inspect };

struct Controls {
    std::string mode = "mri_t1w", plane = "axial", direction = "z";
    std::string layer = "Anatomy", window = "Soft tissue";
    bool realism = true;
    double slice = .5, zoom = 1, panX = 0, panY = 0;
    double thickness = 3, tr = 550, te = 14, ti = 2500, bValue = 850, noise = .01;
    double energy = 70, photons = 200000, frequency = 3.5, range = 55, time = 30;
    int size = 240;
};

struct Image {
    Reply data;
    Controls controls; // Acquisition settings, never the pending edits.
    std::string region;
    bool volume = false;
};

struct Display {
    Intent intent = Intent::Scan;
    Controls controls;
    std::string region, status, error, confirmation, guidance;
    bool connected = false, busy = false;
    Json state, probe;
    double u = 0, v = 0;
    std::shared_ptr<const Image> live, reference;
};

// Display state is owned by the UI thread. Only the serialized I/O worker
// touches the synchronous loopback transport.
class Session {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit Session(unsigned short port);
    ~Session();
    const Display& display() const;
    void tick();
    void command(const std::string& action, double a = 0, double b = 0);
};

void bind_image(Rml::Element& element, Session& session, bool reference);

// The contents of the workbench's panes: hx-subject, hx-reference, hx-live and hx-details. Whoever places these roots
// decides their bounds and visibility.
class View {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    View(Rml::Context& context, Session& session);
    ~View();
    // Takes Workbench::theme_stylesheet() and theme_type() before each update(). The document shows from the first
    // call on, and the sheet it already has costs only a comparison.
    void theme(const std::string& sheet, rmlui_visual::ColorThemeType type);
    void update(int width, int height, float scale);
};
} // namespace hx
