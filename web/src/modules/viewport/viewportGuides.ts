import * as THREE from "three";

// Match stroke_vertex_main in scene_shaders.hpp. Native and WebGL hardware lines
// disagree on diagonal coverage; each instance instead spans one pixel on its minor axis.
const vertexShader = `
  attribute vec3 startPos;
  attribute vec4 startColor;
  attribute vec3 endPos;
  attribute vec4 endColor;
  uniform mat4 strokeClip;
  uniform vec4 strokeViewport;
  uniform vec3 strokeTint;
  uniform float strokeOpacity;
  varying vec4 strokeColor;

  void main() {
    vec4 a = strokeClip * vec4(startPos, 1.0);
    vec4 b = strokeClip * vec4(endPos, 1.0);
    bool atEnd = position.x > 0.0;
    strokeColor = atEnd ? endColor : startColor;
    if (min(a.z, b.z) < 0.0) {
      if (max(a.z, b.z) <= 0.0) {
        gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
        return;
      }
      float t = a.z / (a.z - b.z);
      vec4 cut = mix(a, b, t);
      cut.z = 0.0;
      bool cutEnd = b.z < 0.0;
      if (cutEnd) b = cut;
      else a = cut;
      if (atEnd == cutEnd) strokeColor = mix(startColor, endColor, t);
    }
    strokeColor *= vec4(strokeTint, strokeOpacity);
    strokeColor.a = roundEven(strokeColor.a * 255.0) / 255.0;
    vec2 halfSize = strokeViewport.zw * 0.5;
    vec2 p = roundEven(a.xy / a.w * (halfSize * 16.0)) / 16.0;
    vec2 q = roundEven(b.xy / b.w * (halfSize * 16.0)) / 16.0;
    vec2 span = abs(q - p);
    vec2 minor = span.x >= span.y ? vec2(0.0, 1.0) : vec2(1.0, 0.0);
    vec2 pixel = (atEnd ? q : p) + minor * position.y;
    // Match Dawn's top-edge ownership for horizontal edges through pixel centers.
    if ((span.y > span.x || span.y == 0.0) && fract(halfSize.y - pixel.y) == 0.5) {
      pixel.y += 1.0 / 16.0;
    }
    vec4 clip = atEnd ? b : a;
    gl_Position = vec4(pixel / halfSize * clip.w, 2.0 * clip.z - clip.w, clip.w);
  }
`;

const fragmentShader = `
  varying vec4 strokeColor;
  void main() {
    gl_FragColor = roundEven(strokeColor * 255.0) / 255.0;
  }
`;

// Each pair of XYZ + encoded RGBA vertices describes one segment. TransformControls
// also modulates its segments through the material's linear color and opacity.
export function createViewportStrokes(vertices: Float32Array, color?: THREE.Color) {
  const data = new THREE.InstancedInterleavedBuffer(vertices, 14);
  const geometry = new THREE.InstancedBufferGeometry();
  geometry.instanceCount = data.count;
  geometry.setIndex([0, 1, 2, 2, 1, 3]);
  geometry.setAttribute("position", new THREE.Float32BufferAttribute([
    0, -0.5, 0, 0, 0.5, 0, 1, -0.5, 0, 1, 0.5, 0,
  ], 3));
  geometry.setAttribute("startPos", new THREE.InterleavedBufferAttribute(data, 3, 0));
  geometry.setAttribute("startColor", new THREE.InterleavedBufferAttribute(data, 4, 3));
  geometry.setAttribute("endPos", new THREE.InterleavedBufferAttribute(data, 3, 7));
  geometry.setAttribute("endColor", new THREE.InterleavedBufferAttribute(data, 4, 10));

  const clip = new THREE.Matrix4();
  const viewport = new THREE.Vector4();
  const tint = new THREE.Color();
  const material = Object.assign(new THREE.ShaderMaterial({
    vertexShader,
    fragmentShader,
    uniforms: {
      strokeClip: { value: clip }, strokeViewport: { value: viewport },
      strokeTint: { value: tint }, strokeOpacity: { value: 1 },
    },
    transparent: true,
    depthWrite: false,
    depthFunc: THREE.LessDepth,
    side: THREE.DoubleSide,
    forceSinglePass: true,
    toneMapped: false,
  }), { color: color ?? new THREE.Color() });
  material.onBeforeRender = (renderer, _scene, camera, _geometry, object) => {
    renderer.getCurrentViewport(viewport);
    // Clip against the same [0,w] depth range as Dawn before expanding the stroke.
    clip.multiplyMatrices(camera.projectionMatrix, object.modelViewMatrix);
    const m = clip.elements;
    for (let i = 2; i < 16; i += 4) m[i] = (m[i] + m[i + 1]) * 0.5;
    if (color) tint.copyLinearToSRGB(material.color);
    material.uniforms.strokeOpacity.value = material.opacity;
  };
  const mesh = new THREE.Mesh(geometry, material);
  mesh.frustumCulled = false; // The base quad's bounds don't include the instanced endpoints.
  return mesh;
}

function gridVertices(orbit: boolean) {
  const cell = orbit ? [1, 0.8, 1, 0.5] : [68 / 255, 68 / 255, 68 / 255, 0.4];
  const center = orbit ? [1, 170 / 255, 1, 0.5] : [136 / 255, 136 / 255, 136 / 255, 0.4];
  const half = 10;
  const vertices = new Float32Array((2 * half + 1) * 2 * 14);
  let offset = 0;
  function vertex(x: number, z: number, rgba: number[]) {
    vertices[offset] = x;
    vertices[offset + 2] = z;
    vertices.set(rgba, offset + 3);
    offset += 7;
  }
  // The order of the two translucent sweeps matters where the center lines cross cells.
  for (let x = -half; x <= half; ++x) {
    vertex(x, -half, x === 0 ? center : cell);
    vertex(x, half, x === 0 ? center : cell);
  }
  for (let z = -half; z <= half; ++z) {
    vertex(-half, z, z === 0 ? center : cell);
    vertex(half, z, z === 0 ? center : cell);
  }
  return vertices;
}

export function mountViewportGuide(parent: THREE.Object3D, kind: "grid" | "axes" | "orbit") {
  const vertices = kind === "axes" ? new Float32Array([
    0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0.8, 0, 1,
    0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0.8, 1, 0, 1,
    0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0.8, 1, 1,
  ]) : gridVertices(kind === "orbit");
  const guide = createViewportStrokes(vertices);
  guide.renderOrder = kind === "grid" ? 1 : kind === "axes" ? 2 : 3;
  parent.add(guide);
  return () => {
    parent.remove(guide);
    guide.geometry.dispose();
    guide.material.dispose();
  };
}
