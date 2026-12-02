/**
 * Viewer3D state access hook.
 *
 * Provides typed access to the Viewer3D app's client and sync state.
 */

import { type Accessor, createMemo } from "solid-js";
import type {
  CameraPoseState,
  Viewer3DClientState,
  Viewer3DServerState,
} from "../core/viewer3d.ts";
import { DEFAULT_VIEWPORT_POST_FX } from "../core/viewer3d.ts";
import {
  useAppClientState,
  useAppServerState,
  useAppState,
} from "./useAppState.ts";

/**
 * Access the Viewer3D's client state (local preferences).
 *
 * @returns Accessor to Viewer3DClientState, or undefined if not ready
 *
 * @example
 * ```typescript
 * const state = useViewer3DClientState();
 *
 * // Check visibility flags
 * const showGrid = () => state()?.showGrid ?? true;
 * const showAxes = () => state()?.showAxes ?? true;
 * const showStats = () => state()?.showStats ?? false;
 * ```
 */
export function useViewer3DClientState(): Accessor<
  Viewer3DClientState | undefined
> {
  return useAppClientState<Viewer3DClientState>("viewer3d");
}

/**
 * Access the Viewer3D's sync state (camera pose).
 *
 * @returns Accessor to CameraPoseState, or undefined if not ready
 *
 * @example
 * ```typescript
 * const camera = useViewer3DSyncState();
 *
 * // Get camera position
 * const position = () => camera()?.position ?? [0, 0, 5];
 * const lookAt = () => camera()?.lookAt ?? [0, 0, 0];
 * ```
 */
export function useViewer3DSyncState(): Accessor<CameraPoseState | undefined> {
  return useAppState<CameraPoseState>("viewer3d", "sync");
}

/**
 * Access both Viewer3D states.
 *
 * Convenience hook that returns both client and sync state accessors.
 *
 * @returns Object with client and sync state accessors
 */
export function useViewer3DState() {
  return {
    client: useViewer3DClientState(),
    sync: useViewer3DSyncState(),
  };
}

/**
 * Access the Viewer3D's server state (environment settings).
 */
export function useViewer3DServerState(): Accessor<
  Viewer3DServerState | undefined
> {
  return useAppServerState<Viewer3DServerState>("viewer3d");
}

/**
 * Convenience hook for environment state with defaults.
 *
 * @example
 * ```typescript
 * const env = useViewer3DEnvironmentState();
 * const lightsEnabled = env.enableDefaultLights();  // boolean
 * const fog = env.fog();  // SceneFogMessage | null
 * ```
 */
export function useViewer3DEnvironmentState() {
  const server = useViewer3DServerState();
  return {
    enableDefaultLights: createMemo(() =>
      server()?.enableDefaultLights ?? true
    ),
    enableDefaultLightsShadows: createMemo(
      () => server()?.enableDefaultLightsShadows ?? true,
    ),
    environmentMap: createMemo(() => server()?.environmentMap),
    backgroundImage: createMemo(() => server()?.backgroundImage ?? null),
    fog: createMemo(() => server()?.fog ?? null),
    postFx: createMemo(() => server()?.postFx ?? DEFAULT_VIEWPORT_POST_FX),
  };
}
