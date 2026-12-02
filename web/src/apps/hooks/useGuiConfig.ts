/**
 * GUI component config access hook.
 *
 * Provides typed, fine-grained access to individual GUI component configurations.
 * Each accessor function creates a separate dependency for optimal reactivity.
 */

import { type Accessor, createMemo } from "solid-js";
import type { GuiComponentMessage } from "../core/controlPanel.ts";
import { useControlPanelServerState } from "./useControlPanelState.ts";

/**
 * Accessors for GUI component configuration.
 *
 * Each accessor is a function that returns the current value.
 * Call the accessor in JSX or effects to create reactive dependencies.
 *
 * @template T The specific GUI message type
 */
export interface GuiConfigAccessors<
  T extends GuiComponentMessage = GuiComponentMessage,
> {
  /**
   * The full component config, or undefined if not found.
   * Fine-grained: tracks only this uuid's entry in guiConfigFromUuid.
   */
  config: Accessor<T | undefined>;

  /**
   * Whether the component is visible.
   * Defaults to true if not specified.
   */
  visible: Accessor<boolean>;

  /**
   * Whether the component is disabled.
   * Defaults to false if not specified.
   */
  disabled: Accessor<boolean>;

  /**
   * The component label.
   * Defaults to undefined if not specified.
   */
  label: Accessor<string | undefined>;

  /**
   * The component hint/tooltip.
   * Defaults to null if not specified.
   */
  hint: Accessor<string | null>;

  /**
   * The component's current value (if it has one).
   * Type depends on the component type.
   */
  // deno-lint-ignore no-explicit-any
  value: Accessor<any>;

  /**
   * The component's sort order.
   * Defaults to 0 if not specified.
   */
  order: Accessor<number>;

  /**
   * The component's control layout type.
   * Defaults to "horizontal" if not specified.
   */
  controlLayout: Accessor<"horizontal" | "vertical" | "none">;

  /**
   * The component's container UUID.
   */
  containerUuid: Accessor<string | undefined>;
}

/**
 * Access a specific GUI component's configuration.
 *
 * This hook provides fine-grained reactivity. Each accessor function
 * creates a separate dependency, so components only re-render when
 * the specific property they read changes.
 *
 * @param uuid The component's unique identifier
 * @returns Object with accessor functions for each config property
 *
 * @example
 * ```typescript
 * const { config, visible, disabled, label, value } = useGuiConfig<GuiButtonMessage>(props.uuid);
 *
 * // Each accessor creates a separate dependency
 * return (
 *   <Show when={visible()}>
 *     <button disabled={disabled()} onClick={() => handleClick()}>
 *       {label()}
 *     </button>
 *   </Show>
 * );
 * ```
 *
 * @example
 * ```typescript
 * // For slider component
 * const { config, value } = useGuiConfig<GuiSliderMessage>(props.uuid);
 *
 * // Access slider-specific props
 * const min = () => config()?.props?.min ?? 0;
 * const max = () => config()?.props?.max ?? 100;
 * const step = () => config()?.props?.step ?? 1;
 * ```
 */
export function useGuiConfig<
  T extends GuiComponentMessage = GuiComponentMessage,
>(
  uuid: string,
): GuiConfigAccessors<T> {
  const controlPanelState = useControlPanelServerState();

  // Main config accessor - fine-grained dependency on this specific uuid
  const config = createMemo(() => {
    const state = controlPanelState();
    if (!state) return undefined;
    // Reading guiConfigFromUuid[uuid] creates dependency only on this key
    return state.guiConfigFromUuid[uuid] as T | undefined;
  });

  // Derived accessors - each creates a separate fine-grained dependency
  // SolidJS tracks each call separately

  const visible = () => {
    const cfg = config();
    if (!cfg) return true;
    // Type-safe check for props.visible
    return (cfg.props as { visible?: boolean })?.visible ?? true;
  };

  const disabled = () => {
    const cfg = config();
    if (!cfg) return false;
    return (cfg.props as { disabled?: boolean })?.disabled ?? false;
  };

  const label = () => {
    const cfg = config();
    if (!cfg) return undefined;
    return (cfg.props as { label?: string })?.label;
  };

  const hint = () => {
    const cfg = config();
    if (!cfg) return null;
    return (cfg.props as { hint?: string | null })?.hint ?? null;
  };

  const value = () => {
    const cfg = config();
    if (!cfg) return undefined;
    // Value is a top-level property on many component types
    return (cfg as { value?: unknown }).value;
  };

  const order = () => {
    const cfg = config();
    if (!cfg) return 0;
    return cfg.props.order ?? 0;
  };

  const controlLayout = () => {
    const cfg = config();
    if (!cfg) return "horizontal" as const;
    return (
      (cfg.props as { control_layout?: "horizontal" | "vertical" | "none" })
        ?.control_layout ?? "horizontal"
    );
  };

  const containerUuid = () => {
    const cfg = config();
    return cfg?.container_uuid;
  };

  return {
    config,
    visible,
    disabled,
    label,
    hint,
    value,
    order,
    controlLayout,
    containerUuid,
  };
}

/**
 * Access a GUI component's props directly.
 *
 * Simpler hook when you just need the full config object.
 *
 * @param uuid The component's unique identifier
 * @returns Accessor to the component config, or undefined if not found
 *
 * @example
 * ```typescript
 * const config = useGuiConfigRaw<GuiFolderMessage>(props.uuid);
 *
 * // Access the full config
 * const expandByDefault = () => config()?.props?.expand_by_default ?? false;
 * ```
 */
export function useGuiConfigRaw<
  T extends GuiComponentMessage = GuiComponentMessage,
>(
  uuid: string,
): Accessor<T | undefined> {
  const controlPanelState = useControlPanelServerState();

  return createMemo(() => {
    const state = controlPanelState();
    if (!state) return undefined;
    return state.guiConfigFromUuid[uuid] as T | undefined;
  });
}
