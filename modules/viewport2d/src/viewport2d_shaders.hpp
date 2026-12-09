#pragma once

#include <string>

namespace rmlui_visual::viewport2d_detail {

enum class Sampling { Filtered, ScalarUInt, ScalarFloat, Label, Overlay, Gray };

inline std::string tile_shader(Sampling mode) {
    std::string code = R"(
struct Params {
    tint: vec4f,
    range: vec4f,
    outline: vec4f,
    radius: vec4f,
    borders: vec4u,
}
@group(0) @binding(0) var<uniform> p: Params;
@group(0) @binding(2) var linear_sampler: sampler;
struct VertexOutput {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
}
@vertex fn vertex(@location(0) xy: vec2f, @location(1) uv: vec2f) -> VertexOutput {
    return VertexOutput(vec4f(xy, 0.0, 1.0), uv);
}
fn adjust(v: vec3f) -> vec3f {
    return pow(clamp((v - p.range.x) / max(p.range.y - p.range.x, 0.00000001),
        vec3f(0.0), vec3f(1.0)), vec3f(p.range.z));
}
fn paint(v: vec3f, alpha: f32) -> vec4f {
    let a = alpha * p.range.w * p.tint.a;
    return vec4f(v * p.tint.rgb * a, a);
}
)";
    if (mode == Sampling::Filtered || mode == Sampling::Gray || mode == Sampling::Overlay) {
        code += R"(
@group(0) @binding(1) var tile: texture_2d<f32>;
@fragment fn fragment(in: VertexOutput) -> @location(0) vec4f {
    let c = textureSample(tile, linear_sampler, in.uv);
)";
        if (mode == Sampling::Overlay) code += "return c; }";
        else if (mode == Sampling::Gray) code += "return paint(adjust(vec3f(c.r)), 1.0); }";
        else code += "return paint(adjust(c.rgb), c.a); }";
        return code;
    }

    code += mode == Sampling::ScalarFloat ?
        "@group(0) @binding(1) var tile: texture_2d<f32>;" :
        "@group(0) @binding(1) var tile: texture_2d<u32>;";
    code += R"(
fn safe_coord(q: vec2i) -> vec2i {
    return clamp(q, vec2i(0), vec2i(textureDimensions(tile)) - vec2i(1));
}
)";
    if (mode == Sampling::Label) {
        code += R"(
@group(0) @binding(3) var palette: texture_2d<f32>;
@group(0) @binding(4) var west: texture_2d<u32>;
@group(0) @binding(5) var east: texture_2d<u32>;
@group(0) @binding(6) var north: texture_2d<u32>;
@group(0) @binding(7) var south: texture_2d<u32>;

fn read_adjacent(neighbor: texture_2d<u32>, q: vec2i) -> u32 {
    return textureLoad(neighbor, clamp(q, vec2i(0), vec2i(textureDimensions(neighbor)) - 1), 0).r;
}

// Axis-aligned outline taps cross one resident tile boundary. Until a neighbor
// is available, extend the current edge so missing tiles do not create outlines.
fn label(q: vec2i) -> u32 {
    let size = vec2i(textureDimensions(tile));
    if (q.x < 0 && p.borders.x != 0u) {
        return read_adjacent(west, q + vec2i(i32(textureDimensions(west).x), 0));
    }
    if (q.x >= size.x && p.borders.y != 0u) {
        return read_adjacent(east, q - vec2i(size.x, 0));
    }
    if (q.y < 0 && p.borders.z != 0u) {
        return read_adjacent(north, q + vec2i(0, i32(textureDimensions(north).y)));
    }
    if (q.y >= size.y && p.borders.w != 0u) {
        return read_adjacent(south, q - vec2i(0, size.y));
    }
    return textureLoad(tile, safe_coord(q), 0).r;
}
@fragment fn fragment(in: VertexOutput) -> @location(0) vec4f {
    let at = in.uv * vec2f(textureDimensions(tile));
    let q = vec2i(floor(at));
    let id = textureLoad(tile, safe_coord(q), 0).r;
    if (id == 0u) { return vec4f(0.0); }
    let d = p.radius.xy;
    let border = (d.x > 0.0 && (label(vec2i(floor(at - vec2f(d.x, 0.0)))) != id ||
        label(vec2i(floor(at + vec2f(d.x, 0.0)))) != id)) ||
        (d.y > 0.0 && (label(vec2i(floor(at - vec2f(0.0, d.y)))) != id ||
        label(vec2i(floor(at + vec2f(0.0, d.y)))) != id));
    let fill = textureLoad(palette, vec2i(i32(id & 255u), i32(id >> 8u)), 0);
    if (fill.a == 0.0) { return vec4f(0.0); }
    let c = select(fill, p.outline, border);
    let a = c.a * p.range.w;
    return vec4f(c.rgb * a, a);
}
)";
    } else {
        code += R"(
fn scalar(q: vec2i) -> f32 { return f32(textureLoad(tile, safe_coord(q), 0).r); }
@fragment fn fragment(in: VertexOutput) -> @location(0) vec4f {
    let at = in.uv * vec2f(textureDimensions(tile)) - vec2f(0.5);
    let q = vec2i(floor(at));
    let f = fract(at);
    let a = mix(scalar(q), scalar(q + vec2i(1, 0)), f.x);
    let b = mix(scalar(q + vec2i(0, 1)), scalar(q + vec2i(1, 1)), f.x);
    return paint(adjust(vec3f(mix(a, b, f.y))), 1.0);
}
)";
    }
    return code;
}

inline constexpr auto vector_shader = R"(
struct VertexOutput {
    @builtin(position) position: vec4f,
    @location(0) color: vec4f,
    @location(1) local: vec2f,
    @location(2) @interpolate(flat) diamond: f32,
}
@vertex fn geometry(@location(0) xy: vec2f, @location(1) color: vec4f) -> VertexOutput {
    return VertexOutput(vec4f(xy, 0.0, 1.0), color, vec2f(0.0), 0.0);
}
@vertex fn marker(@builtin(vertex_index) index: u32, @location(0) center: vec2f,
        @location(1) color: vec4f, @location(2) radius: vec2f, @location(3) diamond: f32) -> VertexOutput {
    let corners = array<vec2f, 6>(vec2f(-1, -1), vec2f(1, -1), vec2f(-1, 1),
        vec2f(-1, 1), vec2f(1, -1), vec2f(1, 1));
    let local = corners[index];
    return VertexOutput(vec4f(center + local * radius, 0.0, 1.0), color, local, diamond);
}
@fragment fn fragment(in: VertexOutput) -> @location(0) vec4f {
    let distance = select(length(in.local), abs(in.local.x) + abs(in.local.y), in.diamond > 0.5);
    let feather = max(fwidth(distance), 0.0001);
    return in.color * clamp((1.0 - distance) / feather + 0.5, 0.0, 1.0);
}
)";

}

