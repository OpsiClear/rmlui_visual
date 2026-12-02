/**
 * Viser Module System
 *
 * Modules are the business logic layer that drives widgets. A module encapsulates
 * state and behavior, separate from widget rendering.
 *
 * @example
 * ```tsx
 * import { ModuleProvider, useModule, useModulePanels } from "./modules";
 *
 * // Define a module
 * const cameraModule: ModuleDefinition<CameraState> = {
 *   id: "camera",
 *   displayName: "Camera Controls",
 *   initialState: { position: [0, 0, 5], lookAt: [0, 0, 0] },
 *   panels: [{
 *     slot: "control-panel",
 *     component: CameraPanel,
 *   }],
 * };
 *
 * // Register and use modules
 * function App() {
 *   const registry = useModuleRegistry();
 *   registry.register(cameraModule);
 *
 *   const camera = useModule<CameraState>("camera");
 *   const panels = useModulePanels("control-panel");
 *
 *   return <div>{camera()?.state.position}</div>;
 * }
 * ```
 */

// Types
export type {
  ModuleActions,
  ModuleContext,
  ModuleDefinition,
  ModuleInfo,
  ModuleInstance,
  PanelEntry,
  PanelSlot,
} from "./types.ts";

// Registry
export { createModuleRegistry } from "./registry.ts";
export type { ModuleRegistry } from "./registry.ts";
