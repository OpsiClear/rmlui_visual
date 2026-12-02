/**
 * ImageViewerPanel - Main panel component for the Image Viewer App.
 *
 * Displays the active image with toolbar controls and optional panels.
 */

import { Component, createMemo, For, onCleanup, onMount, Show } from "solid-js";
import { ImageCanvas } from "./components/ImageCanvas.tsx";
import { ComparisonView } from "./components/ComparisonView.tsx";
import type {
  ImageInfo,
  ImageViewerPanelState,
  ImageViewerServerState,
} from "./types.ts";
import type { Message } from "../../WebsocketMessages.ts";
import { LucideIcon } from "../../utils/LucideIcon.tsx";
import HoverTooltip from "../../solid-components/HoverTooltip.tsx";
import { comparisonToolbarButtons } from "./ImageViewerComparisonToolbar.ts";

interface ImageViewerPanelProps {
  panelState: ImageViewerPanelState;
  serverState: ImageViewerServerState;
  onPanelStateChange: (updates: Partial<ImageViewerPanelState>) => void;
  onSendMessage: (message: Message) => void;
}

/**
 * Toolbar button component.
 */
const ToolbarButton: Component<{
  icon: string;
  tooltip: string;
  onClick: () => void;
  active?: boolean;
  disabled?: boolean;
}> = (props) => {
  return (
    <HoverTooltip text={props.tooltip} popup>
      <button
        type="button"
        onClick={props.onClick}
        disabled={props.disabled}
        style={{
          display: "flex",
          "align-items": "center",
          "justify-content": "center",
          width: "28px",
          height: "28px",
          border: "none",
          "border-radius": "3px",
          "background-color": props.active
            ? "var(--vscode-toolbar-activeBackground)"
            : "transparent",
          color: props.disabled
            ? "var(--vscode-disabledForeground)"
            : "var(--vscode-foreground)",
          cursor: props.disabled ? "not-allowed" : "pointer",
          opacity: props.disabled ? "var(--viser-opacity-disabled)" : 1,
        }}
      >
        <LucideIcon name={props.icon} size={16} />
      </button>
    </HoverTooltip>
  );
};

const comparisonToolbarButtonIcons: Record<
  (typeof comparisonToolbarButtons)[number]["mode"],
  string
> = {
  side_by_side: "split-square-horizontal",
  overlay: "layers",
  swipe: "split-square-vertical",
  grid: "grid-2x2",
};

/**
 * Main Image Viewer Panel component.
 */
export const ImageViewerPanel: Component<ImageViewerPanelProps> = (props) => {
  // Get active image
  const activeImage = createMemo((): ImageInfo | null => {
    if (!props.serverState.activeImageUuid) return null;
    return props.serverState.images[props.serverState.activeImageUuid] ?? null;
  });

  // Image list
  const imageList = createMemo((): ImageInfo[] => {
    return props.serverState.imageOrder
      .map((uuid) => props.serverState.images[uuid])
      .filter((img): img is ImageInfo => img !== undefined);
  });

  // Handlers
  const handleZoomChange = (zoom: number) => {
    props.onPanelStateChange({ zoomLevel: zoom });
  };

  const handlePanChange = (pan: { x: number; y: number }) => {
    props.onPanelStateChange({ panOffset: pan });
  };

  const handleZoomIn = () => {
    props.onPanelStateChange({
      zoomLevel: Math.min(10, props.panelState.zoomLevel * 1.25),
    });
  };

  const handleZoomOut = () => {
    props.onPanelStateChange({
      zoomLevel: Math.max(0.1, props.panelState.zoomLevel / 1.25),
    });
  };

  const handleFitToScreen = () => {
    props.onPanelStateChange({
      zoomLevel: 1,
      panOffset: { x: 0, y: 0 },
      fitMode: "fit",
    });
  };

  const handleRotateCW = () => {
    // Send edit message to server
    if (props.serverState.activeImageUuid && props.serverState.viewerUuid) {
      props.onSendMessage({
        type: "ImageViewerEditMessage",
        viewer_uuid: props.serverState.viewerUuid,
        image_uuid: props.serverState.activeImageUuid,
        operation: "rotate",
        params: { angle: 90 },
      });
    }
  };

  const handleRotateCCW = () => {
    if (props.serverState.activeImageUuid && props.serverState.viewerUuid) {
      props.onSendMessage({
        type: "ImageViewerEditMessage",
        viewer_uuid: props.serverState.viewerUuid,
        image_uuid: props.serverState.activeImageUuid,
        operation: "rotate",
        params: { angle: 270 },
      });
    }
  };

  const handleFlipH = () => {
    if (props.serverState.activeImageUuid && props.serverState.viewerUuid) {
      props.onSendMessage({
        type: "ImageViewerEditMessage",
        viewer_uuid: props.serverState.viewerUuid,
        image_uuid: props.serverState.activeImageUuid,
        operation: "flip_h",
        params: {},
      });
    }
  };

  const handleFlipV = () => {
    if (props.serverState.activeImageUuid && props.serverState.viewerUuid) {
      props.onSendMessage({
        type: "ImageViewerEditMessage",
        viewer_uuid: props.serverState.viewerUuid,
        image_uuid: props.serverState.activeImageUuid,
        operation: "flip_v",
        params: {},
      });
    }
  };

  const handleReset = () => {
    if (props.serverState.activeImageUuid && props.serverState.viewerUuid) {
      props.onSendMessage({
        type: "ImageViewerEditMessage",
        viewer_uuid: props.serverState.viewerUuid,
        image_uuid: props.serverState.activeImageUuid,
        operation: "reset",
        params: {},
      });
    }
    // Also reset local view state
    props.onPanelStateChange({
      zoomLevel: 1,
      panOffset: { x: 0, y: 0 },
      rotation: 0,
      flipH: false,
      flipV: false,
      brightness: 0,
      contrast: 0,
    });
  };

  const handleExport = () => {
    if (props.serverState.activeImageUuid && props.serverState.viewerUuid) {
      props.onSendMessage({
        type: "ImageViewerExportMessage",
        viewer_uuid: props.serverState.viewerUuid,
        image_uuid: props.serverState.activeImageUuid,
        format: "png",
        quality: null,
        include_edits: true,
      });
    }
  };

  const handleToggleInfo = () => {
    props.onPanelStateChange({ showInfo: !props.panelState.showInfo });
  };

  const handleSetComparisonMode = (
    mode: "single" | "side_by_side" | "overlay" | "swipe" | "grid",
  ) => {
    props.onPanelStateChange({ activeComparisonMode: mode });
  };

  const handleOverlayOpacityChange = (opacity: number) => {
    props.onPanelStateChange({ overlayOpacity: opacity });
  };

  const handleSwipePositionChange = (position: number) => {
    props.onPanelStateChange({ swipePosition: position });
  };

  const comparisonMode = createMemo(
    () =>
      props.panelState.activeComparisonMode ?? props.serverState.comparisonMode,
  );

  // Check if in comparison mode (not single)
  const isComparisonMode = createMemo(() => comparisonMode() !== "single");

  // Navigation handlers
  const handleNextImage = () => {
    const images = imageList();
    const currentIndex = images.findIndex((img) =>
      img.uuid === props.serverState.activeImageUuid
    );
    if (currentIndex < images.length - 1) {
      handleSelectImage(images[currentIndex + 1].uuid);
    }
  };

  const handlePrevImage = () => {
    const images = imageList();
    const currentIndex = images.findIndex((img) =>
      img.uuid === props.serverState.activeImageUuid
    );
    if (currentIndex > 0) {
      handleSelectImage(images[currentIndex - 1].uuid);
    }
  };

  const handleActualSize = () => {
    props.onPanelStateChange({
      zoomLevel: 1,
      panOffset: { x: 0, y: 0 },
      fitMode: "actual",
    });
  };

  // Keyboard shortcuts
  const handleKeyDown = (e: KeyboardEvent) => {
    // Don't handle if typing in an input
    if (
      e.target instanceof HTMLInputElement ||
      e.target instanceof HTMLTextAreaElement
    ) {
      return;
    }

    const hasActiveImage = activeImage() !== null;

    switch (e.key) {
      // Zoom controls
      case "0":
        if (hasActiveImage) {
          e.preventDefault();
          handleFitToScreen();
        }
        break;
      case "1":
        if (hasActiveImage) {
          e.preventDefault();
          handleActualSize();
        }
        break;
      case "+":
      case "=":
        if (hasActiveImage) {
          e.preventDefault();
          handleZoomIn();
        }
        break;
      case "-":
        if (hasActiveImage) {
          e.preventDefault();
          handleZoomOut();
        }
        break;

      // Navigation
      case "ArrowRight":
        e.preventDefault();
        handleNextImage();
        break;
      case "ArrowLeft":
        e.preventDefault();
        handlePrevImage();
        break;

      // Rotation
      case "r":
        if (hasActiveImage && props.serverState.enableEditing) {
          e.preventDefault();
          handleRotateCCW();
        }
        break;
      case "R":
        if (hasActiveImage && props.serverState.enableEditing) {
          e.preventDefault();
          handleRotateCW();
        }
        break;

      // Flip
      case "h":
        if (hasActiveImage && props.serverState.enableEditing) {
          e.preventDefault();
          handleFlipH();
        }
        break;
      case "v":
        if (hasActiveImage && props.serverState.enableEditing) {
          e.preventDefault();
          handleFlipV();
        }
        break;

      // Info panel (histogram + metadata)
      case "i":
        if (
          props.serverState.enableMetadata || props.serverState.enableHistogram
        ) {
          e.preventDefault();
          handleToggleInfo();
        }
        break;

      // Export
      case "s":
        if (e.ctrlKey && hasActiveImage && props.serverState.enableExport) {
          e.preventDefault();
          handleExport();
        }
        break;

      // Space toggle between fit and actual
      case " ":
        if (hasActiveImage) {
          e.preventDefault();
          if (props.panelState.fitMode === "fit") {
            handleActualSize();
          } else {
            handleFitToScreen();
          }
        }
        break;
    }
  };

  // Set up keyboard listener
  onMount(() => {
    document.addEventListener("keydown", handleKeyDown);
  });

  onCleanup(() => {
    document.removeEventListener("keydown", handleKeyDown);
  });

  const handleSelectImage = (uuid: string) => {
    if (props.serverState.viewerUuid) {
      // Server will update active image
      props.onSendMessage({
        type: "ImageViewerSetActiveMessage",
        viewer_uuid: props.serverState.viewerUuid,
        image_uuid: uuid,
      });
    }
  };

  const hasActiveImage = createMemo(() => activeImage() !== null);

  return (
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        height: "100%",
        "background-color": "var(--vscode-editor-background)",
      }}
    >
      {/* Toolbar */}
      <div
        style={{
          display: "flex",
          "align-items": "center",
          gap: "4px",
          padding: "4px 8px",
          "border-bottom": "1px solid var(--vscode-editorWidget-border)",
          "background-color": "var(--vscode-editorWidget-background)",
        }}
      >
        {/* Zoom controls */}
        <ToolbarButton
          icon="zoom-out"
          tooltip="Zoom Out (-)"
          onClick={handleZoomOut}
          disabled={!hasActiveImage()}
        />
        <ToolbarButton
          icon="zoom-in"
          tooltip="Zoom In (+)"
          onClick={handleZoomIn}
          disabled={!hasActiveImage()}
        />
        <ToolbarButton
          icon="maximize-2"
          tooltip="Fit to Screen (0)"
          onClick={handleFitToScreen}
          disabled={!hasActiveImage()}
        />

        <div
          style={{
            width: "1px",
            height: "20px",
            "background-color": "var(--vscode-editorWidget-border)",
            margin: "0 4px",
          }}
        />

        {/* Transform controls */}
        <Show when={props.serverState.enableEditing}>
          <ToolbarButton
            icon="rotate-ccw"
            tooltip="Rotate CCW (R)"
            onClick={handleRotateCCW}
            disabled={!hasActiveImage()}
          />
          <ToolbarButton
            icon="rotate-cw"
            tooltip="Rotate CW (Shift+R)"
            onClick={handleRotateCW}
            disabled={!hasActiveImage()}
          />
          <ToolbarButton
            icon="flip-horizontal"
            tooltip="Flip Horizontal (H)"
            onClick={handleFlipH}
            disabled={!hasActiveImage()}
          />
          <ToolbarButton
            icon="flip-vertical"
            tooltip="Flip Vertical (V)"
            onClick={handleFlipV}
            disabled={!hasActiveImage()}
          />
          <ToolbarButton
            icon="refresh-cw"
            tooltip="Reset"
            onClick={handleReset}
            disabled={!hasActiveImage()}
          />

          <div
            style={{
              width: "1px",
              height: "20px",
              "background-color": "var(--vscode-editorWidget-border)",
              margin: "0 4px",
            }}
          />
        </Show>

        {/* Comparison controls */}
        <Show
          when={props.serverState.enableComparison && imageList().length > 1}
        >
          <ToolbarButton
            icon="maximize-2"
            tooltip="Single View"
            onClick={() => handleSetComparisonMode("single")}
            active={comparisonMode() === "single"}
          />
          <For each={comparisonToolbarButtons}>
            {(button) => (
              <ToolbarButton
                icon={comparisonToolbarButtonIcons[button.mode]}
                tooltip={button.tooltip}
                onClick={() => handleSetComparisonMode(button.mode)}
                active={comparisonMode() === button.mode}
              />
            )}
          </For>

          <div
            style={{
              width: "1px",
              height: "20px",
              "background-color": "var(--vscode-editorWidget-border)",
              margin: "0 4px",
            }}
          />
        </Show>

        {/* Info panel toggle (histogram + metadata) */}
        <Show
          when={props.serverState.enableMetadata ||
            props.serverState.enableHistogram}
        >
          <ToolbarButton
            icon="info"
            tooltip="Toggle Info Panel (I)"
            onClick={handleToggleInfo}
            active={props.panelState.showInfo}
          />
        </Show>

        {/* Spacer */}
        <div style={{ flex: 1 }} />

        {/* Export */}
        <Show when={props.serverState.enableExport}>
          <ToolbarButton
            icon="download"
            tooltip="Export (Ctrl+S)"
            onClick={handleExport}
            disabled={!hasActiveImage()}
          />
        </Show>
      </div>

      {/* Main content area */}
      <div
        style={{
          flex: 1,
          display: "flex",
          overflow: "hidden",
        }}
      >
        {/* Image canvas - single view or comparison view */}
        <div style={{ flex: 1, position: "relative" }}>
          <Show when={!isComparisonMode()}>
            <ImageCanvas
              imageUrl={activeImage()?.blobUrl ?? null}
              zoom={props.panelState.zoomLevel}
              pan={props.panelState.panOffset}
              rotation={props.panelState.rotation}
              flipH={props.panelState.flipH}
              flipV={props.panelState.flipV}
              brightness={props.panelState.brightness}
              contrast={props.panelState.contrast}
              fitMode={props.panelState.fitMode}
              imageWidth={activeImage()?.width}
              imageHeight={activeImage()?.height}
              onZoomChange={handleZoomChange}
              onPanChange={handlePanChange}
              enableZoom
            />
          </Show>

          <Show when={isComparisonMode() && imageList().length >= 2}>
            <ComparisonView
              images={imageList()}
              mode={comparisonMode()}
              overlayOpacity={props.panelState.overlayOpacity}
              swipePosition={props.panelState.swipePosition}
              syncZoom={props.serverState.comparisonSyncZoom}
              zoom={props.panelState.zoomLevel}
              pan={props.panelState.panOffset}
              onZoomChange={handleZoomChange}
              onPanChange={handlePanChange}
              onOverlayOpacityChange={handleOverlayOpacityChange}
              onSwipePositionChange={handleSwipePositionChange}
              labels={imageList().map((img) => img.name)}
            />
          </Show>
        </div>

        {/* Info sidebar (histogram + metadata) */}
        <Show when={props.panelState.showInfo && activeImage()}>
          <div
            style={{
              width: "220px",
              "border-left": "1px solid var(--vscode-editorWidget-border)",
              "background-color": "var(--vscode-sideBar-background)",
              overflow: "auto",
              "font-size": "0.75rem",
              display: "flex",
              "flex-direction": "column",
            }}
          >
            {/* Histogram at top */}
            <Show
              when={props.serverState.enableHistogram &&
                props.serverState.activeImageUuid}
            >
              <div
                style={{
                  height: "80px",
                  padding: "8px",
                  "border-bottom":
                    "1px solid var(--vscode-editorWidget-border)",
                  "flex-shrink": 0,
                }}
              >
                <HistogramDisplay
                  data={props.serverState
                    .histograms[props.serverState.activeImageUuid!]}
                />
              </div>
            </Show>

            {/* Metadata below */}
            <Show when={props.serverState.enableMetadata}>
              <div style={{ padding: "8px", flex: 1 }}>
                <h4
                  style={{
                    margin: "0 0 8px 0",
                    color: "var(--vscode-foreground)",
                  }}
                >
                  {activeImage()!.name}
                </h4>

                <div style={{ color: "var(--vscode-descriptionForeground)" }}>
                  <div
                    style={{
                      display: "flex",
                      "justify-content": "space-between",
                      padding: "2px 0",
                    }}
                  >
                    <span>Dimensions</span>
                    <span>
                      {activeImage()!.width} x {activeImage()!.height}
                    </span>
                  </div>
                  <Show when={activeImage()!.metadata?.file_size}>
                    <div
                      style={{
                        display: "flex",
                        "justify-content": "space-between",
                        padding: "2px 0",
                      }}
                    >
                      <span>Size</span>
                      <span>
                        {formatFileSize(
                          activeImage()!.metadata!.file_size as number,
                        )}
                      </span>
                    </div>
                  </Show>
                  <Show when={activeImage()!.metadata?.channels}>
                    <div
                      style={{
                        display: "flex",
                        "justify-content": "space-between",
                        padding: "2px 0",
                      }}
                    >
                      <span>Channels</span>
                      <span>{activeImage()!.metadata!.channels}</span>
                    </div>
                  </Show>
                </div>

                {/* EXIF data */}
                <Show
                  when={activeImage()?.metadata?.exif &&
                    Object.keys(activeImage()!.metadata!.exif as object)
                        .length > 0}
                >
                  <h5
                    style={{
                      margin: "12px 0 4px 0",
                      color: "var(--vscode-foreground)",
                    }}
                  >
                    EXIF
                  </h5>
                  <div style={{ color: "var(--vscode-descriptionForeground)" }}>
                    <For
                      each={Object.entries(
                        activeImage()!.metadata!.exif as Record<
                          string,
                          string | number
                        >,
                      )}
                    >
                      {([key, value]) => (
                        <div
                          style={{
                            display: "flex",
                            "justify-content": "space-between",
                            padding: "2px 0",
                            "word-break": "break-word",
                          }}
                        >
                          <span style={{ "max-width": "45%" }}>{key}</span>
                          <span
                            style={{
                              "max-width": "50%",
                              "text-align": "right",
                            }}
                          >
                            {String(value)}
                          </span>
                        </div>
                      )}
                    </For>
                  </div>
                </Show>
              </div>
            </Show>
          </div>
        </Show>
      </div>

      {/* Thumbnail strip (when multiple images) */}
      <Show when={imageList().length > 1}>
        <div
          style={{
            display: "flex",
            gap: "4px",
            padding: "4px 8px",
            "border-top": "1px solid var(--vscode-editorWidget-border)",
            "background-color": "var(--vscode-sideBar-background)",
            "overflow-x": "auto",
          }}
        >
          <For each={imageList()}>
            {(image) => (
              <div
                onClick={() => handleSelectImage(image.uuid)}
                style={{
                  width: "60px",
                  height: "45px",
                  "border-radius": "3px",
                  overflow: "hidden",
                  cursor: "pointer",
                  border: image.uuid === props.serverState.activeImageUuid
                    ? "2px solid var(--vscode-focusBorder)"
                    : "2px solid transparent",
                }}
              >
                <Show when={image.blobUrl}>
                  <img
                    src={image.blobUrl!}
                    alt={image.name}
                    style={{
                      width: "100%",
                      height: "100%",
                      "object-fit": "cover",
                    }}
                  />
                </Show>
              </div>
            )}
          </For>
        </div>
      </Show>
    </div>
  );
};

/**
 * Format file size in human-readable format.
 */
function formatFileSize(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / 1024 / 1024).toFixed(1)} MB`;
}

/**
 * Simple histogram display component.
 * Uses Show for reactivity - early returns break SolidJS reactivity tracking.
 */
const HistogramDisplay: Component<
  { data?: { r?: number[]; g?: number[]; b?: number[]; luminance?: number[] } }
> = (props) => {
  // Create SVG path for a channel
  const createPath = (values: number[] | undefined): string | null => {
    if (!values || values.length === 0) return null;

    const height = 60;
    const width = values.length;
    let path = `M 0 ${height}`;

    for (let i = 0; i < values.length; i++) {
      const y = height - values[i] * height;
      path += ` L ${i} ${y}`;
    }

    path += ` L ${width} ${height} Z`;
    return path;
  };

  return (
    <Show
      when={props.data}
      fallback={
        <div
          style={{
            color: "var(--vscode-descriptionForeground)",
            "text-align": "center",
            padding: "20px",
          }}
        >
          No histogram data
        </div>
      }
    >
      {(data) => (
        <svg
          viewBox="0 0 256 60"
          style={{
            width: "100%",
            height: "100%",
            "background-color": "var(--vscode-input-background)",
          }}
        >
          <Show when={data().r}>
            <path
              d={createPath(data().r)!}
              fill="#ff4444"
              fill-opacity={0.4}
              stroke="#ff4444"
              stroke-width={0.5}
            />
          </Show>
          <Show when={data().g}>
            <path
              d={createPath(data().g)!}
              fill="#44ff44"
              fill-opacity={0.4}
              stroke="#44ff44"
              stroke-width={0.5}
            />
          </Show>
          <Show when={data().b}>
            <path
              d={createPath(data().b)!}
              fill="#4444ff"
              fill-opacity={0.4}
              stroke="#4444ff"
              stroke-width={0.5}
            />
          </Show>
          <Show when={!data().r && !data().g && !data().b && data().luminance}>
            <path
              d={createPath(data().luminance)!}
              fill="#888888"
              fill-opacity={0.5}
              stroke="#888888"
              stroke-width={0.5}
            />
          </Show>
        </svg>
      )}
    </Show>
  );
};

export default ImageViewerPanel;
