import type { TileFormat } from "./tileHttp.ts";

export type Sampling = TileFormat | "overlay";

export const tileVertexShader = `#version 300 es
layout(location = 0) in vec2 xy;
layout(location = 1) in vec2 texcoord;
out vec2 uv;
void main() { gl_Position = vec4(xy, 0, 1); uv = texcoord; }
`;

export function tileFragmentShader(mode: Sampling): string {
  const uint = mode === "R16UInt" || mode === "R8UInt" || mode === "R16Label";
  const header = `#version 300 es
precision highp float;
precision highp int;
in vec2 uv;
out vec4 color;
uniform highp ${uint ? "usampler2D" : "sampler2D"} tile;
uniform vec4 tint;
uniform vec4 range;
uniform sampler2D palette;
uniform vec4 outline;
uniform vec2 radius;
vec3 adjustValue(vec3 v) {
  return pow(clamp((v - range.x) / max(range.y - range.x, 0.00000001), 0.0, 1.0), vec3(range.z));
}
vec4 paint(vec3 v, float alpha) {
  float a = alpha * range.w * tint.a;
  return vec4(v * tint.rgb * a, a);
}
ivec2 safeCoord(ivec2 q) { return clamp(q, ivec2(0), textureSize(tile, 0) - 1); }
`;
  if (mode === "overlay") {
    return header + "void main() { color = texture(tile, uv); }";
  }
  if (mode === "RGBA8" || mode === "R8") {
    return header + `void main() {
      vec4 c = texture(tile, uv);
      color = paint(adjustValue(${mode === "R8" ? "vec3(c.r)" : "c.rgb"}), ${
      mode === "R8" ? "1.0" : "c.a"
    });
    }`;
  }
  if (mode === "R8UInt" || mode === "R16Label") {
    return header + `
uniform highp usampler2D west, east, north, south;
uniform ivec4 borders;
uint adjacent(highp usampler2D neighbor, ivec2 q) {
  return texelFetch(neighbor, clamp(q, ivec2(0), textureSize(neighbor, 0) - 1), 0).r;
}

// Match native outline taps across resident adjacent tiles. Clamp to the
// current edge where no neighbor is available.
uint labelAt(vec2 samplePoint) {
  ivec2 q = ivec2(floor(samplePoint));
  ivec2 size = textureSize(tile, 0);
  if (q.x < 0 && borders.x != 0) return adjacent(west, q + ivec2(textureSize(west, 0).x, 0));
  if (q.x >= size.x && borders.y != 0) return adjacent(east, q - ivec2(size.x, 0));
  if (q.y < 0 && borders.z != 0) return adjacent(north, q + ivec2(0, textureSize(north, 0).y));
  if (q.y >= size.y && borders.w != 0) return adjacent(south, q - ivec2(0, size.y));
  return texelFetch(tile, safeCoord(q), 0).r;
}
void main() {
  vec2 at = uv * vec2(textureSize(tile, 0));
  uint id = texelFetch(tile, safeCoord(ivec2(floor(at))), 0).r;
  if (id == 0u) { color = vec4(0); return; }
  bool border = (radius.x > 0.0 && (labelAt(at + vec2(radius.x, 0)) != id || labelAt(at - vec2(radius.x, 0)) != id)) ||
    (radius.y > 0.0 && (labelAt(at + vec2(0, radius.y)) != id || labelAt(at - vec2(0, radius.y)) != id));
  vec4 fill = texelFetch(palette, ivec2(int(id & 255u), int(id >> 8u)), 0);
  if (fill.a == 0.0) { color = vec4(0); return; }
  vec4 c = border ? outline : fill;
  float a = c.a * range.w;
  color = vec4(c.rgb * a, a);
}`;
  }
  return header + `
float scalarAt(ivec2 q) { return float(texelFetch(tile, safeCoord(q), 0).r); }
void main() {
  vec2 at = uv * vec2(textureSize(tile, 0)) - 0.5;
  ivec2 q = ivec2(floor(at));
  vec2 f = fract(at);
  float a = mix(scalarAt(q), scalarAt(q + ivec2(1, 0)), f.x);
  float b = mix(scalarAt(q + ivec2(0, 1)), scalarAt(q + ivec2(1, 1)), f.x);
  color = paint(adjustValue(vec3(mix(a, b, f.y))), 1.0);
}`;
}

export const vectorVertexShader = `#version 300 es
layout(location = 0) in vec2 xy;
layout(location = 1) in vec4 paint;
layout(location = 2) in vec2 radius;
layout(location = 3) in float shape;
uniform bool markers;
out vec4 vertexColor;
out vec2 local;
flat out float diamond;
void main() {
  const vec2 corners[6] = vec2[6](vec2(-1,-1), vec2(1,-1), vec2(-1,1), vec2(-1,1), vec2(1,-1), vec2(1,1));
  local = markers ? corners[gl_VertexID] : vec2(0);
  gl_Position = vec4(xy + local * radius, 0, 1);
  vertexColor = paint;
  diamond = shape;
}
`;

export const vectorFragmentShader = `#version 300 es
precision highp float;
in vec4 vertexColor;
in vec2 local;
flat in float diamond;
out vec4 color;
void main() {
  float distance = diamond > 0.5 ? abs(local.x) + abs(local.y) : length(local);
  color = vertexColor * clamp((1.0 - distance) / max(fwidth(distance), 0.0001) + 0.5, 0.0, 1.0);
}
`;
