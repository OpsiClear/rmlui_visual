import { batch } from "solid-js";
import { useViewer } from "../session/ViewerContext.tsx";
import { syncSearchParamServer } from "./SearchParamsUtils.tsx";
import { attachWebsocketProducer } from "../protocol/transport/websocketProducer.ts";
import { useTheme } from "../theme/index.ts";
import { useNotifications } from "../session/stores/NotificationProvider.tsx";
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
  const notifications = useNotifications();
  const layer1: Layer1HandlerDeps = {
    state: viewer.layer1State,
    workbenchStore: viewer.workbenchStore,
    documentStore: viewer.documentStore,
    setServerDefaultVSCodeTheme: theme.setServerDefaultVSCodeTheme,
    setServerLiveTheme: theme.setServerLiveTheme,
    setColorCustomizations: theme.setColorCustomizations,
    onOperatorResult: (msg) => {
      if (!msg.done && (msg.error || msg.reason)) {
        notifications.show({
          id: `op-${msg.id}-${Date.now()}`,
          title: msg.id,
          message: msg.error || msg.reason,
          color: msg.error ? "red" : "yellow",
          withCloseButton: true,
          loading: false,
          autoClose: 5000,
        });
      }
    },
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
      batch(() => {
        if (!connected) {
          viewer.layer1State.setLayer1Active(false);
          viewer.layer1State.withRemoteLayout(() => {
            viewer.layer1State.layout.disconnect(viewer.workbenchStore);
            viewer.layer1State.editors.disconnect(viewer.workbenchStore);
          });
        } else if (viewer.layer1State.sessionEstablished) {
          viewer.layer1State.setLayer1Active(true);
        }
        viewer.setWebsocketConnected(connected);
      });
    },
    setLayer1Transport: viewer.setLayer1Transport,
    onLayer1Message: (message) => handleLayer1Message(message, layer1),
    resetProtocolState: () => {
      resetLayer1Session(layer1);
    },
  });

  return null;
}
