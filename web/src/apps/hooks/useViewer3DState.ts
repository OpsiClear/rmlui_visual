/**
 * Viewer3D state access hook.
 *
 * Provides typed access to the Viewer3D app's server state.
 */

import { type Accessor, createMemo } from "solid-js";
import {
  DEFAULT_VIEWPORT_POST_FX,
  type Viewer3DServerState,
} from "../core/viewer3d.ts";
import { useAppServerState } from "./useAppState.ts";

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
