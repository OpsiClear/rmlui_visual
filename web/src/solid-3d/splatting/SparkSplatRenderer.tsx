/**
 * SparkSplatRenderer — Gaussian splat rendering via SparkJS (@sparkjsdev/spark).
 *
 * This module provides the integration between viser's scene system and SparkJS.
 * It is self-contained: all Spark lifecycle (SparkRenderer, SplatMesh, PackedSplats)
 * is managed here.
 *
 * Architecture:
 *   SparkSplatManager — singleton component mounted inside Canvas, owns SparkRenderer
 *   createSparkSplatNode — called from SceneTree's createObjectFactory for GaussianSplatsMessage
 *
 * Data flow:
 *   Python add_gaussian_splats() → GaussianSplatsMessage (centers, scales, wxyzs, rgbs, opacities)
 *   → SceneTree createObjectFactory → createSparkSplatNode()
 *   → builds PackedSplats via setSplat(), wraps in SplatMesh, adds to scene
 *
 * Async-mount race notes (R2-W7.7):
 *   Both `SparkSplatManager` and `createSparkSplatNode` import SparkJS
 *   lazily via `await getSparkModule()`. Without explicit lifecycle
 *   tracking, a cleanup that fires before the await resolves would leave
 *   a fully-constructed renderer/mesh attached to the scene with no
 *   handle for the owner to clean up. The `createSparkSplatLifecycle`
 *   helper threads a `disposed` flag through every side effect so we
 *   never attach to a stale scene and every produced resource is
 *   guaranteed to be disposed.
 */

import { onCleanup, onMount } from "solid-js";
import * as THREE from "three";
import { useThree } from "../../three/useThree.ts";
import { createSparkSplatLifecycle } from "./sparkSplatLifecycle.ts";

// SparkJS imports — the library attaches to Three.js's render pipeline
// deno-lint-ignore no-explicit-any
let SparkModule: any = null;

/**
 * Lazily load SparkJS module. Returns { SparkRenderer, SplatMesh, PackedSplats }.
 * SparkJS is a heavy dependency, so we only import it when Gaussian splats are used.
 */
type SparkModuleShape = {
  // deno-lint-ignore no-explicit-any
  SparkRenderer: any;
  // deno-lint-ignore no-explicit-any
  SplatMesh: any;
  // deno-lint-ignore no-explicit-any
  PackedSplats: any;
};

// Test-only seam for replacing the dynamic import. Production code uses
// the real SparkJS module; tests can swap in a stub that controls when
// (and whether) the promise resolves so the cleanup race is observable.
let sparkModuleLoader: () => Promise<SparkModuleShape> = async () => {
  if (SparkModule) return SparkModule;
  SparkModule = await import("@sparkjsdev/spark");
  return SparkModule;
};

function getSparkModule(): Promise<SparkModuleShape> {
  return sparkModuleLoader();
}

/**
 * Test-only seam. Lets unit tests replace the SparkJS loader with a
 * deferred promise so we can assert that cleanup-before-resolution
 * never attaches a renderer/mesh to the scene.
 */
export function __setSparkModuleLoaderForTesting(
  loader: (() => Promise<SparkModuleShape>) | null,
): void {
  if (loader === null) {
    SparkModule = null;
    sparkModuleLoader = async () => {
      if (SparkModule) return SparkModule;
      SparkModule = await import("@sparkjsdev/spark");
      return SparkModule;
    };
    return;
  }
  sparkModuleLoader = loader;
}

/**
 * SparkSplatManager — Manages the global SparkRenderer instance.
 *
 * Mount this component once inside the Canvas tree. It creates and owns the
 * SparkRenderer, which handles global splat sorting and compositing.
 *
 * SparkRenderer is added to the scene and automatically processes all SplatMesh
 * objects found in the scene graph during each render call.
 */
export function SparkSplatManager() {
  const three = useThree();
  const lifecycle = createSparkSplatLifecycle();

  onMount(async () => {
    if (!three.gl) return;
    if (lifecycle.shouldAbort()) return;

    const { SparkRenderer } = await getSparkModule();
    if (lifecycle.shouldAbort()) return;

    const sparkRenderer = new SparkRenderer({ renderer: three.gl });

    // Register the renderer's cleanup *before* attaching it. `onDispose`
    // is idempotent and runs synchronously if cleanup already fired, so
    // even if disposal lands on the next microtask after the
    // `shouldAbort()` check we still tear the renderer down exactly
    // once.
    lifecycle.onDispose(() => {
      if (three.scene) {
        three.scene.remove(sparkRenderer);
      }
      sparkRenderer.dispose?.();
    });

    // Attach to the scene only if we're still active. If cleanup
    // happened between `getSparkModule()` resolving and now, the
    // onDispose callback above already ran synchronously and removed
    // the renderer from a scene it was never added to (no-op).
    lifecycle.runIfActive(() => {
      if (three.scene) {
        three.scene.add(sparkRenderer);
      }
    });
  });

  onCleanup(() => {
    lifecycle.dispose();
  });

  return null;
}

/**
 * Create a SplatMesh from viser's Gaussian splat data.
 *
 * Called from SceneTree's createObjectFactory for GaussianSplatsMessage.
 * Returns a THREE.Object3D (the SplatMesh) that can be added to the scene tree.
 *
 * @param props - The GaussianSplatsProps from the message
 * @returns ObjectFactoryResult compatible with SceneTree
 */
export function createSparkSplatNode(
  props: {
    centers: Float32Array;
    scales: Float32Array;
    wxyzs: Float32Array;
    rgbs: Uint8Array;
    opacities: Uint8Array;
  },
): {
  makeObject: () => THREE.Object3D;
  cleanup?: () => void;
} {
  const group = new THREE.Group();
  const lifecycle = createSparkSplatLifecycle();

  // Load SparkJS and build the SplatMesh asynchronously
  getSparkModule()
    .then(({ SplatMesh, PackedSplats }) => {
      // First gate: cleanup may have fired between requesting the
      // module and the promise resolving.
      if (lifecycle.shouldAbort()) return;

      const numSplats = props.centers.length / 3;

      // Build PackedSplats programmatically from viser's decomposed data.
      // `construct` is invoked synchronously inside the PackedSplats
      // constructor below, so no additional cleanup check is needed
      // inside it.
      const packedSplats = new PackedSplats({
        // deno-lint-ignore no-explicit-any
        construct: (splats: any) => {
          const center = new THREE.Vector3();
          const scales = new THREE.Vector3();
          const quat = new THREE.Quaternion();
          const color = new THREE.Color();

          for (let i = 0; i < numSplats; i++) {
            const i3 = i * 3;
            const i4 = i * 4;

            center.set(
              props.centers[i3],
              props.centers[i3 + 1],
              props.centers[i3 + 2],
            );
            scales.set(
              props.scales[i3],
              props.scales[i3 + 1],
              props.scales[i3 + 2],
            );
            // wxyzs is (w, x, y, z) — Three.js Quaternion constructor is (x, y, z, w)
            quat.set(
              props.wxyzs[i4 + 1],
              props.wxyzs[i4 + 2],
              props.wxyzs[i4 + 3],
              props.wxyzs[i4],
            );
            color.setRGB(
              props.rgbs[i3] / 255,
              props.rgbs[i3 + 1] / 255,
              props.rgbs[i3 + 2] / 255,
            );

            const opacity = props.opacities[i] / 255;

            splats.pushSplat(center, scales, quat, opacity, color);
          }
        },
      });

      // Second gate: PackedSplats construction is synchronous in the
      // current SparkJS release, but treat it as a yield point — if a
      // future version awaits internally this check still holds.
      if (lifecycle.shouldAbort()) {
        // PackedSplats has no public dispose; allow GC to collect it.
        return;
      }

      const splatMesh = new SplatMesh({ packedSplats });

      // Register dispose for the mesh before we attach it to the group.
      // `onDispose` runs synchronously if cleanup already fired between
      // construction and now, so the mesh is guaranteed to be torn down.
      lifecycle.onDispose(() => {
        splatMesh.dispose?.();
        // Group may be detached from the parent scene already; remove
        // the mesh defensively so the group is empty if it's reused.
        group.remove(splatMesh);
      });

      // Third gate: only attach to the group if still active.
      lifecycle.runIfActive(() => {
        group.add(splatMesh);
      });
    })
    .catch((err: Error) => {
      console.error("[SparkSplat] Failed to load SparkJS:", err);
    });

  return {
    makeObject: () => group,
    cleanup: () => {
      lifecycle.dispose();
    },
  };
}
