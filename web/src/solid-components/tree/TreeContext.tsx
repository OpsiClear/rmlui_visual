/**
 * TreeContext - Shared context for tree state and callbacks.
 */
import { Accessor, createContext, JSX, useContext } from "solid-js";
import { TreeExpansionResult } from "../hooks/useTreeExpansion.ts";
import { TreeSelectionResult } from "../hooks/useTreeSelection.ts";
import { PaintingModeResult } from "../hooks/usePaintingMode.ts";
import { ExclusiveStateResult } from "../hooks/useExclusiveState.ts";
import type { TreeNodeData } from "./types.ts";

export type { TreeNodeData } from "./types.ts";

/**
 * Context passed to slot render functions.
 */
export interface TreeRowRenderContext<TExtra = unknown> {
  /** The node data */
  node: TreeNodeData<TExtra>;
  /** Nesting depth (0 = root level) */
  level: number;
  /** Whether node is expanded */
  isExpanded: Accessor<boolean>;
  /** Whether node is selected */
  isSelected: Accessor<boolean>;
  /** Whether node has children */
  hasChildren: boolean;
  /** Whether node is disabled */
  isDisabled: Accessor<boolean>;
  /** Toggle expansion state */
  toggleExpanded: () => void;
  /** Toggle selection state */
  toggleSelected: () => void;
  /** Full tree context for advanced use */
  treeContext: TreeContextValue<TExtra>;
}

/**
 * Slot render functions for customizing tree appearance.
 */
export interface TreeSlots<TExtra = unknown> {
  /** Leading slot (default: expansion indicator) */
  leading?: (ctx: TreeRowRenderContext<TExtra>) => JSX.Element;
  /** Content slot (default: label text) */
  content?: (ctx: TreeRowRenderContext<TExtra>) => JSX.Element;
  /** Trailing slot (e.g., action buttons) */
  trailing?: (ctx: TreeRowRenderContext<TExtra>) => JSX.Element;
  /** Selection indicator slot (e.g., checkbox, visibility toggle) */
  selectionIndicator?: (ctx: TreeRowRenderContext<TExtra>) => JSX.Element;
  /** Indent slot (e.g., hierarchy lines) */
  indent?: (ctx: TreeRowRenderContext<TExtra>) => JSX.Element;
}

/**
 * Tree context value containing all state and callbacks.
 */
export interface TreeContextValue<TExtra = unknown> {
  /** Expansion state management */
  expansion: TreeExpansionResult;
  /** Selection state management */
  selection: TreeSelectionResult<string>;
  /** Optional painting mode for drag-to-apply */
  painting?: PaintingModeResult<boolean>;
  /** Optional exclusive state for popovers */
  exclusive?: ExclusiveStateResult;
  /** Node data accessor by ID */
  getNode: (id: string) => TreeNodeData<TExtra> | undefined;
  /** All node IDs for expandAll */
  getAllNodeIds: () => string[];
  /** Whether the tree is disabled */
  disabled: Accessor<boolean>;
  /** Slot render functions */
  slots: TreeSlots<TExtra>;
  /** Click handler for rows */
  onRowClick?: (nodeId: string, event: MouseEvent) => void;
  /** Double-click handler for rows */
  onRowDoubleClick?: (nodeId: string, event: MouseEvent) => void;
  /** Hover start handler for rows */
  onRowHoverStart?: (nodeId: string) => void;
  /** Hover end handler for rows */
  onRowHoverEnd?: (nodeId: string) => void;
  /** Context menu handler for rows (right-click) */
  onRowContextMenu?: (nodeId: string, event: MouseEvent) => void;
  /** Cleanup handler when row unmounts */
  onRowCleanup?: (nodeId: string) => void;
  /** CSS class name for rows */
  rowClassName?: string;
  /** Row line height (for consistent hierarchy lines) */
  rowLineHeight?: string;
}

// Each provider owns its slot and node types. The consumer supplies that type.
const TreeContext = createContext<unknown>();

/**
 * Provider component for tree context.
 */
export function TreeProvider<TExtra = unknown>(props: {
  value: TreeContextValue<TExtra>;
  children: JSX.Element;
}) {
  return (
    <TreeContext.Provider value={props.value}>
      {props.children}
    </TreeContext.Provider>
  );
}

/**
 * Hook to access tree context.
 * Throws if used outside TreeProvider.
 */
export function useTreeContext<TExtra = unknown>(): TreeContextValue<TExtra> {
  const context = useContext(TreeContext);
  if (!context) {
    throw new Error("useTreeContext must be used within a TreeProvider");
  }
  return context as TreeContextValue<TExtra>;
}
