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

import { type Component, createEffect, createSignal, type JSX, onCleanup, Show } from "solid-js";
import { Portal } from "solid-js/web";
import HoverTooltip from "../ui/HoverTooltip.tsx";
import { IconLabel } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { sidebar_fit_width } from "../../theme/generated/workbenchPolicy.ts";
import { t } from "../locale.ts";
import "../layout/AppLayout.css";

export interface PanelProps {
  /** Whether the panel content is expanded. */
  expanded: boolean;
  /** Panel title text. */
  title?: string;
  /** Optional custom header content rendered instead of title when expanded. */
  headerContent?: JSX.Element;
  /** Hover info shown on the panel header. */
  hoverInfo?: string;
  /** Tooltip shown on the collapse/expand button. */
  toggleTooltip?: string;
  toggleLabel?: string;
  /** Callback when the collapse/expand toggle is clicked. */
  onToggle?: () => void;
  collapseIcon?: JSX.Element;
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
  onReset?: () => void;
  width?: number;
  /** Minimum width in pixels. */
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
  onReset?: () => void;
  width?: number;
  minWidth: number;
  maxWidth: number;
}) {
  const [dragging, setDragging] = createSignal(false);
  const [previewX, setPreviewX] = createSignal(0);
  let handle!: HTMLDivElement;
  let startRect: DOMRect | null = null;
  let pointerId: number | undefined;
  let origin = 0;

  const clampWidth = (w: number) =>
    Math.max(props.minWidth, Math.min(props.maxWidth, w));

  const widthFromPointer = (clientX: number): number => {
    if (!startRect) return 0;
    const delta = clientX - origin;
    return clampWidth(startRect.width + (props.edge === "right" ? delta : -delta));
  };

  const handlePointerDown = (e: PointerEvent) => {
    if (e.button !== 0 || pointerId !== undefined || e.ctrlKey || e.metaKey || e.altKey) return;
    e.preventDefault();
    handle.setPointerCapture(e.pointerId);
    pointerId = e.pointerId;
    startRect = handle.parentElement!.getBoundingClientRect();
    origin = e.clientX;
    setPreviewX(origin);
    setDragging(true);
  };

  const handlePointerMove = (e: PointerEvent) => {
    if (e.pointerId === pointerId) setPreviewX(e.clientX);
  };

  function cancelDrag() {
    const activeId = pointerId;
    setDragging(false);
    pointerId = undefined;
    startRect = null;
    if (activeId !== undefined && handle?.hasPointerCapture?.(activeId)) {
      handle.releasePointerCapture(activeId);
    }
  }
  onCleanup(cancelDrag);

  const endDrag = (e: PointerEvent) => {
    if (e.pointerId !== pointerId) return;
    if (e.type === "pointerup" && e.clientX !== origin) props.onResize(widthFromPointer(e.clientX));
    cancelDrag();
  };

  createEffect(() => {
    if (!dragging()) return;
    function escape(event: KeyboardEvent) {
      if (event.key !== "Escape") return;
      event.preventDefault();
      event.stopPropagation();
      cancelDrag();
    }
    const doc = handle.ownerDocument;
    const view = doc.defaultView!;
    doc.addEventListener("keydown", escape, true);
    view.addEventListener("blur", cancelDrag);
    onCleanup(() => {
      doc.removeEventListener("keydown", escape, true);
      view.removeEventListener("blur", cancelDrag);
    });
  });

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
        ref={handle}
        class="workbench-sash workbench-sash--vertical app-panel-sash"
        role="separator"
        aria-orientation="vertical"
        aria-label={t("Resize Side Bar")}
        aria-valuemin={Math.round(props.minWidth)}
        aria-valuemax={Math.round(props.maxWidth)}
        aria-valuenow={props.width !== undefined ? Math.round(props.width) : undefined}
        tabIndex={0}
        onDblClick={props.onReset}
        onFocus={(event) => {
          if (props.width !== undefined) return;
          const width = event.currentTarget.parentElement!.offsetWidth;
          event.currentTarget.setAttribute("aria-valuenow", String(width));
        }}
        onKeyDown={(event) => {
          const width = props.width ?? event.currentTarget.parentElement!.offsetWidth;
          const step = (event.shiftKey ? 1 : 10) * (props.edge === "right" ? 1 : -1);
          let next: number;
          if (event.key === "ArrowLeft") next = clampWidth(width - step);
          else if (event.key === "ArrowRight") next = clampWidth(width + step);
          else if (event.key === "Home") next = props.minWidth;
          else if (event.key === "End") next = props.maxWidth;
          else return;
          event.preventDefault();
          props.onResize(next);
          if (props.width === undefined) event.currentTarget.setAttribute("aria-valuenow", String(Math.round(next)));
        }}
        onPointerDown={handlePointerDown}
        onPointerMove={handlePointerMove}
        onPointerUp={endDrag}
        onPointerCancel={endDrag}
        onLostPointerCapture={endDrag}
        style={{ [props.edge]: "calc(-1 * var(--panel-sash-width))" }}
      />
      <Show when={dragging()}>
        <Portal mount={handle.ownerDocument.body}>
          <div
            style={{
              position: "fixed",
              top: `${startRect!.top}px`,
              height: `${startRect!.height}px`,
              left: `${previewLineX()}px`,
              transform: props.edge === "left" ? "translateX(-100%)" : undefined,
              width: "var(--border-indicator)",
              "background-color": "var(--vscode-sash-hoverBorder)",
              "z-index": "var(--rvis-zIndex-dropdown)",
              "pointer-events": "none",
            }}
          />
          {/* Full-screen invisible overlay to keep col-resize cursor everywhere */}
          <div
            style={{
              position: "fixed",
              inset: "0",
              cursor: "col-resize",
              "z-index": "var(--rvis-zIndex-dropdown)",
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
  return (
    <aside
      class="app-panel workbench-sidebar"
      data-resize-edge={props.resizeEdge}
      aria-label={accessibleIconName(props.title ?? "", props.hoverInfo)}
      tabIndex={-1}
      style={props.style}
    >
      {/* Resize handle */}
      <Show when={props.expanded && props.resizeEdge && props.onResize}>
        <ResizeHandle
          edge={props.resizeEdge!}
          onResize={props.onResize!}
          onReset={props.onReset}
          width={props.width}
          minWidth={props.minWidth ?? sidebar_fit_width}
          maxWidth={props.maxWidth ?? 800}
        />
      </Show>

      {/* Header */}
      <div
        class={`workbench-sidebar-header${
          !props.expanded ? " app-panel-header--collapsed" : ""
        }`}
      >
        {/* Title or custom header content (expanded only) */}
        <Show when={props.expanded && props.headerContent} fallback={
          <Show when={props.expanded && props.title}>
            <HoverTooltip text={props.hoverInfo}>
              <div class="workbench-sidebar-title" role="heading" aria-level={2}>
                <IconLabel text={props.title!} />
              </div>
            </HoverTooltip>
          </Show>
        }>
          {(header) => header()}
        </Show>

        {/* Collapse / expand toggle */}
        <Show when={props.onToggle}>
          <HoverTooltip
            text={props.toggleTooltip ??
              (props.expanded ? t("Collapse") : t("Expand"))}
            popup
          >
            <button
              type="button"
              class="workbench-icon-button workbench-sidebar-toggle"
              aria-label={props.toggleLabel ?? (props.expanded ? t("Collapse") : t("Expand"))}
              aria-expanded={props.expanded}
              onClick={(event) => {
                const shell = event.currentTarget.closest(".app-shell");
                const panel = event.currentTarget.closest("aside");
                const primary = panel?.closest(".app-left-panel-area");
                const doc = event.currentTarget.ownerDocument;
                const restore = panel?.contains(doc.activeElement);
                props.onToggle?.();
                if (restore && shell && doc.activeElement === doc.body) {
                  const area = primary ? "PrimarySideBar" : "SecondarySideBar";
                  const toggle = shell.querySelector<HTMLElement>(`button[data-dock-toggle="${area}"]:enabled`);
                  toggle?.focus({ preventScroll: true });
                  if (doc.activeElement === doc.body) {
                    shell.querySelector<HTMLElement>(
                      ".workbench-editor-group.active .workbench-editor-body",
                    )?.focus({ preventScroll: true });
                  }
                }
              }}
            >
              <Show when={props.expanded} fallback={props.expandIcon}>
                {props.collapseIcon}
              </Show>
            </button>
          </HoverTooltip>
        </Show>

        {/* Toolbar area (expanded only) */}
        <Show when={props.expanded && props.toolbar}>
          <div class="workbench-header-actions">{props.toolbar}</div>
        </Show>
      </div>

      {/* Content (expanded only) */}
      <Show when={props.expanded}>
        <div class="app-panel-content">{props.children}</div>
      </Show>

      {/* Collapsed vertical title */}
      <Show when={!props.expanded && props.title}>
        <div class="app-collapsed-title">
          <div class="app-collapsed-title-text">{props.title}</div>
        </div>
      </Show>
    </aside>
  );
};

export default Panel;
