/**
 * Type definitions for the Image Viewer App.
 */

/**
 * localStorage key for persisted image-viewer preferences.
 *
 * Older snapshots are sanitized through the generic client-state restore path,
 * so only the persisted preference fields are restored.
 */
export const IMAGE_VIEWER_PREFERENCES_STORAGE_KEY = "viser-image-viewer-prefs";

/**
 * Comparison mode for multi-image viewing.
 */
export type ComparisonMode =
  | "single"
  | "side_by_side"
  | "overlay"
  | "swipe"
  | "grid";

/**
 * Zoom fit mode.
 */
export type FitMode = "fit" | "actual" | "fill";

/**
 * Image info received from server.
 */
export interface ImageInfo {
  uuid: string;
  name: string;
  source: "file" | "api";
  path: string | null;
  width: number;
  height: number;
  channels: number;
  fileSize: number | null;
  blobUrl: string | null;
  metadata: ImageMetadata | null;
}

/**
 * Image metadata (EXIF, etc.)
 */
export interface ImageMetadata {
  width: number;
  height: number;
  channels: number;
  dtype?: string;
  file_path?: string;
  file_size?: number;
  exif?: Record<string, string | number>;
  [key: string]: unknown;
}

/**
 * Histogram data for an image.
 */
export interface HistogramData {
  r?: number[];
  g?: number[];
  b?: number[];
  luminance?: number[];
}

/**
 * Server-synchronized zoom state for a specific image.
 */
export interface ImageViewerRemoteZoomState {
  zoomLevel: number;
  panOffset: { x: number; y: number };
}

/**
 * Persisted client-owned preferences.
 */
export interface ImageViewerClientState {
  showInfo: boolean;
  fitMode: FitMode;
}

/**
 * Session-local image viewer state.
 *
 * This state is browser-owned but intentionally not persisted. It captures the
 * current viewing session for the active viewer instance.
 */
export interface ImageViewerSessionState {
  zoomLevel: number;
  panOffset: { x: number; y: number };
  rotation: number;
  flipH: boolean;
  flipV: boolean;
  brightness: number;
  contrast: number;
  activeComparisonMode: ComparisonMode | null;
  overlayOpacity: number;
  swipePosition: number;
}

/**
 * Combined panel state consumed by the floating image viewer UI.
 */
export interface ImageViewerPanelState
  extends ImageViewerClientState, ImageViewerSessionState {}

/**
 * Server-side state (received from Python).
 */
export interface ImageViewerServerState {
  viewerUuid: string | null;
  enableEditing: boolean;
  enableExport: boolean;
  enableHistogram: boolean;
  enableMetadata: boolean;
  enableComparison: boolean;
  supportedFormats: string[];
  images: Record<string, ImageInfo>;
  imageOrder: string[];
  activeImageUuid: string | null;
  histograms: Record<string, HistogramData>;
  zoomStateFromImageUuid: Record<string, ImageViewerRemoteZoomState>;
  comparisonImageUuids: string[];
  comparisonMode: ComparisonMode;
  comparisonSyncZoom: boolean;
  comparisonLabels: string[];
}

/**
 * Create initial persisted client preferences.
 */
export function createInitialImageViewerClientState(): ImageViewerClientState {
  return {
    showInfo: true,
    fitMode: "fit",
  };
}

/**
 * Create initial session-local viewer state.
 */
export function createInitialImageViewerSessionState(): ImageViewerSessionState {
  return {
    zoomLevel: 1,
    panOffset: { x: 0, y: 0 },
    rotation: 0,
    flipH: false,
    flipV: false,
    brightness: 0,
    contrast: 0,
    activeComparisonMode: null,
    overlayOpacity: 0.5,
    swipePosition: 0.5,
  };
}

/**
 * Create a combined panel state object for the floating image viewer UI.
 */
export function createInitialImageViewerPanelState(): ImageViewerPanelState {
  return {
    ...createInitialImageViewerClientState(),
    ...createInitialImageViewerSessionState(),
  };
}

/**
 * Create initial server state defaults.
 */
export function createInitialImageViewerServerState(): ImageViewerServerState {
  return {
    viewerUuid: null,
    enableEditing: true,
    enableExport: true,
    enableHistogram: true,
    enableMetadata: true,
    enableComparison: true,
    supportedFormats: ["png", "jpg", "jpeg", "webp"],
    images: {},
    imageOrder: [],
    activeImageUuid: null,
    histograms: {},
    zoomStateFromImageUuid: {},
    comparisonImageUuids: [],
    comparisonMode: "single",
    comparisonSyncZoom: true,
    comparisonLabels: [],
  };
}

/**
 * Split panel-state updates into persisted preferences and session-local view
 * updates.
 */
export function partitionImageViewerPanelStateUpdates(
  updates: Partial<ImageViewerPanelState>,
): {
  clientUpdates: Partial<ImageViewerClientState>;
  sessionUpdates: Partial<ImageViewerSessionState>;
} {
  const clientUpdates: Partial<ImageViewerClientState> = {};
  const sessionUpdates: Partial<ImageViewerSessionState> = {};

  if (updates.showInfo !== undefined) {
    clientUpdates.showInfo = updates.showInfo;
  }
  if (updates.fitMode !== undefined) {
    clientUpdates.fitMode = updates.fitMode;
  }

  if (updates.zoomLevel !== undefined) {
    sessionUpdates.zoomLevel = updates.zoomLevel;
  }
  if (updates.panOffset !== undefined) {
    sessionUpdates.panOffset = updates.panOffset;
  }
  if (updates.rotation !== undefined) {
    sessionUpdates.rotation = updates.rotation;
  }
  if (updates.flipH !== undefined) {
    sessionUpdates.flipH = updates.flipH;
  }
  if (updates.flipV !== undefined) {
    sessionUpdates.flipV = updates.flipV;
  }
  if (updates.brightness !== undefined) {
    sessionUpdates.brightness = updates.brightness;
  }
  if (updates.contrast !== undefined) {
    sessionUpdates.contrast = updates.contrast;
  }
  if (updates.activeComparisonMode !== undefined) {
    sessionUpdates.activeComparisonMode = updates.activeComparisonMode;
  }
  if (updates.overlayOpacity !== undefined) {
    sessionUpdates.overlayOpacity = updates.overlayOpacity;
  }
  if (updates.swipePosition !== undefined) {
    sessionUpdates.swipePosition = updates.swipePosition;
  }

  return { clientUpdates, sessionUpdates };
}
