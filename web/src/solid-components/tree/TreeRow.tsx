/**
 * TreeRow - Row primitive with slot-based rendering.
 */
import {
  Component,
  createMemo,
  createSignal,
  For,
  JSX,
  onCleanup,
  Show,
} from "solid-js";
import {
  TreeNodeData,
  TreeRowRenderContext,
  useTreeContext,
} from "./TreeContext.tsx";
import { ExpansionIndicator } from "./ExpansionIndicator.tsx";
import { HierarchyLine } from "./HierarchyLine.tsx";
import { TREE } from "../StyleConstants.ts";

export interface TreeRowProps<TExtra = unknown> {
  /** Node ID to render */
  nodeId: string;
  /** Nesting level (0 = root) */
  level: number;
}

/**
 * Default leading slot - expansion indicator.
 */
function DefaultLeading<TExtra>(
  ctx: TreeRowRenderContext<TExtra>,
): JSX.Element {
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
 * Default content slot - label text.
 * Wrapped in a Component to ensure SolidJS properly mounts the returned JSX.
 */
const DefaultContentInner: Component<{ ctx: TreeRowRenderContext<unknown> }> = (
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

function DefaultContent<TExtra>(
  ctx: TreeRowRenderContext<TExtra>,
): JSX.Element {
  return <DefaultContentInner ctx={ctx as TreeRowRenderContext<unknown>} />;
}

/**
 * Default indent slot - simple margin-based indent.
 * Wrapped in a Component to ensure SolidJS properly mounts the returned JSX.
 */
const DefaultIndentInner: Component<{ ctx: TreeRowRenderContext<unknown> }> = (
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

function DefaultIndent<TExtra>(ctx: TreeRowRenderContext<TExtra>): JSX.Element {
  return <DefaultIndentInner ctx={ctx as TreeRowRenderContext<unknown>} />;
}

/**
 * TreeRow component - renders a single tree row with slots.
 */
export function TreeRow<TExtra = unknown>(props: TreeRowProps<TExtra>) {
  const context = useTreeContext<TExtra>();
  const [isHovered, setIsHovered] = createSignal(false);

  const node = createMemo(() => context.getNode(props.nodeId));
  const hasChildren = createMemo(() => (node()?.children.length ?? 0) > 0);

  // Cleanup handler when row unmounts (e.g., parent collapses while hovered)
  onCleanup(() => {
    context.onRowCleanup?.(props.nodeId);
  });

  const isExpanded = () => context.expansion.isExpanded(props.nodeId);
  const isSelected = () => context.selection.isSelected(props.nodeId);
  const isDisabled = context.disabled;

  const toggleExpanded = () => {
    if (hasChildren()) {
      context.expansion.toggleExpanded(props.nodeId);
    }
  };

  const toggleSelected = () => {
    context.selection.handleSelect(props.nodeId);
  };

  // Build render context for slots
  const renderContext = createMemo((): TreeRowRenderContext<TExtra> | null => {
    const n = node();
    if (!n) return null;
    return {
      node: n,
      level: props.level,
      isExpanded,
      isSelected,
      hasChildren: hasChildren(),
      isDisabled,
      toggleExpanded,
      toggleSelected,
      treeContext: context,
    };
  });

  const handleClick = (e: MouseEvent) => {
    // Allow custom click handlers
    context.onRowClick?.(props.nodeId, e);

    // Default behavior: toggle expansion if has children
    if (!e.defaultPrevented && hasChildren()) {
      toggleExpanded();
    }
  };

  const handleDoubleClick = (e: MouseEvent) => {
    context.onRowDoubleClick?.(props.nodeId, e);
  };

  const handleContextMenu = (e: MouseEvent) => {
    if (context.onRowContextMenu) {
      e.preventDefault();
      context.onRowContextMenu(props.nodeId, e);
    }
  };

  // Get slot renderers with defaults
  const slots = context.slots;
  const LeadingSlot = slots.leading ?? DefaultLeading;
  const ContentSlot = slots.content ?? DefaultContent;
  const IndentSlot = slots.indent ?? DefaultIndent;
  const TrailingSlot = slots.trailing;
  const SelectionIndicatorSlot = slots.selectionIndicator;

  return (
    <Show when={renderContext()}>
      {(ctx) => (
        <>
          <div
            onClick={handleClick}
            onDblClick={handleDoubleClick}
            onContextMenu={handleContextMenu}
            onKeyDown={(e) => {
              // WAI-ARIA tree pattern: Enter / Space toggle expansion
              // when the row has children, mirroring the click behavior.
              if (isDisabled()) return;
              if (e.key === "Enter" || e.key === " ") {
                e.preventDefault();
                handleClick(
                  e as unknown as MouseEvent,
                );
              }
            }}
            onMouseEnter={() => {
              setIsHovered(true);
              context.onRowHoverStart?.(props.nodeId);
            }}
            onMouseLeave={() => {
              setIsHovered(false);
              context.onRowHoverEnd?.(props.nodeId);
            }}
            class={context.rowClassName}
            style={{
              display: "flex",
              "align-items": "center",
              gap: TREE.rowGap,
              padding: TREE.rowPadding,
              "line-height": context.rowLineHeight,
              "border-radius": "var(--viser-radius-xs)",
              "background-color": isSelected()
                ? "var(--vscode-list-inactiveSelectionBackground)"
                : isHovered()
                ? "var(--vscode-list-hoverBackground)"
                : undefined,
              cursor: isDisabled()
                ? "not-allowed"
                : hasChildren()
                ? "pointer"
                : "default",
              "pointer-events": isDisabled() ? "none" : "auto",
              opacity: isDisabled() ? "var(--viser-opacity-dimmed)" : "1",
              "user-select": "none",
            }}
            role="treeitem"
            tabindex={isDisabled() ? -1 : 0}
            aria-expanded={hasChildren() ? isExpanded() : undefined}
            aria-selected={isSelected()}
            aria-disabled={isDisabled()}
          >
            {/* Indent slot */}
            {IndentSlot(ctx())}

            {/* Leading slot (expansion indicator) */}
            {LeadingSlot(ctx())}

            {/* Selection indicator slot (checkbox/visibility) */}
            <Show when={SelectionIndicatorSlot}>
              {(Slot) => Slot()(ctx())}
            </Show>

            {/* Content slot (label) */}
            {ContentSlot(ctx())}

            {/* Trailing slot (action buttons) */}
            <Show when={TrailingSlot}>
              {(Slot) => Slot()(ctx())}
            </Show>
          </div>

          {/* Render children when expanded */}
          <Show when={isExpanded() && hasChildren()}>
            <For each={ctx().node.children}>
              {(childId) => (
                <TreeRow<TExtra> nodeId={childId} level={props.level + 1} />
              )}
            </For>
          </Show>
        </>
      )}
    </Show>
  );
}
