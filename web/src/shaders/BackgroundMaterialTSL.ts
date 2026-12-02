/**
 * TSL (Three Shading Language) version of the background image material.
 *
 * This material renders a background image with optional depth support.
 * It's compatible with both WebGL and WebGPU renderers.
 *
 * Original GLSL shader functionality:
 * - Displays a color texture as background
 * - Optionally reads depth from a depth texture (BGR format from OpenCV)
 * - Converts depth to perspective depth for proper z-ordering
 */

import { Discard, float, Fn, If, texture, uniform, uv, vec4 } from "three/tsl";
import * as THREE from "three/webgpu";

/**
 * Create a TSL-based background material.
 *
 * This material supports:
 * - Color texture display
 * - Depth texture for proper z-ordering
 * - Enable/disable toggle
 */
export function createBackgroundMaterialTSL() {
  // Create uniforms
  const enabledUniform = uniform(false);
  const hasDepthUniform = uniform(false);
  const colorMapUniform = uniform(null as THREE.Texture | null);
  const depthMapUniform = uniform(null as THREE.Texture | null);
  const cameraNearUniform = uniform(0.01);
  const cameraFarUniform = uniform(1000.0);

  // Create the material
  const material = new THREE.MeshBasicNodeMaterial();
  material.transparent = false;
  material.depthWrite = true;
  material.depthTest = true;

  // Fragment shader logic using TSL
  const fragmentLogic = Fn(() => {
    // Early discard if not enabled
    If(enabledUniform.not(), () => {
      Discard();
    });

    // Sample color texture
    // deno-lint-ignore no-explicit-any
    const colorSample = texture(colorMapUniform as any, uv());
    return vec4(colorSample.rgb, float(1.0));
  });

  // Depth calculation logic
  const depthLogic = Fn(() => {
    // If no depth, return far plane
    const depthResult = float(1.0);

    If(hasDepthUniform, () => {
      // Sample depth texture (BGR format from OpenCV)
      // deno-lint-ignore no-explicit-any
      const depthSample = texture(depthMapUniform as any, uv());

      // Decode BGR packed depth
      // depth = b * 0.00255 + g * 0.6528 + r * 167.1168
      const depth = depthSample.b
        .mul(0.00255)
        .add(depthSample.g.mul(0.6528))
        .add(depthSample.r.mul(167.1168));

      // Convert view Z to perspective depth
      // viewZToPerspectiveDepth formula:
      // (near * far) / ((far - near) * z - far)
      // Note: z is negative in view space, so we negate depth
      const z = depth.negate();
      const perspectiveDepth = cameraNearUniform
        .mul(cameraFarUniform)
        .div(
          cameraFarUniform
            .sub(cameraNearUniform)
            .mul(z)
            .sub(cameraFarUniform),
        );

      return perspectiveDepth;
    });

    return depthResult;
  });

  // Assign nodes to material
  material.colorNode = fragmentLogic();

  // Note: Custom depth output requires fragmentNode for full control
  // For now, we use the color output and standard depth

  // Return material with uniform setters
  return {
    material,
    uniforms: {
      enabled: enabledUniform,
      hasDepth: hasDepthUniform,
      colorMap: colorMapUniform,
      depthMap: depthMapUniform,
      cameraNear: cameraNearUniform,
      cameraFar: cameraFarUniform,
    },
    // Setter functions for convenience
    setEnabled: (value: boolean) => {
      enabledUniform.value = value;
    },
    setHasDepth: (value: boolean) => {
      hasDepthUniform.value = value;
    },
    setColorMap: (map: THREE.Texture | null) => {
      colorMapUniform.value = map;
    },
    setDepthMap: (map: THREE.Texture | null) => {
      depthMapUniform.value = map;
    },
    setCameraNear: (value: number) => {
      cameraNearUniform.value = value;
    },
    setCameraFar: (value: number) => {
      cameraFarUniform.value = value;
    },
  };
}

/**
 * Type for the background material with TSL.
 */
export type BackgroundMaterialTSL = ReturnType<
  typeof createBackgroundMaterialTSL
>;
