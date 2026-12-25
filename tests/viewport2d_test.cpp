#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/viewport2d.hpp>

#include "check.hpp"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/SystemInterface.h>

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

void mounted_vector_labels(Viewport2DView& view, Rml::Context& context, Rml::Element& surface, DawnBackend& backend) {
    Viewport2DState state;
    state.camera = {160, 100, 1};
    state.layers = {layer("objects")};
    auto& objects = state.layers.front();
    objects.kind = Viewport2DLayerKind::Vector;
    state.vectors.resize(3);
    auto& first = state.vectors[0];
    first.layer_id = objects.id;
    first.label = "First";
    first.label_anchor = Point2D{20, 50};
    first.geometry = {Viewport2DGeometryKind::Rect, {{20, 50}, {70, 75}}, {}, {}};
    auto& second = state.vectors[1];
    second = first;
    second.label = "$(x) <b>&amp;";
    second.selected = true;
    second.hit_testable = false;
    second.selected_stroke = {32, 64, 80, 255};
    auto& plain = state.vectors[2];
    plain.label = "Metadata only";
    plain.geometry = {Viewport2DGeometryKind::Point, {{200, 130}}, {}, "Point name"};

    const auto place = [&] {
        view.place({0, 0, 320, 200});
        context.Update();
    };
    const auto update = [&] {
        view.set_state(state);
        place();
    };
    // RmlUi sets Line::width when it generates glyph geometry, not during layout.
    const auto render = [&] {
        const auto dimensions = context.GetDimensions();
        check(gpu().begin_frame(dimensions.x, dimensions.y), "begin offscreen caption frame");
        backend.begin_frame(dimensions.x, dimensions.y);
        context.Render();
        backend.end_frame();
        gpu().end_frame();
    };
    update();
    render();
    Rml::ElementList labels;
    surface.QuerySelectorAll(labels, ".viewport2d-label");
    check(labels.size() == 1 && labels.front()->IsVisible(true), "only one opted-in label fits at this anchor");
    auto* label = labels.front();
    auto* text = static_cast<Rml::ElementText*>(label->GetFirstChild());
    const auto position = [&] {
        return label->GetAbsoluteOffset(Rml::BoxArea::Border) - surface.GetAbsoluteOffset(Rml::BoxArea::Content);
    };
    const auto size = [&] { return label->GetBox().GetSize(Rml::BoxArea::Border); };
    check(text && text->GetLines().size() == 1 && text->GetLines().front().text == second.label &&
        label->GetComputedValues().border_left_color() == Rml::Colourb(32, 64, 80, 255),
        "the selected vector wins collisions and displays its literal name and selected stroke");
    const auto check_bounds = [&](bool expected, const char* message) {
        if (expected) return;
        const auto offset = position(), extent = size();
        throw std::runtime_error(std::string(message) + ": actual rect (" + std::to_string(offset.x) + ", " +
            std::to_string(offset.y) + ", " + std::to_string(extent.x) + ", " + std::to_string(extent.y) +
            "), lines " + std::to_string(text->GetLines().size()) + ", first line width " +
            std::to_string(text->GetLines().empty() ? 0 : text->GetLines().front().width));
    };
    check_bounds(position() == Rml::Vector2f(20, 20) && size().y == 25 && size().x < 200 &&
        text->GetLines().front().width > 0 && size().x == text->GetLines().front().width + 13,
        "the caption sits above its anchor with a backing sized to its text");
    check(context.GetElementAtPoint(label->GetAbsoluteOffset(Rml::BoxArea::Border) + size() * .5f) == &surface &&
        !label->Focus(), "the caption cannot intercept pointer or keyboard focus");

    second.selected = false;
    update();
    check(surface.QuerySelector(".viewport2d-label") == label && text->GetLines().front().text == first.label,
        "selection changes reuse the caption and restore stable vector order");
    surface.DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_ADD))}});
    place();
    check(!label->IsVisible(true), "zoom removes a caption whose anchor moved past the left edge");
    surface.DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_LEFT))}});
    place();
    check_bounds(label->IsVisible(true) && position().x == 17, "panning restores the caption at the projected anchor");
    view.place({0, 0, 240, 160});
    context.Update();
    check(!label->IsVisible(true), "a resize reprojects the anchor without a replacement state");

    state.camera = {80, 50, 1};
    first.label.assign(100, 'W');
    view.set_state(state);
    context.SetDensityIndependentPixelRatio(2);
    refresh_design_metrics(*surface.GetOwnerDocument());
    view.place({0, 0, 160, 100}, 2);
    context.Update();
    render();
    check_bounds(label->IsVisible(true) && position() == Rml::Vector2f(0, 40) && size() == Rml::Vector2f(320, 50) &&
        text->GetLines().size() == 1 && text->GetLines().front().width > size().x,
        "a long label stays on one line inside the high-DPI surface");
    context.SetDensityIndependentPixelRatio(1);
    refresh_design_metrics(*surface.GetOwnerDocument());
    objects.opacity = 0;
    update();
    check(!label->IsVisible(true), "transparent layers hide their captions");
    objects.opacity = 1;
    objects.visible = false;
    update();
    check(!label->IsVisible(true), "hidden layers cannot show captions");
    objects.visible = true;
    update();
    check(label->IsVisible(true), "restoring layer visibility restores its captions");
    state.empty_message = "Open an image";
    update();
    check(!label->IsVisible(true), "an empty viewport never retains visible vector labels");
}

void viewport_interaction_modes() {
    DawnBackend backend(gpu());
    Rml::SystemInterface system;
    Rml::SetSystemInterface(&system);
    Rml::SetRenderInterface(&backend.render_interface());
    struct Shutdown {
        ~Shutdown() {
            Rml::Shutdown();
            Rml::SetRenderInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
        }
    } shutdown;
    check(Rml::Initialise(), "initialise the viewport host");
    auto* context = Rml::CreateContext("viewport2d", {320, 200});
    check(context, "create the viewport context");
    check(Rml::LoadFontFace(RMLUI_VISUAL_TEST_FONT, "Viewport", Rml::Style::FontStyle::Normal),
        "load the viewport font");
    const auto& theme = builtin_color_theme(BuiltinTheme::Dark2026);
    const auto styles = design_tokens_stylesheet(resolve_colors(vscode_color_registry(), theme), theme.type, false);
    auto* doc = context->LoadDocumentFromMemory("<rml><head><style>" + styles +
        "body { display: block; width: 100%; height: 100%; font-family: Viewport; font-size: var(--font-body); }"
        "#host { display: block; position: relative; width: 100%; height: 100%; }"
        "</style></head><body><div id=\"host\"/></body></rml>");
    check(doc && doc->GetElementById("host"), "load the viewport host");
    doc->Show();
    Viewport2DView view(backend.render_interface());
    view.mount(*doc->GetElementById("host"), "map");
    unsigned changes = 0, edits = 0;
    view.set_callbacks({[&](const auto&) { ++changes; },
        [&](auto, const auto&, bool finished) { if (finished) ++edits; }, {}});
    Viewport2DState state;
    state.active_tool = Viewport2DTool::Rect;
    const auto update = [&] {
        view.set_state(state);
        view.place({0, 0, 320, 200});
        context->Update();
    };
    update();
    auto* surface = doc->QuerySelector("viewport2d-view");
    check(surface, "mount the drawing surface");
    const auto gesture = [&] {
        surface->DispatchEvent("mousedown", {{"mouse_x", Rml::Variant(0)}});
        surface->DispatchEvent("mouseup", {{"mouse_x", Rml::Variant(40)}});
        surface->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_LEFT))}});
    };
    gesture();
    check(edits == 1 && changes == 1, "the host receives geometry and pan gestures");
    state.read_only = true;
    update();
    gesture();
    check(edits == 1 && changes == 2, "read-only suppresses drawing but keeps navigation");
    state.active_tool = Viewport2DTool::Measure;
    update();
    gesture();
    auto* distance = doc->QuerySelector(".viewport2d-measure");
    check(edits == 1 && changes == 3 && distance && distance->GetInnerRML() == "40 \xc2\xb5m",
        "read-only measurements stay visible locally without committing geometry");
    state.unit_name = "px";
    state.microns_per_world = Point2D{.25, .5};
    state.source_scale_caption = "Source 2:1";
    update();
    auto* calibration = doc->QuerySelector(".viewport2d-calibration");
    check(calibration && calibration->GetInnerRML() == "Source 2:1 \xc2\xb7 0.25 \xc3\x97 0.5 \xc2\xb5m/px",
        "acquisition scale and both pixel axes are distinct from digital zoom");
    check(!doc->QuerySelector(".viewport2d-measure"), "recalibration clears the previous measurement");
    surface->DispatchEvent("mousedown", {{"mouse_x", Rml::Variant(0)}, {"mouse_y", Rml::Variant(0)}});
    surface->DispatchEvent("mouseup", {{"mouse_x", Rml::Variant(12)}, {"mouse_y", Rml::Variant(8)}});
    distance = doc->QuerySelector(".viewport2d-measure");
    check(distance && distance->GetInnerRML() == "5 \xc2\xb5m",
        "read-only diagonal uses both physical axes, not the legacy scalar");
    state.empty_message = "Open an image";
    update();
    gesture();
    auto* status = doc->QuerySelector(".viewport2d-empty");
    check(status && status->IsVisible(true) && status->GetAttribute<Rml::String>("role", "") == "status" &&
        status->GetInnerRML() == state.empty_message &&
        !doc->QuerySelector(".viewport2d-measure") && edits == 1 && changes == 3,
        "empty viewport replaces measurements with its message and refuses input");
    state.empty_message.clear();
    state.read_only = false;
    state.active_tool = Viewport2DTool::Rect;
    state.source_scale_caption.clear();
    state.microns_per_world.reset();
    update();
    check(calibration->GetInnerRML() == "Calibration unknown", "new sources cannot retain old acquisition scale");
    gesture();
    check(!doc->QuerySelector(".viewport2d-empty") && edits == 2 && changes == 4,
        "loading an image restores interaction without a stale placeholder");

    state.layers = {layer("other"), layer("base")};
    auto& image = state.layers.back();
    image.width = 500;
    image.height = 400;
    image.pixel_size = 2;
    state.fit_layer_id = image.id;
    update();
    check(view.state().camera.center_x == 500 && view.state().camera.center_y == 400 &&
        view.state().camera.zoom == 0.25 && changes == 4, "fit uses the named layer's world extent without a camera edit");
    view.place({0, 0, 100, 120}, 2);
    auto* zoom = doc->QuerySelector(".viewport2d-zoom");
    check(view.state().camera.zoom == 0.1 && zoom && zoom->GetInnerRML() == "10%",
        "fit and its zoom readout track logical size rather than backing texture pixels");
    surface->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_LEFT))}});
    view.place({0, 0, 320, 200});
    check(view.state().camera.zoom == 0.1 && view.state().camera.center_x != 500 && changes == 5 &&
        zoom->IsVisible(true) && zoom->GetInnerRML() == "10%", "manual navigation keeps the actual zoom visible");
    update();
    check(view.state().camera.zoom == 0.25 && view.state().camera.center_x == 500, "the host can request a new fit");
    mounted_vector_labels(view, *context, *surface, backend);
}

void empty_view_forgets_layer_history() {
    std::atomic<bool> replacement{false};
    DawnBackend backend(gpu());
    Viewport2DRenderer renderer(gpu());
    Viewport2DView view(gpu(), backend, renderer);
    renderer.set_tile_callback([&](std::string_view, const TileCoord2D&) {
        const bool next = replacement.load();
        return tile<std::uint8_t>(TilePixelFormat::R8, [next](unsigned, unsigned) { return next ? 200 : 80; },
            13, 9, next ? 1 : 5);
    });
    Viewport2DState state;
    state.view_id = "map";
    state.camera = {6.5, 4.5, 1};
    state.layers = {layer("image")};
    view.set_state(state);
    renderer.invalidate_layer("image", 5);
    Target target(13, 9);
    const auto ready = [](auto stats) { return stats.cached_tiles == 1; };
    wait_for(renderer, view.state(), target, ready);
    expect(target, 6, 4, {80, 80, 80, 255});

    state.layers.clear();
    state.empty_message = "Open an image";
    view.set_state(state);
    replacement = true;
    state.empty_message.clear();
    state.layers = {layer("image")};
    view.set_state(state);
    wait_for(renderer, view.state(), target, ready);
    expect(target, 6, 4, {200, 200, 200, 255});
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

using Color = std::array<std::uint8_t, 4>;

Viewport2DState fit_state(int columns = 3) {
    Viewport2DState state;
    state.layers = {layer("slide")};
    auto& slide = state.layers.front();
    slide.width = columns * 16;
    slide.height = 16;
    slide.pixel_size = 1.5;
    slide.tile_size = 8;
    slide.level_scales = {2, 1};
    slide.overview_source_pixel_limit = 64;
    state.camera.fit_bounds({0, 0, slide.width * slide.pixel_size, slide.height * slide.pixel_size}, columns * 8, 8);
    return state;
}

TileData2D fit_tile(std::string_view, const TileCoord2D& coord) {
    const Color color = coord.tx == 1 ? Color{0, 200, 0, 255} : Color{200, 0, 0, 255};
    return tile<Color>(TilePixelFormat::RGBA8, [color](unsigned, unsigned) { return color; }, 8, 8);
}

void cold_fit_presents_complete_level() {
    JobSystem jobs(1);
    std::atomic<unsigned> calls{0};
    Viewport2DRenderer renderer(gpu(), &jobs);
    renderer.set_limits({3 * 8 * 8 * 4, 2, 1});
    renderer.set_tile_callback([&](auto id, const auto& coord) {
        ++calls;
        return fit_tile(id, coord);
    });
    const auto state = fit_state();
    Target target(24, 8);
    target.draw(renderer, state);
    for (unsigned resident : {1u, 2u}) {
        jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
        target.draw(renderer, state);
        check(renderer.stats().cached_tiles == resident && renderer.needs_render(),
            "a cold fit continues uploading within the frame budget");
        expect(target, 12, 4, {0, 0, 0, 0});
        expect(target, 4, 4, {0, 0, 0, 0});
    }
    target.draw(renderer, state);
    check(calls == 3 && !renderer.needs_render(), "only display tiles were fetched");
    expect(target, 4, 4, {200, 0, 0, 255});
    expect(target, 12, 4, {0, 200, 0, 255});
    expect(target, 20, 4, {200, 0, 0, 255});
}

template<class Move>
void check_cold_fit_navigation(int width, Move move) {
    JobSystem jobs(1);
    std::promise<void> release;
    std::atomic<unsigned> wakes{0};
    Viewport2DRenderer renderer(gpu(), &jobs, [&] { ++wakes; });
    renderer.set_limits({3 * 8 * 8 * 4, 1, 1});
    renderer.set_tile_callback([gate = release.get_future().share()](auto id, const auto& coord) {
        if (coord.tx != 1) gate.wait();
        return fit_tile(id, coord);
    });
    auto state = fit_state();
    const auto& slide = state.layers.front();
    state.fit_layer_id = slide.id;
    Target target(width, 8);
    target.draw(renderer, state);
    jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
    target.draw(renderer, state);
    check(wakes == 1 && !renderer.needs_render(), "waiting for a stalled edge does not spin");
    expect(target, width / 2, 4, {0, 0, 0, 0});
    const auto fit = state.camera;
    Target smaller(width / 2, 4);
    state.camera.fit_bounds({0, 0, slide.width * slide.pixel_size, slide.height * slide.pixel_size},
        smaller.width, smaller.height);
    smaller.draw(renderer, state);
    expect(smaller, smaller.width / 2, 2, {0, 0, 0, 0});
    state.camera = fit;
    target.draw(renderer, state);
    expect(target, width / 2, 4, {0, 0, 0, 0});

    state.fit_layer_id.clear();
    move(state.camera);
    target.draw(renderer, state);
    expect(target, width / 2, 4, {0, 200, 0, 255});
    state.camera = fit;
    target.draw(renderer, state);
    expect(target, width / 2, 4, {0, 200, 0, 255});
    release.set_value();
    wait_for(renderer, state, target, [](auto stats) { return stats.cached_tiles == 3; });
    expect(target, width / 2 + 8, 4, {200, 0, 0, 255});
}

void cold_fit_releases_on_navigation() {
    const auto pan = [](auto& camera) { camera.pan(1, 0); };
    check_cold_fit_navigation(24, pan);
    check_cold_fit_navigation(32, pan);
    check_cold_fit_navigation(24, [](auto& camera) { camera.zoom *= 0.75; });
}

void cold_fit_bypasses_unavailable_coverage() {
    JobSystem jobs(1);
    const auto show_center = [&](Viewport2DRenderer& renderer, int columns = 3) {
        const auto state = fit_state(columns);
        Target target(columns * 8, 8);
        target.draw(renderer, state);
        jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
        target.draw(renderer, state);
        if (columns == 3) expect(target, 12, 4, {0, 200, 0, 255});
        else expect(target, target.width / 2, 4, {200, 0, 0, 255});
    };
    for (const int columns : {3, 129}) {
        Viewport2DRenderer renderer(gpu(), &jobs);
        renderer.set_limits({columns == 3 ? 2u * 8 * 8 * 4 : 1024u * 1024, 1, 1});
        renderer.set_tile_callback(fit_tile);
        show_center(renderer, columns);
    }
    for (const bool failed : {false, true}) {
        Viewport2DRenderer renderer(gpu(), &jobs);
        renderer.set_limits({3 * 8 * 8 * 4, 2, 2});
        renderer.set_tile_callback([failed](auto id, const auto& coord) -> std::optional<TileData2D> {
            if (coord.tx) return fit_tile(id, coord);
            if (failed) throw std::runtime_error("No tile data");
            return {};
        });
        show_center(renderer);
    }
    Viewport2DRenderer renderer(gpu(), &jobs);
    renderer.set_limits({3 * 8 * 8 * 4, 1, 1});
    renderer.set_tile_callback(fit_tile);
    renderer.set_overview_callback([](auto, auto, auto, int, int) { return std::make_shared<TileData2D>(); });
    show_center(renderer);
}

void overview_then_detail() {
    JobSystem jobs(1);
    std::promise<void> release;
    Viewport2DRenderer renderer(gpu(), &jobs);
    renderer.set_limits({1024, 2, 1});
    renderer.set_tile_callback([gate = release.get_future().share()](std::string_view, const TileCoord2D& coord) {
        gate.wait();
        const Color color = coord.tx == 0 ? Color{0, 200, 0, 128} : Color{0, 0, 0, 0};
        return tile<Color>(TilePixelFormat::RGBA8, [color](unsigned, unsigned) { return color; }, 8, 8);
    });
    const auto image = std::make_shared<TileData2D>(tile<Color>(TilePixelFormat::RGBA8,
        [](unsigned x, unsigned) { return x < 2 ? Color{0, 0, 200, 255} : Color{200, 0, 0, 255}; }, 4, 2));
    unsigned lookups = 0;
    renderer.set_overview_callback([&](auto view, auto id, auto revision, int z, int t) {
        check(view == "slide" && id == "base" && revision == 1 && z == 2 && t == 3, "overview identity");
        ++lookups;
        return image;
    });
    Viewport2DState state;
    state.view_id = "slide";
    state.layers = {layer("base")};
    auto& base = state.layers.front();
    base.width = 16;
    base.height = base.tile_size = 8;
    base.pixel_size = 1.5;
    state.camera = {12, 6, 2.0 / 3, 0, 2, 3};
    const auto fit = state.camera;
    Target target(16, 8);
    target.draw(renderer, state);
    check(renderer.stats().gpu_bytes == 32 && renderer.stats().uploads_this_frame == 1 &&
        renderer.stats().in_flight == 2, "first paint uploads the overview while both tiles wait");
    expect(target, 0, 0, {0, 0, 200, 255});
    expect(target, 15, 7, {200, 0, 0, 255});

    state.camera.zoom *= 2;
    state.camera.pan(-8, 0);
    target.draw(renderer, state);
    expect(target, 7, 4, {200, 0, 0, 255});
    state.camera = fit;
    state.camera.rotation_deg = 90;
    Target rotated(8, 16);
    rotated.draw(renderer, state);
    expect(rotated, 4, 0, {0, 0, 200, 255});
    expect(rotated, 4, 15, {200, 0, 0, 255});
    check(lookups == 1, "navigation reprojects the cached overview");

    state.camera = fit;
    release.set_value();
    jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
    target.draw(renderer, state);
    check(renderer.stats().uploads_this_frame == 1 && renderer.needs_render(), "second detail upload waits a frame");
    expect(target, 4, 4, {0, 100, 0, 128});
    expect(target, 14, 4, {200, 0, 0, 255});
    target.draw(renderer, state);
    expect(target, 4, 4, {0, 100, 0, 128});
    expect(target, 14, 4, {0, 0, 0, 0});
    renderer.set_overview_callback({});
    target.draw(renderer, state);
    check(renderer.stats().gpu_bytes == 512 && !renderer.stats().uploads_this_frame, "clearing retains detail");
    expect(target, 4, 4, {0, 100, 0, 128});
}

void overview_fills_partial_parent_gaps() {
    Viewport2DRenderer renderer(gpu());
    renderer.set_tile_callback([](std::string_view, const TileCoord2D& coord) -> std::optional<TileData2D> {
        if (!coord.level || coord.tx) return {};
        return tile<Color>(TilePixelFormat::RGBA8, [](unsigned, unsigned) { return Color{200, 0, 0, 128}; }, 8, 6);
    });
    const auto image = std::make_shared<TileData2D>(tile<Color>(TilePixelFormat::RGBA8,
        [](unsigned, unsigned) { return Color{0, 0, 200, 255}; }, 3, 1));
    renderer.set_overview_callback([image](auto, auto, auto, int, int) { return image; });
    Viewport2DState state;
    state.camera = {6, 2, 2};
    state.layers = {layer("base")};
    auto& base = state.layers.front();
    base.width = 24;
    base.height = base.tile_size = 8;
    base.level_scales = {1, 1.5};
    base.pixel_size = 0.5;
    base.opacity = 0.5;
    Target target(24, 8);
    wait_for(renderer, state, target, [](auto stats) { return stats.parent_fallbacks == 2; });
    expect(target, 11, 4, {50, 0, 0, 64});
    expect(target, 12, 4, {0, 0, 100, 128});
    expect(target, 23, 4, {0, 0, 100, 128});
}

void overview_identity_and_limits() {
    Viewport2DRenderer renderer(gpu());
    auto image = std::make_shared<TileData2D>(tile<Color>(TilePixelFormat::RGBA8,
        [](unsigned, unsigned) { return Color{0, 200, 0, 255}; }, 2, 2));
    renderer.set_overview_callback([&](auto view, auto id, auto, int z, int t) {
        return view == "slide" && id == "base" && !z && !t ? image : nullptr;
    });
    Viewport2DState state;
    state.view_id = "slide";
    state.camera = {6.5, 4.5, 1};
    state.layers = {layer("base")};
    auto& base = state.layers.front();
    Target target(13, 9);
    const auto show = [&](bool visible) {
        target.draw(renderer, state);
        expect(target, 6, 4, {0, visible ? 200 : 0, 0, visible ? 255 : 0});
    };
    renderer.set_limits({15, 1, 1});
    show(false);
    renderer.set_limits({16, 1, 0});
    show(false);
    check(!renderer.needs_render(), "disabled uploads do not spin");
    renderer.set_limits({16, 1, 1});
    base.overview_source_pixel_limit = 4;
    show(true);
    base.overview_source_pixel_limit = 3;
    show(false);
    base.overview_source_pixel_limit = 64 * 1024 * 1024 + 1;
    show(false);
    base.overview_source_pixel_limit.reset();
    image->format = TilePixelFormat::R8;
    show(false);
    image->format = TilePixelFormat::RGBA8;
    show(true);
    state.camera.plane_z = 1;
    show(false);
    state.camera.plane_z = 0;
    state.camera.plane_t = 1;
    show(false);
    state.camera.plane_t = 0;
    show(true);
    state.view_id = "other";
    show(false);
    state.view_id = "slide";
    show(true);
    base.id = "other";
    show(false);
    base.id = "base";
    show(true);
    renderer.invalidate_layer("base", 2);
    show(false);
    image->revision = 2;
    show(true);
    base.revision = 3;
    show(false);
}

void overview_provider_changes() {
    Viewport2DRenderer renderer(gpu());
    Viewport2DState state;
    state.camera = {6.5, 4.5, 1};
    state.layers = {layer("base"), layer("extra")};
    Target target(13, 9);
    auto first = std::make_shared<TileData2D>(tile<Color>(TilePixelFormat::RGBA8,
        [](unsigned, unsigned) { return Color{200, 0, 0, 255}; }, 1, 1));
    const auto second = std::make_shared<TileData2D>(tile<Color>(TilePixelFormat::RGBA8,
        [](unsigned, unsigned) { return Color{0, 200, 0, 255}; }, 1, 1));
    unsigned calls = 0;
    const auto replacement = [&](auto, auto id, auto, int, int) -> std::shared_ptr<const TileData2D> {
        if (id != "base") return {};
        if (++calls == 1) renderer.render(target.texture, state, target.width, target.height);
        return second;
    };
    const std::weak_ptr<TileData2D> lifetime = first;
    renderer.set_overview_callback([&, image = std::move(first)](auto, auto, auto, int, int) {
        renderer.set_overview_callback(replacement);
        check(!lifetime.expired(), "the old provider survives until its lookup returns");
        return image;
    });
    target.draw(renderer, state);
    check(!renderer.stats().gpu_bytes && renderer.needs_render(), "a replaced lookup cannot populate the cache");
    expect(target, 6, 4, {0, 0, 0, 0});
    target.draw(renderer, state);
    check(calls == 1 && renderer.stats().gpu_bytes == 4 && renderer.stats().uploads_this_frame == 1,
        "recursive rendering does not charge a duplicate upload");
    expect(target, 6, 4, {0, 200, 0, 255});

    renderer.set_overview_callback([&](auto, auto, auto, int, int) {
        renderer.set_overview_callback({});
        return second;
    });
    target.draw(renderer, state);
    expect(target, 6, 4, {0, 0, 0, 0});
    renderer.set_overview_callback([&](auto, auto, auto, int, int) {
        renderer.invalidate_layer("base", 2);
        return second;
    });
    target.draw(renderer, state);
    expect(target, 6, 4, {0, 0, 0, 0});
}

void overview_releases_blocked_detail() {
    JobSystem jobs(1);
    Viewport2DRenderer renderer(gpu(), &jobs);
    renderer.set_limits({28, 2, 2});
    renderer.set_tile_callback([](std::string_view, const TileCoord2D& coord) {
        const Color color = coord.tx ? Color{0, 200, 0, 255} : Color{200, 0, 0, 255};
        return tile<Color>(TilePixelFormat::RGBA8, [color](unsigned, unsigned) { return color; }, coord.tx ? 3 : 4, 1);
    });
    const auto image = std::make_shared<TileData2D>(tile<Color>(TilePixelFormat::RGBA8,
        [](unsigned, unsigned) { return Color{0, 0, 200, 255}; }, 4, 1));
    renderer.set_overview_callback([image](auto, auto, auto, int, int) { return image; });
    Viewport2DState state;
    state.camera = {4, 0.5, 1};
    state.layers = {layer("base")};
    auto& base = state.layers.front();
    base.width = 7;
    base.height = 1;
    base.tile_size = 4;
    base.overview_source_pixel_limit = 4;
    Target target(8, 1);
    target.draw(renderer, state);
    jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
    target.draw(renderer, state);
    check(!renderer.stats().evictions && renderer.stats().gpu_bytes == 28 && renderer.stats().uploads_this_frame == 1,
        "an oversized tile cannot displace the smaller resident detail beside a protected overview");
    expect(target, 1, 0, {0, 0, 200, 255});
    expect(target, 5, 0, {0, 200, 0, 255});

    base.overview_source_pixel_limit = 3;
    target.draw(renderer, state);
    jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
    target.draw(renderer, state);
    expect(target, 1, 0, {200, 0, 0, 255});
    expect(target, 5, 0, {0, 200, 0, 255});
}

void overview_survives_plan_and_cache_limits() {
    JobSystem jobs(1);
    Viewport2DRenderer renderer(gpu(), &jobs);
    renderer.set_limits({8, 1, 1});
    renderer.set_tile_callback([](std::string_view, const TileCoord2D&) {
        return tile<Color>(TilePixelFormat::RGBA8, [](unsigned, unsigned) { return Color{0, 200, 0, 255}; }, 1, 1);
    });
    const auto image = std::make_shared<TileData2D>(tile<Color>(TilePixelFormat::RGBA8,
        [](unsigned, unsigned) { return Color{0, 0, 200, 255}; }, 1, 1));
    renderer.set_overview_callback([image](auto, auto, auto, int, int) { return image; });
    Viewport2DState state;
    state.camera = {64, 32, 1};
    state.layers = {layer("base")};
    auto& base = state.layers.front();
    base.width = 128;
    base.height = 64;
    base.tile_size = 1;
    Target target(128, 64);
    target.draw(renderer, state);
    for (int x : {63, 64}) {
        jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
        target.draw(renderer, state);
        check(renderer.stats().gpu_bytes == 8 && renderer.stats().uploads_this_frame == 1,
            "overview and one changing detail share the cache");
        expect(target, x, 31, {0, 200, 0, 255});
        expect(target, 0, 0, {0, 0, 200, 255});
        expect(target, 127, 63, {0, 0, 200, 255});
    }
    expect(target, 63, 31, {0, 0, 200, 255});

    renderer.set_limits({4, 1, 1});
    jobs.submit<int>([](JobProgress&) { return 0; }, {}).wait();
    target.draw(renderer, state);
    check(renderer.stats().gpu_bytes == 4, "the last four bytes preserve whole-layer coverage");
    expect(target, 64, 31, {0, 0, 200, 255});
    expect(target, 0, 0, {0, 0, 200, 255});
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
    state.vectors[0].label = "Area";
    state.vectors[0].label_anchor = Point2D{5, 5};
    target.draw(renderer, state);
    check(renderer.stats().overlay_rebuilds == 1, "changing only the caption keeps the cached shape overlay");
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
        {"viewport_interaction_modes", viewport_interaction_modes},
        {"empty_view_forgets_layer_history", empty_view_forgets_layer_history},
        {"filtered_tiles", filtered_tiles},
        {"scalar_tiles", scalar_tiles},
        {"label_tiles", label_tiles},
        {"label_outlines_cross_tile_boundaries", label_outlines_cross_tile_boundaries},
        {"borrowed_jobs_and_view_switch", borrowed_jobs_and_view_switch},
        {"borrowed_jobs_drop_late_completions", borrowed_jobs_drop_late_completions},
        {"cold_cache_walks_past_missing_parent", cold_cache_walks_past_missing_parent},
        {"cold_fit_presents_complete_level", cold_fit_presents_complete_level},
        {"cold_fit_releases_on_navigation", cold_fit_releases_on_navigation},
        {"cold_fit_bypasses_unavailable_coverage", cold_fit_bypasses_unavailable_coverage},
        {"overview_then_detail", overview_then_detail},
        {"overview_fills_partial_parent_gaps", overview_fills_partial_parent_gaps},
        {"overview_identity_and_limits", overview_identity_and_limits},
        {"overview_provider_changes", overview_provider_changes},
        {"overview_releases_blocked_detail", overview_releases_blocked_detail},
        {"overview_survives_plan_and_cache_limits", overview_survives_plan_and_cache_limits},
        {"vectors_and_overlay_cache", vectors_and_overlay_cache},
        {"parent_fallback_and_eviction", parent_fallback_and_eviction},
    });
}

