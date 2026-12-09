import { type Accessor, createRenderEffect, onCleanup } from "solid-js";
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
        if (data.replayBroadcast) {
          params.resetProtocolState();
        }
        params.setWebsocketConnected(true);
        params.setLayer1Transport((value) => {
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
          try {
            sendBytes(encode(value, { ignoreUndefined: true, forceIntegerToFloat }));
            return true;
          } catch {
            return false;
          }
        });
      } else if (data.type === "closed") {
        params.setWebsocketConnected(false);
        params.setLayer1Transport(null);
        if (data.versionMismatch) {
          logger.error(`[Connection rejected] ${data.closeReason}`);
        }
      } else if (data.type === "message_batch") {
        for (const message of data.messages) {
          if (isLayer1InboundMessage(message)) {
            params.onLayer1Message(message);
          }
        }
      }
    };

    postToWorker({ type: "set_server", server: serverValue });

    reactiveApi.onCleanup(() => {
      disposed = true;
      worker.onmessage = null;
      params.resetProtocolState();
      params.setWebsocketConnected(false);
      params.setLayer1Transport(null);
      postToWorker({ type: "close" });
    });
  });
}
