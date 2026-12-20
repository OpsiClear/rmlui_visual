import * as THREE from "three";
import type { ProjectedViewportSettings } from "../../scene/documentSceneProjection.ts";

// Scope the fallback rig to its own viewport. Explicit lights and HDRIs retain
// Three's standard material response, including environment reflections.
const defaultLitScenes = new WeakSet<THREE.Scene>();

export function createDefaultLighting(scene: THREE.Scene) {
  const ambient = new THREE.AmbientLight(0xffffff, 0.35);
  const key = new THREE.DirectionalLight(0xffffff, 0.65);
  key.position.set(0.3, 0.8, 0.5).normalize();

  function detach() {
    if (!defaultLitScenes.delete(scene)) return;
    scene.remove(ambient, key);
  }
  return {
    update({ hasSceneLights, environment }: ProjectedViewportSettings) {
      if (hasSceneLights || environment?.enableDefaultLights === false) {
        detach();
        return;
      }
      ambient.intensity = 0.35 * Math.max(0, environment?.environmentIntensity ?? 1);
      if (defaultLitScenes.has(scene)) return;
      defaultLitScenes.add(scene);
      scene.add(ambient, key);
    },
    dispose() {
      detach();
      ambient.dispose();
      key.dispose();
    },
  };
}

export class Layer1MeshMaterial extends THREE.MeshStandardMaterial {
  private unorm = true;
  private baseColor = "#ffffff";
  private readonly rasterViewport = { value: new THREE.Vector4() };

  constructor() {
    super({ roughness: 0.55, forceSinglePass: true });
  }

  setBaseColor(color: string) {
    this.baseColor = color;
    this.color.setStyle(color, this.unorm ? THREE.LinearSRGBColorSpace : THREE.SRGBColorSpace);
  }

  override onBeforeRender(renderer: THREE.WebGLRenderer, scene: THREE.Scene) {
    if (!this.wireframe) renderer.getCurrentViewport(this.rasterViewport.value);
    const unorm = this.wireframe || (!scene.environment && defaultLitScenes.has(scene));
    if (this.unorm === unorm) return;
    this.unorm = unorm;
    this.metalness = unorm ? 0 : 0.08;
    this.setBaseColor(this.baseColor);
    this.needsUpdate = true;
  }

  override customProgramCacheKey() {
    return this.wireframe ? "layer1-wire" : this.unorm ? "layer1-diffuse" : "layer1-standard";
  }

  override onBeforeCompile(shader: THREE.WebGLProgramParametersWithUniforms) {
    // Use the four subpixel bits guaranteed by WebGL, also used in scene_shaders.hpp.
    // Snap relative to the viewport centre in physical pixels, leaving depth intact.
    shader.uniforms.layer1Viewport = this.rasterViewport;
    if (!this.wireframe) {
      shader.vertexShader = "uniform vec4 layer1Viewport;\n" +
        shader.vertexShader.replace("#include <project_vertex>", `
          #include <project_vertex>
          if (gl_Position.w > 0.0) {
            vec2 grid = layer1Viewport.zw * (0.5 * 16.0);
            gl_Position.xy = roundEven(gl_Position.xy / gl_Position.w * grid) / grid * gl_Position.w;
          }
        `);
    }
    if (!this.unorm) return;
    // SceneRenderer shades encoded RGB into RGBA8Unorm. Keep Three's light,
    // normal and shadow handling, undo Lambert's 1/pi, and skip specular and OETF.
    shader.fragmentShader = shader.fragmentShader.replace(
      "#include <colorspace_fragment>",
      this.wireframe ? "gl_FragColor.rgb = diffuseColor.rgb;" : "gl_FragColor.rgb = PI * totalDiffuse;",
    );
    if (!shader.flatShading) {
      // With nonuniform scale the native shader normalizes after interpolation.
      shader.vertexShader = shader.vertexShader.replace("#include <normal_vertex>", "vNormal = transformedNormal;");
    }
    if (shader.fog && shader.useFog && !shader.fogExp2) {
      const fog = shader.outputColorSpace === THREE.SRGBColorSpace
        ? "fogColor"
        : "sRGBTransferOETF(vec4(fogColor, 1.0)).rgb";
      shader.fragmentShader = shader.fragmentShader.replace("#include <fog_fragment>", `
        float span = max(fogFar - fogNear, 1e-4);
        float factor = clamp((length(vViewPosition) - fogNear) / span, 0.0, 1.0);
        gl_FragColor.rgb = mix(gl_FragColor.rgb, ${fog}, factor);
      `);
    }
    // Round only at final opaque output; blended and post-FX passes need the original precision.
    if (shader.opaque && !this.wireframe && shader.outputColorSpace === THREE.SRGBColorSpace) {
      shader.fragmentShader = shader.fragmentShader.replace("#include <dithering_fragment>", `
        #include <dithering_fragment>
        gl_FragColor.rgb = roundEven(gl_FragColor.rgb * 255.0) / 255.0;
      `);
    }
  }
}
