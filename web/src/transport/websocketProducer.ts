import { type Accessor, createRenderEffect, onCleanup } from "solid-js";
import { encode } from "@msgpack/msgpack";

import type { Message } from "../WebsocketMessages.ts";
import type {
  WsWorkerIncoming,
  WsWorkerOutgoing,
} from "./websocketWorkerTypes.ts";
import type { AppConnectionInfo, AppDisconnectInfo } from "../apps/types.ts";
import type {
  ViewerInteractionMutable,
  ViewerMessageSenderMutable,
  ViewerTransportRuntimeMutable,
  ViewerViewportMutable,
} from "../context/ViewerContext.tsx";
import { resetScenePointerOverlayState } from "../solid-3d/viewportInteractionUtils.ts";
import {
  isLayer1Message,
  type Layer1InboundMessage,
} from "../workbench/protocol/layer1Messages.ts";

export interface WebsocketWorkerLike {
  onmessage: ((event: MessageEvent<WsWorkerOutgoing>) => void) | null;
  postMessage(data: WsWorkerIncoming, transfer: Transferable[]): void;
  postMessage(
    data: WsWorkerIncoming,
    options?: StructuredSerializeOptions,
  ): void;
}

type WebsocketProducerSender = Pick<ViewerMessageSenderMutable, "sendMessage">;
type WebsocketProducerTransport = Pick<
  ViewerTransportRuntimeMutable,
  "messageQueue"
>;
type WebsocketProducerScenePointerInfo =
  ViewerInteractionMutable["scenePointerInfo"];
type WebsocketProducerViewportOverlay = Pick<
  ViewerViewportMutable,
  "canvas2d" | "cameraControl"
>;

interface WebsocketProducerAppRegistry {
  handleConnectionChange: (
    connected: boolean,
    details?: AppConnectionInfo | AppDisconnectInfo,
  ) => void;
}

interface WebsocketProducerParams {
  server: Accessor<string>;
  syncSearchParamServer: (server: string) => void;
  createWorker: () => WebsocketWorkerLike;
  setWebsocketConnected: (connected: boolean) => void;
  setShareUrl: (url: string | null) => void;
  setUploadsInProgress: (uploads: Record<string, unknown>) => void;
  resetProtocolState: () => void;
  // Shared-state clearing is injected separately so the producer does not need
  // to depend on the legacy transport compatibility alias.
  clearSharedStates: () => void;
  sender: WebsocketProducerSender;
  setLayer1Transport?: (send: ((message: unknown) => void) | null) => void;
  onLayer1Message?: (msg: Layer1InboundMessage) => void;
  transport: WebsocketProducerTransport;
  scenePointerInfo: WebsocketProducerScenePointerInfo;
  viewport: WebsocketProducerViewportOverlay;
  appRegistry: WebsocketProducerAppRegistry;
  logger?: Pick<Console, "error" | "log" | "warn">;
}

interface WebsocketProducerReactiveApi {
  createEffect: (fn: () => void) => void;
  onCleanup: typeof onCleanup;
}

const defaultReactiveApi: WebsocketProducerReactiveApi = {
  createEffect: createRenderEffect,
  onCleanup,
};

export function attachWebsocketProducer(
  params: WebsocketProducerParams,
  reactiveApi: WebsocketProducerReactiveApi = defaultReactiveApi,
) {
  const logger = params.logger ?? console;

  reactiveApi.createEffect(() => {
    const serverValue = params.server();
    params.syncSearchParamServer(serverValue);

    const worker = params.createWorker();
    let disposed = false;
    const postToWorker = (data: WsWorkerIncoming) => worker.postMessage(data);
    const sendBytes = (bytes: Uint8Array) =>
      worker.postMessage({ type: "send_bytes", bytes }, [bytes.buffer]);

    worker.onmessage = (event) => {
      if (disposed) {
        return;
      }
      const data: WsWorkerOutgoing = event.data;
      if (data.type === "connected") {
        params.setShareUrl(null);
        params.setUploadsInProgress({});
        if (data.replayBroadcast) {
          params.resetProtocolState();
          // Scene tree reset is handled by Viewer3D app's onServerConnect lifecycle.
          // Clear shared state because the server will replay current state from buffer.
          params.clearSharedStates();
        }
        params.setWebsocketConnected(true);
        params.sender.sendMessage = (message) => {
          // Encode to msgpack on the main thread where SolidJS proxies are
          // accessible, then transfer the raw bytes to the Worker zero-copy.
          // This avoids Worker.postMessage's structured clone failing on
          // SolidJS store proxy objects.
          sendBytes(encode(message));
        };
        params.setLayer1Transport?.((value) => {
          const message = value as {
            type?: string;
            id?: string;
            params?: Record<string, unknown>;
          };
          // The native document operator distinguishes real numbers from integers by
          // their MessagePack tags. Tagged int/time values use the default encoder.
          const forceIntegerToFloat =
            message.type === "WorkbenchOperatorInvokeMessage" &&
            (message.id === "doc.setProperty" ||
              message.id === "scene.set_property") &&
            typeof message.params?.value === "number";
          sendBytes(
            encode(value, { ignoreUndefined: true, forceIntegerToFloat }),
          );
        });

        // Reset pointer/selection state so stale drags and modes don't
        // persist across reconnections.
        resetScenePointerOverlayState(params.scenePointerInfo, params.viewport);

        params.appRegistry.handleConnectionChange(true, {
          replayBroadcast: data.replayBroadcast,
          broadcastGeneration: data.broadcastGeneration,
        });
      } else if (data.type === "closed") {
        params.appRegistry.handleConnectionChange(false, {
          preserveServerState: true,
        });
        params.setShareUrl(null);
        params.setUploadsInProgress({});
        params.setWebsocketConnected(false);
        params.setLayer1Transport?.(null);
        params.sender.sendMessage = (message) => {
          logger.warn(`Websocket not connected, dropping: ${message.type}`);
        };

        if (data.versionMismatch) {
          logger.error(`[Connection rejected] ${data.closeReason}`);
        }
      } else if (data.type === "message_batch") {
        if (!params.onLayer1Message) {
          // Preserve the legacy queue contract for consumers without a Layer 1 handler.
          params.transport.messageQueue.push(...data.messages as Message[]);
          return;
        }
        for (const message of data.messages) {
          if (isLayer1Message(message)) params.onLayer1Message(message);
          else params.transport.messageQueue.push(message as Message);
        }
      }
    };

    postToWorker({ type: "set_server", server: serverValue });

    reactiveApi.onCleanup(() => {
      disposed = true;
      worker.onmessage = null;
      params.resetProtocolState();
      params.sender.sendMessage = (message) =>
        logger.log(
          `Tried to send ${message.type} but websocket is not connected!`,
        );
      params.setWebsocketConnected(false);
      params.setLayer1Transport?.(null);
      postToWorker({ type: "close" });
    });
  });
}
