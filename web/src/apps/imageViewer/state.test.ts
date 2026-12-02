import {
  assertEquals,
  assertNotStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { ImageViewerApp } from "./index.ts";
import {
  createInitialImageViewerPanelState,
  createInitialImageViewerServerState,
  createInitialImageViewerSessionState,
  partitionImageViewerPanelStateUpdates,
} from "./types.ts";

Deno.test("image viewer factories return fresh state for nested server collections", () => {
  const first = createInitialImageViewerServerState();
  const second = createInitialImageViewerServerState();

  first.images.image = {
    uuid: "image",
    name: "Image",
    source: "api",
    path: null,
    width: 32,
    height: 32,
    channels: 3,
    fileSize: null,
    blobUrl: null,
    metadata: null,
  };
  first.imageOrder.push("image");
  first.histograms.image = { luminance: [0.1, 0.2] };
  first.zoomStateFromImageUuid.image = {
    zoomLevel: 2,
    panOffset: { x: 1, y: -1 },
  };
  first.comparisonImageUuids.push("image");
  first.comparisonLabels.push("Image");

  assertEquals(second.images, {});
  assertEquals(second.imageOrder, []);
  assertEquals(second.histograms, {});
  assertEquals(second.zoomStateFromImageUuid, {});
  assertEquals(second.comparisonImageUuids, []);
  assertEquals(second.comparisonLabels, []);
  assertNotStrictEquals(first.images, second.images);
  assertNotStrictEquals(first.histograms, second.histograms);
  assertNotStrictEquals(
    first.zoomStateFromImageUuid,
    second.zoomStateFromImageUuid,
  );
});

Deno.test("image viewer panel updates split persisted preferences from session state", () => {
  const { clientUpdates, sessionUpdates } =
    partitionImageViewerPanelStateUpdates(
      {
        showInfo: false,
        fitMode: "actual",
        zoomLevel: 2,
        panOffset: { x: 4, y: -3 },
        activeComparisonMode: "overlay",
        overlayOpacity: 0.8,
      },
    );

  assertEquals(clientUpdates, {
    showInfo: false,
    fitMode: "actual",
  });
  assertEquals(sessionUpdates, {
    zoomLevel: 2,
    panOffset: { x: 4, y: -3 },
    activeComparisonMode: "overlay",
    overlayOpacity: 0.8,
  });
});

Deno.test("image viewer panel state starts with transient comparison mode unset", () => {
  assertEquals(
    createInitialImageViewerSessionState().activeComparisonMode,
    null,
  );
  assertEquals(createInitialImageViewerPanelState().activeComparisonMode, null);
});

Deno.test("image viewer disconnect handler resets to a fresh fallback", () => {
  const onDisconnect = ImageViewerApp.composition.server?.onDisconnect;
  if (!onDisconnect) {
    throw new Error(
      "Image viewer server composition must provide onDisconnect",
    );
  }

  const dirtyState = createInitialImageViewerServerState();
  dirtyState.images.image = {
    uuid: "image",
    name: "Image",
    source: "api",
    path: null,
    width: 64,
    height: 64,
    channels: 3,
    fileSize: null,
    blobUrl: null,
    metadata: null,
  };
  dirtyState.imageOrder.push("image");
  dirtyState.histograms.image = { r: [0.1, 0.2] };
  dirtyState.zoomStateFromImageUuid.image = {
    zoomLevel: 3,
    panOffset: { x: 0.25, y: -0.5 },
  };
  dirtyState.comparisonImageUuids.push("image");
  dirtyState.comparisonLabels.push("Image");

  const previousImages = dirtyState.images;
  const previousHistograms = dirtyState.histograms;
  const previousZoomState = dirtyState.zoomStateFromImageUuid;
  const resetState = onDisconnect(dirtyState);

  assertEquals(resetState, createInitialImageViewerServerState());
  assertNotStrictEquals(resetState.images, previousImages);
  assertNotStrictEquals(resetState.histograms, previousHistograms);
  assertNotStrictEquals(resetState.zoomStateFromImageUuid, previousZoomState);
});

Deno.test("image viewer zoom handler stores per-image remote zoom state", () => {
  const zoomHandler = ImageViewerApp.composition.server?.handlers
    .ImageViewerZoomMessage;
  if (!zoomHandler) {
    throw new Error("Image viewer must handle ImageViewerZoomMessage");
  }

  const state = createInitialImageViewerServerState();
  zoomHandler(state, {
    type: "ImageViewerZoomMessage",
    viewer_uuid: "viewer",
    image_uuid: "image-1",
    zoom_level: 2.5,
    pan_x: 0.1,
    pan_y: -0.2,
  });

  assertEquals(state.zoomStateFromImageUuid["image-1"], {
    zoomLevel: 2.5,
    panOffset: { x: 0.1, y: -0.2 },
  });
});

Deno.test("image viewer remove handler clears remote zoom state for removed images", () => {
  const removeHandler = ImageViewerApp.composition.server?.handlers
    .ImageViewerRemoveMessage;
  if (!removeHandler) {
    throw new Error("Image viewer must handle ImageViewerRemoveMessage");
  }

  const state = createInitialImageViewerServerState();
  state.images["image-1"] = {
    uuid: "image-1",
    name: "Image",
    source: "api",
    path: null,
    width: 64,
    height: 64,
    channels: 3,
    fileSize: null,
    blobUrl: null,
    metadata: null,
  };
  state.imageOrder.push("image-1");
  state.zoomStateFromImageUuid["image-1"] = {
    zoomLevel: 1.8,
    panOffset: { x: -0.25, y: 0.5 },
  };

  removeHandler(state, {
    type: "ImageViewerRemoveMessage",
    viewer_uuid: "viewer",
    image_uuid: "image-1",
  });

  assertEquals(state.zoomStateFromImageUuid["image-1"], undefined);
});
