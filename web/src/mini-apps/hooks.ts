/**
 * Mini-App hooks for accessing the registry from components.
 */

import { createMemo } from "solid-js";
import { useViewer } from "../context/ViewerContext.tsx";
import type { MiniAppDefinition, MiniAppRenderTarget } from "./types.ts";
import type { MiniAppRegistry } from "./registry.ts";

/** Get the mini-app registry from context. */
export function useMiniAppRegistry(): MiniAppRegistry {
  return useViewer().miniAppRegistry;
}

/** Get sorted mini-apps for a specific render target. */
export function useMiniAppsForTarget(target: MiniAppRenderTarget) {
  const registry = useMiniAppRegistry();
  return createMemo(() => registry.getAppsForTarget(target));
}

/** Get the currently active mini-app definition for a target, or null. */
export function useActiveMiniApp(target: MiniAppRenderTarget) {
  const registry = useMiniAppRegistry();
  return createMemo(() => {
    const activeId = registry.getActiveForTarget(target);
    return activeId ? registry.get(activeId) ?? null : null;
  });
}
