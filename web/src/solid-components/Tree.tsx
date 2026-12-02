import { Component, createMemo, createSignal, JSX, Show } from "solid-js";
import { GuiTreeMessage } from "../WebsocketMessages.ts";
import { ViserInputComponent } from "./common.tsx";
import {
  ExpansionIndicator,
  TreeBase,
  TreeNodeData,
  TreeRowRenderContext,
} from "./tree/index.ts";
import { TREE } from "./StyleConstants.ts";
import { type RowAction, RowActionButtons } from "./RowActionButtons.tsx";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { useMessageSender } from "../context/ViewerContext.tsx";

// Original tree node data type from message
interface GuiTreeNodeData {
  label: string;
  value: string;
  children?: GuiTreeNodeData[];
}

/**
 * Convert nested tree structure to flat map format.
 * Returns { nodeMap, rootIds, allNodeIds }
 */
function flattenTreeData(data: GuiTreeNodeData[]): {
  nodeMap: Record<string, TreeNodeData>;
  rootIds: string[];
  allNodeIds: string[];
} {
  const nodeMap: Record<string, TreeNodeData> = {};
  const rootIds: string[] = [];
  const allNodeIds: string[] = [];

  function traverse(nodes: GuiTreeNodeData[]): string[] {
    const ids: string[] = [];
    for (const node of nodes) {
      const childIds = node.children ? traverse(node.children) : [];
      nodeMap[node.value] = {
        id: node.value,
        label: node.label,
        children: childIds,
      };
      ids.push(node.value);
      allNodeIds.push(node.value);
    }
    return ids;
  }

  rootIds.push(...traverse(data));
  return { nodeMap, rootIds, allNodeIds };
}

/**
 * Get default expanded state (all nodes expanded).
 */
function getAllExpandedState(allNodeIds: string[]): Record<string, boolean> {
  const state: Record<string, boolean> = {};
  for (const id of allNodeIds) {
    state[id] = true;
  }
  return state;
}

/**
 * Custom leading slot - expansion indicator.
 */
function GuiTreeLeading(ctx: TreeRowRenderContext): JSX.Element {
  return (
    <ExpansionIndicator
      isExpanded={ctx.isExpanded()}
      hasChildren={ctx.hasChildren}
      onClick={ctx.toggleExpanded}
      size={TREE.expansionIconSize}
      emptyOpacity={0}
    />
  );
}

/**
 * Custom indent slot - margin-based indent.
 * Wrapped in a Component to ensure SolidJS properly mounts the returned JSX.
 */
const GuiTreeIndentInner: Component<{ ctx: TreeRowRenderContext }> = (
  props,
) => {
  return (
    <div
      style={{
        width: `calc(${props.ctx.level} * ${TREE.indentWidth})`,
        "flex-shrink": "0",
      }}
    />
  );
};

function GuiTreeIndent(ctx: TreeRowRenderContext): JSX.Element {
  return <GuiTreeIndentInner ctx={ctx} />;
}

/**
 * Custom content slot - node label text.
 * Wrapped in a Component to ensure SolidJS properly mounts the returned JSX.
 */
const GuiTreeContentInner: Component<{ ctx: TreeRowRenderContext }> = (
  props,
) => {
  return (
    <span
      style={{
        "font-size": "var(--viser-typography-fontSize-sm)",
        "line-height": "1.2",
        "user-select": "none",
        "white-space": "nowrap",
        overflow: "hidden",
        "text-overflow": "ellipsis",
        "flex-grow": "1",
      }}
    >
      {props.ctx.node.label}
    </span>
  );
};

function GuiTreeContent(ctx: TreeRowRenderContext): JSX.Element {
  return <GuiTreeContentInner ctx={ctx} />;
}

const TreeComponent: Component<{ uuid: string }> = (props) => {
  const sendMessage = useMessageSender();
  const { config, visible, disabled, hint, label, controlLayout } =
    useGuiConfig<GuiTreeMessage>(props.uuid);
  const { setValue } = useGuiActions();

  // Cast data to proper type and flatten
  const treeStructure = createMemo(() => {
    const data = (config()?.props?.data as GuiTreeNodeData[]) ?? [];
    return flattenTreeData(data);
  });

  const nodeMap = () => treeStructure().nodeMap;
  const rootIds = () => treeStructure().rootIds;
  const allNodeIds = () => treeStructure().allNodeIds;

  // Convert current value to array for consistent handling
  const selectedValues = createMemo(() => {
    const value = config()?.value;
    if (value === null || value === undefined) return [];
    if (Array.isArray(value)) return value as string[];
    return [value as string];
  });

  // Handle selection changes - send to server
  const handleSelectionChange = (newValue: string | string[] | null) => {
    setValue(props.uuid as string, newValue);
  };

  // Get default expanded state if configured
  const defaultExpanded = createMemo(() => {
    if (config()?.props?.default_expanded) {
      return getAllExpandedState(allNodeIds());
    }
    return {};
  });

  // Props for TreeBase
  const isMultiSelect = () => config()?.props?.multi_select ?? false;
  const isSelectable = () => config()?.props?.selectable ?? false;
  const isDisabled = () => disabled();

  // Hover state for row actions
  const [hoveredRowId, setHoveredRowId] = createSignal<string | null>(null);

  // Get row actions from config
  const rowActions = () =>
    (config()?.props?.row_actions as RowAction[] | undefined) ?? [];

  // Handle row action button click
  const handleRowActionClick = (
    actionId: string,
    nodeId: string,
    e: MouseEvent,
  ) => {
    e.stopPropagation();
    sendMessage({
      type: "TreeRowActionMessage",
      uuid: props.uuid,
      action_id: actionId,
      node_id: nodeId,
    });
  };

  // Trailing slot - row action buttons
  const GuiTreeTrailingInner: Component<{
    ctx: TreeRowRenderContext;
  }> = (innerProps) => {
    const actions = rowActions();
    if (actions.length === 0) return null;

    return (
      <RowActionButtons
        actions={actions}
        nodeId={innerProps.ctx.node.id}
        isHovered={hoveredRowId() === innerProps.ctx.node.id}
        onActionClick={handleRowActionClick}
      />
    );
  };

  const GuiTreeTrailing = (ctx: TreeRowRenderContext): JSX.Element => {
    return <GuiTreeTrailingInner ctx={ctx} />;
  };

  // Custom selection indicator slot - checkbox for multi-select
  // Wrapped in a Component to ensure SolidJS properly mounts the returned JSX
  const SelectionIndicatorInner: Component<
    { ctx: TreeRowRenderContext; showCheckbox: boolean }
  > = (innerProps) => {
    if (!innerProps.showCheckbox) {
      return null;
    }

    return (
      <input
        type="checkbox"
        checked={innerProps.ctx.isSelected()}
        onChange={() => innerProps.ctx.toggleSelected()}
        disabled={innerProps.ctx.isDisabled()}
        onClick={(e) => e.stopPropagation()}
        style={{
          width: TREE.checkboxSize,
          height: TREE.checkboxSize,
          margin: "0",
          cursor: innerProps.ctx.isDisabled() ? "not-allowed" : "pointer",
          "pointer-events": innerProps.ctx.isDisabled() ? "none" : "auto",
          "flex-shrink": "0",
        }}
      />
    );
  };

  const SelectionIndicator = (ctx: TreeRowRenderContext): JSX.Element => {
    const c = config();
    const showCheckbox = !!(c?.props?.multi_select && c?.props?.selectable);
    return <SelectionIndicatorInner ctx={ctx} showCheckbox={showCheckbox} />;
  };

  // Handle row click - select for single-select mode
  const handleRowClick = (nodeId: string, event: MouseEvent) => {
    const target = event.target as HTMLElement;
    const isCheckboxClick = target.closest('input[type="checkbox"]') !== null;

    if (isCheckboxClick) {
      event.preventDefault();
      return;
    }

    // Handle selection for single-select trees
    const c = config();
    if (
      c?.props?.selectable && !c?.props?.disabled && !c?.props?.multi_select
    ) {
      const current = selectedValues();
      const newValue = current.includes(nodeId) ? null : nodeId;
      handleSelectionChange(newValue);
    }
  };

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <TreeBase
          rootIds={rootIds}
          getNode={(id) => nodeMap()[id]}
          getAllNodeIds={allNodeIds}
          disabled={isDisabled}
          expansion={{
            defaultExpanded: defaultExpanded(),
          }}
          selection={{
            value: selectedValues,
            onChange: handleSelectionChange,
            multiSelect: isMultiSelect,
            selectable: isSelectable,
            disabled: isDisabled,
          }}
          slots={{
            leading: GuiTreeLeading,
            indent: GuiTreeIndent,
            content: GuiTreeContent,
            selectionIndicator: SelectionIndicator,
            trailing: GuiTreeTrailing,
          }}
          onRowClick={handleRowClick}
          onRowHoverStart={(nodeId) => setHoveredRowId(nodeId)}
          onRowHoverEnd={() => setHoveredRowId(null)}
        />
      </ViserInputComponent>
    </Show>
  );
};

export default TreeComponent;
