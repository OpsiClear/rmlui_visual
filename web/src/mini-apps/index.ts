/**
 * Mini-App system — barrel exports.
 */

export type {
  MiniAppContentProps,
  MiniAppDefinition,
  MiniAppRenderTarget,
} from "./types.ts";

export type { MiniAppRegistry, MiniAppRegistryState } from "./registry.ts";
export { createMiniAppRegistry } from "./registry.ts";

export {
  useActiveMiniApp,
  useMiniAppRegistry,
  useMiniAppsForTarget,
} from "./hooks.ts";
