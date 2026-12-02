/**
 * ImageViewerFloatingPanel - Centered, draggable floating panel for Image Viewer.
 *
 * Features:
 * - Centered initial position using CSS transform
 * - Responsive sizing: min(90vw, 1200px) x min(80vh, 900px)
 * - Draggable header with mouse/touch support
 * - Viewport boundary constraints
 * - Close button
 */

import {
  Component,
  createMemo,
  createSignal,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { ImageViewerPanel } from "./ImageViewerPanel.tsx";
import type { ImageViewerPanelState, ImageViewerServerState } from "./types.ts";
import type { Message } from "../../WebsocketMessages.ts";
import { LucideIcon } from "../../utils/LucideIcon.tsx";
import HoverTooltip from "../../solid-components/HoverTooltip.tsx";
import {
  clampImageViewerPosition,
  getImageViewerCenteredPosition,
  getImageViewerPanelSize,
  type ImageViewerViewportSize,
} from "./ImageViewerFloatingPanelLayout.ts";

interface ImageViewerFloatingPanelProps {
  serverState: ImageViewerServerState;
  panelState: ImageViewerPanelState;
  onPanelStateChange: (updates: Partial<ImageViewerPanelState>) => void;
  onSendMessage: (message: Message) => void;
  onClose: () => void;
}

interface DragState {
  isDragging: boolean;
  startX: number;
  startY: number;
  startPosX: number;
  startPosY: number;
}

/**
 * Floating panel container for the Image Viewer.
 */
export const ImageViewerFloatingPanel: Component<
  ImageViewerFloatingPanelProps
> = (props) => {
  let panelRef: HTMLDivElement | undefined;
  const getViewportSize = (): ImageViewerViewportSize => ({
    width: globalThis.innerWidth,
    height: globalThis.innerHeight,
  });

  // Position state - null means centered
  const [position, setPosition] = createSignal<{ x: number; y: number } | null>(
    null,
  );
  const [viewportSize, setViewportSize] = createSignal(getViewportSize());

  // Drag state
  const [dragState, setDragState] = createSignal<DragState>({
    isDragging: false,
    startX: 0,
    startY: 0,
    startPosX: 0,
    startPosY: 0,
  });

  // Calculate panel dimensions
  const getPanelSize = () => getImageViewerPanelSize(viewportSize());

  // Get centered position
  const getCenteredPosition = () =>
    getImageViewerCenteredPosition(viewportSize());

  // Clamp position to viewport bounds
  const clampToViewport = (x: number, y: number) =>
    clampImageViewerPosition(viewportSize(), x, y);

  // Current position (either explicit or centered)
  const currentPosition = createMemo(() => {
    const pos = position();
    return pos ?? getCenteredPosition();
  });

  // Handle drag start
  const handleDragStart = (e: MouseEvent | TouchEvent) => {
    e.preventDefault();

    const clientX = "touches" in e ? e.touches[0].clientX : e.clientX;
    const clientY = "touches" in e ? e.touches[0].clientY : e.clientY;

    // If not dragged yet, convert centered position to explicit
    const pos = position() ?? getCenteredPosition();

    setDragState({
      isDragging: true,
      startX: clientX,
      startY: clientY,
      startPosX: pos.x,
      startPosY: pos.y,
    });

    // Set explicit position if not already
    if (position() === null) {
      setPosition(pos);
    }
  };

  // Handle drag move
  const handleDragMove = (e: MouseEvent | TouchEvent) => {
    const state = dragState();
    if (!state.isDragging) return;

    const clientX = "touches" in e ? e.touches[0].clientX : e.clientX;
    const clientY = "touches" in e ? e.touches[0].clientY : e.clientY;

    const deltaX = clientX - state.startX;
    const deltaY = clientY - state.startY;

    const newPos = clampToViewport(
      state.startPosX + deltaX,
      state.startPosY + deltaY,
    );

    setPosition(newPos);
  };

  // Handle drag end
  const handleDragEnd = () => {
    setDragState((prev) => ({ ...prev, isDragging: false }));
  };

  // Set up global event listeners for drag
  onMount(() => {
    const handleMouseMove = (e: MouseEvent) => handleDragMove(e);
    const handleMouseUp = () => handleDragEnd();
    const handleTouchMove = (e: TouchEvent) => handleDragMove(e);
    const handleTouchEnd = () => handleDragEnd();

    document.addEventListener("mousemove", handleMouseMove);
    document.addEventListener("mouseup", handleMouseUp);
    document.addEventListener("touchmove", handleTouchMove);
    document.addEventListener("touchend", handleTouchEnd);

    onCleanup(() => {
      document.removeEventListener("mousemove", handleMouseMove);
      document.removeEventListener("mouseup", handleMouseUp);
      document.removeEventListener("touchmove", handleTouchMove);
      document.removeEventListener("touchend", handleTouchEnd);
    });
  });

  // Handle window resize - recenter if still centered
  onMount(() => {
    const handleResize = () => {
      const nextViewport = getViewportSize();
      setViewportSize(nextViewport);
      if (position() === null) {
        return;
      }
      // Clamp to new viewport bounds
      const pos = position()!;
      setPosition(clampImageViewerPosition(nextViewport, pos.x, pos.y));
    };

    globalThis.addEventListener("resize", handleResize);
    onCleanup(() => globalThis.removeEventListener("resize", handleResize));
  });

  // Panel size as CSS
  const panelStyle = createMemo(() => {
    const pos = currentPosition();
    const size = getPanelSize();
    return {
      position: "fixed" as const,
      left: `${pos.x}px`,
      top: `${pos.y}px`,
      width: `${size.width}px`,
      height: `${size.height}px`,
      "min-width": "400px",
      "min-height": "300px",
      "z-index": "var(--viser-zIndex-modal)",
      "background-color": "var(--vscode-editor-background)",
      border: "1px solid var(--vscode-editorWidget-border)",
      "border-radius": "8px",
      "box-shadow": "0 8px 32px rgba(0, 0, 0, 0.4)",
      overflow: "hidden",
      display: "flex",
      "flex-direction": "column" as const,
    };
  });

  return (
    <>
      {/* Overlay backdrop - click does NOT close (use X button to close) */}
      <div
        style={{
          position: "fixed",
          inset: 0,
          "z-index": "calc(var(--viser-zIndex-modal) - 1)",
          "background-color": "rgba(0, 0, 0, 0.4)",
          // Prevent clicks from going through to 3D scene
          "pointer-events": "auto",
        }}
      />

      {/* Floating panel */}
      <div ref={panelRef} style={panelStyle()}>
        {/* Draggable header */}
        <div
          style={{
            display: "flex",
            "align-items": "center",
            "justify-content": "space-between",
            padding: "8px 12px",
            "background-color": "var(--vscode-sideBarSectionHeader-background)",
            "border-bottom": "1px solid var(--vscode-editorWidget-border)",
            cursor: dragState().isDragging ? "grabbing" : "grab",
            "user-select": "none",
          }}
          onMouseDown={handleDragStart}
          onTouchStart={handleDragStart}
        >
          <div
            style={{
              display: "flex",
              "align-items": "center",
              gap: "8px",
            }}
          >
            <span style={{ opacity: 0.5, display: "inline-flex" }}>
              <LucideIcon name="grip-horizontal" size={14} />
            </span>
            <span
              style={{
                "font-weight": "500",
                color: "var(--vscode-foreground)",
              }}
            >
              Image Viewer
            </span>
          </div>

          <HoverTooltip text="Close" popup>
            <button
              type="button"
              onClick={(e) => {
                e.stopPropagation();
                props.onClose();
              }}
              style={{
                background: "transparent",
                border: "none",
                color: "var(--vscode-foreground)",
                cursor: "pointer",
                padding: "4px",
                display: "flex",
                "align-items": "center",
                "justify-content": "center",
                "border-radius": "3px",
              }}
              onMouseEnter={(e) => {
                e.currentTarget.style.backgroundColor =
                  "var(--vscode-toolbar-hoverBackground)";
              }}
              onMouseLeave={(e) => {
                e.currentTarget.style.backgroundColor = "transparent";
              }}
            >
              <LucideIcon name="x" size={16} />
            </button>
          </HoverTooltip>
        </div>

        {/* Panel content */}
        <div style={{ flex: 1, overflow: "hidden" }}>
          <ImageViewerPanel
            serverState={props.serverState}
            panelState={props.panelState}
            onPanelStateChange={props.onPanelStateChange}
            onSendMessage={props.onSendMessage}
          />
        </div>
      </div>
    </>
  );
};

export default ImageViewerFloatingPanel;
