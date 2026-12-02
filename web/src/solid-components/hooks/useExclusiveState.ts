/**
 * Hook for managing exclusive/single-active-node state.
 * Only one node can be active at a time (e.g., open popovers).
 */
import { Accessor, createSignal } from "solid-js";

export interface UseExclusiveStateOptions {
  /** Initial active node ID */
  defaultActiveId?: string | null;
  /** Controlled active node ID */
  activeId?: Accessor<string | null>;
  /** Callback when active node changes */
  onActiveIdChange?: (activeId: string | null) => void;
}

export interface ExclusiveStateResult {
  /** Current active node ID accessor */
  activeNodeId: Accessor<string | null>;
  /** Check if a specific node is active */
  isActive: (nodeId: string) => boolean;
  /** Toggle a node's active state (activates if inactive, deactivates if active) */
  toggleActive: (nodeId: string) => void;
  /** Set a specific node as active */
  setActive: (nodeId: string) => void;
  /** Clear the active node */
  clearActive: () => void;
}

/**
 * Hook for managing exclusive state where only one node can be active.
 * Useful for popovers, dropdowns, or any UI element where only one should be open.
 *
 * Usage:
 *   const { isActive, toggleActive } = useExclusiveState();
 *
 *   <button onClick={() => toggleActive(nodeId)}>
 *     Edit
 *   </button>
 *   <Show when={isActive(nodeId)}>
 *     <Popover>...</Popover>
 *   </Show>
 */
export function useExclusiveState(
  options: UseExclusiveStateOptions = {},
): ExclusiveStateResult {
  // Internal state for uncontrolled mode
  const [internalActiveId, setInternalActiveId] = createSignal<string | null>(
    options.defaultActiveId ?? null,
  );

  // Use controlled or uncontrolled state
  const isControlled = options.activeId !== undefined;

  const activeNodeId: Accessor<string | null> = () => {
    return isControlled ? options.activeId!() : internalActiveId();
  };

  const updateActiveId = (nodeId: string | null) => {
    if (isControlled) {
      options.onActiveIdChange?.(nodeId);
    } else {
      setInternalActiveId(nodeId);
    }
  };

  const isActive = (nodeId: string): boolean => {
    return activeNodeId() === nodeId;
  };

  const toggleActive = (nodeId: string): void => {
    if (activeNodeId() === nodeId) {
      updateActiveId(null);
    } else {
      updateActiveId(nodeId);
    }
  };

  const setActive = (nodeId: string): void => {
    updateActiveId(nodeId);
  };

  const clearActive = (): void => {
    updateActiveId(null);
  };

  return {
    activeNodeId,
    isActive,
    toggleActive,
    setActive,
    clearActive,
  };
}
