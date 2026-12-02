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
import { useTheme } from "./theme/index.ts";
import { LogCategory, logger } from "./utils/logger.ts";
import {
  handleLayer1Message,
  type Layer1HandlerDeps,
  resetLayer1Session,
} from "./workbench/protocol/index.ts";

/**
 * Component for handling websocket connections.
 */
export function WebsocketMessageProducer() {
  const viewer = useViewer();
  const sender = useViewerMessageSenderMutable();
  const transport = useViewerTransportRuntimeMutable();
  const interaction = useViewerInteractionMutable();
  const viewport = useViewerViewportMutable();
  const theme = useTheme();
  const layer1: Layer1HandlerDeps = {
    state: viewer.layer1State,
    workbenchStore: viewer.workbenchStore,
    documentStore: viewer.documentStore,
    setServerDefaultVSCodeTheme: theme.setServerDefaultVSCodeTheme,
    setColorCustomizations: theme.setColorCustomizations,
    onDiagnostic: (message) =>
      logger.warn(LogCategory.HANDLER, "[Web bridge] " + message),
  };
  attachWebsocketProducer({
    server: viewer.serverUrl,
    syncSearchParamServer,
    createWorker: () => new WebsocketServerWorker(),
    setWebsocketConnected: (connected) => {
      if (!connected) viewer.layer1State.setLayer1Active(false);
      viewer.setWebsocketConnected(connected);
    },
    setLayer1Transport: viewer.setLayer1Transport,
    onLayer1Message: (message) => handleLayer1Message(message, layer1),
    setShareUrl: viewer.setShareUrl,
    setUploadsInProgress: viewer.setUploadsInProgress as (
      uploads: Record<string, unknown>,
    ) => void,
    resetProtocolState: () => {
      resetLayer1Session(layer1);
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
