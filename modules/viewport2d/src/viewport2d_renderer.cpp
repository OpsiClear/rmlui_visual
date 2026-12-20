#include <rmlui_visual/viewport2d.hpp>

#include "viewport2d_shaders.hpp"
#include "viewport2d_vectors.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <thread>
#include <tuple>
#include <utility>

namespace rmlui_visual {
namespace {

using viewport2d_detail::Sampling;
using viewport2d_detail::rgba;

struct Key {
    std::string layer;
    TileCoord2D coord;
    bool overview = false;
    bool operator<(const Key& other) const {
        return std::tie(layer, coord, overview) < std::tie(other.layer, other.coord, other.overview);
    }
    bool operator==(const Key&) const = default;
};

struct PixelLayout {
    wgpu::TextureFormat format;
    Sampling sampling;
    std::uint32_t bytes;
};

PixelLayout pixel_layout(TilePixelFormat format) {
    using Format = wgpu::TextureFormat;
    switch (format) {
    case TilePixelFormat::RGBA8: return {Format::RGBA8Unorm, Sampling::Filtered, 4};
    case TilePixelFormat::R8: return {Format::R8Unorm, Sampling::Gray, 1};
    case TilePixelFormat::R16UInt: return {Format::R16Uint, Sampling::ScalarUInt, 2};
    case TilePixelFormat::R32F: return {Format::R32Float, Sampling::ScalarFloat, 4};
    case TilePixelFormat::R8UInt: return {Format::R8Uint, Sampling::Label, 1};
    case TilePixelFormat::R16Label: return {Format::R16Uint, Sampling::Label, 2};
    }
    return {Format::Undefined, Sampling::Filtered, 0};
}

struct CachedTile {
    wgpu::TextureView view;
    Sampling sampling;
    std::uint32_t width, height;
    std::size_t bytes, accessed;
};

struct TileVertex { float x, y, u, v; };

struct TileParams {
    std::array<float, 4> tint{1, 1, 1, 1};
    std::array<float, 4> range{0, 1, 1, 1};
    std::array<float, 4> outline{1, 1, 1, 1};
    std::array<float, 4> radius{};
    std::array<std::uint32_t, 4> borders{};
};

struct Pipeline {
    wgpu::BindGroupLayout bindings;
    wgpu::RenderPipeline render;
};

Pipeline tile_pipeline(const wgpu::Device& device, Sampling sampling, bool additive) {
    const auto code = viewport2d_detail::tile_shader(sampling);
    wgpu::ShaderSourceWGSL source;
    source.code = code.c_str();
    wgpu::ShaderModuleDescriptor shader;
    shader.nextInChain = &source;
    const auto module = device.CreateShaderModule(&shader);
    wgpu::BindGroupLayoutEntry entries[8]{};
    const std::uint32_t count = sampling == Sampling::Label ? 8 : 3;
    for (std::uint32_t i = 0; i < count; ++i) {
        entries[i].binding = i;
        entries[i].visibility = wgpu::ShaderStage::Fragment;
    }
    entries[0].buffer.type = wgpu::BufferBindingType::Uniform;
    entries[0].buffer.hasDynamicOffset = true;
    entries[0].buffer.minBindingSize = sizeof(TileParams);
    entries[1].texture.viewDimension = wgpu::TextureViewDimension::e2D;
    using SampleType = wgpu::TextureSampleType;
    entries[1].texture.sampleType = sampling == Sampling::ScalarFloat ? SampleType::UnfilterableFloat :
        (sampling == Sampling::ScalarUInt || sampling == Sampling::Label ? SampleType::Uint : SampleType::Float);
    entries[2].sampler.type = wgpu::SamplerBindingType::Filtering;
    for (std::uint32_t i = 3; i < count; ++i) {
        entries[i].texture.viewDimension = wgpu::TextureViewDimension::e2D;
        entries[i].texture.sampleType = i == 3 ? SampleType::Float : SampleType::Uint;
    }
    wgpu::BindGroupLayoutDescriptor bindings;
    bindings.entryCount = count;
    bindings.entries = entries;
    Pipeline out;
    out.bindings = device.CreateBindGroupLayout(&bindings);
    wgpu::PipelineLayoutDescriptor layout;
    layout.bindGroupLayoutCount = 1;
    layout.bindGroupLayouts = &out.bindings;

    wgpu::VertexAttribute attrs[2]{};
    attrs[0].format = attrs[1].format = wgpu::VertexFormat::Float32x2;
    attrs[1].offset = offsetof(TileVertex, u);
    attrs[1].shaderLocation = 1;
    wgpu::VertexBufferLayout vertices;
    vertices.arrayStride = sizeof(TileVertex);
    vertices.attributeCount = 2;
    vertices.attributes = attrs;
    wgpu::BlendState blend;
    blend.color.srcFactor = blend.alpha.srcFactor = wgpu::BlendFactor::One;
    blend.color.dstFactor = additive ? wgpu::BlendFactor::One : wgpu::BlendFactor::OneMinusSrcAlpha;
    blend.alpha.dstFactor = blend.color.dstFactor;
    wgpu::ColorTargetState color;
    color.format = wgpu::TextureFormat::RGBA8Unorm;
    color.blend = &blend;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fragment";
    fragment.targetCount = 1;
    fragment.targets = &color;
    wgpu::RenderPipelineDescriptor pipeline;
    pipeline.layout = device.CreatePipelineLayout(&layout);
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = "vertex";
    pipeline.vertex.bufferCount = 1;
    pipeline.vertex.buffers = &vertices;
    pipeline.fragment = &fragment;
    out.render = device.CreateRenderPipeline(&pipeline);
    return out;
}

wgpu::RenderPassEncoder begin_pass(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& target) {
    wgpu::RenderPassColorAttachment attachment;
    attachment.view = target;
    attachment.loadOp = wgpu::LoadOp::Clear;
    attachment.storeOp = wgpu::StoreOp::Store;
    wgpu::RenderPassDescriptor pass;
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &attachment;
    return encoder.BeginRenderPass(&pass);
}

double scale_at(const Viewport2DLayerSpec& layer, int level) {
    return layer.level_scales.empty() ? std::ldexp(1.0, level) : layer.level_scales[level];
}

double span_at(const Viewport2DLayerSpec& layer, int level) {
    return layer.tile_size * layer.pixel_size * scale_at(layer, level);
}

std::uint64_t overview_pixel_limit(const Viewport2DLayerSpec& layer) {
    const auto limit = layer.overview_source_pixel_limit.value_or(4 * 1024 * 1024);
    return limit <= 64 * 1024 * 1024 ? limit : 0;
}

Viewport2DBounds tile_bounds(const Viewport2DLayerSpec& layer, const TileCoord2D& coord) {
    const auto span = span_at(layer, coord.level);
    return {coord.tx * span, coord.ty * span, std::min((coord.tx + 1.0) * span, layer.width * layer.pixel_size),
        std::min((coord.ty + 1.0) * span, layer.height * layer.pixel_size)};
}

std::vector<int> parent_levels(const Viewport2DLayerSpec& layer, int level) {
    std::vector<int> parents;
    if (layer.level_scales.empty()) {
        for (int i = level + 1; i <= std::min(1023, layer.max_level); ++i) parents.push_back(i);
    } else {
        for (std::size_t i = 0; i < layer.level_scales.size(); ++i)
            if (layer.level_scales[i] > scale_at(layer, level) && std::isfinite(layer.level_scales[i]))
                parents.push_back(static_cast<int>(i));
        std::stable_sort(parents.begin(), parents.end(),
            [&](int a, int b) { return scale_at(layer, a) < scale_at(layer, b); });
    }
    return parents;
}

std::vector<TileCoord2D> parent_coords(const Viewport2DLayerSpec& layer, TileCoord2D child,
        const Viewport2DBounds& bounds, int level) {
    const auto span = span_at(layer, level);
    if (!(span > 0) || !std::isfinite(span)) return {};
    const auto x0 = std::floor(bounds.min_x / span), y0 = std::floor(bounds.min_y / span);
    const auto x1 = std::max(x0, std::ceil(bounds.max_x / span) - 1);
    const auto y1 = std::max(y0, std::ceil(bounds.max_y / span) - 1);
    if (x1 > std::numeric_limits<int>::max() || y1 > std::numeric_limits<int>::max()) return {};
    std::vector<TileCoord2D> out;
    for (auto y = static_cast<std::int64_t>(y0); y <= y1; ++y)
        for (auto x = static_cast<std::int64_t>(x0); x <= x1; ++x)
            out.push_back({level, static_cast<int>(x), static_cast<int>(y), child.plane_z, child.plane_t});
    return out;
}

Viewport2DBounds intersection(Viewport2DBounds a, Viewport2DBounds b) {
    return {std::max(a.min_x, b.min_x), std::max(a.min_y, b.min_y),
        std::min(a.max_x, b.max_x), std::min(a.max_y, b.max_y)};
}

bool nonempty(const Viewport2DBounds& box) {
    return box.min_x < box.max_x && box.min_y < box.max_y;
}

void append_uncovered(std::vector<Viewport2DBounds>& out, Viewport2DBounds box, Viewport2DBounds covered) {
    for (const auto& rest : {Viewport2DBounds{box.min_x, box.min_y, box.max_x, covered.min_y},
             {box.min_x, covered.max_y, box.max_x, box.max_y},
             {box.min_x, covered.min_y, covered.min_x, covered.max_y},
             {covered.max_x, covered.min_y, box.max_x, covered.max_y}}) {
        if (nonempty(rest)) out.push_back(rest);
    }
}

template<class Visitor>
bool visit_parents(const Viewport2DLayerSpec& layer, TileCoord2D child, Viewport2DBounds bounds,
        const std::vector<int>& levels, Visitor visit, std::vector<Viewport2DBounds>* gaps = nullptr) {
    if (levels.empty()) {
        if (gaps) gaps->push_back(bounds);
        return false;
    }
    // Declared scales need not nest. Carve out each painted region before trying a coarser level.
    std::vector<Viewport2DBounds> remaining{bounds}, next;
    bool used = false;
    for (const auto level : levels) {
        for (const auto parent : parent_coords(layer, child, bounds, level)) {
            const auto area = tile_bounds(layer, parent);
            next.clear();
            for (const auto box : remaining) {
                const auto covered = intersection(box, area);
                if (!nonempty(covered) || !visit(parent, covered, area)) {
                    next.push_back(box);
                    continue;
                }
                used = true;
                append_uncovered(next, box, covered);
            }
            remaining.swap(next);
            if (remaining.empty()) return true;
        }
    }
    if (gaps) gaps->insert(gaps->end(), remaining.begin(), remaining.end());
    return used;
}

float opacity(double value) { return value > 0 ? static_cast<float>(std::min(1.0, value)) : 0.f; }

class CallbackSource final : public TileSource2D {
    Viewport2DRenderer::FetchTile fetch_;

public:
    explicit CallbackSource(Viewport2DRenderer::FetchTile fetch) : fetch_(std::move(fetch)) {}
    std::optional<TileData2D> fetch_tile(std::string_view layer_id, const TileCoord2D& coord) override {
        return fetch_(layer_id, coord);
    }
};

}

struct Viewport2DRenderer::Impl {
    struct Request {
        Key key;
        std::uint64_t revision;
        JobHandle job;
        std::optional<TileData2D> tile;
        bool abandoned = false, ready = false, fetched = false;
    };
    struct Completion {
        std::uint64_t id;
        std::optional<TileData2D> tile;
        bool fetched = false;
    };
    struct Mailbox {
        std::atomic<bool> wake_pending{false};
        std::mutex mutex;
        std::function<void()> wake;
        std::vector<Completion> completed;
    };
    struct FirstFit {
        using Clock = std::chrono::steady_clock;
        std::string layer;
        Viewport2DCamera camera;
        std::optional<Clock::time_point> deadline = Clock::now() + std::chrono::seconds(10);
        std::jthread alarm{};

        bool expired() const { return deadline && Clock::now() >= *deadline; }

        void watch(const std::shared_ptr<Mailbox>& mailbox) {
            if (alarm.joinable() || !mailbox->wake) return;
            // A stalled fetch may occupy the only worker. Wake event-driven hosts without polling or using that pool.
            alarm = std::jthread([mailbox, until = *deadline](std::stop_token stop) {
                std::condition_variable_any timer;
                std::function<void()> wake;
                {
                    std::unique_lock lock(mailbox->mutex);
                    timer.wait_until(lock, stop, until, [] { return false; });
                    if (!stop.stop_requested()) wake = mailbox->wake;
                }
                if (wake) wake();
            });
        }
    };
    struct LayerPlan {
        const Viewport2DLayerSpec* layer;
        std::uint64_t revision;
        std::vector<PlannedTile2D> plan;
        std::vector<int> parents;
        const Key* overview;
    };
    struct CachedPalette {
        std::vector<Rgba8> colors;
        wgpu::Texture texture;
        wgpu::TextureView view;
    };
    struct Draw {
        const Pipeline* pipeline;
        wgpu::TextureView view;
        TileParams params;
        wgpu::TextureView palette;
        std::array<wgpu::TextureView, 4> neighbors;
        std::uint32_t vertex_count = 6;
    };

    wgpu::Device device;
    wgpu::Queue queue;
    std::unique_ptr<JobSystem> owned_jobs;
    JobSystem& jobs;
    std::shared_ptr<Mailbox> mailbox = std::make_shared<Mailbox>();
    std::shared_ptr<TileSource2D> source;
    std::shared_ptr<const FindOverview> find_overview;
    std::map<std::uint64_t, Request> requests;
    std::optional<std::string> current_view_id_;
    std::optional<FirstFit> first_fit;
    Limits limits;
    Viewport2DRenderStats stats;
    struct MissingTile {
        std::size_t accessed = 0;
        int attempts = 0;
        std::chrono::steady_clock::time_point retry_after{};
    };
    std::map<Key, CachedTile> tiles;
    std::map<Key, MissingTile> missing;
    std::set<Key> requested_view, budget_blocked;
    std::map<std::string, std::uint64_t, std::less<>> revisions, invalidations;
    std::map<std::string, CachedPalette, std::less<>> palettes;
    std::map<std::pair<Sampling, bool>, Pipeline> pipelines;
    std::uint64_t next_request = 0;
    std::size_t access = 0;
    std::uint32_t max_dimension = 0;
    bool dirty = true, rendering = false;
    wgpu::Sampler sampler;
    wgpu::Texture overlay;
    wgpu::TextureView overlay_view;
    wgpu::Buffer tile_vbo, tile_ubo;
    std::size_t tile_vbo_cap = 0, tile_ubo_cap = 0;
    std::vector<std::uint8_t> tile_uniform_scratch, upload_staging;
    struct TileBindKey {
        const Pipeline* pipeline;
        WGPUTextureView view;
        WGPUTextureView palette;
        std::array<WGPUTextureView, 4> neighbors;
        bool operator<(const TileBindKey& o) const {
            return std::tie(pipeline, view, palette, neighbors) < std::tie(o.pipeline, o.view, o.palette, o.neighbors);
        }
    };
    wgpu::RenderPipeline geometry_pipeline, marker_pipeline;
    viewport2d_detail::VectorBuffers overlay_vector_buffers, preview_vector_buffers;
    std::map<TileBindKey, wgpu::BindGroup> tile_bind_groups;
    Viewport2DState overlay_state;
    int overlay_width = 0, overlay_height = 0;
    float overlay_dpr = 0;

    Impl(GpuDevice& gpu, JobSystem* workers, std::function<void()> wake)
        : device(gpu.device()), queue(gpu.queue()),
          owned_jobs(workers ? nullptr : std::make_unique<JobSystem>(4)),
          jobs(workers ? *workers : *owned_jobs) {
        mailbox->wake = std::move(wake);
        wgpu::Limits device_limits;
        if (device.GetLimits(&device_limits) == wgpu::Status::Success)
            max_dimension = device_limits.maxTextureDimension2D;
        wgpu::SamplerDescriptor desc;
        desc.minFilter = desc.magFilter = wgpu::FilterMode::Linear;
        sampler = device.CreateSampler(&desc);
    }

    ~Impl() {
        for (auto& [id, request] : requests) request.job.cancel();
        const std::lock_guard lock(mailbox->mutex);
        mailbox->wake = {};
    }

    const Pipeline& pipeline(Sampling sampling, bool additive) {
        const auto key = std::make_pair(sampling, additive);
        const auto found = pipelines.find(key);
        if (found != pipelines.end()) return found->second;
        return pipelines.emplace(key, tile_pipeline(device, sampling, additive)).first->second;
    }

    bool missing_blocked(const Key& key, std::chrono::steady_clock::time_point now) const {
        const auto it = missing.find(key);
        return it != missing.end() && (it->second.attempts >= 4 || now < it->second.retry_after);
    }

    void request(const Key& key, std::uint64_t revision, const std::set<Key>& desired,
            std::chrono::steady_clock::time_point now) {
        auto& pending = requests;
        if (!source || missing_blocked(key, now) || tiles.count(key) || budget_blocked.count(key)) return;
        if (std::any_of(pending.begin(), pending.end(), [&](const auto& entry) {
                return !entry.second.abandoned && entry.second.key == key;
            })) return;
        auto active_pending = static_cast<std::size_t>(std::count_if(pending.begin(), pending.end(),
            [](const auto& entry) { return !entry.second.abandoned; }));
        if (active_pending >= limits.max_pending_jobs) {
            for (auto& [id, entry] : pending) {
                if (!entry.abandoned && !entry.ready && !desired.count(entry.key)) {
                    entry.abandoned = true;
                    entry.job.cancel();
                    --active_pending;
                    break;
                }
            }
        }
        if (active_pending >= limits.max_pending_jobs) return;
        const auto id = ++next_request;
        const std::weak_ptr<Mailbox> weak = mailbox;
        auto& entry = pending.emplace(id, Request{key, revision, {}, {}, false, false}).first->second;
        auto result = std::make_shared<Completion>(Completion{id, {}, false});
        entry.job = jobs.submit<int>(
            [captured = source, key, result](JobProgress&) {
                try {
                    result->tile = captured->fetch_tile(key.layer, key.coord);
                } catch (...) {
                    result->tile.reset();
                }
                result->fetched = true;
                return 0;
            }, {}, [weak, result] {
                if (const auto state = weak.lock()) {
                    std::function<void()> wake;
                    {
                        const std::lock_guard lock(state->mutex);
                        state->completed.push_back(std::move(*result));
                        state->wake_pending = true;
                        wake = state->wake;
                    }
                    if (wake) wake();
                }
            });
    }

    void erase_tile(std::map<Key, CachedTile>::iterator entry) {
        stats.gpu_bytes -= entry->second.bytes;
        tiles.erase(entry);
        tile_bind_groups.clear();
    }

    bool evict(const std::set<Key>& visible, std::size_t incoming) {
        const auto target = limits.max_gpu_bytes - incoming;
        if (incoming && find_overview && stats.gpu_bytes > target) {
            // Do not sacrifice useful detail if protected coverage will still prevent the upload.
            auto needed = stats.gpu_bytes - target;
            for (const auto& [key, tile] : tiles) {
                if (key.overview && visible.count(key)) continue;
                needed -= std::min(needed, tile.bytes);
                if (!needed) break;
            }
            if (needed) return false;
        }
        struct EvictCandidate {
            int rank;
            std::size_t accessed;
            std::map<Key, CachedTile>::iterator it;
        };
        std::vector<EvictCandidate> candidates;
        candidates.reserve(tiles.size());
        for (auto it = tiles.begin(); it != tiles.end(); ++it) {
            const int rank = visible.count(it->first) ? (it->first.overview ? 2 : 1) : 0;
            candidates.push_back({rank, it->second.accessed, it});
        }
        std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
            return std::tie(a.rank, a.accessed) < std::tie(b.rank, b.accessed);
        });
        for (const auto& candidate : candidates) {
            if (stats.gpu_bytes <= target) break;
            if (candidate.rank > 0) budget_blocked.insert(candidate.it->first);
            else budget_blocked.clear();
            erase_tile(candidate.it);
            ++stats.evictions;
        }
        return true;
    }

    std::optional<CachedTile> upload(const TileData2D& data, const std::set<Key>& visible) {
        const auto layout = pixel_layout(data.format);
        if (!layout.bytes || !data.width || !data.height || data.width > max_dimension || data.height > max_dimension)
            return {};
        const auto row = data.width * layout.bytes;
        const auto stride = data.stride_bytes ? data.stride_bytes : row;
        const auto bytes = std::size_t(row) * data.height;
        if (stride < row || bytes > limits.max_gpu_bytes ||
            data.pixels.size() < std::size_t(stride) * (data.height - 1) + row) return {};
        if (!evict(visible, bytes)) return {};
        const auto padded = (row + 255u) & ~255u;
        upload_staging.resize(std::size_t(padded) * data.height);
        for (std::uint32_t y = 0; y < data.height; ++y)
            std::memcpy(upload_staging.data() + std::size_t(y) * padded, data.pixels.data() + std::size_t(y) * stride, row);
        wgpu::TextureDescriptor desc;
        desc.size = {data.width, data.height, 1};
        desc.format = layout.format;
        desc.usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding;
        auto texture = device.CreateTexture(&desc);
        wgpu::TexelCopyTextureInfo destination;
        destination.texture = texture;
        wgpu::TexelCopyBufferLayout rows;
        rows.bytesPerRow = padded;
        rows.rowsPerImage = data.height;
        queue.WriteTexture(&destination, upload_staging.data(), upload_staging.size(), &rows, &desc.size);
        stats.gpu_bytes += bytes;
        ++stats.uploads_this_frame;
        return CachedTile{texture.CreateView(), layout.sampling, data.width, data.height, bytes, ++access};
    }

    void prepare_overview(std::string_view view_id, const Key& key, const Viewport2DLayerSpec& layer,
            std::uint64_t revision, const std::set<Key>& visible) {
        const auto limit = overview_pixel_limit(layer);
        const auto fits = [&](const auto& image) { return std::uint64_t(image.width) * image.height <= limit; };
        const auto cached = tiles.find(key);
        if (cached != tiles.end()) {
            if (!fits(cached->second)) {
                erase_tile(cached);
                budget_blocked.clear();
            }
            return;
        }
        if (dirty || !limit || budget_blocked.count(key)) return;
        if (stats.uploads_this_frame >= limits.max_uploads_per_frame) {
            if (limits.max_uploads_per_frame) dirty = true;
            return;
        }
        const auto find = find_overview;
        const auto image = (*find)(view_id, key.layer, revision, key.coord.plane_z, key.coord.plane_t);
        if (dirty || !image || image->revision != revision || image->format != TilePixelFormat::RGBA8 || !fits(*image))
            return;
        if (auto uploaded = upload(*image, visible)) tiles.emplace(key, std::move(*uploaded));
    }

    void consume(const std::set<Key>& visible, const std::set<Key>& desired,
            std::chrono::steady_clock::time_point now) {
        auto& pending = requests;
        for (auto it = pending.begin(); it != pending.end();) {
            const auto& entry = it->second;
            if (!entry.ready) { ++it; continue; }
            if (!entry.abandoned && desired.count(entry.key)) {
                if (stats.uploads_this_frame >= limits.max_uploads_per_frame) { ++it; continue; }
                const auto& data = entry.tile;
                const bool revision_mismatch = data && data->revision && data->revision != entry.revision;
                if (!revision_mismatch) {
                    std::optional<CachedTile> uploaded;
                    if (data) uploaded = upload(*data, visible);
                    if (uploaded) {
                        tiles.emplace(entry.key, std::move(*uploaded));
                        missing.erase(entry.key);
                    } else if (entry.fetched && !data) {
                        auto& miss = missing[entry.key];
                        miss.accessed = ++access;
                        ++miss.attempts;
                        miss.retry_after = now + std::chrono::seconds(2 << std::min(miss.attempts - 1, 2));
                        if (missing.size() > 4096) {
                            const auto oldest = std::min_element(missing.begin(), missing.end(),
                                [](const auto& a, const auto& b) { return a.second.accessed < b.second.accessed; });
                            missing.erase(oldest);
                        }
                    } else {
                        budget_blocked.insert(entry.key);
                    }
                }
            }
            it = pending.erase(it);
        }
    }

    void clear_layer(std::string_view layer) {
        if (first_fit && first_fit->layer == layer) first_fit.reset();
        for (auto it = tiles.begin(); it != tiles.end();) {
            if (it->first.layer == layer) erase_tile(it++);
            else ++it;
        }
        for (auto it = missing.begin(); it != missing.end();) {
            if (it->first.layer == layer) it = missing.erase(it);
            else ++it;
        }
        for (auto& [id, entry] : requests) {
            if (entry.key.layer != layer) continue;
            entry.abandoned = true;
            entry.job.cancel();
        }
        stats.cached_tiles = tiles.size();
        budget_blocked.clear();
        dirty = true;
    }

    void clear() {
        first_fit.reset();
        for (auto& [id, entry] : requests) {
            entry.abandoned = true;
            entry.job.cancel();
        }
        tiles.clear();
        missing.clear();
        requested_view.clear();
        budget_blocked.clear();
        palettes.clear();
        tile_bind_groups.clear();
        stats.cached_tiles = stats.gpu_bytes = 0;
        dirty = true;
    }

    void reset_view() {
        clear();
        current_view_id_.reset();
        revisions.clear();
        invalidations.clear();
        overlay = nullptr;
        overlay_state = {};
    }

    void quad(std::vector<TileVertex>& vertices, const Viewport2DCamera& camera, Viewport2DBounds box,
            Viewport2DBounds tile, double w, double h) {
        const auto project = [&](double x, double y) {
            const auto p = camera.world_to_view(x, y, w, h);
            return TileVertex{float(2 * p.x / w - 1), float(1 - 2 * p.y / h),
                float((x - tile.min_x) / (tile.max_x - tile.min_x)),
                float((y - tile.min_y) / (tile.max_y - tile.min_y))};
        };
        const auto a = project(box.min_x, box.min_y), b = project(box.max_x, box.min_y);
        const auto c = project(box.min_x, box.max_y), d = project(box.max_x, box.max_y);
        vertices.insert(vertices.end(), {a, b, c, c, b, d});
    }

    wgpu::TextureView palette_for(const Viewport2DLayerSpec& layer) {
        auto [entry, inserted] = palettes.try_emplace(layer.id);
        if (!inserted && entry->second.view && entry->second.colors == layer.palette) return entry->second.view;
        constexpr std::uint32_t side = 256;
        std::vector<std::uint8_t> pixels(side * side * 4, 0);
        for (std::size_t i = 0; i < std::min(layer.palette.size(), pixels.size() / 4); ++i) {
            const auto& c = layer.palette[i];
            pixels[i * 4] = c.r;
            pixels[i * 4 + 1] = c.g;
            pixels[i * 4 + 2] = c.b;
            pixels[i * 4 + 3] = c.a;
        }
        wgpu::TextureDescriptor desc;
        desc.size = {side, side, 1};
        desc.format = wgpu::TextureFormat::RGBA8Unorm;
        desc.usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding;
        if (!entry->second.texture) {
            entry->second.texture = device.CreateTexture(&desc);
            entry->second.view = entry->second.texture.CreateView();
        }
        wgpu::TexelCopyTextureInfo destination;
        destination.texture = entry->second.texture;
        wgpu::TexelCopyBufferLayout rows;
        rows.bytesPerRow = side * 4;
        rows.rowsPerImage = side;
        queue.WriteTexture(&destination, pixels.data(), pixels.size(), &rows, &desc.size);
        entry->second.colors = layer.palette;
        tile_bind_groups.clear();
        return entry->second.view;
    }

    void tile_draw(std::vector<Draw>& draws, std::vector<TileVertex>& vertices, CachedTile& tile,
            const Viewport2DLayerSpec& layer, const Viewport2DCamera& camera, std::span<const Viewport2DBounds> boxes,
            Viewport2DBounds bounds, TileCoord2D coord, wgpu::TextureView& palette, double w, double h) {
        if (boxes.empty() || !nonempty(boxes.front())) return;
        tile.accessed = ++access;
        TileParams params;
        params.range[3] = opacity(layer.opacity);
        const bool additive = layer.blend == Viewport2DBlendMode::Additive;
        std::array<wgpu::TextureView, 4> neighbors;
        if (tile.sampling == Sampling::Label) {
            if (!palette) palette = palette_for(layer);
            neighbors.fill(tile.view);
            constexpr std::array<std::pair<int, int>, 4> offsets{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
            for (std::size_t i = 0; i < offsets.size(); ++i) {
                const auto [dx, dy] = offsets[i];
                if ((dx > 0 && coord.tx == std::numeric_limits<int>::max()) ||
                        (dy > 0 && coord.ty == std::numeric_limits<int>::max())) continue;
                auto adjacent = coord;
                adjacent.tx += dx;
                adjacent.ty += dy;
                const auto found = tiles.find({layer.id, adjacent});
                if (found != tiles.end() && found->second.sampling == Sampling::Label) {
                    neighbors[i] = found->second.view;
                    params.borders[i] = 1;
                }
            }
            if (!layer.channels.empty()) params.outline = rgba(layer.channels.front().tint);
            const double outline = std::max(0.0, layer.outline_width_px) / camera.zoom;
            params.radius[0] = float(outline * tile.width / (bounds.max_x - bounds.min_x));
            params.radius[1] = float(outline * tile.height / (bounds.max_y - bounds.min_y));
        }
        if (tile.sampling == Sampling::ScalarUInt) params.range[1] = 65535;
        const auto add = [&](TileParams next, bool plus) {
            for (const auto& box : boxes) quad(vertices, camera, box, bounds, w, h);
            draws.push_back({&pipeline(tile.sampling, plus), tile.view, next,
                tile.sampling == Sampling::Label ? palette : nullptr, neighbors, std::uint32_t(6 * boxes.size())});
        };
        if (layer.channels.empty() || tile.sampling == Sampling::Label) {
            add(params, additive);
            return;
        }
        for (const auto& channel : layer.channels) {
            if (!channel.visible || !(channel.opacity > 0)) continue;
            auto next = params;
            next.tint = rgba(channel.tint);
            next.range = {float(channel.min_val), float(channel.max_val),
                channel.gamma > 0 && std::isfinite(channel.gamma) ? float(channel.gamma) : 1.f,
                params.range[3] * opacity(channel.opacity)};
            add(next, additive);
        }
    }

    bool can_wait_for_fit(const LayerPlan& base, std::span<const LayerPlan> layers,
            const Viewport2DState& state, double w, double h) const {
        const auto& layer = *base.layer;
        if (!source || !limits.max_pending_jobs || !limits.max_uploads_per_frame || base.overview ||
                !overview_pixel_limit(layer) || base.plan.size() < 2 ||
                (!state.fit_layer_id.empty() && state.fit_layer_id != layer.id)) return false;

        // Only group ordinary display requests. Allow full-sized RGBA edge tiles and space for every visible layer.
        std::size_t slots = 128, bytes = limits.max_gpu_bytes;
        for (const auto& item : layers) {
            const std::size_t side = item.layer->tile_size;
            const auto count = item.plan.size();
            if (!item.parents.empty() || count > slots || side > max_dimension || count > bytes / 4 / side / side)
                return false;
            bytes -= count * side * side * 4;
            slots -= count;
        }
        const auto width = layer.width * layer.pixel_size, height = layer.height * layer.pixel_size;
        const auto& camera = state.camera;
        const auto& initial = first_fit->camera;
        if (camera.center_x != initial.center_x || camera.center_y != initial.center_y ||
                camera.rotation_deg != initial.rotation_deg) return false;
        if (camera.zoom != initial.zoom) {
            // Resizing an automatically fitted view changes zoom without user navigation.
            if (state.fit_layer_id.empty()) return false;
            auto fitted = initial;
            fitted.fit_bounds({0, 0, width, height}, w, h);
            if (camera.zoom != fitted.zoom) return false;
        }
        const auto span = span_at(layer, base.plan.front().level);
        if (std::ceil(width / span) * std::ceil(height / span) != double(base.plan.size())) return false;
        for (double x : {0.0, width}) {
            for (double y : {0.0, height}) {
                const auto p = camera.world_to_view(x, y, w, h);
                constexpr double epsilon = 1e-7;
                if (p.x < -epsilon || p.y < -epsilon || p.x > w + epsilon || p.y > h + epsilon) return false;
            }
        }
        const auto now = std::chrono::steady_clock::now();
        bool pending = false;
        for (const auto& key : requested_view) {
            if (key.layer != layer.id) continue;
            if (missing_blocked(key, now) || budget_blocked.count(key)) return false;
            if (!tiles.count(key)) pending = true;
        }
        return pending;
    }

    bool hold_first_fit(std::span<const LayerPlan> layers, const Viewport2DState& state, double w, double h) {
        const auto base = std::find_if(layers.begin(), layers.end(),
            [](const auto& item) { return item.layer->kind == Viewport2DLayerKind::Pyramid; });
        const auto& camera = state.camera;
        if (base != layers.end() && (!first_fit || first_fit->layer != base->layer->id ||
                first_fit->camera.plane_z != camera.plane_z || first_fit->camera.plane_t != camera.plane_t))
            first_fit.emplace(FirstFit{base->layer->id, camera});
        if (!first_fit || !first_fit->deadline) return false;
        if (base == layers.end() || first_fit->expired() || !can_wait_for_fit(*base, layers, state, w, h)) {
            // Once detail is released, returning to fit must not hide the image again.
            first_fit->deadline.reset();
            first_fit->alarm = {};
            return false;
        }
        first_fit->camera.zoom = camera.zoom;
        if (!tiles.empty()) first_fit->watch(mailbox);
        return true;
    }

    void render(WGPUTexture target, const Viewport2DState& state, int width, int height, float dpr,
            const Viewport2DGeometry* preview) {
        if (std::exchange(rendering, true)) return;
        struct RenderGuard {
            bool& active;
            ~RenderGuard() { active = false; }
        } guard{rendering};
        if (owned_jobs) owned_jobs->drain();
        if (current_view_id_ != state.view_id) {
            if (current_view_id_) reset_view();
            current_view_id_ = state.view_id;
        }
        {
            const std::lock_guard lock(mailbox->mutex);
            for (auto& completion : mailbox->completed) {
                auto& request = requests.at(completion.id);
                request.tile = std::move(completion.tile);
                request.fetched = completion.fetched;
                request.ready = true;
            }
            mailbox->completed.clear();
            mailbox->wake_pending = false;
        }
        dirty = false;
        stats.uploads_this_frame = stats.parent_fallbacks = 0;
        const auto now = std::chrono::steady_clock::now();
        std::set<Key> visible;
        std::set<Key> wanted;
        std::set<Key> desired;
        std::vector<LayerPlan> layers;
        const double w = width / double(dpr), h = height / double(dpr);
        const bool has_camera = state.camera.zoom > 0 && std::isfinite(state.camera.zoom) &&
            std::isfinite(state.camera.center_x) && std::isfinite(state.camera.center_y) &&
            std::isfinite(state.camera.rotation_deg);
        std::set<std::string_view> layer_ids;
        for (const auto& layer : state.layers) {
            layer_ids.insert(layer.id);
            const auto invalidation = invalidations.find(layer.id);
            const auto revision = invalidation == invalidations.end() ? layer.revision :
                std::max(invalidation->second, layer.revision);
            auto [entry, inserted] = revisions.try_emplace(layer.id, revision);
            if (!inserted && entry->second != revision) {
                clear_layer(layer.id);
                entry->second = revision;
            }
            if (!has_camera || layer.kind == Viewport2DLayerKind::Vector || !layer.visible || !(layer.opacity > 0)) continue;
            auto plan = plan_pyramid_tiles(state.camera, layer, w, h, dpr);
            if (plan.empty()) continue;
            auto parents = parent_levels(layer, plan.front().level);
            for (const auto& item : plan) {
                const TileCoord2D coord{item.level, item.tx, item.ty, state.camera.plane_z, state.camera.plane_t};
                const Key key{layer.id, coord};
                visible.insert(key);
                wanted.insert(key);
                if (tiles.count(key)) continue;
                desired.insert(key);
                const auto bounds = tile_bounds(layer, coord);
                visit_parents(layer, coord, bounds, parents, [&](TileCoord2D parent, const auto&, const auto&) {
                    const Key key_parent{layer.id, parent};
                    if (!tiles.count(key_parent)) return false;
                    visible.insert(key_parent);
                    return true;
                });
                visit_parents(layer, coord, bounds, parents, [&](TileCoord2D parent, const auto&, const auto&) {
                    const Key key_parent{layer.id, parent};
                    if (missing_blocked(key_parent, now) || budget_blocked.count(key_parent)) return false;
                    if (!tiles.count(key_parent)) desired.insert(key_parent);
                    return true;
                });
            }
            const Key* overview = nullptr;
            if (find_overview && layer.kind == Viewport2DLayerKind::Pyramid) {
                const TileCoord2D plane{0, 0, 0, state.camera.plane_z, state.camera.plane_t};
                overview = &*visible.insert({layer.id, plane, true}).first;
                desired.insert(*overview);
            }
            layers.push_back({&layer, revision, std::move(plan), std::move(parents), overview});
        }
        for (auto it = revisions.begin(); it != revisions.end();) {
            if (layer_ids.count(it->first)) { ++it; continue; }
            clear_layer(it->first);
            invalidations.erase(it->first);
            palettes.erase(it->first);
            it = revisions.erase(it);
        }
        if (wanted != requested_view) {
            requested_view = std::move(wanted);
            budget_blocked.clear();
        }
        for (auto& [id, entry] : requests) {
            if (!entry.abandoned &&
                    (entry.key.coord.plane_z != state.camera.plane_z ||
                     entry.key.coord.plane_t != state.camera.plane_t)) {
                entry.abandoned = true;
                entry.job.cancel();
            }
        }
        evict(visible, 0);
        if (find_overview) {
            // A host mutation during lookup marks the frame dirty again. Stop using its old plan for lookups.
            const bool pending = std::exchange(dirty, false);
            for (const auto& item : layers)
                if (item.overview) prepare_overview(state.view_id, *item.overview, *item.layer, item.revision, visible);
            dirty = dirty || pending;
        }
        consume(visible, desired, now);
        const bool hold = hold_first_fit(layers, state, w, h);

        std::vector<TileVertex> vertices;
        std::vector<Draw> draws;
        std::vector<Viewport2DBounds> gaps;
        for (const auto& item : layers) {
            const auto& layer = *item.layer;
            const auto overview = item.overview ? tiles.find(*item.overview) : tiles.end();
            const auto first_draw = draws.size();
            const Viewport2DBounds full{0, 0, layer.width * layer.pixel_size, layer.height * layer.pixel_size};
            Viewport2DBounds planned_area{full.max_x, full.max_y, 0, 0};
            gaps.clear();
            wgpu::TextureView palette;
            for (const auto& planned : item.plan) {
                const TileCoord2D coord{planned.level, planned.tx, planned.ty, state.camera.plane_z, state.camera.plane_t};
                const Key key{layer.id, coord};
                const auto bounds = tile_bounds(layer, coord);
                if (overview != tiles.end()) {
                    planned_area.min_x = std::min(planned_area.min_x, bounds.min_x);
                    planned_area.min_y = std::min(planned_area.min_y, bounds.min_y);
                    planned_area.max_x = std::max(planned_area.max_x, bounds.max_x);
                    planned_area.max_y = std::max(planned_area.max_y, bounds.max_y);
                }
                const auto tile = tiles.find(key);
                if (tile != tiles.end()) {
                    if (hold) continue;
                    tile_draw(draws, vertices, tile->second, layer, state.camera, {&bounds, 1}, bounds, coord, palette, w, h);
                    continue;
                }
                request(key, item.revision, desired, now);
                const bool used = visit_parents(layer, coord, bounds, item.parents,
                    [&](TileCoord2D parent, const auto& box, const auto& area) {
                        const Key parent_key{layer.id, parent};
                        const auto cached = tiles.find(parent_key);
                        if (cached == tiles.end()) return false;
                        tile_draw(draws, vertices, cached->second, layer, state.camera, {&box, 1}, area, parent, palette, w, h);
                        return true;
                    }, overview != tiles.end() ? &gaps : nullptr);
                if (used) ++stats.parent_fallbacks;
                visit_parents(layer, coord, bounds, item.parents,
                    [&](TileCoord2D parent, const auto&, const auto&) {
                        const Key parent_key{layer.id, parent};
                        if (missing_blocked(parent_key, now) || budget_blocked.count(parent_key)) return false;
                        request(parent_key, item.revision, desired, now);
                        return true;
                    });
            }
            if (overview != tiles.end()) {
                // The planner can cap the detail rectangle inside the viewport on very large layers.
                if (draws.size() == first_draw) gaps.assign(1, full);
                else append_uncovered(gaps, full, planned_area);
                tile_draw(draws, vertices, overview->second, layer, state.camera, gaps, full,
                    item.overview->coord, palette, w, h);
            }
        }
        const auto encoder = device.CreateCommandEncoder();
        if (has_camera && !state.vectors.empty()) {
            if (!overlay || width != overlay_width || height != overlay_height || dpr != overlay_dpr ||
                    !viewport2d_detail::same_overlay(state, overlay_state)) {
                if (!overlay || width != overlay_width || height != overlay_height) {
                    wgpu::TextureDescriptor desc;
                    desc.format = wgpu::TextureFormat::RGBA8Unorm;
                    desc.size = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
                    desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
                    overlay = device.CreateTexture(&desc);
                    overlay_view = overlay.CreateView();
                    tile_bind_groups.clear();
                }
                auto pass = begin_pass(encoder, overlay_view);
                draw_vectors(pass, state, width, height, dpr, nullptr);
                pass.End();
                overlay_width = width;
                overlay_height = height;
                overlay_dpr = dpr;
                overlay_state = state;
                ++stats.overlay_rebuilds;
            }
            vertices.insert(vertices.end(), {{-1, 1, 0, 0}, {1, 1, 1, 0}, {-1, -1, 0, 1},
                {-1, -1, 0, 1}, {1, 1, 1, 0}, {1, -1, 1, 1}});
            draws.push_back({&pipeline(Sampling::Overlay, false), overlay_view, {}});
        } else if (overlay) {
            overlay = nullptr;
            overlay_view = nullptr;
            overlay_state = {};
            tile_bind_groups.clear();
        }

        auto pass = begin_pass(encoder, wgpu::Texture(target).CreateView());
        if (!vertices.empty()) draw_tiles(pass, vertices, draws);
        if (has_camera && preview) draw_vectors(pass, state, width, height, dpr, preview);
        pass.End();
        const auto commands = encoder.Finish();
        queue.Submit(1, &commands);
        stats.cached_tiles = tiles.size();
        stats.in_flight = std::count_if(requests.begin(), requests.end(),
            [](const auto& entry) { return !entry.second.ready && !entry.second.abandoned; });
    }

    void draw_vectors(const wgpu::RenderPassEncoder& pass, const Viewport2DState& state,
            int width, int height, float dpr, const Viewport2DGeometry* preview) {
        if (!geometry_pipeline) geometry_pipeline = viewport2d_detail::vector_pipeline(device, false);
        if (!marker_pipeline) marker_pipeline = viewport2d_detail::vector_pipeline(device, true);
        const auto mesh = viewport2d_detail::vector_mesh(state, width, height, dpr, preview);
        auto& buffers = preview ? preview_vector_buffers : overlay_vector_buffers;
        viewport2d_detail::draw_vectors(device, pass, geometry_pipeline, marker_pipeline, mesh, buffers);
    }

    void draw_tiles(const wgpu::RenderPassEncoder& pass, const std::vector<TileVertex>& vertices,
            const std::vector<Draw>& draws) {
        const std::size_t vbo_bytes = vertices.size() * sizeof(TileVertex);
        if (!tile_vbo || vbo_bytes > tile_vbo_cap) {
            tile_vbo_cap = std::max(vbo_bytes, std::max<std::size_t>(tile_vbo_cap * 2, 64 * sizeof(TileVertex)));
            wgpu::BufferDescriptor desc;
            desc.size = tile_vbo_cap;
            desc.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::Vertex;
            tile_vbo = device.CreateBuffer(&desc);
        }
        queue.WriteBuffer(tile_vbo, 0, vertices.data(), vbo_bytes);
        pass.SetVertexBuffer(0, tile_vbo, 0, vbo_bytes);
        // Bindings use aligned offsets into a single upload for the frame.
        constexpr auto stride = (sizeof(TileParams) + 255) & ~std::size_t(255);
        const std::size_t ubo_bytes = draws.size() * stride;
        tile_uniform_scratch.resize(ubo_bytes);
        for (std::size_t i = 0; i < draws.size(); ++i)
            std::memcpy(tile_uniform_scratch.data() + i * stride, &draws[i].params, sizeof(TileParams));
        if (!tile_ubo || ubo_bytes > tile_ubo_cap) {
            tile_ubo_cap = std::max(ubo_bytes, std::max<std::size_t>(tile_ubo_cap * 2, 16 * stride));
            wgpu::BufferDescriptor desc;
            desc.size = tile_ubo_cap;
            desc.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::Uniform;
            tile_ubo = device.CreateBuffer(&desc);
            tile_bind_groups.clear();
        }
        queue.WriteBuffer(tile_ubo, 0, tile_uniform_scratch.data(), ubo_bytes);
        std::uint32_t first = 0;
        for (std::size_t i = 0; i < draws.size(); ++i) {
            const auto& draw = draws[i];
            TileBindKey key{
                draw.pipeline,
                draw.view.Get(),
                draw.palette.Get(),
                {draw.neighbors[0].Get(), draw.neighbors[1].Get(), draw.neighbors[2].Get(), draw.neighbors[3].Get()},
            };
            auto it = tile_bind_groups.find(key);
            if (it == tile_bind_groups.end()) {
                if (tile_bind_groups.size() > 2048) tile_bind_groups.clear();
                wgpu::BindGroupEntry entries[8]{};
                entries[0].buffer = tile_ubo;
                entries[0].offset = 0;
                entries[0].size = sizeof(TileParams);
                entries[1].binding = 1;
                entries[1].textureView = draw.view;
                entries[2].binding = 2;
                entries[2].sampler = sampler;
                wgpu::BindGroupDescriptor bindings;
                bindings.layout = draw.pipeline->bindings;
                bindings.entryCount = draw.palette ? 8 : 3;
                if (draw.palette) {
                    entries[3].binding = 3;
                    entries[3].textureView = draw.palette;
                    for (std::uint32_t n = 0; n < draw.neighbors.size(); ++n) {
                        entries[4 + n].binding = 4 + n;
                        entries[4 + n].textureView = draw.neighbors[n];
                    }
                }
                bindings.entries = entries;
                it = tile_bind_groups.emplace(key, device.CreateBindGroup(&bindings)).first;
            }
            const auto dyn_offset = static_cast<std::uint32_t>(i * stride);
            pass.SetPipeline(draw.pipeline->render);
            pass.SetBindGroup(0, it->second, 1, &dyn_offset);
            pass.Draw(draw.vertex_count, 1, first);
            first += draw.vertex_count;
        }
    }
};

Viewport2DRenderer::Viewport2DRenderer(GpuDevice& gpu, JobSystem* jobs, std::function<void()> on_wake)
    : impl_(std::make_unique<Impl>(gpu, jobs, std::move(on_wake))) {}

Viewport2DRenderer::~Viewport2DRenderer() = default;

void Viewport2DRenderer::set_limits(Limits limits) {
    impl_->limits = limits;
    impl_->missing.clear();
    impl_->budget_blocked.clear();
    impl_->dirty = true;
}

void Viewport2DRenderer::set_tile_source(std::shared_ptr<TileSource2D> source) {
    if (impl_->source == source) return;
    impl_->source = std::move(source);
    reset_view();
}

void Viewport2DRenderer::set_tile_callback(FetchTile fetch) {
    set_tile_source(fetch ? std::make_shared<CallbackSource>(std::move(fetch)) : nullptr);
}

void Viewport2DRenderer::set_overview_callback(FindOverview find) {
    impl_->find_overview = find ? std::make_shared<const FindOverview>(std::move(find)) : nullptr;
    for (auto it = impl_->tiles.begin(); it != impl_->tiles.end();) {
        if (it->first.overview) impl_->erase_tile(it++);
        else ++it;
    }
    impl_->stats.cached_tiles = impl_->tiles.size();
    impl_->budget_blocked.clear();
    impl_->dirty = true;
}

void Viewport2DRenderer::invalidate_layer(std::string_view layer_id, std::uint64_t revision) {
    auto& floor = impl_->invalidations[std::string(layer_id)];
    const auto current = impl_->revisions.find(layer_id);
    if (revision < floor || (current != impl_->revisions.end() && revision < current->second)) return;
    floor = revision;
    impl_->clear_layer(layer_id);
}

void Viewport2DRenderer::invalidate_all() { impl_->clear(); }

void Viewport2DRenderer::reset_view() { impl_->reset_view(); }

void Viewport2DRenderer::render(WGPUTexture target, const Viewport2DState& state, int width, int height, float dpr) {
    render_with_preview(target, state, width, height, dpr, nullptr);
}

void Viewport2DRenderer::render_with_preview(WGPUTexture target, const Viewport2DState& state,
        int width, int height, float dpr,
        const Viewport2DGeometry* preview) {
    if (target && width > 0 && height > 0 && dpr > 0 && std::isfinite(dpr))
        impl_->render(target, state, width, height, dpr, preview);
}

const Viewport2DRenderStats& Viewport2DRenderer::stats() const { return impl_->stats; }

bool Viewport2DRenderer::needs_render() const {
    const auto& mailbox = *impl_->mailbox;
    return impl_->dirty || mailbox.wake_pending || (impl_->first_fit && impl_->first_fit->expired()) ||
        (impl_->limits.max_uploads_per_frame && std::any_of(impl_->requests.begin(), impl_->requests.end(),
            [](const auto& entry) { return entry.second.ready; }));
}

bool Viewport2DRenderer::has_failed_tiles() const {
    return std::any_of(impl_->requested_view.begin(), impl_->requested_view.end(),
        [this](const auto& key) { return impl_->missing.count(key) != 0; });
}

bool Viewport2DRenderer::loading() const {
    return (impl_->first_fit && impl_->first_fit->deadline) ||
        std::any_of(impl_->requests.begin(), impl_->requests.end(),
            [](const auto& entry) { return !entry.second.ready && !entry.second.abandoned; });
}

}

