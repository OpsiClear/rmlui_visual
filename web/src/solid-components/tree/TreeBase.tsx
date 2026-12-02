/**
 * TreeBase - Main container component for tree rendering.
 */
import { Accessor, Component, createMemo, For, JSX } from "solid-js";
import {
  TreeContextValue,
  TreeNodeData,
  TreeProvider,
  TreeSlots,
} from "./TreeContext.tsx";
import { TreeRow } from "./TreeRow.tsx";
import {
  useTreeExpansion,
  UseTreeExpansionOptions,
} from "../hooks/useTreeExpansion.ts";
import {
  useTreeSelection,
  UseTreeSelectionOptions,
} from "../hooks/useTreeSelection.ts";
import {
  usePaintingMode,
  UsePaintingModeOptions,
} from "../hooks/usePaintingMode.ts";
import {
  useExclusiveState,
  UseExclusiveStateOptions,
} from "../hooks/useExclusiveState.ts";

export interface TreeBaseProps<TExtra = unknown> {
  /** Root node IDs to render */
  rootIds: string[] | Accessor<string[]>;
  /** Node data accessor by ID */
  getNode: (id: string) => TreeNodeData<TExtra> | undefined;
  /** All node IDs for expandAll */
  getAllNodeIds?: () => string[];
  /** Slot render functions */
  slots?: TreeSlots<TExtra>;
  /** Whether the tree is disabled */
  disabled?: boolean | Accessor<boolean>;
  /** Expansion options */
  expansion?: UseTreeExpansionOptions;
  /** Selection options */
  selection?: UseTreeSelectionOptions<string>;
  /** Painting mode options (for drag-to-apply) */
  painting?: UsePaintingModeOptions<boolean>;
  /** Exclusive state options (for popovers) */
  exclusive?: UseExclusiveStateOptions;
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
  /** Additional container styles */
  style?: JSX.CSSProperties;
  /** Additional container class */
  class?: string;
  /** Accessible name announced for the whole tree widget. */
  ariaLabel?: string;
  /** Multi-select semantics for AT — propagates the selection mode. */
  ariaMultiSelectable?: boolean;
}

/**
 * Collect all node IDs recursively from root nodes.
 */
function collectAllNodeIds<TExtra>(
  rootIds: string[],
  getNode: (id: string) => TreeNodeData<TExtra> | undefined,
): string[] {
  const ids: string[] = [];

  function traverse(nodeId: string) {
    ids.push(nodeId);
    const node = getNode(nodeId);
    if (node?.children) {
      for (const childId of node.children) {
        traverse(childId);
      }
    }
  }

  for (const rootId of rootIds) {
    traverse(rootId);
  }

  return ids;
}

/**
 * TreeBase - Generic tree component with slot-based customization.
 *
 * Usage:
 * ```tsx
 * <TreeBase
 *   rootIds={["root1", "root2"]}
 *   getNode={(id) => nodeMap()[id]}
 *   slots={{
 *     selectionIndicator: (ctx) => <Checkbox checked={ctx.isSelected()} />,
 *     trailing: (ctx) => <EditButton onClick={() => edit(ctx.node.id)} />,
 *   }}
 *   selection={{ multiSelect: true, selectable: true }}
 * />
 * ```
 */
export function TreeBase<TExtra = unknown>(props: TreeBaseProps<TExtra>) {
  // Normalize accessors
  const rootIds = createMemo(() => {
    const ids = props.rootIds;
    return typeof ids === "function" ? ids() : ids;
  });

  const disabled: Accessor<boolean> = createMemo(() => {
    const d = props.disabled;
    if (d === undefined) return false;
    return typeof d === "function" ? d() : d;
  });

  // Initialize hooks
  const expansion = useTreeExpansion(props.expansion ?? {});

  const selection = useTreeSelection<string>({
    selectable: true,
    ...props.selection,
  });

  // Painting mode is optional
  const painting = props.painting
    ? usePaintingMode<boolean>(props.painting)
    : undefined;

  // Exclusive state is optional
  const exclusive = props.exclusive
    ? useExclusiveState(props.exclusive)
    : undefined;

  // Node data accessor
  const getNode = (id: string) => props.getNode(id);

  // Get all node IDs for expandAll
  const getAllNodeIds = () => {
    if (props.getAllNodeIds) {
      return props.getAllNodeIds();
    }
    return collectAllNodeIds(rootIds(), getNode);
  };

  // Build context value
  const contextValue = createMemo((): TreeContextValue<TExtra> => ({
    expansion,
    selection,
    painting,
    exclusive,
    getNode,
    getAllNodeIds,
    disabled,
    slots: props.slots ?? {},
    onRowClick: props.onRowClick,
    onRowDoubleClick: props.onRowDoubleClick,
    onRowHoverStart: props.onRowHoverStart,
    onRowHoverEnd: props.onRowHoverEnd,
    onRowContextMenu: props.onRowContextMenu,
    onRowCleanup: props.onRowCleanup,
    rowClassName: props.rowClassName,
    rowLineHeight: props.rowLineHeight,
  }));

  return (
    <TreeProvider value={contextValue()}>
      <div
        class={props.class}
        style={{
          "user-select": "none",
          ...props.style,
        }}
        role="tree"
        aria-label={props.ariaLabel}
        aria-multiselectable={props.ariaMultiSelectable}
        aria-disabled={disabled() || undefined}
      >
        <For each={rootIds()}>
          {(nodeId) => <TreeRow<TExtra> nodeId={nodeId} level={0} />}
        </For>
      </div>
    </TreeProvider>
  );
}

export default TreeBase;
