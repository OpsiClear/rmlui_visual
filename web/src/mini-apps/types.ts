/**
 * Mini-App type definitions.
 *
 * A mini-app is a self-contained UI feature that registers into the viser
 * shell.  Each declares where it renders and provides a content component.
 */

import type { Component, JSX } from "solid-js";

/** Where a mini-app renders its content. */
export type MiniAppRenderTarget =
  | "right-panel"
  | "left-panel"
  | "modal"
  | "floating"
  | "top-bar-action";

/** Props passed to a mini-app's content component. */
export interface MiniAppContentProps {
  /** Close / deactivate the mini-app. */
  close: () => void;
}

/** Definition for a mini-app. */
export interface MiniAppDefinition {
  /** Unique identifier.  Convention: "category.name" e.g. "core.settings". */
  id: string;

  /** Human-readable name (panel title / dialog title / tooltip). */
  displayName: string;

  /** Icon for the trigger button. */
  icon: JSX.Element | string | null;

  /** Where the content renders. */
  renderTarget: MiniAppRenderTarget;

  /** Ordering priority (lower = first).  Default: 100. */
  priority?: number;

  /** Reactive visibility.  When false the trigger and content are hidden. */
  visible?: () => boolean;

  /** Reactive disabled state for the trigger button. */
  disabled?: () => boolean;

  /** The content component. */
  content: Component<MiniAppContentProps>;

  /** Size hint for modal render target. */
  modalSize?: "sm" | "md" | "lg";

  /** "client" = defined in client code, "server" = created by Python API. */
  source?: "client" | "server";

  /**
   * For server-created mini-apps: UUID of the GUI container to render.
   * When set, `content` is ignored and a GeneratedGuiContainer is used.
   */
  linkedContainerUuid?: string;

  /** Called when the mini-app becomes active. */
  onActivate?: () => void;

  /** Called when the mini-app becomes inactive. */
  onDeactivate?: () => void;
}
