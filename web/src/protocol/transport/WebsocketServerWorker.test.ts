import {
    assertEquals,
    assertExists,
    assertStringIncludes,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { encode } from "@msgpack/msgpack";

import { WEBSOCKET_PROTOCOL } from "../version.ts";

import {
    __TRANSFERABLE_TOP_LEVEL_KEYS_FOR_TESTING,
    collectArrayBuffers,
    getWorkerRuntimeDeps,
    getWorkerScope,
    registerWebsocketServerWorker,
} from "./WebsocketServerWorker.ts";
import type {
    WsWorkerIncoming,
    WsWorkerOutgoing,
} from "./websocketWorkerTypes.ts";

type SerializedStruct = {
  messages: Array<{ type: string }>;
  timestampSec: number;
  broadcastGeneration?: number;
  replayBroadcast?: boolean;
};

type OutgoingPost = {
  data: WsWorkerOutgoing;
  transfer?: Transferable[];
};

type MessageBatchPost = Extract<WsWorkerOutgoing, { type: "message_batch" }>;

type MockTimer = {
  id: number;
  delay: number;
  callback: () => void;
};

class MockWebSocket {
  static readonly CONNECTING = 0;
  static readonly OPEN = 1;
  static readonly CLOSING = 2;
  static readonly CLOSED = 3;

  static instances: MockWebSocket[] = [];

  readonly url: string;
  readonly protocols: string[];
  readyState = MockWebSocket.CONNECTING;
  onopen: ((event: Event) => void) | null = null;
  onclose: ((event: CloseEvent) => void) | null = null;
  onmessage: ((event: MessageEvent) => void | Promise<void>) | null = null;
  sent: Array<string | ArrayBufferLike | Blob | ArrayBufferView> = [];
  throwOnSend: Error | null = null;

  constructor(url: string, protocols: string[]) {
    this.url = url;
    this.protocols = protocols;
    MockWebSocket.instances.push(this);
  }

  open() {
    this.readyState = MockWebSocket.OPEN;
    this.onopen?.({} as Event);
  }

  close() {
    this.readyState = MockWebSocket.CLOSED;
  }

  send(data: string | ArrayBufferLike | Blob | ArrayBufferView) {
    if (this.throwOnSend !== null) {
      throw this.throwOnSend;
    }
    this.sent.push(data);
  }

  async receive(packet: SerializedStruct) {
    const bytes = encode(packet);
    const encoded = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    await this.onmessage?.({
      data: {
        arrayBuffer: () =>
          Promise.resolve(
            encoded.buffer.slice(
              encoded.byteOffset,
              encoded.byteOffset + encoded.byteLength,
            ),
          ),
      },
    } as MessageEvent);
  }
}

function makeTestMessage(type: string): { type: string } {
  return { type };
}

function getOutgoingBatchTypes(outgoing: OutgoingPost[]) {
  return outgoing
    .map((entry) => entry.data)
    .filter((data): data is MessageBatchPost => data.type === "message_batch")
    .map((data) => (data.messages[0] as { type?: string } | undefined)?.type);
}

async function withWorkerHarness(
  callback: (harness: {
    dispatch: (data: WsWorkerIncoming) => void;
    errors: string[];
    logs: string[];
    outgoing: OutgoingPost[];
    pendingTimers: () => number;
    queueNow: (...values: number[]) => void;
    runNextTimer: () => void;
    sockets: () => MockWebSocket[];
  }) => void | Promise<void>,
) {
  const outgoing: OutgoingPost[] = [];
  const errors: string[] = [];
  const logs: string[] = [];
  let nextTimerId = 1;
  let currentNow = 0;
  const nowQueue: number[] = [];
  const timers = new Map<number, MockTimer>();

  const mockSelf = {
    location: { href: "https://workbench.test/client" },
    onmessage: null as ((event: MessageEvent<WsWorkerIncoming>) => void) | null,
    postMessage(data: WsWorkerOutgoing, transfer?: Transferable[]) {
      outgoing.push({ data, transfer });
    },
    close() {},
  };

  const runtimeDeps = {
    WebSocketImpl: MockWebSocket,
    clearTimeoutFn: ((id: number) => {
      timers.delete(id);
    }) as typeof clearTimeout,
    now: () => {
      const nextNow = nowQueue.shift();
      if (nextNow !== undefined) {
        currentNow = nextNow;
      }
      return currentNow;
    },
    requestAnimationFrameFn: ((callback: FrameRequestCallback) => {
      callback(0);
      return 1;
    }) as typeof requestAnimationFrame,
    setTimeoutFn: ((callback: () => void, delay = 0) => {
      const id = nextTimerId++;
      timers.set(id, { id, delay, callback });
      return id;
    }) as typeof setTimeout,
  };

  const originalConsoleError = console.error;
  const originalConsoleLog = console.log;
  const originalConsoleWarn = console.warn;
  console.error = (...args: unknown[]) => {
    errors.push(args.map(String).join(" "));
  };
  console.log = (...args: unknown[]) => {
    logs.push(args.map(String).join(" "));
  };
  console.warn = () => {};

  MockWebSocket.instances = [];
  registerWebsocketServerWorker(mockSelf, runtimeDeps);

  try {
    await callback({
      dispatch: (data) => {
        mockSelf.onmessage?.({ data } as MessageEvent<WsWorkerIncoming>);
      },
      errors,
      logs,
      outgoing,
      pendingTimers: () => timers.size,
      queueNow: (...values) => {
        nowQueue.push(...values);
      },
      runNextTimer: () => {
        const nextTimer = Array.from(timers.values()).sort((a, b) =>
          a.delay === b.delay ? a.id - b.id : a.delay - b.delay
        )[0];
        if (!nextTimer) {
          throw new Error("No pending timers");
        }
        timers.delete(nextTimer.id);
        nextTimer.callback();
      },
      sockets: () => [...MockWebSocket.instances],
    });
  } finally {
    console.error = originalConsoleError;
    console.log = originalConsoleLog;
    console.warn = originalConsoleWarn;
  }
}

Deno.test("worker offers the bridge protocol and stops on a protocol error", async () => {
  await withWorkerHarness(({ dispatch, logs, outgoing, pendingTimers, sockets }) => {
    dispatch({ type: "set_server", server: "ws://bridge.test?token=example" });
    const socket = sockets()[0];
    assertEquals(new URL(socket.url).searchParams.get("token"), "example");
    assertEquals(socket.protocols, [WEBSOCKET_PROTOCOL]);
    socket.open();
    socket.onclose?.({ code: 1002, reason: "Invalid frame" } as CloseEvent);
    assertEquals(outgoing.at(-1)?.data, {
      type: "closed",
      closeCode: 1002,
      closeReason: "Invalid frame",
    });
    assertEquals(logs.some((line) => line.includes("token=example")), false);
    assertEquals(pendingTimers(), 0);
  });
});

Deno.test("worker retries network drops but not a later rejected connection", async () => {
  await withWorkerHarness(({ dispatch, pendingTimers, runNextTimer, sockets }) => {
    dispatch({ type: "set_server", server: "ws://first" });
    sockets()[0].onclose?.({ code: 1006, reason: "" } as CloseEvent);
    assertEquals(pendingTimers(), 1);
    runNextTimer();
    const retry = sockets()[1];
    assertEquals(retry.url, "ws://first/");
    retry.onclose?.({ code: 1006, reason: "" } as CloseEvent);
    assertEquals(pendingTimers(), 1);

    dispatch({ type: "set_server", server: "ws://second" });
    sockets()[2].onclose?.({ code: 1002, reason: "" } as CloseEvent);
    assertEquals(pendingTimers(), 0);
    assertEquals(sockets().length, 3);
  });
});

Deno.test("resume drops a direct dialog but keeps a shared one", async () => {
  await withWorkerHarness(async ({ dispatch, sockets, outgoing, runNextTimer }) => {
    dispatch({ type: "set_server", server: "ws://bridge.test" });
    const owner = sockets()[0];
    owner.open();
    const dialog = { type: "DialogStateMessage", id: "confirm", revision: 1, open: true };
    await owner.receive({
      messages: [makeTestMessage("ThemeTokensMessage")],
      timestampSec: 1,
      replayBroadcast: true,
      broadcastGeneration: 4,
    });
    await owner.receive({ messages: [dialog], timestampSec: 1, broadcastGeneration: 4 });
    await owner.receive({
      messages: [makeTestMessage("DocumentPatchMessage")],
      timestampSec: 1,
      broadcastGeneration: 5,
    });
    owner.onclose?.({ code: 1006, reason: "" } as CloseEvent);
    assertEquals(outgoing.at(-2)?.data, {
      type: "message_batch",
      messages: [{ ...dialog, open: false }],
    });
    runNextTimer();
    const resumed = sockets()[1];
    assertEquals(new URL(resumed.url).searchParams.get("resume_broadcast_generation"), "5");
    resumed.open();
    await resumed.receive({ messages: [], timestampSec: 2, replayBroadcast: false, broadcastGeneration: 5 });
    await resumed.receive({ messages: [dialog], timestampSec: 2, broadcastGeneration: 6 });
    resumed.onclose?.({ code: 1006, reason: "" } as CloseEvent);
    assertEquals(outgoing.at(-2)?.data, { type: "message_batch", messages: [dialog] });
  });
});

Deno.test(
  "worker ignores stale delayed batches after reconnect and preserves resume generation",
  async () => {
    await withWorkerHarness(async (harness) => {
      harness.dispatch({ type: "set_server", server: "ws://first" });
      const firstSocket = harness.sockets()[0];
      firstSocket.open();

      harness.queueNow(900, 900);
      await firstSocket.receive({
        messages: [],
        timestampSec: 0.9,
        replayBroadcast: true,
        broadcastGeneration: 10,
      });

      harness.queueNow(1000, 1000);
      await firstSocket.receive({
        messages: [makeTestMessage("FirstBatch")],
        timestampSec: 1.0,
        broadcastGeneration: 11,
      });

      harness.queueNow(1001, 1001);
      await firstSocket.receive({
        messages: [makeTestMessage("StaleBatch")],
        timestampSec: 1.01,
        broadcastGeneration: 12,
      });

      assertEquals(getOutgoingBatchTypes(harness.outgoing), ["FirstBatch"]);
      assertEquals(harness.pendingTimers(), 1);

      harness.dispatch({ type: "set_server", server: "ws://second" });
      const secondSocket = harness.sockets()[1];
      secondSocket.open();
      assertEquals(harness.pendingTimers(), 0);

      assertEquals(
        new URL(secondSocket.url).searchParams.get(
          "resume_broadcast_generation",
        ),
        "11",
      );

      harness.queueNow(2000, 2000);
      await secondSocket.receive({
        messages: [makeTestMessage("FreshBatch")],
        timestampSec: 2.0,
        broadcastGeneration: 20,
      });

      assertEquals(getOutgoingBatchTypes(harness.outgoing), [
        "FirstBatch",
        "FreshBatch",
      ]);

      harness.dispatch({ type: "set_server", server: "ws://third" });
      const thirdSocket = harness.sockets()[2];
      assertEquals(
        new URL(thirdSocket.url).searchParams.get(
          "resume_broadcast_generation",
        ),
        "20",
      );
    });
  },
);

Deno.test(
  "worker only advances the resume token after applied metadata or batches",
  async () => {
    await withWorkerHarness(async (harness) => {
      harness.dispatch({ type: "set_server", server: "ws://first" });
      const firstSocket = harness.sockets()[0];
      firstSocket.open();

      harness.queueNow(900, 900);
      await firstSocket.receive({
        messages: [],
        timestampSec: 0.9,
        replayBroadcast: true,
        broadcastGeneration: 10,
      });

      harness.dispatch({ type: "set_server", server: "ws://second" });
      const secondSocket = harness.sockets()[1];
      assertEquals(
        new URL(secondSocket.url).searchParams.get(
          "resume_broadcast_generation",
        ),
        null,
      );
      secondSocket.open();

      harness.queueNow(1900, 1900);
      await secondSocket.receive({
        messages: [],
        timestampSec: 1.9,
        replayBroadcast: false,
        broadcastGeneration: 20,
      });

      harness.dispatch({ type: "set_server", server: "ws://third" });
      const thirdSocket = harness.sockets()[2];
      assertEquals(
        new URL(thirdSocket.url).searchParams.get(
          "resume_broadcast_generation",
        ),
        "20",
      );
    });
  },
);

Deno.test("worker catches `send_bytes` websocket send failures", async () => {
  await withWorkerHarness((harness) => {
    harness.dispatch({ type: "set_server", server: "ws://send-bytes" });
    const socket = harness.sockets()[0];
    socket.open();
    socket.throwOnSend = new Error("send failed");

    harness.dispatch({
      type: "send_bytes",
      bytes: new Uint8Array([1, 2, 3]),
    });

    assertEquals(socket.sent.length, 0);
    assertEquals(harness.errors.length, 1);
    assertStringIncludes(
      harness.errors[0],
      "[WebsocketWorker] ws.send failed; dropping pre-serialized message:",
    );
    assertStringIncludes(harness.errors[0], "Error: send failed");
  });
});

Deno.test(
  "collectArrayBuffers descends only into known top-level binary slots (R2-W7.11)",
  () => {
    // Build a heterogeneous batch covering every legitimate top-level
    // slot plus a "decoy" payload parked under a key the bounded walk
    // is explicitly NOT supposed to visit.
    const propsBuffer = new Float32Array([1, 2, 3]).buffer;
    const boneIndices = new Uint32Array([0, 1, 2]);
    const boneWxyzs = new Float32Array([0, 0, 0, 1]);
    const bonePositions = new Float32Array([4, 5, 6]);
    const filePartContent = new Uint8Array([10, 11, 12]);
    const renderResponsePayload = new Uint8Array([99]);
    const bgRgb = new Uint8Array([1, 1, 1]);
    const bgDepth = new Uint8Array([2, 2]);
    const imageData = new Uint8Array([3, 3, 3]);
    const decoyBuffer = new Uint8Array([99]).buffer;
    const visitedTopLevelKey = new Uint8Array([4, 4]);
    const livePixels = new Uint8Array([7, 9, 128, 255]);
    const configPixels = new Uint8Array([0, 0, 255, 64]);
    const panelRgb = new Uint8Array([1, 2, 3]);
    const configRgb = new Uint8Array([3, 2, 1]);

    const sceneMessage = {
      type: "PointCloudMessage",
      name: "/cloud",
      scene_id: "main",
      props: {
        points: new Uint8Array(propsBuffer),
        colors: new Uint8Array([255, 255, 255]),
        point_size: 0.1,
      },
    };
    const boneMessage = {
      type: "SetBonePosesMessage",
      name: "/skin",
      scene_id: "",
      bone_indices: boneIndices,
      wxyzs: boneWxyzs,
      positions: bonePositions,
    };
    const fileTransferPart = {
      type: "FileTransferPart",
      transfer_uuid: "x",
      part_index: 0,
      content: filePartContent,
    };
    const renderResponse = {
      type: "GetRenderResponseMessage",
      payload: renderResponsePayload,
    };
    const backgroundImage = {
      type: "BackgroundImageMessage",
      rgb_data: bgRgb,
      depth_data: bgDepth,
    };
    const imageViewerShow = {
      type: "ImageViewerShowMessage",
      viewer_uuid: "v",
      image_uuid: "i",
      _data: imageData,
    };
    const decoyMessage = {
      type: "PingMessage",
      // Same payload shape as a real binary field, but parked under
      // top-level keys that aren't in the schema list. The bounded
      // walk skips these — that is the load-bearing property here.
      extras: { payload: new Uint8Array(decoyBuffer) },
      arbitrary: { content: visitedTopLevelKey },
    };

    const buffers = collectArrayBuffers(
      [
        sceneMessage,
        boneMessage,
        fileTransferPart,
        renderResponse,
        backgroundImage,
        imageViewerShow,
        {
          type: "CollectionSnapshotMessage",
          snapshot: {
            rows: [{ extra: decoyBuffer }],
            gallery: { thumbnails: [{ rgba: livePixels }] },
          },
        },
        {
          type: "PropertyPanelMessage",
          fields: [
            { kind: "ImagePreview", image: { rgb: panelRgb } },
            { kind: "Text", value: { unrelated: decoyBuffer } },
          ],
        },
        {
          type: "WorkbenchConfigMessage",
          config: { views: {
            assets: { collection: { gallery: { thumbnails: [{ rgba: configPixels }] } } },
            panel: { fields: [{ kind: "ImagePreview", image: { rgb: configRgb } }] },
          } },
        },
        decoyMessage,
      ],
      new Set(),
    );

    // All buffers parked under recognized top-level keys are collected.
    assertEquals(buffers.has(propsBuffer), true);
    assertEquals(buffers.has(boneIndices.buffer), true);
    assertEquals(buffers.has(boneWxyzs.buffer), true);
    assertEquals(buffers.has(bonePositions.buffer), true);
    assertEquals(buffers.has(filePartContent.buffer), true);
    assertEquals(buffers.has(renderResponsePayload.buffer), true);
    assertEquals(buffers.has(bgRgb.buffer), true);
    assertEquals(buffers.has(bgDepth.buffer), true);
    assertEquals(buffers.has(imageData.buffer), true);
    assertEquals(buffers.has(livePixels.buffer), true);
    assertEquals(buffers.has(configPixels.buffer), true);
    assertEquals(buffers.has(panelRgb.buffer), true);
    assertEquals(buffers.has(configRgb.buffer), true);

    // Buffers parked under unlisted top-level keys are NOT collected.
    // Failing this assertion would mean the bounded walk regressed
    // back into a deep-walk over every property.
    assertEquals(buffers.has(decoyBuffer), false);
    assertEquals(buffers.has(visitedTopLevelKey.buffer), false);
  },
);

Deno.test(
  "TRANSFERABLE_TOP_LEVEL_KEYS list is locked against accidental expansion (R2-W7.11)",
  () => {
    // Lock the contract: adding a new key requires updating this list
    // alongside `_message_defs/` so a one-time codebase scan stays
    // consistent with the worker's bounded walk.
    assertEquals(
      [...__TRANSFERABLE_TOP_LEVEL_KEYS_FOR_TESTING].sort(),
      [
        "_data",
        "bone_indices",
        "content",
        "depth_data",
        "payload",
        "positions",
        "props",
        "rgb_data",
        "wxyzs",
      ],
    );
  },
);

Deno.test("getWorkerScope binds postMessage to the worker global", () => {
  const posted: OutgoingPost[] = [];
  const workerGlobal = {
    close() {},
    importScripts() {},
    location: { href: "https://workbench.test/client" },
    onmessage: null as ((event: MessageEvent<WsWorkerIncoming>) => void) | null,
    postMessage(
      this: typeof workerGlobal,
      data: WsWorkerOutgoing,
      transfer?: Transferable[],
    ) {
      if (this !== workerGlobal) {
        throw new TypeError("Illegal invocation");
      }
      posted.push({ data, transfer });
    },
  } as unknown as typeof globalThis;

  const scope = getWorkerScope(workerGlobal);
  assertExists(scope);

  scope.postMessage({ type: "closed" });
  assertEquals(posted, [{ data: { type: "closed" }, transfer: undefined }]);
});

Deno.test("getWorkerRuntimeDeps binds timer functions to the worker global", () => {
  const timerCalls: number[] = [];
  const clearedTimers: number[] = [];
  const animationFrames: number[] = [];
  let timeoutCallbackCount = 0;

  class FakeWebSocket extends MockWebSocket {}

  const workerGlobal = {
    WebSocket: FakeWebSocket,
    clearTimeout(this: object, timer: number) {
      if (this !== workerGlobal) {
        throw new TypeError("Illegal invocation");
      }
      clearedTimers.push(timer);
    },
    performance: {
      now() {
        return 42;
      },
    },
    requestAnimationFrame(this: object, callback: FrameRequestCallback) {
      if (this !== workerGlobal) {
        throw new TypeError("Illegal invocation");
      }
      animationFrames.push(123);
      callback(123);
      return 1;
    },
    setTimeout(this: object, callback: () => void, delay = 0) {
      if (this !== workerGlobal) {
        throw new TypeError("Illegal invocation");
      }
      timerCalls.push(delay);
      timeoutCallbackCount += 1;
      callback();
      return 7 as ReturnType<typeof setTimeout>;
    },
  } as unknown as typeof globalThis;

  const runtimeDeps = getWorkerRuntimeDeps(workerGlobal);
  assertExists(runtimeDeps);

  let frameTimestamp = 0;
  runtimeDeps.requestAnimationFrameFn((timestamp) => {
    frameTimestamp = timestamp;
  });
  runtimeDeps.setTimeoutFn(() => {}, 25);
  runtimeDeps.clearTimeoutFn(9 as ReturnType<typeof setTimeout>);

  assertEquals(runtimeDeps.WebSocketImpl, FakeWebSocket);
  assertEquals(runtimeDeps.now(), 42);
  assertEquals(frameTimestamp, 123);
  assertEquals(animationFrames, [123]);
  assertEquals(timerCalls, [25]);
  assertEquals(timeoutCallbackCount, 1);
  assertEquals(clearedTimers, [9]);
});

Deno.test("worker propagates sessionId to resume_session_id and recovers from corrupt binary frame", async () => {
  await withWorkerHarness(async (harness) => {
    harness.dispatch({ type: "set_server", server: "ws://session" });
    const first = harness.sockets()[0];
    first.open();

    harness.queueNow(100, 100);
    await first.receive({
      messages: [makeTestMessage("Hello")],
      timestampSec: 0.1,
      replayBroadcast: true,
      broadcastGeneration: 5,
      sessionId: "abc123session",
    } as never);

    // Deliver corrupt frame that rejects arrayBuffer() — must not deadlock orderLock.
    await first.onmessage?.({
      data: {
        arrayBuffer: () => Promise.reject(new Error("corrupt frame")),
      },
    } as unknown as MessageEvent);

    harness.queueNow(200, 200);
    await first.receive({
      messages: [makeTestMessage("Recovered")],
      timestampSec: 0.2,
      broadcastGeneration: 6,
      sessionId: "abc123session",
    } as never);
    assertEquals(getOutgoingBatchTypes(harness.outgoing), ["Hello", "Recovered"]);

    harness.dispatch({ type: "set_server", server: "ws://session-reconnected" });
    const second = harness.sockets()[1];
    const url = new URL(second.url);
    assertEquals(url.searchParams.get("resume_broadcast_generation"), "6");
    assertEquals(url.searchParams.get("resume_session_id"), "abc123session");
  });
});

Deno.test("worker cancels deferred send and lock timeout timers cleanly on reconnect", async () => {
  await withWorkerHarness(async (harness) => {
    harness.dispatch({ type: "set_server", server: "ws://first" });
    const firstSocket = harness.sockets()[0];
    firstSocket.open();

    harness.queueNow(900, 900);
    await firstSocket.receive({
      messages: [makeTestMessage("First")],
      timestampSec: 0.9,
      broadcastGeneration: 1,
    });

    harness.queueNow(901, 901);
    await firstSocket.receive({
      messages: [makeTestMessage("Delayed")],
      timestampSec: 0.92,
      broadcastGeneration: 2,
    });

    // Second frame arrives while "Delayed" holds the order lock with a deferred timer.
    const queuedPromise = firstSocket.receive({
      messages: [makeTestMessage("Queued")],
      timestampSec: 0.93,
      broadcastGeneration: 3,
    });
    assertEquals(harness.pendingTimers(), 2);

    harness.dispatch({ type: "set_server", server: "ws://second" });
    const secondSocket = harness.sockets()[1];
    secondSocket.open();
    await queuedPromise;

    assertEquals(harness.pendingTimers(), 0);
    assertEquals(getOutgoingBatchTypes(harness.outgoing), ["First"]);
  });
});

Deno.test("worker closes socket and drops timed-out frame when order lock times out", async () => {
  await withWorkerHarness(async (harness) => {
    harness.dispatch({ type: "set_server", server: "ws://timeout" });
    const socket = harness.sockets()[0];
    socket.open();

    const wedgedPromise = socket.onmessage?.({
      data: {
        arrayBuffer: () => new Promise<ArrayBuffer>(() => {}),
      },
    } as unknown as MessageEvent);

    const secondFramePromise = socket.receive({
      messages: [makeTestMessage("ShouldNotEmitOutOfOrder")],
      timestampSec: 1.0,
      broadcastGeneration: 1,
    });

    // 1 timer: the 10s orderLock wait timer for the second frame.
    assertEquals(harness.pendingTimers(), 1);
    harness.runNextTimer();
    await secondFramePromise;

    assertEquals(socket.readyState, MockWebSocket.CLOSED);
    assertEquals(getOutgoingBatchTypes(harness.outgoing), []);
    void wedgedPromise;
  });
});
