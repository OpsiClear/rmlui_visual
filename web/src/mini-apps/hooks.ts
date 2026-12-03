/**
 * Mini-App hooks for accessing the registry from components.
 */

import { useViewer } from "../context/ViewerContext.tsx";
import type { MiniAppRegistry } from "./registry.ts";

/** Get the mini-app registry from context. */
export function useMiniAppRegistry(): MiniAppRegistry {
  return useViewer().miniAppRegistry;
}
