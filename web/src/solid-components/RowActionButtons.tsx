/**
 * RowActionButtons - Shared component for rendering row action buttons in trees.
 *
 * Used by both Tree and FileBrowser components.
 */

import { Component, For } from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";

/** Row action definition from server */
export interface RowAction {
  id: string;
  label: string;
  icon: string | null;
  show_on_hover: boolean;
  /** Optional: for FileBrowser, filter by file/folder */
  show_for?: "file" | "folder" | "both";
}

export interface RowActionButtonsProps {
  /** List of row actions */
  actions: RowAction[];
  /** Node ID for the current row */
  nodeId: string;
  /** Whether the row is currently hovered */
  isHovered: boolean;
  /** Whether the node is a folder (for FileBrowser filtering) */
  isFolder?: boolean;
  /** Callback when an action button is clicked */
  onActionClick: (actionId: string, nodeId: string, event: MouseEvent) => void;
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
 * RowActionButtons component - renders action buttons on the right side of tree rows.
 */
export const RowActionButtons: Component<RowActionButtonsProps> = (props) => {
  if (props.actions.length === 0) return null;

  // Filter actions based on show_for (for FileBrowser)
  const visibleActions = () =>
    props.actions.filter((action) => {
      // If show_for is not specified, show for all
      if (!action.show_for || action.show_for === "both") return true;
      // If isFolder is undefined, show all (for regular Tree)
      if (props.isFolder === undefined) return true;
      if (action.show_for === "file" && !props.isFolder) return true;
      if (action.show_for === "folder" && props.isFolder) return true;
      return false;
    });

  return (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        gap: "2px",
        "margin-left": "auto",
        "flex-shrink": "0",
      }}
    >
      <For each={visibleActions()}>
        {(action) => {
          // Show based on hover or show_on_hover setting
          // Use visibility instead of conditional rendering to prevent size changes
          const isVisible = () => !action.show_on_hover || props.isHovered;
          const iconName = normalizeIconName(action.icon);
          const iconSize = "var(--viser-component-toolbar-iconSize)";

          return (
            <button
              type="button"
              onClick={(e) => props.onActionClick(action.id, props.nodeId, e)}
              aria-label={action.label}
              style={{
                display: "flex",
                "align-items": "center",
                "justify-content": "center",
                width: "20px",
                height: "20px",
                padding: "2px",
                border: "none",
                background: "transparent",
                "border-radius": "3px",
                cursor: "pointer",
                color: "var(--vscode-foreground)",
                opacity: isVisible() ? "0.85" : "0",
                visibility: isVisible() ? "visible" : "hidden",
                "pointer-events": isVisible() ? "auto" : "none",
              }}
              onMouseEnter={(e) => {
                e.currentTarget.style.backgroundColor =
                  "var(--vscode-toolbar-hoverBackground)";
                e.currentTarget.style.opacity = "1";
              }}
              onMouseLeave={(e) => {
                e.currentTarget.style.backgroundColor = "transparent";
                e.currentTarget.style.opacity = isVisible() ? "0.85" : "0";
              }}
            >
              <LucideIcon name={iconName} size={iconSize} />
            </button>
          );
        }}
      </For>
    </div>
  );
};

export default RowActionButtons;
