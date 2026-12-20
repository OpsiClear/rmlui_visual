#include "viewport2d_vectors.hpp"
#include "viewport2d_shaders.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace rmlui_visual::viewport2d_detail {
namespace {

bool same_point(Point2D a, Point2D b) { return a.x == b.x && a.y == b.y; }

bool same_ring(const std::vector<Point2D>& a, const std::vector<Point2D>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), same_point);
}

bool same_item(const Viewport2DVectorItem& a, const Viewport2DVectorItem& b) {
    if (std::tie(a.id, a.layer_id, a.fill, a.stroke, a.selected_fill, a.selected_stroke,
            a.stroke_px, a.radius_px, a.selected, a.hit_testable, a.editable, a.geometry.kind) !=
        std::tie(b.id, b.layer_id, b.fill, b.stroke, b.selected_fill, b.selected_stroke,
            b.stroke_px, b.radius_px, b.selected, b.hit_testable, b.editable, b.geometry.kind)) return false;
    const auto& x = a.geometry;
    const auto& y = b.geometry;
    return same_ring(x.points, y.points) && x.holes.size() == y.holes.size() &&
        std::equal(x.holes.begin(), x.holes.end(), y.holes.begin(), same_ring);
}

const Viewport2DLayerSpec* vector_layer(const Viewport2DState& state, const Viewport2DVectorItem& item) {
    const auto found = std::find_if(state.layers.begin(), state.layers.end(),
        [&](const auto& layer) { return layer.id == item.layer_id; });
    return found == state.layers.end() ? nullptr : &*found;
}

const std::vector<std::array<Point2D, 3>>& cached_triangles(const std::vector<Point2D>& ring,
        const std::vector<std::vector<Point2D>>& holes, std::vector<std::array<Point2D, 3>>& scratch) {
    struct Entry {
        std::uint64_t hash = 0;
        std::vector<Point2D> ring;
        std::vector<std::vector<Point2D>> holes;
        std::vector<std::array<Point2D, 3>> triangles;
    };
    if (ring.size() < 8 && holes.empty()) {
        scratch = triangulate_polygon2d({ring, holes});
        return scratch;
    }
    const auto mix = [](std::uint64_t& h, std::uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, ring.size());
    mix(hash, holes.size());
    auto hash_pt = [&](Point2D p) {
        std::uint64_t bits = 0;
        const double nx = p.x == 0.0 ? 0.0 : p.x;
        const double ny = p.y == 0.0 ? 0.0 : p.y;
        static_assert(sizeof(double) == sizeof(std::uint64_t));
        std::memcpy(&bits, &nx, sizeof(bits));
        mix(hash, bits);
        std::memcpy(&bits, &ny, sizeof(bits));
        mix(hash, bits);
    };
    for (const auto p : ring) hash_pt(p);
    for (const auto& hole : holes) {
        mix(hash, hole.size());
        for (const auto p : hole) hash_pt(p);
    }
    static thread_local std::deque<Entry> cache;
    for (const auto& entry : cache) {
        if (entry.hash == hash && same_ring(entry.ring, ring) && entry.holes.size() == holes.size() &&
                std::equal(entry.holes.begin(), entry.holes.end(), holes.begin(), same_ring)) {
            return entry.triangles;
        }
    }
    if (cache.size() >= 256) cache.pop_front();
    cache.push_back({hash, ring, holes, triangulate_polygon2d({ring, holes})});
    return cache.back().triangles;
}

std::vector<Point2D> outline(const Viewport2DGeometry& geometry) {
    using Kind = Viewport2DGeometryKind;
    if (geometry.kind != Kind::Rect && geometry.kind != Kind::Ellipse) return geometry.points;
    if (geometry.points.size() < 2) return {};
    const auto a = geometry.points[0], b = geometry.points[1];
    if (geometry.kind == Kind::Rect) return {a, {b.x, a.y}, b, {a.x, b.y}};
    std::vector<Point2D> ring;
    for (int i = 0; i < 64; ++i) {
        const double angle = i * (6.283185307179586 / 64);
        ring.push_back({a.x + (b.x - a.x) * (0.5 + 0.5 * std::cos(angle)),
            a.y + (b.y - a.y) * (0.5 + 0.5 * std::sin(angle))});
    }
    return ring;
}

std::array<float, 4> premultiplied(Rgba8 color, float opacity) {
    auto out = rgba(color);
    out[3] *= opacity;
    for (int i = 0; i < 3; ++i) out[i] *= out[3];
    return out;
}

void append_draw(VectorMesh& mesh, bool marker, std::size_t first, std::size_t end) {
    if (first == end) return;
    if (!mesh.draws.empty() && mesh.draws.back().marker == marker) {
        mesh.draws.back().count += static_cast<std::uint32_t>(end - first);
        return;
    }
    mesh.draws.push_back({marker, static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(end - first)});
}

}

std::array<float, 4> rgba(Rgba8 color) {
    return {color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f};
}

bool same_overlay(const Viewport2DState& a, const Viewport2DState& b) {
    const auto& x = a.camera;
    const auto& y = b.camera;
    if (a.view_id != b.view_id || a.active_tool != b.active_tool ||
        std::tie(x.center_x, x.center_y, x.zoom, x.rotation_deg, x.plane_z, x.plane_t) !=
        std::tie(y.center_x, y.center_y, y.zoom, y.rotation_deg, y.plane_z, y.plane_t) ||
        a.vectors.size() != b.vectors.size() || a.layers.size() != b.layers.size()) return false;
    return std::equal(a.vectors.begin(), a.vectors.end(), b.vectors.begin(), same_item) &&
        std::equal(a.layers.begin(), a.layers.end(), b.layers.begin(), [](const auto& left, const auto& right) {
            return std::tie(left.id, left.visible, left.opacity) == std::tie(right.id, right.visible, right.opacity);
        });
}

bool vector_visible(const Viewport2DState& state, const Viewport2DVectorItem& item) {
    const auto* layer = vector_layer(state, item);
    return !layer || (layer->visible && layer->opacity > 0);
}

bool vector_hit(const Viewport2DVectorItem& item, Point2D point, double zoom) {
    using Kind = Viewport2DGeometryKind;
    const auto& geometry = item.geometry;
    if (geometry.kind == Kind::Point || geometry.kind == Kind::Points) {
        return std::any_of(geometry.points.begin(), geometry.points.end(), [&](Point2D p) {
            return std::hypot(point.x - p.x, point.y - p.y) <= (item.radius_px + 3) / zoom;
        });
    }
    const auto ring = outline(geometry);
    const double tol = (item.stroke_px / 2 + 3) / zoom;
    if (geometry.kind == Kind::Polyline)
        return distance_to_polyline_2d(point, ring) <= tol;
    if (point_in_polygon2d(point, {ring, geometry.holes})) return true;
    const auto closed_hit = [&](const std::vector<Point2D>& r) {
        if (r.size() < 2) return false;
        return distance_to_polyline_2d(point, r) <= tol ||
            distance_to_polyline_2d(point, {r.back(), r.front()}) <= tol;
    };
    return closed_hit(ring) || std::any_of(geometry.holes.begin(), geometry.holes.end(), closed_hit);
}

VectorMesh vector_mesh(const Viewport2DState& state, int width, int height, float dpr,
        const Viewport2DGeometry* preview) {
    using Kind = Viewport2DGeometryKind;
    VectorMesh mesh;
    std::unordered_map<std::string_view, const Viewport2DLayerSpec*> layers;
    layers.reserve(state.layers.size());
    for (const auto& layer : state.layers) layers.emplace(layer.id, &layer);
    const auto find_layer = [&](std::string_view id) -> const Viewport2DLayerSpec* {
        const auto it = layers.find(id);
        return it == layers.end() ? nullptr : it->second;
    };
    std::vector<std::array<Point2D, 3>> tri_scratch;
    const auto project = [&](Point2D p) {
        auto screen = state.camera.world_to_view(p.x, p.y, width / double(dpr), height / double(dpr));
        return Point2D{screen.x * dpr, screen.y * dpr};
    };
    const auto vertex = [&](Point2D p, const std::array<float, 4>& color) {
        return VectorVertex{float(2 * p.x / width - 1), float(1 - 2 * p.y / height), color};
    };
    const auto append = [&](const Viewport2DVectorItem& item, float opacity, bool use_cache) {
        const auto fill = premultiplied(item.selected ? item.selected_fill : item.fill, opacity);
        const auto stroke = premultiplied(item.selected ? item.selected_stroke : item.stroke, opacity);
        const auto& geometry = item.geometry;
        if (geometry.kind == Kind::Point || geometry.kind == Kind::Points) {
            const auto color = fill[3] > 0 ? fill : stroke;
            const double radius = item.radius_px * dpr;
            if (!(radius > 0) || color[3] == 0) return;
            double min_x = std::numeric_limits<double>::infinity(), min_y = min_x;
            double max_x = -min_x, max_y = -min_y;
            for (double x : {-radius, width + radius}) {
                for (double y : {-radius, height + radius}) {
                    const auto p = state.camera.view_to_world(x / dpr, y / dpr, width / double(dpr), height / double(dpr));
                    min_x = std::min(min_x, p.x);
                    min_y = std::min(min_y, p.y);
                    max_x = std::max(max_x, p.x);
                    max_y = std::max(max_y, p.y);
                }
            }
            const auto first = mesh.markers.size();
            for (const auto p : geometry.points) {
                if (!(p.x >= min_x && p.x <= max_x && p.y >= min_y && p.y <= max_y)) continue;
                mesh.markers.push_back({vertex(project(p), color), float(2 * radius / width),
                    float(2 * radius / height), geometry.kind == Kind::Point ? 1.f : 0.f});
            }
            append_draw(mesh, true, first, mesh.markers.size());
            return;
        }

        const auto first = mesh.vertices.size();
        const auto ring = outline(geometry);
        const bool closed = geometry.kind != Kind::Polyline;
        if (closed && fill[3] > 0) {
            const auto& triangles = use_cache ? cached_triangles(ring, geometry.holes, tri_scratch)
                : (tri_scratch = triangulate_polygon2d({ring, geometry.holes}), tri_scratch);
            for (const auto& triangle : triangles)
                for (const auto p : triangle) mesh.vertices.push_back(vertex(project(p), fill));
        }
        const auto line = [&](const std::vector<Point2D>& points, bool loop) {
            if (points.size() < 2 || !(item.stroke_px > 0) || stroke[3] == 0) return;
            const auto segments = points.size() - (loop ? 0 : 1);
            for (std::size_t i = 0; i < segments; ++i) {
                const auto a = project(points[i]), b = project(points[(i + 1) % points.size()]);
                const auto length = std::hypot(b.x - a.x, b.y - a.y);
                if (!(length > 0) || !std::isfinite(length)) continue;
                const auto half = item.stroke_px * dpr / (2 * length);
                const auto nx = (a.y - b.y) * half, ny = (b.x - a.x) * half;
                const Point2D p{a.x + nx, a.y + ny}, q{a.x - nx, a.y - ny};
                const Point2D r{b.x + nx, b.y + ny}, s{b.x - nx, b.y - ny};
                for (const auto corner : {p, q, r, r, q, s}) mesh.vertices.push_back(vertex(corner, stroke));
            }
        };
        line(ring, closed);
        for (const auto& hole : geometry.holes) line(hole, true);
        append_draw(mesh, false, first, mesh.vertices.size());
    };
    const auto add_handles = [&](const Viewport2DGeometry& geom, const std::array<float, 4>& stroke, float radius_px) {
        if (geom.kind == Kind::Rect || geom.kind == Kind::Ellipse) return;
        const double r = std::max(4.0, double(radius_px)) * dpr;
        const std::array<float, 4> inner{1.f, 1.f, 1.f, 1.f};
        const auto first = mesh.markers.size();
        const auto push_ring = [&](const std::vector<Point2D>& pts) {
            for (const auto p : pts) {
                const auto c = project(p);
                mesh.markers.push_back({vertex(c, stroke), float(2 * (r + 1.5 * dpr) / width),
                    float(2 * (r + 1.5 * dpr) / height), 0.f});
                mesh.markers.push_back({vertex(c, inner), float(2 * r / width),
                    float(2 * r / height), 0.f});
            }
        };
        push_ring(geom.points);
        for (const auto& hole : geom.holes) push_ring(hole);
        append_draw(mesh, true, first, mesh.markers.size());
    };
    if (preview) {
        Viewport2DVectorItem item;
        item.geometry = *preview;
        item.selected = true;
        append(item, 1, false);
        if (state.active_tool == Viewport2DTool::VertexEdit)
            add_handles(*preview, premultiplied(item.selected_stroke, 1.f), item.radius_px);
    } else {
        for (const auto& item : state.vectors) {
            const auto* layer = find_layer(item.layer_id);
            if (layer && (!layer->visible || !(layer->opacity > 0))) continue;
            append(item, layer ? float(std::min(1.0, layer->opacity)) : 1.f, true);
        }
        if (state.active_tool == Viewport2DTool::VertexEdit) {
            for (const auto& item : state.vectors) {
                if (!item.hit_testable || !item.editable) continue;
                const auto* layer = find_layer(item.layer_id);
                if (layer && (!layer->visible || !(layer->opacity > 0))) continue;
                const auto stroke = premultiplied(item.selected ? item.selected_stroke : item.stroke, 1.f);
                add_handles(item.geometry, stroke, item.radius_px);
            }
        }
    }
    return mesh;
}

wgpu::RenderPipeline vector_pipeline(const wgpu::Device& device, bool markers) {
    wgpu::ShaderSourceWGSL source;
    source.code = vector_shader;
    wgpu::ShaderModuleDescriptor shader;
    shader.nextInChain = &source;
    const auto module = device.CreateShaderModule(&shader);
    wgpu::VertexAttribute attrs[4]{};
    attrs[0].format = wgpu::VertexFormat::Float32x2;
    attrs[1].format = wgpu::VertexFormat::Float32x4;
    attrs[1].offset = offsetof(VectorVertex, color);
    attrs[1].shaderLocation = 1;
    attrs[2].format = wgpu::VertexFormat::Float32x2;
    attrs[2].offset = offsetof(MarkerInstance, rx);
    attrs[2].shaderLocation = 2;
    attrs[3].format = wgpu::VertexFormat::Float32;
    attrs[3].offset = offsetof(MarkerInstance, diamond);
    attrs[3].shaderLocation = 3;
    wgpu::VertexBufferLayout layout;
    layout.arrayStride = markers ? sizeof(MarkerInstance) : sizeof(VectorVertex);
    layout.stepMode = markers ? wgpu::VertexStepMode::Instance : wgpu::VertexStepMode::Vertex;
    layout.attributeCount = markers ? 4 : 2;
    layout.attributes = attrs;
    wgpu::BlendState blend;
    blend.color.srcFactor = blend.alpha.srcFactor = wgpu::BlendFactor::One;
    blend.color.dstFactor = blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
    wgpu::ColorTargetState color;
    color.format = wgpu::TextureFormat::RGBA8Unorm;
    color.blend = &blend;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fragment";
    fragment.targetCount = 1;
    fragment.targets = &color;
    wgpu::RenderPipelineDescriptor pipeline;
    pipeline.vertex.module = module;
    pipeline.vertex.entryPoint = markers ? "marker" : "geometry";
    pipeline.vertex.bufferCount = 1;
    pipeline.vertex.buffers = &layout;
    pipeline.fragment = &fragment;
    return device.CreateRenderPipeline(&pipeline);
}

void draw_vectors(const wgpu::Device& device, const wgpu::RenderPassEncoder& pass,
        const wgpu::RenderPipeline& geometry, const wgpu::RenderPipeline& markers, const VectorMesh& mesh,
        VectorBuffers& buffers) {
    const auto ensure_and_write = [&](wgpu::Buffer& buf, std::size_t& cap, const void* data, std::size_t size) {
        if (!buf || size > cap) {
            cap = std::max(size, std::max<std::size_t>(cap * 2, 4096));
            wgpu::BufferDescriptor desc;
            desc.size = cap;
            desc.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
            buf = device.CreateBuffer(&desc);
        }
        device.GetQueue().WriteBuffer(buf, 0, data, size);
    };
    if (!mesh.vertices.empty()) {
        ensure_and_write(buffers.geometry, buffers.geometry_capacity, mesh.vertices.data(),
            mesh.vertices.size() * sizeof(VectorVertex));
    }
    if (!mesh.markers.empty()) {
        ensure_and_write(buffers.markers, buffers.marker_capacity, mesh.markers.data(),
            mesh.markers.size() * sizeof(MarkerInstance));
    }
    for (const auto& draw : mesh.draws) {
        pass.SetPipeline(draw.marker ? markers : geometry);
        pass.SetVertexBuffer(0, draw.marker ? buffers.markers : buffers.geometry);
        if (draw.marker) pass.Draw(6, draw.count, 0, draw.first);
        else pass.Draw(draw.count, 1, draw.first);
    }
}

}

