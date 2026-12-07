/**
 * useGuiVisibility - Hook for checking GUI component visibility.
 *
 * A focused hook that returns just the visibility state.
 * Use when you only need visibility checking and nothing else.
 *
 * This is a thin wrapper around useGuiConfig for backwards compatibility.
 *
 * Usage:
 * ```typescript
 * const visible = useGuiVisibility(props.uuid);
 *
 * return (
 *   <Show when={visible()}>
 *     <MyComponent />
 *   </Show>
 * );
 * ```
 */

import { useGuiConfig } from "./useGuiConfig.ts";

/**
 * Hook for checking GUI component visibility.
 *
 * @param uuid - The component UUID
 * @returns Accessor that returns true if visible, false otherwise
 */
export function useGuiVisibility(uuid: string): () => boolean {
  const { visible } = useGuiConfig(uuid);
  return visible;
}
