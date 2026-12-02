/**
 * App state access hooks for SolidJS components.
 *
 * These hooks provide typed, reactive access to app state with proper
 * SolidJS patterns (accessor functions, fine-grained dependencies).
 *
 * ## Key Patterns
 *
 * 1. **Return Accessor Functions**: Hooks return `() => T`, not `T` directly
 * 2. **Use createMemo for Derived State**: Caches computation, tracks dependencies
 * 3. **Never Destructure in Hooks**: Return object with accessor methods
 * 4. **Context Required**: Hooks must be called within ViewerProvider
 *
 * ## Usage Example
 *
 * ```typescript
 * const Component = (props: { uuid: string }) => {
 *   const { config, visible, disabled, label } = useGuiConfig(props.uuid);
 *
 *   return (
 *     <Show when={visible()}>
 *       <button disabled={disabled()}>
 *         {label()}
 *       </button>
 *     </Show>
 *   );
 * };
 * ```
 *
 * @see ../core/controlPanel.ts for state shape
 */

export {
  useAppClientState,
  useAppServerState,
  useAppState,
} from "./useAppState.ts";
export {
  type ControlPanelClientActions,
  type ControlPanelServerActions,
  useControlPanelClientActions,
  useControlPanelClientState,
  useControlPanelServerActions,
  useControlPanelServerState,
  useControlPanelState,
} from "./useControlPanelState.ts";
export { useStatusBarState } from "./useStatusBarState.ts";
export {
  useViewer3DClientState,
  useViewer3DEnvironmentState,
  useViewer3DServerState,
  useViewer3DState,
  useViewer3DSyncState,
} from "./useViewer3DState.ts";
export { type GuiConfigAccessors, useGuiConfig } from "./useGuiConfig.ts";
