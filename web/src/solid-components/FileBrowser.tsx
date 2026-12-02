/**
 * FileBrowser - VS Code-style file browser widget.
 *
 * Provides file tree navigation with icons, selection, and file operations.
 */

import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  For,
  JSX,
  on,
  onCleanup,
  Show,
  untrack,
} from "solid-js";
import { GuiFileBrowserMessage } from "../WebsocketMessages.ts";
import { useMessageSender } from "../context/ViewerContext.tsx";
import { INPUT_STYLES, ViserInputComponent } from "./common.tsx";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import {
  ExpansionIndicator,
  TreeBase,
  TreeRowRenderContext,
} from "./tree/index.ts";
import { TREE } from "./StyleConstants.ts";
import { FileIcon } from "./FileIcon.tsx";
import {
  type CustomAction,
  FileBrowserContextMenu,
} from "./FileBrowserContextMenu.tsx";
import { type RowAction, RowActionButtons } from "./RowActionButtons.tsx";
import { handleFileBrowserShortcutKeyDown } from "./fileBrowserShortcuts.ts";
import {
  createFileBrowserBreadcrumbs,
  FileBrowserNodeData,
  FileBrowserNodeExtra,
  filterFileBrowserData,
  flattenFileBrowserData,
} from "./fileBrowserDisplay.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";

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
 * Custom leading slot - file icon + expansion indicator.
 */
const FileBrowserLeadingInner: Component<{
  ctx: TreeRowRenderContext<FileBrowserNodeExtra>;
}> = (props) => {
  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "2px",
        "flex-shrink": "0",
      }}
    >
      <ExpansionIndicator
        isExpanded={props.ctx.isExpanded()}
        hasChildren={props.ctx.hasChildren}
        onClick={props.ctx.toggleExpanded}
        size={TREE.expansionIconSize}
        emptyOpacity={0}
      />
      <FileIcon
        path={props.ctx.node.extra?.path ?? props.ctx.node.id}
        isFolder={props.ctx.node.extra?.isFolder ?? false}
        isExpanded={props.ctx.isExpanded()}
        icon={props.ctx.node.extra?.icon}
        size={TREE.actionIconSize}
      />
    </div>
  );
};

function FileBrowserLeading(
  ctx: TreeRowRenderContext<FileBrowserNodeExtra>,
): JSX.Element {
  return <FileBrowserLeadingInner ctx={ctx} />;
}

/**
 * Custom indent slot - margin-based indent.
 */
const FileBrowserIndentInner: Component<{
  ctx: TreeRowRenderContext<FileBrowserNodeExtra>;
}> = (props) => {
  return (
    <div
      style={{
        width: `calc(${props.ctx.level} * ${TREE.indentWidth})`,
        "flex-shrink": "0",
      }}
    />
  );
};

function FileBrowserIndent(
  ctx: TreeRowRenderContext<FileBrowserNodeExtra>,
): JSX.Element {
  return <FileBrowserIndentInner ctx={ctx} />;
}

/**
 * Custom content slot - file/folder name.
 */
const FileBrowserContentInner: Component<{
  ctx: TreeRowRenderContext<FileBrowserNodeExtra>;
}> = (props) => {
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

function FileBrowserContent(
  ctx: TreeRowRenderContext<FileBrowserNodeExtra>,
): JSX.Element {
  return <FileBrowserContentInner ctx={ctx} />;
}

/**
 * FileBrowser component.
 */
const FileBrowserComponent: Component<{ uuid: string }> = (props) => {
  const sendMessage = useMessageSender();
  const { config, visible, disabled, hint, label, controlLayout } =
    useGuiConfig<GuiFileBrowserMessage>(props.uuid);
  const { setValue } = useGuiActions();

  const rawData = createMemo(() => {
    const data = (config()?.props?.data as FileBrowserNodeData[]) ?? [];
    return data;
  });

  const [searchQuery, setSearchQuery] = createSignal("");

  const fullTreeStructure = createMemo(() => flattenFileBrowserData(rawData()));
  const filteredTreeData = createMemo(() =>
    filterFileBrowserData(rawData(), searchQuery())
  );
  const treeStructure = createMemo(() =>
    flattenFileBrowserData(filteredTreeData())
  );

  const fullNodeMap = () => fullTreeStructure().nodeMap;
  const fullRootIds = () => fullTreeStructure().rootIds;

  const nodeMap = () => treeStructure().nodeMap;
  const rootIds = () => treeStructure().rootIds;
  const allNodeIds = () => treeStructure().allNodeIds;

  const hasActiveSearch = createMemo(() => searchQuery().trim().length > 0);

  const defaultExpanded = createMemo(() => {
    if (config()?.props?.default_expanded) {
      return getAllExpandedState(allNodeIds());
    }
    return {};
  });

  const [expandedState, setExpandedState] = createSignal<
    Record<string, boolean>
  >(
    untrack(() => defaultExpanded()),
  );
  const [expandedBeforeSearch, setExpandedBeforeSearch] = createSignal<
    Record<string, boolean> | null
  >(null);

  // Convert current value to array for consistent handling
  const selectedValues = createMemo(() => {
    const value = config()?.value;
    if (value === null || value === undefined) return [];
    if (Array.isArray(value)) return value as string[];
    return [value as string];
  });

  // Handle selection changes - send to server
  const handleSelectionChange = (newValue: string | string[] | null) => {
    setValue(props.uuid, newValue);
  };

  createEffect(
    on(searchQuery, (query, previousQuery) => {
      const isSearching = query.trim().length > 0;
      const wasSearching = (previousQuery ?? "").trim().length > 0;

      if (isSearching) {
        if (!wasSearching) {
          setExpandedBeforeSearch(expandedState());
        }
        setExpandedState(getAllExpandedState(allNodeIds()));
        return;
      }

      if (wasSearching) {
        setExpandedState(expandedBeforeSearch() ?? defaultExpanded());
        setExpandedBeforeSearch(null);
      }
    }),
  );

  createEffect(() => {
    if (hasActiveSearch()) {
      setExpandedState(getAllExpandedState(allNodeIds()));
      return;
    }

    if (!config()?.props?.default_expanded) {
      return;
    }

    setExpandedState((current) => {
      const nextState = { ...current };
      let changed = false;
      for (const id of allNodeIds()) {
        if (nextState[id] !== true) {
          nextState[id] = true;
          changed = true;
        }
      }
      return changed ? nextState : current;
    });
  });

  // Props for TreeBase
  const isMultiSelect = () => config()?.props?.multi_select ?? false;
  const isSelectable = () => config()?.props?.selectable ?? true;
  const isDisabled = disabled;
  const isEditable = () => config()?.props?.editable ?? true;

  // Context menu state
  const [contextMenu, setContextMenu] = createSignal({
    visible: false,
    x: 0,
    y: 0,
  });

  // Hover state for row actions
  const [hoveredRowId, setHoveredRowId] = createSignal<string | null>(null);

  // Get row actions from config
  const rowActions = () =>
    (config()?.props?.row_actions as RowAction[] | undefined) ?? [];

  const activeBreadcrumbPath = createMemo(() => {
    const selected = selectedValues();
    if (selected.length === 1) return selected[0];
    if (selected.length === 0) return fullRootIds()[0] ?? null;
    return null;
  });

  const breadcrumbSegments = createMemo(() =>
    createFileBrowserBreadcrumbs(
      activeBreadcrumbPath(),
      (path) => fullNodeMap()[path]?.label,
    )
  );

  // Get whether selected item(s) are folders
  const getSelectedIsFolder = (): boolean | null => {
    const paths = selectedValues();
    if (paths.length === 0) return null;
    if (paths.length > 1) return null; // Mixed or multiple
    const node = fullNodeMap()[paths[0]];
    return node?.extra?.isFolder ?? null;
  };

  // Context menu handler
  const handleRowContextMenu = (nodeId: string, event: MouseEvent) => {
    // Select the right-clicked node if not already selected
    const current = selectedValues();
    if (!current.includes(nodeId)) {
      handleSelectionChange(isMultiSelect() ? [nodeId] : nodeId);
    }

    setContextMenu({
      visible: true,
      x: event.clientX,
      y: event.clientY,
    });
  };

  // Close context menu
  const closeContextMenu = () => {
    setContextMenu((prev) => ({ ...prev, visible: false }));
  };

  // Handle rename action (placeholder - will be implemented in Phase 3)
  const handleRenameAction = () => {
    const paths = selectedValues();
    if (paths.length !== 1) return;
    // For now, just send a rename message with the current name
    // Phase 3 will add inline editing
    const node = fullNodeMap()[paths[0]];
    if (node) {
      sendMessage({
        type: "FileBrowserRenameMessage",
        uuid: props.uuid,
        old_path: paths[0],
        new_name: node.label, // Placeholder - Phase 3 will prompt for new name
      });
    }
  };

  // Keyboard shortcuts only apply while the widget is visible and interactive.
  createEffect(() => {
    if (!visible() || !isEditable() || isDisabled()) return;

    const handleKeyDown = (e: KeyboardEvent) => {
      handleFileBrowserShortcutKeyDown({
        event: e,
        isDisabled: isDisabled(),
        isEditable: isEditable(),
        onDelete: () =>
          sendMessage({
            type: "FileBrowserDeleteMessage",
            uuid: props.uuid,
            paths: selectedValues(),
          }),
        onRename: handleRenameAction,
        selectedCount: selectedValues().length,
      });
    };

    document.addEventListener("keydown", handleKeyDown);
    onCleanup(() => document.removeEventListener("keydown", handleKeyDown));
  });

  // Custom selection indicator slot - checkbox for multi-select
  const SelectionIndicatorInner: Component<{
    ctx: TreeRowRenderContext<FileBrowserNodeExtra>;
    showCheckbox: boolean;
  }> = (innerProps) => {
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

  const SelectionIndicator = (
    ctx: TreeRowRenderContext<FileBrowserNodeExtra>,
  ): JSX.Element => {
    const c = config();
    const showCheckbox = !!(c?.props?.multi_select && c?.props?.selectable);
    return <SelectionIndicatorInner ctx={ctx} showCheckbox={showCheckbox} />;
  };

  // Handle row action button click
  const handleRowActionClick = (
    actionId: string,
    path: string,
    e: MouseEvent,
  ) => {
    e.stopPropagation();
    sendMessage({
      type: "FileBrowserRowActionMessage",
      uuid: props.uuid,
      action_id: actionId,
      path: path,
    });
  };

  // Trailing slot - row action buttons (uses shared RowActionButtons component)
  const FileBrowserTrailingInner: Component<{
    ctx: TreeRowRenderContext<FileBrowserNodeExtra>;
  }> = (innerProps) => {
    const actions = rowActions();
    if (actions.length === 0) return null;

    const isFolder = innerProps.ctx.node.extra?.isFolder ?? false;
    const path = innerProps.ctx.node.extra?.path ?? innerProps.ctx.node.id;

    return (
      <RowActionButtons
        actions={actions}
        nodeId={path}
        isHovered={hoveredRowId() === innerProps.ctx.node.id}
        isFolder={isFolder}
        onActionClick={handleRowActionClick}
      />
    );
  };

  const FileBrowserTrailing = (
    ctx: TreeRowRenderContext<FileBrowserNodeExtra>,
  ): JSX.Element => {
    return <FileBrowserTrailingInner ctx={ctx} />;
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

  const handleBreadcrumbClick = (path: string) => {
    setSearchQuery("");
    handleSelectionChange(isMultiSelect() ? [path] : path);
  };

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <div
          style={{
            display: "flex",
            "flex-direction": "column",
            gap: "var(--viser-spacing-xs)",
          }}
        >
          <Show when={config()?.props?.show_search}>
            <input
              type="text"
              value={searchQuery()}
              onInput={(e) => setSearchQuery(e.currentTarget.value)}
              placeholder="Search files..."
              aria-label="Search files"
              style={{
                ...INPUT_STYLES.base,
                "font-size": "var(--viser-typography-fontSize-sm)",
              }}
            />
          </Show>

          <Show when={config()?.props?.show_breadcrumbs}>
            <div
              style={{
                display: "flex",
                "align-items": "center",
                gap: "var(--viser-spacing-xs)",
                "min-height": "var(--viser-spacing-lg)",
                "flex-wrap": "wrap",
                color: "var(--vscode-descriptionForeground)",
                "font-size": "var(--viser-typography-fontSize-sm)",
              }}
            >
              <Show
                when={selectedValues().length > 1}
                fallback={
                  <For each={breadcrumbSegments()}>
                    {(segment, index) => (
                      <>
                        <Show when={index() > 0}>
                          <span
                            style={{
                              color: "var(--vscode-breadcrumb-foreground)",
                              opacity: "0.8",
                              display: "inline-flex",
                            }}
                          >
                            <LucideIcon name="chevron-right" size={14} />
                          </span>
                        </Show>
                        <Show
                          when={index() === breadcrumbSegments().length - 1}
                          fallback={
                            <button
                              type="button"
                              onClick={() =>
                                handleBreadcrumbClick(segment.path)}
                              style={{
                                border: "none",
                                background: "transparent",
                                color: "var(--vscode-breadcrumb-foreground)",
                                cursor: "pointer",
                                padding: "0",
                                "font-size":
                                  "var(--viser-typography-fontSize-sm)",
                              }}
                            >
                              {segment.label}
                            </button>
                          }
                        >
                          <span
                            style={{
                              color: "var(--vscode-foreground)",
                              "font-weight": "500",
                            }}
                          >
                            {segment.label}
                          </span>
                        </Show>
                      </>
                    )}
                  </For>
                }
              >
                <span>{selectedValues().length} items selected</span>
              </Show>
            </div>
          </Show>

          {
            /*
             * File tree. The `ariaLabel` provides an announceable name for
             * the whole tree widget (TreeBase emits `role="tree"`); without
             * it AT users hear only the individual treeitem rows. The
             * `ariaMultiSelectable` mirrors the multi-select prop so AT
             * users hear the correct selection semantics. We pass these via
             * the TreeBase ariaLabel / ariaMultiSelectable props (TreeBase
             * forwards them to the underlying `<div role="tree">`).
             */
          }
          <TreeBase<FileBrowserNodeExtra>
            ariaLabel={label() || "File browser"}
            ariaMultiSelectable={isMultiSelect()}
            rootIds={rootIds}
            getNode={(id) => nodeMap()[id]}
            getAllNodeIds={allNodeIds}
            disabled={isDisabled}
            expansion={{
              expanded: expandedState,
              onExpandedChange: setExpandedState,
            }}
            selection={{
              value: selectedValues,
              onChange: handleSelectionChange,
              multiSelect: isMultiSelect,
              selectable: isSelectable,
              disabled: isDisabled,
            }}
            slots={{
              leading: FileBrowserLeading,
              indent: FileBrowserIndent,
              content: FileBrowserContent,
              selectionIndicator: SelectionIndicator,
              trailing: FileBrowserTrailing,
            }}
            onRowClick={handleRowClick}
            onRowContextMenu={handleRowContextMenu}
            onRowHoverStart={(nodeId) => setHoveredRowId(nodeId)}
            onRowHoverEnd={() => setHoveredRowId(null)}
          />

          {/* Context menu */}
          <FileBrowserContextMenu
            visible={contextMenu().visible}
            x={contextMenu().x}
            y={contextMenu().y}
            onClose={closeContextMenu}
            uuid={props.uuid}
            selectedPaths={selectedValues()}
            selectedIsFolder={getSelectedIsFolder()}
            editable={isEditable()}
            onRename={handleRenameAction}
            customActions={config()?.props?.custom_actions as
              | CustomAction[]
              | undefined}
          />
        </div>
      </ViserInputComponent>
    </Show>
  );
};

export default FileBrowserComponent;
