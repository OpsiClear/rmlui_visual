#pragma once

namespace rmlui_visual {

// Draws RmlUi geometry as its premultiplied vertex colour times the bound texture, which is a 1x1 white
// texture for untextured geometry. Group 0 holds one draw's uniforms at a dynamic offset, and group 1 the texture.
inline constexpr char geometry_shader[] = R"wgsl(
struct Uniforms {
    transform: mat4x4f,
    translation: vec2f,
}

struct Varyings {
    @builtin(position) position: vec4f,
    @location(0) colour: vec4f,
    @location(1) uv: vec2f,
}

@group(0) @binding(0) var<uniform> uniforms: Uniforms;
@group(1) @binding(0) var image: texture_2d<f32>;
@group(1) @binding(1) var image_sampler: sampler;

@vertex
fn vertex_main(@location(0) position: vec2f, @location(1) colour: vec4f, @location(2) uv: vec2f) -> Varyings {
    var result: Varyings;
    result.position = uniforms.transform * vec4f(position + uniforms.translation, 0.0, 1.0);
    result.colour = colour;
    result.uv = uv;
    return result;
}

@fragment
fn fragment_main(input: Varyings) -> @location(0) vec4f {
    return input.colour * textureSample(image, image_sampler, input.uv);
}
)wgsl";

}
