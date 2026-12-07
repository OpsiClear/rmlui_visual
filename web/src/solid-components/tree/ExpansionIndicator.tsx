/**
 * ExpansionIndicator - Chevron icon showing expand/collapse state.
 */
import { Component, Show } from "solid-js";
import { LucideIcon } from "../../utils/LucideIcon.tsx";

export interface ExpansionIndicatorProps {
  /** Whether the node is expanded */
  isExpanded: boolean;
  /** Whether the node has children (shows indicator only if true) */
  hasChildren: boolean;
  /** Optional click handler */
  onClick?: () => void;
  /** Icon size - can be CSS variable or value like "1em", "16px" */
  size?: string;
  /** Additional opacity when no children */
  emptyOpacity?: number;
}

/**
 * Chevron indicator for tree node expansion state.
 * Shows ChevronRight when collapsed, ChevronDown when expanded.
 * Fades out when node has no children.
 */
export const ExpansionIndicator: Component<ExpansionIndicatorProps> = (
  props,
) => {
  const size = () => props.size ?? "1em";
  const emptyOpacity = () => props.emptyOpacity ?? 0.1;

  // Use CSS-based sizing to support CSS variables (lucide size prop doesn't handle var())
  const iconStyle = () => ({
    display: "block",
    width: size(),
    height: size(),
  });

  return (
    // The chevron is decorative — the parent treeitem row handles keyboard
    // activation and exposes aria-expanded. Keep this element out of the
    // accessibility tree to avoid duplicate announcements.
    <div
      aria-hidden="true"
      onClick={(e) => {
        e.stopPropagation();
        props.onClick?.();
      }}
      style={{
        opacity: props.hasChildren ? "0.7" : String(emptyOpacity()),
        cursor: props.hasChildren ? "pointer" : "default",
        display: "flex",
        "align-items": "center",
        "justify-content": "center",
        "flex-shrink": "0",
        width: size(),
        height: size(),
      }}
    >
      <Show
        when={props.isExpanded}
        fallback={
          <span style={iconStyle()}>
            <LucideIcon
              name="chevron-right"
              stroke-width={2}
              size={size()}
            />
          </span>
        }
      >
        <span style={iconStyle()}>
          <LucideIcon
            name="chevron-down"
            stroke-width={2}
            size={size()}
          />
        </span>
      </Show>
    </div>
  );
};
