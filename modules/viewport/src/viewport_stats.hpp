#pragma once

#include <RmlUi/Core/ObserverPtr.h>
#include <webgpu/webgpu.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

namespace Rml { class Element; class ElementText; }

namespace rmlui_visual::viewport_detail {

// Owned by one mounted view while enabled. Only its display pass lends this to the shared renderer.
class ViewportStats {
public:
    explicit ViewportStats(Rml::Element& surface);
    ~ViewportStats();
    ViewportStats(const ViewportStats&) = delete;
    ViewportStats& operator=(const ViewportStats&) = delete;

    void pause() { window_.reset(); }
    // Also follows the selected language.
    void fit(int width, int height);
    void begin_frame();
    void triangles(WGPUBuffer geometry, std::uint64_t count, WGPUBindGroup texture = nullptr);
    void points(WGPUBuffer instances, std::uint32_t count);
    void lines(WGPUBuffer geometry, std::uint32_t count);
    void submitted();

private:
    enum Metric { Calls, Triangles, Points, Lines, Geometries, Textures, MetricCount };
    using Clock = std::chrono::steady_clock;

    Rml::ObserverPtr<Rml::Element> panel_;
    Rml::ElementText* fps_;
    Rml::ElementText* ms_;
    std::array<Rml::ElementText*, MetricCount> captions_, values_;
    std::uint64_t language_ = 0;
    void name();
    float logical_width_ = 0, logical_height_ = 0;
    float cached_line_ = 0, cached_font_ = 0, cached_space_ = 0;
    enum class Layout { Hidden, Timing, Draws, Compact, Full };
    std::optional<Layout> layout_;
    std::array<std::uint64_t, MetricCount> frame_{}, shown_{};
    std::vector<WGPUBuffer> geometries_;
    std::vector<WGPUBindGroup> textures_;
    std::optional<Clock::time_point> window_;
    Clock::time_point first_start_;
    std::uint64_t intervals_ = 0;
    bool have_rate_ = false;
};

} // namespace rmlui_visual::viewport_detail
