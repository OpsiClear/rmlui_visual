/**
 * Panel - Shared docked panel primitive for left and right sidebars.
 *
 * Provides: header (title + toolbar), divider, scrollable content,
 * collapsed vertical title, and a draggable resize handle.
 *
 * Resize uses a lightweight overlay preview during drag so the Three.js
 * canvas is NOT resized on every frame.  The actual grid width is only
 * committed on pointer-up.
 */

import { type Component, createSignal, type JSX, Show } from "solid-js";
import { Portal } from "solid-js/web";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { toolbarButton } from "../solid-components/ComponentStyles.css.ts";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";
import {
  collapsedTitle,
  collapsedTitleText,
  panel,
  panelContent,
  panelDivider,
  panelHeader,
  panelHeaderCollapsed,
  panelTitle,
  panelToolbar,
} from "../layout/AppLayout.css.ts";

export interface PanelProps {
  /** Whether the panel content is expanded. */
  expanded: boolean;
  /** Panel title text. */
  title?: string;
  /** Hover info shown on the panel header. */
  hoverInfo?: string;
  /** Callback when the collapse/expand toggle is clicked. */
  onToggle?: () => void;
  /** Icon shown when panel is collapsed. */
  collapseIcon?: JSX.Element;
  /** Icon shown when panel is expanded. */
  expandIcon?: JSX.Element;
  /** Extra buttons rendered in the header toolbar area. */
  toolbar?: JSX.Element;
  /** Main scrollable content. */
  children: JSX.Element;
  /** Extra wrapper style on the outermost div. */
  style?: JSX.CSSProperties;
  /** Which edge the resize handle sits on ("left" or "right"). */
  resizeEdge?: "left" | "right";
  /** Called with the final width in pixels on drag end. */
  onResize?: (widthPx: number) => void;
  /** Minimum width in pixels (default 250). */
  minWidth?: number;
  /** Maximum width in pixels (default 800). */
  maxWidth?: number;
}

// ============================================================================
// Resize Handle — preview-only during drag, commit on release
// ============================================================================

function ResizeHandle(props: {
  edge: "left" | "right";
  onResize: (widthPx: number) => void;
  minWidth: number;
  maxWidth: number;
}) {
  const [dragging, setDragging] = createSignal(false);
  const [previewX, setPreviewX] = createSignal(0);
  let panelEl: HTMLElement | null = null;
  let startRect: DOMRect | null = null;

  const clampWidth = (w: number) =>
    Math.max(props.minWidth, Math.min(props.maxWidth, w));

  const widthFromPointer = (clientX: number): number => {
    if (!startRect) return 0;
    if (props.edge === "right") {
      return clampWidth(clientX - startRect.left);
    }
    return clampWidth(startRect.right - clientX);
  };

  const handlePointerDown = (e: PointerEvent) => {
    e.preventDefault();
    const target = e.currentTarget as HTMLElement;
    target.setPointerCapture(e.pointerId);
    panelEl = target.closest(`.${panel}`) as HTMLElement | null;
    startRect = panelEl?.getBoundingClientRect() ?? null;
    setPreviewX(e.clientX);
    setDragging(true);
  };

  const handlePointerMove = (e: PointerEvent) => {
    if (!dragging()) return;
    setPreviewX(e.clientX);
  };

  const handlePointerUp = (e: PointerEvent) => {
    if (!dragging()) return;
    const finalWidth = widthFromPointer(e.clientX);
    setDragging(false);
    panelEl = null;
    startRect = null;
    props.onResize(finalWidth);
  };

  // Compute preview line position
  const previewLineX = () => {
    if (!startRect) return 0;
    const w = widthFromPointer(previewX());
    if (props.edge === "right") {
      return startRect.left + w;
    }
    return startRect.right - w;
  };

  return (
    <>
      <div
        onPointerDown={handlePointerDown}
        onPointerMove={handlePointerMove}
        onPointerUp={handlePointerUp}
        onPointerCancel={handlePointerUp}
        style={{
          position: "absolute",
          top: "0",
          bottom: "0",
          [props.edge]: "-2px",
          width: "5px",
          cursor: "col-resize",
          "z-index": "10",
          "touch-action": "none",
          "background-color": dragging()
            ? "var(--vscode-focusBorder)"
            : "transparent",
        }}
        onMouseEnter={(e) => {
          if (!dragging()) {
            (e.currentTarget as HTMLElement).style.backgroundColor =
              "var(--vscode-focusBorder)";
          }
        }}
        onMouseLeave={(e) => {
          if (!dragging()) {
            (e.currentTarget as HTMLElement).style.backgroundColor =
              "transparent";
          }
        }}
      />
      {/* Preview line rendered via Portal so it overlays the entire viewport */}
      <Show when={dragging()}>
        <Portal>
          <div
            style={{
              position: "fixed",
              top: "0",
              bottom: "0",
              left: `${previewLineX()}px`,
              width: "2px",
              "background-color": "var(--vscode-focusBorder)",
              /* resize preview: above modal layer, below notifications */
              "z-index": "8000",
              "pointer-events": "none",
            }}
          />
          {/* Full-screen invisible overlay to keep col-resize cursor everywhere */}
          <div
            style={{
              position: "fixed",
              inset: "0",
              cursor: "col-resize",
              /* col-resize cursor capture: one below preview line */
              "z-index": "7999",
              "pointer-events": "auto",
              "user-select": "none",
            }}
          />
        </Portal>
      </Show>
    </>
  );
}

// ============================================================================
// Panel
// ============================================================================

const Panel: Component<PanelProps> = (props) => {
  const debug = useUiDebugLabel();
  return (
    <div class={panel} style={props.style}>
      {/* Resize handle */}
      <Show when={props.expanded && props.resizeEdge && props.onResize}>
        <ResizeHandle
          edge={props.resizeEdge!}
          onResize={props.onResize!}
          minWidth={props.minWidth ?? 250}
          maxWidth={props.maxWidth ?? 800}
        />
      </Show>

      {/* Header */}
      <HoverTooltip text={props.hoverInfo}>
        <div
          class={`${panelHeader}${
            !props.expanded ? ` ${panelHeaderCollapsed}` : ""
          }`}
        >
          {/* Title (expanded only) */}
          <Show when={props.expanded && props.title}>
            <div class={panelTitle}>{props.title}</div>
          </Show>

          {/* Collapse / expand toggle */}
          <Show when={props.onToggle}>
            <HoverTooltip
              text={debug.appendClientSuffix(
                props.expanded ? "Collapse" : "Expand",
              )}
            >
              <button
                type="button"
                class={toolbarButton}
                aria-label={props.expanded ? "Collapse" : "Expand"}
                aria-expanded={props.expanded}
                style={{
                  cursor: "pointer",
                  padding: "var(--viser-component-toolbar-buttonPadding)",
                  display: "flex",
                  "align-items": "center",
                  "justify-content": "center",
                  color: "var(--vscode-foreground)",
                  "border-radius": "var(--viser-radius-xs)",
                  background: "none",
                  border: "none",
                }}
                onClick={props.onToggle}
              >
                <div class="toolbar-button-icon">
                  <Show when={props.expanded} fallback={props.expandIcon}>
                    {props.collapseIcon}
                  </Show>
                </div>
              </button>
            </HoverTooltip>
          </Show>

          {/* Toolbar area (expanded only) */}
          <Show when={props.expanded && props.toolbar}>
            <div class={panelToolbar}>{props.toolbar}</div>
          </Show>
        </div>
      </HoverTooltip>

      {/* Divider */}
      <div class={panelDivider} />

      {/* Content (expanded only) */}
      <Show when={props.expanded}>
        <div class={panelContent}>{props.children}</div>
      </Show>

      {/* Collapsed vertical title */}
      <Show when={!props.expanded && props.title}>
        <div class={collapsedTitle}>
          <div class={collapsedTitleText}>{props.title}</div>
        </div>
      </Show>
    </div>
  );
};

export default Panel;
