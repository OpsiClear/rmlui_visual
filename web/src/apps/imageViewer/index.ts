/**
 * Image Viewer App - Professional image viewing and editing.
 *
 * Provides:
 * - Image display with zoom, pan, rotation
 * - Multi-image comparison (side-by-side, overlay, swipe)
 * - Basic editing (brightness, contrast, filters)
 * - Metadata and histogram display
 * - Export functionality
 */

import { defineApp } from "../types.ts";
import type { ServerState } from "../state-types.ts";
import type {
  ComparisonMode,
  FitMode,
  HistogramData,
  ImageInfo,
  ImageMetadata,
  ImageViewerClientState,
  ImageViewerPanelState,
  ImageViewerServerState,
  ImageViewerSessionState,
} from "./types.ts";
import {
  createInitialImageViewerClientState,
  createInitialImageViewerServerState,
  IMAGE_VIEWER_PREFERENCES_STORAGE_KEY,
} from "./types.ts";
import type {
  ImageViewerCompareMessage,
  ImageViewerConfigMessage,
  ImageViewerHistogramMessage,
  ImageViewerRemoveMessage,
  ImageViewerSetActiveMessage,
  ImageViewerShowMessage,
  ImageViewerUpdateMessage,
  ImageViewerZoomMessage,
} from "../../WebsocketMessages.ts";

/**
 * Create blob URL from binary data.
 */
function createBlobUrl(data: Uint8Array, format: "jpeg" | "png"): string {
  const mimeType = format === "jpeg" ? "image/jpeg" : "image/png";
  // Create a new Uint8Array view to ensure compatibility
  const bytes = new Uint8Array(data.length);
  bytes.set(data);
  const blob = new Blob([bytes], { type: mimeType });
  return URL.createObjectURL(blob);
}

/**
 * Handler for ImageViewerShowMessage.
 */
function handleShowMessage(
  state: ImageViewerServerState,
  msg: ImageViewerShowMessage,
): void {
  // Revoke old blob URL if replacing an existing image (memory leak fix)
  const existing = state.images[msg.image_uuid];
  if (existing?.blobUrl) {
    URL.revokeObjectURL(existing.blobUrl);
  }

  // Create blob URL from data
  let blobUrl: string | null = null;
  if (msg._data) {
    blobUrl = createBlobUrl(msg._data, msg._format);
  }

  // Create image info with proper spread order:
  // User metadata is spread first, then width/height take precedence
  const metadata: ImageMetadata | null = msg.metadata
    ? {
      ...(msg.metadata as Record<string, unknown>),
      width: msg.width,
      height: msg.height,
      channels: (msg.metadata.channels as number) ?? 3,
    }
    : null;

  const imageInfo: ImageInfo = {
    uuid: msg.image_uuid,
    name: msg.label ?? `Image ${Object.keys(state.images).length + 1}`,
    source: "api",
    path: null,
    width: msg.width,
    height: msg.height,
    channels: 3,
    fileSize: null,
    blobUrl,
    metadata,
  };

  // Add to state
  state.images[msg.image_uuid] = imageInfo;
  if (!state.imageOrder.includes(msg.image_uuid)) {
    state.imageOrder.push(msg.image_uuid);
  }

  // Set as active if first image or no active image
  if (state.activeImageUuid === null) {
    state.activeImageUuid = msg.image_uuid;
  }

  // Set viewer UUID
  if (state.viewerUuid === null) {
    state.viewerUuid = msg.viewer_uuid;
  }
}

/**
 * Handler for ImageViewerUpdateMessage.
 */
function handleUpdateMessage(
  state: ImageViewerServerState,
  msg: ImageViewerUpdateMessage,
): void {
  const image = state.images[msg.image_uuid];
  if (image) {
    // Apply updates
    for (const [key, value] of Object.entries(msg.updates)) {
      if (key === "label" && typeof value === "string") {
        image.name = value;
      }
      // Add other update handling as needed
    }
  }
}

/**
 * Handler for ImageViewerRemoveMessage.
 */
function handleRemoveMessage(
  state: ImageViewerServerState,
  msg: ImageViewerRemoveMessage,
): void {
  const image = state.images[msg.image_uuid];
  if (image) {
    // Revoke blob URL to free memory
    if (image.blobUrl) {
      URL.revokeObjectURL(image.blobUrl);
    }
    // Remove from state
    delete state.images[msg.image_uuid];
    delete state.zoomStateFromImageUuid[msg.image_uuid];
    state.imageOrder = state.imageOrder.filter((uuid) =>
      uuid !== msg.image_uuid
    );

    // Update active image if removed
    if (state.activeImageUuid === msg.image_uuid) {
      state.activeImageUuid = state.imageOrder[0] ?? null;
    }
  }
}

/**
 * Handler for ImageViewerSetActiveMessage.
 */
function handleSetActiveMessage(
  state: ImageViewerServerState,
  msg: ImageViewerSetActiveMessage,
): void {
  if (msg.image_uuid in state.images) {
    state.activeImageUuid = msg.image_uuid;
  }
}

/**
 * Handler for ImageViewerCompareMessage.
 */
function handleCompareMessage(
  state: ImageViewerServerState,
  msg: ImageViewerCompareMessage,
): void {
  state.comparisonImageUuids = [...msg.image_uuids];
  state.comparisonMode = msg.mode as ComparisonMode;
  state.comparisonSyncZoom = msg.sync_zoom;
  state.comparisonLabels = msg.labels ? [...msg.labels] : [];
}

/**
 * Handler for ImageViewerHistogramMessage.
 */
function handleHistogramMessage(
  state: ImageViewerServerState,
  msg: ImageViewerHistogramMessage,
): void {
  const histogramData: HistogramData = {};
  for (const [channel, values] of Object.entries(msg.histograms)) {
    histogramData[channel as keyof HistogramData] = [...values];
  }
  state.histograms[msg.image_uuid] = histogramData;
}

/**
 * Handler for ImageViewerConfigMessage.
 */
function handleConfigMessage(
  state: ImageViewerServerState,
  msg: ImageViewerConfigMessage,
): void {
  state.viewerUuid = msg.viewer_uuid;
  state.enableEditing = msg.enable_editing;
  state.enableExport = msg.enable_export;
  state.enableHistogram = msg.enable_histogram;
  state.enableMetadata = msg.enable_metadata;
  state.enableComparison = msg.enable_comparison;
  state.supportedFormats = [...msg.supported_formats];
}

/**
 * Handler for ImageViewerZoomMessage.
 *
 * The floating viewer panel owns the active session state locally, but the
 * server can still broadcast authoritative zoom/pan updates for specific
 * images. We store those per-image overrides here so the UI can apply them
 * when the corresponding image is active.
 */
function handleZoomMessage(
  state: ImageViewerServerState,
  msg: ImageViewerZoomMessage,
): void {
  state.zoomStateFromImageUuid[msg.image_uuid] = {
    zoomLevel: msg.zoom_level,
    panOffset: {
      x: msg.pan_x,
      y: msg.pan_y,
    },
  };
}

/**
 * Image Viewer App composition.
 */
const imageViewerComposition = {
  client: {
    initial: createInitialImageViewerClientState(),
    persist: true,
    persistKey: IMAGE_VIEWER_PREFERENCES_STORAGE_KEY,
  },
  server: {
    fallback: createInitialImageViewerServerState(),
    handlers: {
      ImageViewerShowMessage: handleShowMessage,
      ImageViewerUpdateMessage: handleUpdateMessage,
      ImageViewerRemoveMessage: handleRemoveMessage,
      ImageViewerSetActiveMessage: handleSetActiveMessage,
      ImageViewerCompareMessage: handleCompareMessage,
      ImageViewerHistogramMessage: handleHistogramMessage,
      ImageViewerConfigMessage: handleConfigMessage,
      ImageViewerZoomMessage: handleZoomMessage,
    },
    onDisconnect: (state: ImageViewerServerState): ImageViewerServerState => {
      // Revoke all blob URLs on disconnect
      for (const image of Object.values(state.images)) {
        if (image.blobUrl) {
          URL.revokeObjectURL(image.blobUrl);
        }
      }
      return createInitialImageViewerServerState();
    },
  } satisfies ServerState<ImageViewerServerState>,
};

/**
 * Image Viewer App definition.
 */
export const ImageViewerApp = defineApp({
  id: "image_viewer",
  displayName: "Image Viewer",
  version: "1.0.0",
  composition: imageViewerComposition,
  dependencies: [],
});

export type ImageViewerComposition = typeof imageViewerComposition;

// Re-export types
export type {
  ComparisonMode,
  FitMode,
  HistogramData,
  ImageInfo,
  ImageViewerClientState,
  ImageViewerPanelState,
  ImageViewerServerState,
  ImageViewerSessionState,
};
