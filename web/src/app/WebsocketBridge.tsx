import { useViewer } from "../session/ViewerContext.tsx";
import { syncSearchParamServer } from "./SearchParamsUtils.tsx";
import { attachWebsocketProducer } from "../protocol/transport/websocketProducer.ts";
import { useTheme } from "../theme/index.ts";
import { LogCategory, logger } from "../utils/logger.ts";
import {
  handleLayer1Message,
  type Layer1HandlerDeps,
  resetLayer1Session,
} from "../protocol/index.ts";

/**
 * Component for handling Layer 1 websocket connections.
 */
export function WebsocketMessageProducer() {
  const viewer = useViewer();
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
    createWorker: () =>
      new Worker(
        new URL(
          "../protocol/transport/WebsocketServerWorker.ts",
          import.meta.url,
        ),
        {
          type: "module",
        },
      ),
    setWebsocketConnected: (connected) => {
      if (!connected) viewer.layer1State.setLayer1Active(false);
      viewer.setWebsocketConnected(connected);
    },
    setLayer1Transport: viewer.setLayer1Transport,
    onLayer1Message: (message) => handleLayer1Message(message, layer1),
    resetProtocolState: () => {
      resetLayer1Session(layer1);
    },
  });

  return null;
}
