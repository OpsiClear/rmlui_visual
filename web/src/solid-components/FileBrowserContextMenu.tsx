/**
 * FileBrowserContextMenu - Context menu for file browser operations.
 *
 * Provides right-click menu with rename, delete, create, and copy path actions.
 * Supports custom actions registered via Python API.
 */

import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  For,
  onCleanup,
  Show,
} from "solid-js";
import { Portal } from "solid-js/web";
import { useMessageSender } from "../context/ViewerContext.tsx";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import { attachDelayedDismissListeners } from "../utils/delayedDismiss.ts";

/** Custom action definition from server */
export interface CustomAction {
  id: string;
  label: string;
  icon: string | null;
  shortcut: string | null;
  show_for: "file" | "folder" | "both";
}

export interface FileBrowserContextMenuProps {
  /** Whether the menu is visible */
  visible: boolean;
  /** X position (clientX from mouse event) */
  x: number;
  /** Y position (clientY from mouse event) */
  y: number;
  /** Close handler */
  onClose: () => void;
  /** FileBrowser component UUID */
  uuid: string;
  /** Currently selected paths */
  selectedPaths: string[];
  /** Whether selected item is a folder (null if multiple items) */
  selectedIsFolder: boolean | null;
  /** Whether editing is enabled */
  editable: boolean;
  /** Callback to trigger rename mode */
  onRename?: () => void;
  /** Custom actions from server */
  customActions?: CustomAction[];
}

interface MenuItem {
  label: string;
  shortcut?: string;
  icon: string;
  disabled: boolean;
  action: () => void;
  separator?: boolean;
}

/**
 * Get parent path from a file path.
 */
function getParentPath(path: string): string {
  const parts = path.split("/");
  parts.pop();
  return parts.join("/") || "/";
}

/**
 * Normalize icon name to kebab-case for LucideIcon.
 * Handles both kebab-case and snake_case inputs.
 */
function normalizeIconName(name: string | null): string {
  if (!name) return "circle";
  return name.replace(/_/g, "-");
}

/**
 * FileBrowserContextMenu component.
 */
export function FileBrowserContextMenu(props: FileBrowserContextMenuProps) {
  let ref: HTMLDivElement | undefined;
  const sendMessage = useMessageSender();

  // Clamped position signals — start at click position, then adjust after measuring.
  const [clampedX, setClampedX] = createSignal(props.x);
  const [clampedY, setClampedY] = createSignal(props.y);

  // Whenever the menu becomes visible at a new position, measure and clamp.
  createEffect(() => {
    if (!props.visible) return;
    // Reset to click position first so the element renders near the cursor.
    setClampedX(props.x);
    setClampedY(props.y);
    // After the DOM updates, measure the actual menu size and clamp.
    requestAnimationFrame(() => {
      if (!ref) return;
      const rect = ref.getBoundingClientRect();
      const vw = globalThis.innerWidth;
      const vh = globalThis.innerHeight;
      setClampedX(Math.min(props.x, Math.max(0, vw - rect.width)));
      setClampedY(Math.min(props.y, Math.max(0, vh - rect.height)));
    });
  });

  createEffect(() => {
    if (!props.visible) return;

    const cleanup = attachDelayedDismissListeners({
      documentApi: document,
      timerApi: window,
      onClose: props.onClose,
      isTargetInside: (target) =>
        !!ref && !!target && ref.contains(target as Node),
    });

    onCleanup(cleanup);
  });

  const isSingleSelect = () => props.selectedPaths.length === 1;
  const hasSelection = () => props.selectedPaths.length > 0;
  const isFolder = () => props.selectedIsFolder;

  // Action handlers
  const handleRename = () => {
    props.onRename?.();
    props.onClose();
  };

  const handleDelete = () => {
    if (!hasSelection()) return;
    sendMessage({
      type: "FileBrowserDeleteMessage",
      uuid: props.uuid,
      paths: props.selectedPaths,
    });
    props.onClose();
  };

  const handleCreate = (isFolder: boolean) => {
    const parentPath = props.selectedIsFolder === true && isSingleSelect()
      ? props.selectedPaths[0]
      : hasSelection()
      ? getParentPath(props.selectedPaths[0])
      : "";

    sendMessage({
      type: "FileBrowserCreateMessage",
      uuid: props.uuid,
      parent_path: parentPath,
      name: isFolder ? "New Folder" : "New File",
      is_folder: isFolder,
    });
    props.onClose();
  };

  const handleCopyPath = () => {
    if (!isSingleSelect()) return;
    navigator.clipboard.writeText(props.selectedPaths[0]);
    props.onClose();
  };

  // Handler for custom actions
  const handleCustomAction = (actionId: string) => {
    sendMessage({
      type: "FileBrowserCustomActionMessage",
      uuid: props.uuid,
      action_id: actionId,
      paths: props.selectedPaths,
    });
    props.onClose();
  };

  // Check if a custom action should be shown based on selection
  const shouldShowCustomAction = (action: CustomAction): boolean => {
    if (!hasSelection()) return false;
    if (action.show_for === "both") return true;
    // For null (mixed/unknown selection), only show "both" actions
    if (isFolder() === null) return false;
    if (action.show_for === "file" && isFolder() === false) return true;
    if (action.show_for === "folder" && isFolder() === true) return true;
    return false;
  };

  // Menu items with conditions
  const menuItems = createMemo((): MenuItem[] => {
    const items: MenuItem[] = [];

    if (props.editable) {
      items.push({
        label: "Rename",
        shortcut: "F2",
        icon: "pencil",
        disabled: !isSingleSelect(),
        action: handleRename,
      });

      items.push({
        label: "Delete",
        shortcut: "Del",
        icon: "trash-2",
        disabled: !hasSelection(),
        action: handleDelete,
      });

      // Separator
      items.push({
        label: "",
        icon: "circle",
        disabled: true,
        action: () => {},
        separator: true,
      });

      items.push({
        label: "New File",
        icon: "file-plus",
        disabled: isFolder() === false, // Disabled if file selected
        action: () => handleCreate(false),
      });

      items.push({
        label: "New Folder",
        icon: "folder-plus",
        disabled: isFolder() === false,
        action: () => handleCreate(true),
      });
    }

    // Separator before copy path (if editable items exist)
    if (props.editable && items.length > 0) {
      items.push({
        label: "",
        icon: "circle",
        disabled: true,
        action: () => {},
        separator: true,
      });
    }

    items.push({
      label: "Copy Path",
      icon: "copy",
      disabled: !isSingleSelect(),
      action: handleCopyPath,
    });

    // Add custom actions
    const customActions = props.customActions ?? [];
    if (customActions.length > 0) {
      // Separator before custom actions
      items.push({
        label: "",
        icon: "circle",
        disabled: true,
        action: () => {},
        separator: true,
      });

      for (const action of customActions) {
        const showAction = shouldShowCustomAction(action);
        items.push({
          label: action.label,
          shortcut: action.shortcut ?? undefined,
          icon: normalizeIconName(action.icon),
          disabled: !showAction,
          action: () => handleCustomAction(action.id),
        });
      }
    }

    return items;
  });

  // Filter out separators for rendering
  const visibleItems = createMemo(() =>
    menuItems().filter((item) => !item.separator)
  );

  // Check if we should show a separator at a position
  const hasSeparatorBefore = (index: number) => {
    const items = menuItems();
    let visibleIndex = 0;
    for (let i = 0; i < items.length; i++) {
      if (items[i].separator) {
        if (visibleIndex === index) return true;
      } else {
        if (visibleIndex === index) return false;
        visibleIndex++;
      }
    }
    return false;
  };

  return (
    <Show when={props.visible}>
      <Portal>
        <div
          ref={ref}
          role="menu"
          aria-label="File browser actions"
          style={{
            position: "fixed",
            top: `${clampedY()}px`,
            left: `${clampedX()}px`,
            "z-index": "var(--viser-zIndex-dropdown)",
            "min-width": "180px",
            padding: "4px 0",
            "border-width": "1px",
            "border-style": "solid",
            "border-color":
              "var(--vscode-menu-border, var(--vscode-editorWidget-border))",
            "border-radius": "4px",
            "background-color":
              "var(--vscode-menu-background, var(--vscode-editor-background))",
            "box-shadow": "0 2px 8px rgba(0, 0, 0, 0.15)",
          }}
        >
          <For each={visibleItems()}>
            {(item, index) => (
              <>
                <Show when={hasSeparatorBefore(index())}>
                  <div
                    role="separator"
                    aria-orientation="horizontal"
                    style={{
                      height: "1px",
                      margin: "4px 8px",
                      "background-color":
                        "var(--vscode-menu-separatorBackground, var(--vscode-editorWidget-border))",
                    }}
                  />
                </Show>
                <button
                  type="button"
                  role="menuitem"
                  aria-disabled={item.disabled || undefined}
                  aria-keyshortcuts={item.shortcut}
                  onClick={item.action}
                  disabled={item.disabled}
                  style={{
                    display: "flex",
                    "align-items": "center",
                    gap: "8px",
                    width: "100%",
                    padding: "4px 12px",
                    border: "none",
                    background: "transparent",
                    color: item.disabled
                      ? "var(--vscode-disabledForeground)"
                      : "var(--vscode-menu-foreground, var(--vscode-foreground))",
                    "font-size": "13px",
                    "text-align": "left",
                    cursor: item.disabled ? "not-allowed" : "pointer",
                    opacity: item.disabled
                      ? "var(--viser-opacity-disabled)"
                      : "1",
                  }}
                  onMouseEnter={(e) => {
                    if (!item.disabled) {
                      e.currentTarget.style.backgroundColor =
                        "var(--vscode-menu-selectionBackground, var(--vscode-list-hoverBackground))";
                    }
                  }}
                  onMouseLeave={(e) => {
                    e.currentTarget.style.backgroundColor = "transparent";
                  }}
                >
                  <LucideIcon name={item.icon} size={14} />
                  <span style={{ "flex-grow": "1" }}>{item.label}</span>
                  <Show when={item.shortcut}>
                    <span
                      // Decorative — the actual shortcut is announced via
                      // `aria-keyshortcuts` on the button above.
                      aria-hidden="true"
                      style={{
                        "font-size": "11px",
                        color: "var(--vscode-descriptionForeground)",
                        opacity: "0.7",
                      }}
                    >
                      {item.shortcut}
                    </span>
                  </Show>
                </button>
              </>
            )}
          </For>
        </div>
      </Portal>
    </Show>
  );
}

export default FileBrowserContextMenu;
