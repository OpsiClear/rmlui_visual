import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { decode } from "@msgpack/msgpack";
import {
  createEffect,
  createRoot,
  createSignal,
  onCleanup,
} from "npm:solid-js@^1.9.10/dist/solid.js";

import type {
  WsWorkerIncoming,
  WsWorkerOutgoing,
} from "./websocketWorkerTypes.ts";
import {
  attachWebsocketProducer,
  type WebsocketWorkerLike,
} from "./websocketProducer.ts";
import { createLayer1Sender } from "../layer1Handler.ts";
import type { Layer1InboundMessage } from "../layer1Messages.ts";

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

function createHarness() {
  const syncCalls: string[] = [];
  const connectedStates: boolean[] = [];
  const loggerErrors: string[] = [];
  const resetCount = { value: 0 };
  const inboundMessages: Layer1InboundMessage[] = [];
  let layer1Transport: ((message: unknown) => void) | null = null;
  const layer1Sender = createLayer1Sender((message) =>
    layer1Transport?.(message)
  );

  type MockWorker = WebsocketWorkerLike & {
    posts: WsWorkerIncoming[];
  };

  const workers: MockWorker[] = [];

  const root = createRoot((dispose: () => void) => {
    const [server, setServer] = createSignal("ws://initial");

    attachWebsocketProducer(
      {
        server,
        syncSearchParamServer: (value) => {
          syncCalls.push(value);
        },
        createWorker: () => {
          const worker: MockWorker = {
            onmessage: null,
            posts: [],
            postMessage(data) {
              worker.posts.push(data);
            },
          };
          workers.push(worker);
          return worker;
        },
        setWebsocketConnected: (connected) => {
          connectedStates.push(connected);
        },
        setLayer1Transport: (send) => {
          layer1Transport = send;
        },
        onLayer1Message: (message) => {
          inboundMessages.push(message);
        },
        resetProtocolState: () => {
          resetCount.value += 1;
        },
        logger: {
          error: (...args: unknown[]) => loggerErrors.push(args.join(" ")),
          log: () => {},
          warn: () => {},
        },
      },
      { createEffect, onCleanup },
    );

    return { dispose, setServer };
  });

  return {
    ...root,
    syncCalls,
    connectedStates,
    loggerErrors,
    resetCount,
    inboundMessages,
    layer1Sender,
    workers,
  };
}

Deno.test("attachWebsocketProducer manages Layer 1 connection, encoding, replay reset, and teardown", async () => {
  const h = createHarness();
  try {
    await flushEffects();
    assertEquals(h.syncCalls, ["ws://initial"]);
    assertEquals(h.workers.length, 1);
    const worker = h.workers[0];
    assertEquals(worker.posts[0], {
      type: "set_server",
      server: "ws://initial",
    });

    worker.onmessage?.({
      data: {
        type: "connected",
        replayBroadcast: true,
        broadcastGeneration: 1,
      },
    } as MessageEvent<WsWorkerOutgoing>);

    assertEquals(h.resetCount.value, 1);
    assertEquals(h.connectedStates, [true]);

    // doc.setProperty and scene.set_property numeric floats encode as MessagePack float64,
    // while tagged $type="int" stays int.
    h.layer1Sender.invokeOperator("scene.set_property", {
      object: "slider-1",
      property: "value",
      value: 2,
    });
    const sendPost = worker.posts[1];
    assertEquals(sendPost.type, "send_bytes");
    if (sendPost.type === "send_bytes") {
      // MsgPack header 0xcb indicates float64 for integer value `2`.
      assertEquals(sendPost.bytes.includes(0xcb), true);
      const decoded = decode(sendPost.bytes) as {
        id: string;
        params: Record<string, unknown>;
      };
      assertEquals(decoded.id, "scene.set_property");
      assertEquals(decoded.params.value, 2);
    }

    worker.onmessage?.({
      data: {
        type: "message_batch",
        messages: [
          {
            type: "DocumentSnapshotMessage",
            revision: 3,
            roots: ["cube-1"],
            objects: {},
          },
          {
            type: "LegacyIgnoredMessage",
            payload: 123,
          },
        ],
      },
    } as MessageEvent<WsWorkerOutgoing>);

    assertEquals(h.inboundMessages.length, 1);
    assertEquals(h.inboundMessages[0].type, "DocumentSnapshotMessage");

    worker.onmessage?.({
      data: {
        type: "closed",
        closeCode: 1002,
        closeReason: "Invalid frame",
      },
    } as MessageEvent<WsWorkerOutgoing>);
    assertEquals(h.connectedStates, [true, false]);
    assertEquals(h.loggerErrors, ["WebSocket protocol error (1002): Invalid frame"]);

    h.dispose();
    assertEquals(
      worker.posts.some((p: WsWorkerIncoming) => p.type === "close"),
      true,
    );
  } finally {
    h.dispose();
  }
});

Deno.test("attachWebsocketProducer reports a protocol error without a server reason", async () => {
  const h = createHarness();
  try {
    await flushEffects();
    h.workers[0].onmessage?.({
      data: { type: "closed", closeCode: 1002, closeReason: "" },
    } as MessageEvent<WsWorkerOutgoing>);
    assertEquals(h.loggerErrors, ["WebSocket protocol error (1002)"]);
  } finally {
    h.dispose();
  }
});

Deno.test("attachWebsocketProducer preserves session across resumed reconnect without replay reset", async () => {
  const h = createHarness();
  try {
    await flushEffects();
    const worker = h.workers[0];

    worker.onmessage?.({
      data: {
        type: "connected",
        replayBroadcast: true,
        broadcastGeneration: 1,
      },
    } as MessageEvent<WsWorkerOutgoing>);
    assertEquals(h.resetCount.value, 1);
    assertEquals(h.connectedStates, [true]);

    worker.onmessage?.({
      data: {
        type: "closed",
        closeCode: 1006,
        closeReason: "socket dropped",
      },
    } as MessageEvent<WsWorkerOutgoing>);
    assertEquals(h.connectedStates, [true, false]);
    assertEquals(h.loggerErrors, []);

    // Resumed reconnect emits replayBroadcast: false -> no resetProtocolState(), connection restored.
    worker.onmessage?.({
      data: {
        type: "connected",
        replayBroadcast: false,
        broadcastGeneration: 1,
      },
    } as MessageEvent<WsWorkerOutgoing>);
    assertEquals(h.resetCount.value, 1);
    assertEquals(h.connectedStates, [true, false, true]);
  } finally {
    h.dispose();
  }
});
