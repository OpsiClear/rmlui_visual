/**
 * StatusBar App - Bottom status bar.
 *
 * Hybrid execution: client state for UI, server state for status items.
 *
 * ## State Architecture
 *
 * The status bar displays status items from the server. Each item can have:
 * - label, icon, tooltip
 * - value (boolean state)
 * - visibility and disabled states
 * - color styling
 *
 * Items are stored in a sorted array for rendering.
 *
 * @see ../index.ts for app system documentation
 */

import { defineApp } from "../types.ts";
import type {
  GuiRemoveMessage,
  GuiStatusMessage,
} from "../../WebsocketMessages.ts";

// =============================================================================
// Types
// =============================================================================

export interface StatusBarConfig {
  visible?: boolean;
}

export interface StatusBarClientState {
  collapsed: boolean;
}

/**
 * Color type matching the server color options.
 */
export type StatusItemColor =
  | "dark"
  | "gray"
  | "red"
  | "pink"
  | "grape"
  | "violet"
  | "indigo"
  | "blue"
  | "cyan"
  | "green"
  | "lime"
  | "yellow"
  | "orange"
  | "teal"
  | [number, number, number]
  | null;

/**
 * Status bar item definition.
 *
 * Derived from GuiStatusMessage props.
 */
export interface StatusItem {
  /** Unique identifier (from uuid). */
  id: string;
  /** Display label. */
  label: string;
  /** Icon name (kebab-case lucide icon name). */
  icon: string | null;
  /** Tooltip/hint text. */
  tooltip: string | null;
  /** Boolean value state. */
  value: boolean;
  /** Whether the item is visible. */
  visible: boolean;
  /** Whether the item is disabled. */
  disabled: boolean;
  /** Sort order. */
  order: number;
  /** Color styling. */
  color: StatusItemColor;
  /** Control layout type. */
  controlLayout: "horizontal" | "vertical" | "none";
}

export interface StatusBarServerState {
  /**
   * Status items indexed by uuid for O(1) lookup.
   */
  itemsById: Record<string, StatusItem>;
  /**
   * Ordered array of item ids for rendering.
   * Kept in sync with itemsById and sorted by order.
   */
  sortedIds: string[];
}

// =============================================================================
// Handler Helpers
// =============================================================================

/**
 * Create a StatusItem from a GuiStatusMessage.
 */
function messageToItem(msg: GuiStatusMessage): StatusItem {
  return {
    id: msg.uuid,
    label: msg.props.label,
    icon: msg.props._icon_name,
    tooltip: msg.props.hint,
    value: msg.value,
    visible: msg.props.visible,
    disabled: msg.props.disabled,
    order: msg.props.order,
    color: msg.props.color,
    controlLayout: msg.props.control_layout,
  };
}

/**
 * Resort the sortedIds array based on current items.
 */
function resortItems(state: StatusBarServerState): void {
  state.sortedIds = Object.keys(state.itemsById).sort((a, b) => {
    const orderA = state.itemsById[a]?.order ?? 0;
    const orderB = state.itemsById[b]?.order ?? 0;
    return orderA - orderB;
  });
}

// =============================================================================
// Composition Definition
// =============================================================================

const statusBarComposition = {
  client: {
    initial: { collapsed: false } as StatusBarClientState,
  },
  server: {
    fallback: {
      itemsById: {},
      sortedIds: [],
    } as StatusBarServerState,

    handlers: {
      /**
       * Handle status item creation/update.
       */
      GuiStatusMessage: (
        state: StatusBarServerState,
        msg: GuiStatusMessage,
      ) => {
        state.itemsById[msg.uuid] = messageToItem(msg);
        resortItems(state);
      },

      /**
       * Handle status item removal.
       *
       * Note: We only remove if the item exists in our itemsById.
       * Other GuiRemoveMessage for non-status items are ignored.
       */
      GuiRemoveMessage: (
        state: StatusBarServerState,
        msg: GuiRemoveMessage,
      ) => {
        if (state.itemsById[msg.uuid]) {
          delete state.itemsById[msg.uuid];
          state.sortedIds = state.sortedIds.filter((id) => id !== msg.uuid);
        }
      },
    },
  },
};

// =============================================================================
// App Definition
// =============================================================================

export const StatusBarApp = defineApp({
  id: "core.status-bar",
  displayName: "Status Bar",
  version: "1.0.0",
  composition: statusBarComposition,
});

export type StatusBarComposition = typeof statusBarComposition;
