// @ts-expect-error Vite worker import syntax (`?worker`) is processed by the bundler but not the Deno typechecker.
import WebsocketServerWorker from "./WebsocketServerWorker.ts?worker";

import {
  useViewer,
  useViewerInteractionMutable,
  useViewerMessageSenderMutable,
  useViewerTransportRuntimeMutable,
  useViewerViewportMutable,
} from "./context/ViewerContext.tsx";
import { syncSearchParamServer } from "./SearchParamsUtils.tsx";
import { attachWebsocketProducer } from "./websocketProducer.ts";

/**
 * Component for handling websocket connections.
 */
export function WebsocketMessageProducer() {
  const viewer = useViewer();
  const sender = useViewerMessageSenderMutable();
  const transport = useViewerTransportRuntimeMutable();
  const interaction = useViewerInteractionMutable();
  const viewport = useViewerViewportMutable();
  attachWebsocketProducer({
    server: viewer.serverUrl,
    syncSearchParamServer,
    createWorker: () => new WebsocketServerWorker(),
    setWebsocketConnected: viewer.setWebsocketConnected,
    setShareUrl: viewer.setShareUrl,
    setUploadsInProgress: viewer.setUploadsInProgress as (
      uploads: Record<string, unknown>,
    ) => void,
    resetProtocolState: () => {
      viewer.animationStore.actions.reset();
      viewer.animationEditorStore.actions.reset();
      viewer.timelineStore.actions.reset();
    },
    clearSharedStates: () => {
      viewer.sharedStateStore.actions.clear();
    },
    sender,
    transport,
    scenePointerInfo: interaction.scenePointerInfo,
    viewport,
    appRegistry: viewer.appRegistry,
  });

  return null;
}
