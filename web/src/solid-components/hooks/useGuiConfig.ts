/**
 * useGuiConfig - Hook for accessing GUI component configuration.
 *
 * Re-exports from apps/hooks for consistent migration behavior.
 * This allows components to continue using the same import path
 * while reading from the composed control-panel owner.
 *
 * Usage:
 * ```typescript
 * const { config, visible, disabled, label, hint, controlLayout } = useGuiConfig<GuiButtonMessage>(props.uuid);
 *
 * return (
 *   <Show when={visible()}>
 *     <button disabled={disabled()}>{label()}</button>
 *   </Show>
 * );
 * ```
 */

import {
  type GuiConfigAccessors as AppGuiConfigAccessors,
  useGuiConfig as useGuiConfigFromApp,
} from "../../apps/hooks/index.ts";
import type { GuiComponentMessage } from "../../apps/core/controlPanel.ts";

/**
 * Common accessors derived from GUI config.
 * Re-exported from apps/hooks for type compatibility.
 */
export type GuiConfigAccessors<
  T extends GuiComponentMessage = GuiComponentMessage,
> = AppGuiConfigAccessors<T>;

/**
 * Hook for accessing typed GUI component configuration.
 *
 * This is a re-export of the app-level hook for backwards compatibility.
 * Components can continue using `import { useGuiConfig } from "./hooks"`
 * while reading from the composed control-panel state.
 *
 * @param uuid - The component UUID
 * @returns Typed config accessor and common derived accessors
 */
export function useGuiConfig<
  T extends GuiComponentMessage = GuiComponentMessage,
>(
  uuid: string,
): GuiConfigAccessors<T> {
  return useGuiConfigFromApp<T>(uuid);
}
