#include <rmlui_visual/viewport2d.hpp>

#include "check.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace rmlui_visual;

namespace {

GpuDevice& gpu() {
    static GpuDevice device;
    return device;
}

class Target {
public:
    const int width, height;
    WGPUTexture texture;

    Target(int width, int height) : width(width), height(height) {
        WGPUTextureDescriptor desc{};
        desc.dimension = WGPUTextureDimension_2D;
        desc.mipLevelCount = desc.sampleCount = 1;
        desc.format = WGPUTextureFormat_RGBA8Unorm;
        desc.size = {unsigned(width), unsigned(height), 1};
        desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc;
        texture = wgpuDeviceCreateTexture(gpu().device(), &desc);
    }
    ~Target() { wgpuTextureRelease(texture); }

    void draw(Viewport2DRenderer& renderer, const Viewport2DState& state) const {
        renderer.render(texture, state, width, height);
        const auto errors = gpu().take_errors();
        if (!errors.empty()) throw std::runtime_error(errors.front());
    }

    std::array<int, 4> pixel(int x, int y) const {
        const auto bytes = gpu().read_pixels(texture, x, y, 1, 1);
        return {bytes.at(0), bytes.at(1), bytes.at(2), bytes.at(3)};
    }
};

void expect(const Target& target, int x, int y, std::array<int, 4> color) {
    const auto value = target.pixel(x, y);
    for (int i = 0; i < 4; ++i) {
        if (std::abs(color[i] - value[i]) > 2)
            throw std::runtime_error("Unexpected pixel at " + std::to_string(x) + "," + std::to_string(y) +
                " channel " + std::to_string(i) + ": expected " + std::to_string(color[i]) +
                ", found " + std::to_string(value[i]));
    }
}

template<class Value, class Pixel>
TileData2D tile(TilePixelFormat format, Pixel pixel, unsigned w = 13, unsigned h = 9, std::uint64_t revision = 1) {
    const auto row = w * sizeof(Value);
    const auto stride = row + 3;
    TileData2D data{w, h, static_cast<unsigned>(stride), format, revision, std::vector<std::uint8_t>(stride * h)};
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            const Value value = pixel(x, y);
            std::memcpy(data.pixels.data() + y * stride + x * sizeof(Value), &value, sizeof(Value));
        }
    }
    return data;
}

Viewport2DLayerSpec layer(std::string id) {
    Viewport2DLayerSpec spec;
    spec.id = std::move(id);
    spec.width = 13;
    spec.height = 9;
    spec.tile_size = 13;
    return spec;
}

template<class Condition>
void wait_for(Viewport2DRenderer& renderer, const Viewport2DState& state, const Target& target, Condition condition) {
    for (int i = 0; i < 300; ++i) {
        target.draw(renderer, state);
        if (condition(renderer.stats())) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    throw std::runtime_error("Timed out waiting for tiles");
}

void filtered_tiles() {
    Viewport2DRenderer renderer(gpu());
    renderer.set_tile_callback([](std::string_view id, const TileCoord2D&) {
        if (id == "base") return tile<std::array<std::uint8_t, 4>>(TilePixelFormat::RGBA8,
            [](unsigned, unsigned) { return std::array<std::uint8_t, 4>{200, 0, 0, 128}; });
        return tile<std::uint8_t>(TilePixelFormat::R8, [](unsigned x, unsigned y) { return x + y == 20 ? 80 : 0; });
    });
    Viewport2DState state;
    state.camera = {6.5, 4.5, 1};
    state.layers = {layer("base"), layer("gray")};
    state.layers[1].channels.push_back({"gray", "Gray", 0, 1, 1, 0.5, {0, 255, 0, 255}});
    Target target(13, 9);
    wait_for(renderer, state, target, [](auto stats) { return stats.cached_tiles == 2; });
    expect(target, 12, 8, {50, 40, 0, 192});
    expect(target, 0, 0, {50, 0, 0, 192});
}

void scalar_tiles() {
    Viewport2DRenderer renderer(gpu());
    renderer.set_tile_callback([](std::string_view id, const TileCoord2D&) {
        if (id == "integer")
            return tile<std::uint16_t>(TilePixelFormat::R16UInt, [](unsigned x, unsigned) { return x < 6 ? 0 : 65535; });
        return tile<float>(TilePixelFormat::R32F, [](unsigned x, unsigned) { return x < 6 ? 10.f : 30.f; });
    });
    Viewport2DState state;
    state.camera = {6.5, 4.5, 2};
    state.layers = {layer("integer"), layer("float")};
    state.layers[0].channels.push_back({"one", "One", 0, 65535, 2, 1, {255, 0, 0, 255}});
    state.layers[1].channels.push_back({"two", "Two", 10, 30, 1, 0.5, {0, 255, 0, 255}});
    state.layers[1].blend = Viewport2DBlendMode::Additive;
    Target target(26, 18);
    wait_for(renderer, state, target, [](auto stats) { return stats.cached_tiles == 2; });
    expect(target, 12, 8, {143, 96, 0, 255});
    expect(target, 0, 0, {0, 0, 0, 255});
}

void label_tiles() {
    for (const auto format : {TilePixelFormat::R8UInt, TilePixelFormat::R16Label}) {
        Viewport2DRenderer renderer(gpu());
        renderer.set_tile_callback([format](std::string_view, const TileCoord2D&) {
            if (format == TilePixelFormat::R8UInt)
                return tile<std::uint8_t>(format, [](unsigned x, unsigned) { return x < 5 ? 0 : 1; });
            return tile<std::uint16_t>(format, [](unsigned x, unsigned) { return x < 5 ? 0 : 257; });
        });
        Viewport2DState state;
        state.camera = {6.5, 4.5, 1};
        state.layers = {layer("mask")};
        auto& mask = state.layers.front();
        mask.kind = Viewport2DLayerKind::LabelMask;
        mask.palette.resize(258, {0, 0, 0, 0});
        mask.palette[1] = {0, 100, 200, 128};
        mask.palette[257] = {180, 100, 0, 255};
        mask.channels.push_back({"edge", "Edge", 0, 1, 1, 1, {255, 50, 0, 255}});
        Target target(13, 9);
        wait_for(renderer, state, target, [](auto stats) { return stats.cached_tiles == 1; });
        expect(target, 4, 4, {0, 0, 0, 0});
        expect(target, 5, 4, {255, 50, 0, 255});
        if (format == TilePixelFormat::R8UInt) expect(target, 6, 4, {0, 50, 100, 128});
        else expect(target, 6, 4, {180, 100, 0, 255});
        target.draw(renderer, state);
        if (format == TilePixelFormat::R8UInt) {
            expect(target, 6, 4, {0, 50, 100, 128});
            mask.palette[1] = {20, 40, 200, 255};
            target.draw(renderer, state);
            expect(target, 6, 4, {20, 40, 200, 255});
        } else {
            expect(target, 6, 4, {180, 100, 0, 255});
            mask.palette[257] = {10, 20, 240, 255};
            target.draw(renderer, state);
            expect(target, 6, 4, {10, 20, 240, 255});
        }
    }
}

void label_outlines_cross_tile_boundaries() {
    Viewport2DRenderer renderer(gpu());
    renderer.set_tile_callback([](std::string_view, const TileCoord2D& coord) {
        return tile<std::uint16_t>(TilePixelFormat::R16Label, [&](unsigned, unsigned) {
            return coord.tx ? 257 : 1;
        });
    });
    Viewport2DState state;
    state.camera = {13, 4.5, 1};
    state.layers = {layer("labels")};
    auto& labels = state.layers.front();
    labels.width = 26;
    labels.kind = Viewport2DLayerKind::LabelMask;
    labels.palette.resize(258, {0, 0, 0, 0});
    labels.palette[1] = {255, 0, 0, 255};
    labels.palette[257] = {0, 255, 0, 255};
    Target target(26, 9);
    wait_for(renderer, state, target, [](auto stats) { return stats.cached_tiles == 2; });
    expect(target, 4, 4, {255, 0, 0, 255});
    expect(target, 12, 4, {255, 255, 255, 255});
    expect(target, 13, 4, {255, 255, 255, 255});
    expect(target, 20, 4, {0, 255, 0, 255});
}

void borrowed_jobs_and_view_switch() {
    JobSystem jobs(1);
    bool unrelated_completion = false;
    const auto unrelated = jobs.submit<int>([](JobProgress&) { return 0; },
        [&](JobResult<int>) { unrelated_completion = true; });
    unrelated.wait();
    Viewport2DRenderer renderer(gpu(), &jobs);
    std::atomic<bool> second_view{false};
    renderer.set_tile_callback([&](std::string_view, const TileCoord2D&) {
        const auto color = second_view.load() ? std::array<std::uint8_t, 4>{0, 255, 0, 255} :
            std::array<std::uint8_t, 4>{255, 0, 0, 255};
        return tile<std::array<std::uint8_t, 4>>(TilePixelFormat::RGBA8, [&](unsigned, unsigned) { return color; });
    });
    Viewport2DState state;
    state.view_id = "first";
    state.camera = {6.5, 4.5, 1};
    state.layers = {layer("shared")};
    Target target(13, 9);
    wait_for(renderer, state, target, [](auto stats) { return stats.cached_tiles == 1; });
    expect(target, 6, 4, {255, 0, 0, 255});
    check(!unrelated_completion, "render leaves unrelated completions for the job owner");
    jobs.drain();
    check(unrelated_completion, "the owner can still drain the borrowed pool");
    second_view = true;
    state.view_id = "second";
    target.draw(renderer, state);
    expect(target, 6, 4, {0, 0, 0, 0});
    wait_for(renderer, state, target, [](auto stats) { return stats.cached_tiles == 1; });
    expect(target, 6, 4, {0, 255, 0, 255});
}

void borrowed_jobs_drop_late_completions() {
    JobSystem jobs(1);
    const auto started = std::make_shared<std::promise<void>>();
    std::promise<void> release;
    auto waiting = release.get_future().share();
    const auto red = [](unsigned, unsigned) { return std::array<std::uint8_t, 4>{255, 0, 0, 255}; };
    Viewport2DState state;
    state.camera = {6.5, 4.5, 1};
    state.layers = {layer("shared")};
    state.view_id = "first";
    Target target(13, 9);
    {
        Viewport2DRenderer renderer(gpu(), &jobs);
        renderer.set_tile_callback([started, waiting, red](std::string_view, const TileCoord2D&) {
            started->set_value();
            waiting.wait_for(std::chrono::seconds(3));
            return tile<std::array<std::uint8_t, 4>>(TilePixelFormat::RGBA8, red);
        });
        target.draw(renderer, state);
        check(started->get_future().wait_for(std::chrono::seconds(3)) == std::future_status::ready,
            "borrowed job started");
    }
    release.set_value();
    const auto marker = jobs.submit<int>([](JobProgress&) { return 0; }, {});
    marker.wait();
    check(jobs.drain() == 2, "late tile work and owner completions are safe after renderer destruction");
}

void cold_cache_walks_past_missing_parent() {
    Viewport2DRenderer renderer(gpu());
    renderer.set_tile_callback([](std::string_view, const TileCoord2D& coord) -> std::optional<TileData2D> {
        if (coord.level < 2) return {};
        return tile<std::uint8_t>(TilePixelFormat::R8, [](unsigned, unsigned) { return 80; });
    });
    Viewport2DState state;
    state.camera = {6.5, 4.5, 1};
    state.layers = {layer("pyramid")};
    state.layers.front().max_level = 2;
    Target target(13, 9);
    wait_for(renderer, state, target, [](auto stats) { return stats.parent_fallbacks == 1; });
    expect(target, 6, 4, {80, 80, 80, 255});
}

void vectors_and_overlay_cache() {
    Viewport2DRenderer renderer(gpu());
    Target target(64, 64);
    Viewport2DState state;
    state.camera = {32, 32, 1};
    Viewport2DVectorItem area;
    area.id = "area";
    area.geometry = {Viewport2DGeometryKind::Polygon,
        {{5, 5}, {48, 5}, {48, 24}, {28, 24}, {28, 54}, {5, 54}},
        {{{9, 9}, {18, 9}, {18, 18}, {9, 18}}}, {}};
    area.fill = {240, 120, 0, 128};
    area.stroke.a = 0;
    Viewport2DVectorItem markers;
    markers.id = "markers";
    markers.geometry.kind = Viewport2DGeometryKind::Points;
    markers.fill = {0, 255, 0, 255};
    markers.radius_px = 2;
    for (unsigned i = 0; i < 12000; ++i)
        markers.geometry.points.push_back({52.5 + 3 * double(i % 4), 31.5 + double(i % 26)});
    for (unsigned i = 0; i < 90000; ++i) markers.geometry.points.push_back({10000.0 + i, 10});
    state.vectors = {std::move(area), std::move(markers)};
    target.draw(renderer, state);
    expect(target, 7, 7, {120, 60, 0, 128});
    expect(target, 13, 13, {0, 0, 0, 0});
    expect(target, 35, 35, {0, 0, 0, 0});
    expect(target, 53, 32, {0, 255, 0, 255});
    target.draw(renderer, state);
    if (renderer.stats().overlay_rebuilds != 1) throw std::runtime_error("Overlay rebuilt without changes");
    state.vectors[0].selected = true;
    target.draw(renderer, state);
    if (renderer.stats().overlay_rebuilds != 2) throw std::runtime_error("Overlay selection was not rebuilt");
}

void parent_fallback_and_eviction() {
    constexpr std::size_t bytes = 13 * 9 * 4;
    std::atomic<unsigned> wakes{0};
    JobSystem jobs(2);
    Viewport2DRenderer pyramid(gpu(), &jobs, [&] { ++wakes; });
    pyramid.set_limits({bytes * 2, 4, 1});
    pyramid.set_tile_callback([](std::string_view, const TileCoord2D& coord) {
        const auto color = coord.level ? std::array<std::uint8_t, 4>{255, 0, 0, 255} :
            std::array<std::uint8_t, 4>{0, 255, 0, 255};
        return tile<std::array<std::uint8_t, 4>>(TilePixelFormat::RGBA8, [color](unsigned, unsigned) { return color; });
    });
    auto spec = layer("floor");
    spec.width = 52;
    spec.max_level = 1;
    Viewport2DState state;
    state.layers = {spec};
    state.camera = {13, 9, 0.5};
    Target target(13, 9);
    wait_for(pyramid, state, target, [](auto stats) { return stats.cached_tiles == 1; });
    expect(target, 6, 2, {255, 0, 0, 255});

    state.camera = {6.5, 4.5, 1};
    target.draw(pyramid, state);
    if (!pyramid.stats().parent_fallbacks) throw std::runtime_error("Parent tile did not cover a missing child");
    expect(target, 6, 2, {255, 0, 0, 255});
    wait_for(pyramid, state, target, [](auto stats) { return stats.cached_tiles == 2; });
    expect(target, 6, 2, {0, 255, 0, 255});

    state.camera.center_x = 32.5;
    wait_for(pyramid, state, target, [](auto stats) { return stats.evictions > 0 && stats.uploads_this_frame == 1; });
    if (pyramid.stats().gpu_bytes > bytes * 2 || !wakes) throw std::runtime_error("Tile budget or wake failed");
    expect(target, 6, 2, {0, 255, 0, 255});
}

}

int main() {
    try {
        gpu();
    } catch (const GpuUnavailable& unavailable) {
        std::cout << unavailable.what() << '\n';
        return 77;
    }
    return run_cases("viewport2d_test", {
        {"filtered_tiles", filtered_tiles},
        {"scalar_tiles", scalar_tiles},
        {"label_tiles", label_tiles},
        {"label_outlines_cross_tile_boundaries", label_outlines_cross_tile_boundaries},
        {"borrowed_jobs_and_view_switch", borrowed_jobs_and_view_switch},
        {"borrowed_jobs_drop_late_completions", borrowed_jobs_drop_late_completions},
        {"cold_cache_walks_past_missing_parent", cold_cache_walks_past_missing_parent},
        {"vectors_and_overlay_cache", vectors_and_overlay_cache},
        {"parent_fallback_and_eviction", parent_fallback_and_eviction},
    });
}

