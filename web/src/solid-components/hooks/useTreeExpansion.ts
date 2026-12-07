/**
 * Hook for managing tree expansion state.
 * Supports controlled and uncontrolled modes.
 */
import { Accessor, createSignal } from "solid-js";

export interface UseTreeExpansionOptions {
  /** Initial expanded state (node IDs to expanded boolean) */
  defaultExpanded?: Record<string, boolean>;
  /** Controlled expanded state */
  expanded?: Accessor<Record<string, boolean>>;
  /** Callback when expansion changes (for controlled mode) */
  onExpandedChange?: (expanded: Record<string, boolean>) => void;
}

export interface TreeExpansionResult {
  /** Current expanded state accessor */
  expandedState: Accessor<Record<string, boolean>>;
  /** Check if a specific node is expanded */
  isExpanded: (nodeId: string) => boolean;
  /** Toggle a node's expanded state */
  toggleExpanded: (nodeId: string) => void;
  /** Set a node's expanded state explicitly */
  setExpanded: (nodeId: string, expanded: boolean) => void;
  /** Expand all nodes (requires node IDs) */
  expandAll: (nodeIds: string[]) => void;
  /** Collapse all nodes */
  collapseAll: () => void;
}

/**
 * Hook for managing tree node expansion state.
 *
 * Uncontrolled mode:
 *   const { isExpanded, toggleExpanded } = useTreeExpansion({ defaultExpanded: {} });
 *
 * Controlled mode:
 *   const [expanded, setExpanded] = createSignal({});
 *   const { isExpanded, toggleExpanded } = useTreeExpansion({
 *     expanded: () => expanded(),
 *     onExpandedChange: setExpanded
 *   });
 */
export function useTreeExpansion(
  options: UseTreeExpansionOptions = {},
): TreeExpansionResult {
  // Internal state for uncontrolled mode
  const [internalState, setInternalState] = createSignal<
    Record<string, boolean>
  >(
    options.defaultExpanded ?? {},
  );

  // Use controlled or uncontrolled state
  const isControlled = options.expanded !== undefined;

  const expandedState: Accessor<Record<string, boolean>> = () => {
    return isControlled ? options.expanded!() : internalState();
  };

  const updateState = (newState: Record<string, boolean>) => {
    if (isControlled) {
      options.onExpandedChange?.(newState);
    } else {
      setInternalState(newState);
    }
  };

  const isExpanded = (nodeId: string): boolean => {
    return expandedState()[nodeId] ?? false;
  };

  const toggleExpanded = (nodeId: string): void => {
    const current = expandedState();
    updateState({
      ...current,
      [nodeId]: !current[nodeId],
    });
  };

  const setExpanded = (nodeId: string, expanded: boolean): void => {
    const current = expandedState();
    if (current[nodeId] !== expanded) {
      updateState({
        ...current,
        [nodeId]: expanded,
      });
    }
  };

  const expandAll = (nodeIds: string[]): void => {
    const newState: Record<string, boolean> = {};
    for (const id of nodeIds) {
      newState[id] = true;
    }
    updateState(newState);
  };

  const collapseAll = (): void => {
    updateState({});
  };

  return {
    expandedState,
    isExpanded,
    toggleExpanded,
    setExpanded,
    expandAll,
    collapseAll,
  };
}
