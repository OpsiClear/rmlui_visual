import { type Accessor, batch as solidBatch, createRenderEffect, onCleanup } from "solid-js";
import { encode } from "@msgpack/msgpack";

import type {
  WsWorkerIncoming,
  WsWorkerOutgoing,
} from "./websocketWorkerTypes.ts";
import {
  isLayer1InboundMessage,
  type Layer1InboundMessage,
} from "../layer1Messages.ts";

export interface WebsocketWorkerLike {
  onmessage: ((event: MessageEvent<WsWorkerOutgoing>) => void) | null;
  postMessage(data: WsWorkerIncoming, transfer: Transferable[]): void;
  postMessage(
    data: WsWorkerIncoming,
    options?: StructuredSerializeOptions,
  ): void;
}

export interface WebsocketProducerParams {
  server: Accessor<string>;
  syncSearchParamServer: (server: string) => void;
  createWorker: () => WebsocketWorkerLike;
  setWebsocketConnected: (connected: boolean) => void;
  setLayer1Transport: (send: ((message: unknown) => boolean) | null) => void;
  onLayer1Message: (msg: Layer1InboundMessage) => void;
  resetProtocolState: () => void;
  logger?: Pick<Console, "error" | "log" | "warn">;
}

interface WebsocketProducerReactiveApi {
  createEffect: (fn: () => void) => void;
  onCleanup: typeof onCleanup;
  batch?: typeof solidBatch;
}

const defaultReactiveApi: WebsocketProducerReactiveApi = {
  createEffect: createRenderEffect,
  onCleanup,
  batch: solidBatch,
};

export function attachWebsocketProducer(
  params: WebsocketProducerParams,
  reactiveApi: WebsocketProducerReactiveApi = defaultReactiveApi,
) {
  const logger = params.logger ?? console;
  const runBatch = reactiveApi.batch ?? solidBatch;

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
        runBatch(() => {
          if (data.replayBroadcast) {
            params.resetProtocolState();
          }
          params.setLayer1Transport((value) => {
            const message = value as {
              type?: string;
              id?: string;
              params?: Record<string, unknown>;
            };
            // The native document operator distinguishes real numbers from integers by
            // their MessagePack tags. Tagged int/time values use the default encoder.
            const forceIntegerToFloat =
              (message.type === "WorkbenchOperatorInvokeMessage" &&
                (message.id === "doc.setProperty" ||
                  message.id === "scene.set_property") &&
                typeof message.params?.value === "number") ||
              (message.type === "WorkbenchStreamOverrideMessage" &&
                typeof (message as { value?: unknown }).value === "number");
            try {
              sendBytes(encode(value, { ignoreUndefined: true, forceIntegerToFloat }));
              return true;
            } catch {
              return false;
            }
          });
          params.setWebsocketConnected(true);
        });
      } else if (data.type === "closed") {
        params.setLayer1Transport(null);
        params.setWebsocketConnected(false);
        if (data.closeCode === 1002) {
          const detail = data.closeReason ? `: ${data.closeReason}` : "";
          logger.error(`WebSocket protocol error (1002)${detail}`);
        }
      } else if (data.type === "send_failed") {
        logger.warn("WebSocket send failed; message was not delivered");
      } else if (data.type === "message_batch") {
        runBatch(() => {
          for (const message of data.messages) {
            if (isLayer1InboundMessage(message)) {
              params.onLayer1Message(message);
            }
          }
        });
      }
    };

    postToWorker({ type: "set_server", server: serverValue });

    reactiveApi.onCleanup(() => {
      disposed = true;
      worker.onmessage = null;
      params.resetProtocolState();
      params.setLayer1Transport(null);
      params.setWebsocketConnected(false);
      postToWorker({ type: "close" });
    });
  });
}
