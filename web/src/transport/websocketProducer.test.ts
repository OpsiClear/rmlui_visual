import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { decode } from "@msgpack/msgpack";
import {
  createEffect,
  createRoot,
  createSignal,
  onCleanup,
} from "npm:solid-js@^1.9.10/dist/solid.js";

import { createAnimationEditorStore } from "../stores/animationEditorStore.ts";
import { createAnimationStore } from "../stores/animationStore.ts";
import { createTimelineStore } from "../stores/timelineStore.ts";
import { createSharedStateStore } from "../stores/sharedStateStore.ts";
import type { Message } from "../WebsocketMessages.ts";
import type {
  WsWorkerIncoming,
  WsWorkerOutgoing,
} from "./websocketWorkerTypes.ts";
import type { MessageHandlerContext } from "../message-handlers/types.ts";
import {
  attachWebsocketProducer,
  type WebsocketWorkerLike,
} from "./websocketProducer.ts";
import { timelineHandler } from "../message-handlers/handlers/timeline.ts";
import { createLayer1Sender } from "../workbench/protocol/layer1Handler.ts";

function createSenderAndTransport(
  sharedStates: Record<string, Record<string, unknown>>,
) {
  const sender = {
    sendMessage: (_message: Message) => {},
  };
  const transport = {
    messageQueue: [] as Message[],
    getRenderRequestState: "ready" as const,
    getRenderRequest: null,
    sharedStates,
  } as {
    messageQueue: Message[];
    getRenderRequestState: "ready" | "triggered" | "pause" | "in_progress";
    getRenderRequest: null;
    sharedStates: Record<string, Record<string, unknown>>;
    sendMessage: (message: Message) => void;
  };

  Object.defineProperty(transport, "sendMessage", {
    configurable: true,
    enumerable: true,
    get: () => sender.sendMessage,
    set: (nextSendMessage: typeof sender.sendMessage) => {
      sender.sendMessage = nextSendMessage;
    },
  });

  return { sender, transport };
}

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

function createHarness(options: {
  reactiveSharedState?: boolean;
  onLayer1Message?: (message: unknown) => void;
} = {}) {
  const syncCalls: string[] = [];
  const guiConnectedStates: boolean[] = [];
  const appConnectionStates: boolean[] = [];
  const appConnectionDetails: unknown[] = [];
  const loggerWarnings: string[] = [];
  const loggerErrors: string[] = [];
  const loggerLogs: string[] = [];
  const protocolResets: string[] = [];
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
    const sharedStateStore = options.reactiveSharedState
      ? createSharedStateStore()
      : null;
    if (sharedStateStore !== null) {
      sharedStateStore.actions.setSnapshot("preserved", { value: "keep" });
    }
    const sharedStates = (sharedStateStore?.state ?? {
      preserved: { value: "keep" },
    }) as Record<string, Record<string, unknown>>;
    const { sender, transport } = createSenderAndTransport(sharedStates);
    const mutable = {
      sender,
      transport,
      interaction: {
        scenePointerInfo: {
          enabled: false as
            | false
            | "click"
            | "double_click"
            | "right_click"
            | "rect-select"
            | "polygon-select"
            | "paint-select",
          dragStart: [0, 0] as [number, number],
          dragEnd: [0, 0] as [number, number],
          isDragging: false,
          polygonVertices: [] as [number, number][],
          polygonMode: "discrete" as "discrete" | "continuous",
          paintPath: [] as [number, number][],
          paintBrushSize: 20,
          paintBrushColor: "#228be6",
          canClose: false,
          currentMousePos: null as [number, number] | null,
        },
      },
      viewport: {
        canvas2d: null as HTMLCanvasElement | null,
        cameraControl: null,
      },
    };

    attachWebsocketProducer({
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
        guiConnectedStates.push(connected);
      },
      setShareUrl: () => {},
      setUploadsInProgress: () => {},
      resetProtocolState: () => {
        protocolResets.push("reset");
      },
      clearSharedStates: () => {
        if (sharedStateStore !== null) {
          sharedStateStore.actions.clear();
          return;
        }
        for (const key of Object.keys(mutable.transport.sharedStates)) {
          delete mutable.transport.sharedStates[key];
        }
      },
      sender: mutable.sender,
      onLayer1Message: options.onLayer1Message,
      setLayer1Transport: (send) => {
        layer1Transport = send;
      },
      transport: mutable.transport,
      scenePointerInfo: mutable.interaction.scenePointerInfo,
      viewport: mutable.viewport,
      appRegistry: {
        handleConnectionChange: (connected, details) => {
          appConnectionStates.push(connected);
          appConnectionDetails.push(details);
        },
      },
      logger: {
        warn: (message) => {
          loggerWarnings.push(message);
        },
        error: (message) => {
          loggerErrors.push(message);
        },
        log: (message) => {
          loggerLogs.push(message);
        },
      },
    }, { createEffect, onCleanup });

    return { dispose, mutable, setServer, sharedStateStore };
  });

  return {
    ...root,
    syncCalls,
    guiConnectedStates,
    appConnectionStates,
    appConnectionDetails,
    loggerWarnings,
    loggerErrors,
    loggerLogs,
    protocolResets,
    workers,
    layer1Sender,
  };
}

function createTimelineReconnectHarness() {
  type MockWorker = WebsocketWorkerLike & {
    posts: WsWorkerIncoming[];
  };

  const workers: MockWorker[] = [];

  const root = createRoot((dispose: () => void) => {
    const [server] = createSignal("ws://initial");
    const timelineStore = createTimelineStore();
    const animationStore = createAnimationStore();
    const animationEditorStore = createAnimationEditorStore();
    const { sender, transport } = createSenderAndTransport(
      {} as Record<string, Record<string, unknown>>,
    );
    const mutable = {
      sender,
      transport,
      interaction: {
        scenePointerInfo: {
          enabled: false as
            | false
            | "click"
            | "double_click"
            | "right_click"
            | "rect-select"
            | "polygon-select"
            | "paint-select",
          dragStart: [0, 0] as [number, number],
          dragEnd: [0, 0] as [number, number],
          isDragging: false,
          polygonVertices: [] as [number, number][],
          polygonMode: "discrete" as "discrete" | "continuous",
          paintPath: [] as [number, number][],
          paintBrushSize: 20,
          paintBrushColor: "#228be6",
          canClose: false,
          currentMousePos: null as [number, number] | null,
        },
      },
      viewport: {
        canvas2d: null as HTMLCanvasElement | null,
        cameraControl: null,
      },
    };

    attachWebsocketProducer({
      server,
      syncSearchParamServer: () => {},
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
      setWebsocketConnected: () => {},
      setShareUrl: () => {},
      setUploadsInProgress: () => {},
      resetProtocolState: () => {
        animationStore.actions.reset();
        animationEditorStore.actions.reset();
        timelineStore.actions.reset();
      },
      clearSharedStates: () => {},
      sender: mutable.sender,
      transport: mutable.transport,
      scenePointerInfo: mutable.interaction.scenePointerInfo,
      viewport: mutable.viewport,
      appRegistry: {
        handleConnectionChange: () => {},
      },
      logger: {
        warn: () => {},
        error: () => {},
        log: () => {},
      },
    }, { createEffect, onCleanup });

    return {
      dispose,
      timelineStore,
      animationStore,
      animationEditorStore,
    };
  });

  return {
    ...root,
    workers,
  };
}

function seedTimelineReplayState(
  timelineStore: ReturnType<typeof createTimelineStore>,
) {
  const context = {
    viewer: {
      timelineStore,
    },
  } as MessageHandlerContext;

  timelineHandler.handle({
    type: "TimelineConfigMessage",
    duration: 5,
    fps: 24,
    loop: true,
    speed: 0.5,
    visible: true,
  } as never, context);
  timelineHandler.handle({
    type: "TimelinePlaybackStateMessage",
    playing: true,
    time: 2.25,
    speed: 0.5,
  } as never, context);
}

Deno.test("attachWebsocketProducer syncs URL state and reconnects on server changes", async () => {
  const harness = createHarness();

  await flushEffects();
  assertEquals(harness.syncCalls, ["ws://initial"]);
  assertEquals(harness.workers.length, 1);
  assertEquals(harness.workers[0].posts, [
    { type: "set_server", server: "ws://initial" },
  ]);

  harness.setServer("ws://next");
  await flushEffects();

  assertEquals(harness.syncCalls, ["ws://initial", "ws://next"]);
  assertEquals(harness.workers.length, 2);
  assertEquals(harness.workers[0].posts, [
    { type: "set_server", server: "ws://initial" },
    { type: "close" },
  ]);
  assertEquals(harness.workers[1].posts, [
    { type: "set_server", server: "ws://next" },
  ]);

  harness.dispose();
  assertEquals(harness.workers[1].posts, [
    { type: "set_server", server: "ws://next" },
    { type: "close" },
  ]);
});

Deno.test("attachWebsocketProducer resets protocol state only when the server will replay", async () => {
  const harness = createHarness();

  await flushEffects();
  const worker = harness.workers[0];

  worker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: true,
      broadcastGeneration: 12,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.protocolResets, ["reset"]);
  assertEquals(harness.guiConnectedStates, [true]);
  assertEquals(harness.appConnectionStates, [true]);
  assertEquals(harness.appConnectionDetails, [{
    replayBroadcast: true,
    broadcastGeneration: 12,
  }]);
  assertEquals(harness.mutable.transport.sharedStates, {});

  const outgoingMessage = { type: "ExampleMessage" } as unknown as Message;
  harness.mutable.transport.sendMessage(outgoingMessage);
  // sendMessage now encodes to msgpack on main thread and sends raw bytes.
  assertEquals(worker.posts.length, 2);
  assertEquals(worker.posts[0], {
    type: "set_server",
    server: "ws://initial",
  });
  assertEquals(worker.posts[1].type, "send_bytes");
  // Verify the bytes are a Uint8Array (msgpack-encoded).
  assertEquals(worker.posts[1].bytes instanceof Uint8Array, true);

  const incomingBatch = [
    { type: "BatchedMessage" } as unknown as Message,
  ];
  worker.onmessage?.({
    data: { type: "message_batch", messages: incomingBatch },
  } as MessageEvent<WsWorkerOutgoing>);
  assertEquals(harness.mutable.transport.messageQueue, incomingBatch);

  worker.onmessage?.({
    data: {
      type: "closed",
      versionMismatch: true,
      closeReason: "Version mismatch",
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.protocolResets, ["reset"]);
  assertEquals(harness.guiConnectedStates, [true, false]);
  assertEquals(harness.appConnectionStates, [true, false]);
  assertEquals(harness.appConnectionDetails, [
    {
      replayBroadcast: true,
      broadcastGeneration: 12,
    },
    { preserveServerState: true },
  ]);
  assertEquals(harness.loggerErrors, [
    "[Connection rejected] Version mismatch",
  ]);

  const droppedMessage = { type: "DroppedMessage" } as unknown as Message;
  harness.mutable.transport.sendMessage(droppedMessage);
  assertEquals(harness.loggerWarnings, [
    "Websocket not connected, dropping: DroppedMessage",
  ]);

  harness.dispose();
  assertEquals(harness.protocolResets, ["reset", "reset"]);
  assertEquals(harness.guiConnectedStates, [true, false, false]);
});

Deno.test("attachWebsocketProducer preserves protocol and shared state on replay-skip reconnect", async () => {
  const harness = createHarness();

  await flushEffects();
  const worker = harness.workers[0];

  worker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: false,
      broadcastGeneration: 42,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.protocolResets, []);
  assertEquals(harness.mutable.transport.sharedStates, {
    preserved: { value: "keep" },
  });
  assertEquals(harness.guiConnectedStates, [true]);
  assertEquals(harness.appConnectionStates, [true]);
  assertEquals(harness.appConnectionDetails, [{
    replayBroadcast: false,
    broadcastGeneration: 42,
  }]);

  harness.dispose();
});

Deno.test("attachWebsocketProducer dispatches mixed Layer 1 batches immediately and keeps Layer 2 order", async () => {
  const dispatched: unknown[] = [];
  const harness = createHarness({
    onLayer1Message: (message) => dispatched.push(message),
  });
  try {
    await flushEffects();
    const before = { type: "BeforeMessage" } as unknown as Message;
    const after = { type: "AfterMessage" } as unknown as Message;
    const layout = { type: "LayoutSnapshotMessage", snapshot: "{}" } as const;
    const theme = {
      type: "ThemeTokensMessage",
      theme: { colors: {} },
    } as const;
    harness.workers[0].onmessage?.({
      data: { type: "message_batch", messages: [before, layout, theme, after] },
    } as MessageEvent<WsWorkerOutgoing>);
    assertEquals(dispatched, [layout, theme]);
    assertEquals(harness.mutable.transport.messageQueue, [before, after]);
  } finally {
    harness.dispose();
  }
});

Deno.test("Layer 1 outbound bytes omit undefined context values and preserve document number types", async () => {
  const harness = createHarness();
  try {
    await flushEffects();
    const worker = harness.workers[0];
    worker.onmessage?.({
      data: {
        type: "connected",
        replayBroadcast: true,
        broadcastGeneration: 1,
      },
    } as MessageEvent<WsWorkerOutgoing>);
    harness.layer1Sender.invokeAction("edit.undo", {
      view: "scene.tree",
      scope: undefined,
    });
    harness.layer1Sender.invokeOperator("doc.setProperty", {
      id: "camera",
      property: "lens",
      value: 35,
    });
    harness.layer1Sender.invokeOperator("doc.setProperty", {
      id: "camera",
      property: "time",
      value: { $type: "time", flicks: 5 },
    });
    const bytes = worker.posts.flatMap((message: WsWorkerIncoming) =>
      message.type === "send_bytes" ? [message.bytes] : []
    );
    assertEquals(decode(bytes[0]), {
      type: "WorkbenchActionInvokeMessage",
      id: "edit.undo",
      context: { view: "scene.tree" },
    });
    assertEquals(decode(bytes[1]), {
      type: "WorkbenchOperatorInvokeMessage",
      id: "doc.setProperty",
      params: { id: "camera", property: "lens", value: 35 },
    });
    assertEquals(bytes[1].at(-9), 0xcb); // float64 tag
    assertEquals(bytes[2].at(-1), 5); // positive fixint
    worker.onmessage?.(
      { data: { type: "closed" } } as MessageEvent<WsWorkerOutgoing>,
    );
    harness.layer1Sender.undoRedo("redo");
    assertEquals(worker.posts.length, 4);
  } finally {
    harness.dispose();
  }
});

Deno.test("attachWebsocketProducer clears shared scene pointer drag state on connect", async () => {
  const harness = createHarness();

  await flushEffects();
  const worker = harness.workers[0];
  const pointerInfo = harness.mutable.interaction.scenePointerInfo;

  pointerInfo.enabled = "rect-select";
  pointerInfo.dragStart = [12, 34];
  pointerInfo.dragEnd = [56, 78];
  pointerInfo.isDragging = true;
  pointerInfo.polygonVertices = [[1, 2]];
  pointerInfo.paintPath = [[3, 4]];
  pointerInfo.canClose = true;
  pointerInfo.currentMousePos = [9, 10];

  worker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: false,
      broadcastGeneration: 7,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(pointerInfo.enabled, false);
  assertEquals(pointerInfo.dragStart, [0, 0]);
  assertEquals(pointerInfo.dragEnd, [0, 0]);
  assertEquals(pointerInfo.isDragging, false);
  assertEquals(pointerInfo.polygonVertices, []);
  assertEquals(pointerInfo.paintPath, []);
  assertEquals(pointerInfo.canClose, false);
  assertEquals(pointerInfo.currentMousePos, null);

  harness.dispose();
});

Deno.test("attachWebsocketProducer clears and preserves the reactive shared-state store across replay and replay-skip reconnects", async () => {
  const harness = createHarness({ reactiveSharedState: true });

  await flushEffects();
  const firstWorker = harness.workers[0];
  assertEquals(harness.sharedStateStore!.state, {
    preserved: { value: "keep" },
  });

  firstWorker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: true,
      broadcastGeneration: 12,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.sharedStateStore!.state, {});

  harness.sharedStateStore!.actions.setSnapshot("preserved", { value: "keep" });
  harness.setServer("ws://next");
  await flushEffects();

  const secondWorker = harness.workers[1];
  secondWorker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: false,
      broadcastGeneration: 42,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.sharedStateStore!.state, {
    preserved: { value: "keep" },
  });

  harness.dispose();
});

Deno.test("attachWebsocketProducer ignores stale events from a replaced worker", async () => {
  const harness = createHarness();

  await flushEffects();
  const oldWorker = harness.workers[0];
  const oldHandler = oldWorker.onmessage;

  oldHandler?.({
    data: {
      type: "connected",
      replayBroadcast: false,
      broadcastGeneration: 1,
    },
  } as MessageEvent<WsWorkerOutgoing>);
  assertEquals(harness.guiConnectedStates, [true]);

  harness.setServer("ws://next");
  await flushEffects();

  const newWorker = harness.workers[1];
  newWorker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: false,
      broadcastGeneration: 2,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  const guiStatesBeforeStaleEvents = [...harness.guiConnectedStates];
  const appStatesBeforeStaleEvents = [...harness.appConnectionStates];
  assertEquals(oldWorker.onmessage, null);

  oldHandler?.({
    data: {
      type: "closed",
      closeReason: "stale close",
    },
  } as MessageEvent<WsWorkerOutgoing>);
  oldHandler?.({
    data: {
      type: "message_batch",
      messages: [{ type: "StaleMessage" } as unknown as Message],
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.guiConnectedStates, guiStatesBeforeStaleEvents);
  assertEquals(harness.appConnectionStates, appStatesBeforeStaleEvents);
  assertEquals(harness.mutable.transport.messageQueue, []);

  harness.dispose();
});

Deno.test("attachWebsocketProducer replay reconnect resets legacy timeline state", async () => {
  const harness = createTimelineReconnectHarness();

  await flushEffects();
  seedTimelineReplayState(harness.timelineStore);
  const worker = harness.workers[0];

  assertEquals(harness.timelineStore.state.configured, true);
  assertEquals(harness.timelineStore.state.config.duration, 5);
  assertEquals(harness.timelineStore.state.playback.playing, true);
  assertEquals(harness.timelineStore.state.playback.serverTime, 2.25);
  assertEquals(harness.timelineStore.state.playback.serverSpeed, 0.5);

  worker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: true,
      broadcastGeneration: 11,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.timelineStore.state.configured, false);
  assertEquals(harness.timelineStore.state.config.duration, 0);
  assertEquals(harness.timelineStore.state.config.fps, 30);
  assertEquals(harness.timelineStore.state.config.loop, false);
  assertEquals(harness.timelineStore.state.config.speed, 1);
  assertEquals(harness.timelineStore.state.config.visible, true);
  assertEquals(harness.timelineStore.state.playback.playing, false);
  assertEquals(harness.timelineStore.state.playback.serverTime, 0);
  assertEquals(harness.timelineStore.state.playback.serverSpeed, 1);
  assertEquals(harness.timelineStore.state.playback.receiptTimestamp, 0);

  harness.dispose();
});

Deno.test("attachWebsocketProducer replay-skip reconnect preserves legacy timeline state", async () => {
  const harness = createTimelineReconnectHarness();

  await flushEffects();
  seedTimelineReplayState(harness.timelineStore);
  const worker = harness.workers[0];

  worker.onmessage?.({
    data: {
      type: "connected",
      replayBroadcast: false,
      broadcastGeneration: 12,
    },
  } as MessageEvent<WsWorkerOutgoing>);

  assertEquals(harness.timelineStore.state.configured, true);
  assertEquals(harness.timelineStore.state.config.duration, 5);
  assertEquals(harness.timelineStore.state.config.fps, 24);
  assertEquals(harness.timelineStore.state.config.loop, true);
  assertEquals(harness.timelineStore.state.config.speed, 0.5);
  assertEquals(harness.timelineStore.state.config.visible, true);
  assertEquals(harness.timelineStore.state.playback.playing, true);
  assertEquals(harness.timelineStore.state.playback.serverTime, 2.25);
  assertEquals(harness.timelineStore.state.playback.serverSpeed, 0.5);

  harness.dispose();
});
