import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  Show,
} from "solid-js";
import { createStore, reconcile } from "solid-js/store";
import {
  useAppClientState,
  useAppServerState,
  useComposedApp,
} from "../apps/hooks/useAppState.ts";
import { ImageViewerFloatingPanel } from "../apps/imageViewer/ImageViewerFloatingPanel.tsx";
import type { ImageViewerComposition } from "../apps/imageViewer/index.ts";
import {
  createInitialImageViewerSessionState,
  type ImageViewerClientState,
  type ImageViewerPanelState,
  type ImageViewerServerState,
  type ImageViewerSessionState,
  partitionImageViewerPanelStateUpdates,
} from "../apps/imageViewer/types.ts";
import { useMessageSender } from "../context/ViewerContext.tsx";
import type { Message } from "../WebsocketMessages.ts";

/**
 * Global Image Viewer component.
 *
 * Renders the ImageViewerFloatingPanel when images are available.
 * The panel is centered, properly sized, and draggable.
 */
export const GlobalImageViewer: Component = () => {
  const sendMessage = useMessageSender();
  const serverState = useAppServerState<ImageViewerServerState>("image_viewer");
  const preferencesState = useAppClientState<ImageViewerClientState>(
    "image_viewer",
  );
  const app = useComposedApp<ImageViewerComposition>("image_viewer");
  const [sessionState, setSessionState] = createStore<ImageViewerSessionState>(
    createInitialImageViewerSessionState(),
  );

  // Check if there are images to display
  const hasImages = createMemo(() => {
    const state = serverState();
    return state && Object.keys(state.images).length > 0;
  });

  // Track image count to auto-open when new images are added
  const imageCount = createMemo(() => {
    const state = serverState();
    return state ? Object.keys(state.images).length : 0;
  });

  const panelState = createMemo<ImageViewerPanelState | undefined>(() => {
    const preferences = preferencesState();
    if (!preferences) {
      return undefined;
    }
    return {
      ...preferences,
      ...sessionState,
    };
  });

  // State visibility toggle
  const [isOpen, setIsOpen] = createSignal(true);

  // Auto-open when new images are added (allows viewer.show() to reopen panel)
  createEffect(() => {
    const count = imageCount();
    if (count > 0) {
      setIsOpen(true);
    }
  });

  createEffect((previousViewerUuid: string | null | undefined) => {
    const nextViewerUuid = serverState()?.viewerUuid ?? null;
    if (
      previousViewerUuid !== undefined && nextViewerUuid !== previousViewerUuid
    ) {
      setSessionState(reconcile(createInitialImageViewerSessionState()));
    }
    return nextViewerUuid;
  });

  createEffect((previousHadImages = false) => {
    const nextHasImages = hasImages();
    if (previousHadImages && !nextHasImages) {
      setSessionState(reconcile(createInitialImageViewerSessionState()));
    }
    return nextHasImages;
  });

  createEffect((previousComparisonSignature: string | undefined) => {
    const state = serverState();
    const nextComparisonSignature = state
      ? [
        state.viewerUuid ?? "",
        state.comparisonMode,
        ...state.comparisonImageUuids,
      ].join("|")
      : "";
    if (
      previousComparisonSignature !== undefined &&
      nextComparisonSignature !== previousComparisonSignature
    ) {
      setSessionState("activeComparisonMode", null);
    }
    return nextComparisonSignature;
  });

  createEffect((previousZoomSignature: string | undefined) => {
    const state = serverState();
    const activeImageUuid = state?.activeImageUuid;
    const remoteZoom = activeImageUuid
      ? state?.zoomStateFromImageUuid[activeImageUuid]
      : undefined;
    const nextZoomSignature = activeImageUuid && remoteZoom
      ? [
        state?.viewerUuid ?? "",
        activeImageUuid,
        remoteZoom.zoomLevel,
        remoteZoom.panOffset.x,
        remoteZoom.panOffset.y,
      ].join("|")
      : "";

    if (
      previousZoomSignature !== undefined &&
      nextZoomSignature !== previousZoomSignature &&
      remoteZoom
    ) {
      setSessionState("zoomLevel", remoteZoom.zoomLevel);
      setSessionState("panOffset", remoteZoom.panOffset);
    }

    return nextZoomSignature;
  });

  // Handle panel state changes
  const handlePanelStateChange = (
    updates: Partial<ImageViewerPanelState>,
  ) => {
    const { clientUpdates, sessionUpdates } =
      partitionImageViewerPanelStateUpdates(updates);
    const appInstance = app();
    if (Object.keys(clientUpdates).length > 0 && appInstance?.clientState) {
      appInstance.clientState.update(clientUpdates);
    }
    if (Object.keys(sessionUpdates).length > 0) {
      setSessionState(sessionUpdates);
    }
  };

  // Send message to server
  const handleSendMessage = (message: Message) => {
    sendMessage(message);
  };

  // Handle close
  const handleClose = () => {
    setIsOpen(false);
  };

  return (
    <Show when={hasImages() && isOpen() && serverState() && panelState()}>
      <ImageViewerFloatingPanel
        serverState={serverState()!}
        panelState={panelState()!}
        onPanelStateChange={handlePanelStateChange}
        onSendMessage={handleSendMessage}
        onClose={handleClose}
      />
    </Show>
  );
};
