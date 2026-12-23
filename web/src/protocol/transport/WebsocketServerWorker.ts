import { decode } from "@msgpack/msgpack";
import { COLLECTION_THUMBNAIL_LIMIT } from "../generated/contracts.ts";
import { record as isRecord } from "../record.ts";
import { WEBSOCKET_PROTOCOL } from "../version.ts";
import type {
    WsWorkerIncoming,
    WsWorkerOutgoing,
} from "./websocketWorkerTypes.ts";

type WorkerScope = {
  close: () => void;
  location?: { href?: string };
  onmessage: ((event: MessageEvent<WsWorkerIncoming>) => void) | null;
  postMessage: (data: WsWorkerOutgoing, transfer?: Transferable[]) => void;
};

type WebSocketLike = {
  binaryType?: BinaryType;
  close: () => void;
  onclose: ((event: CloseEvent) => void) | null;
  onmessage: ((event: MessageEvent) => void | Promise<void>) | null;
  onopen: ((event: Event) => void) | null;
  readyState: number;
  send: (data: string | ArrayBufferLike | Blob | ArrayBufferView) => void;
};

type WebSocketConstructor = {
  new (url: string, protocols: string[]): WebSocketLike;
  OPEN: number;
};

type SetTimeoutFn = (
  callback: () => void,
  timeout?: number,
) => ReturnType<typeof setTimeout>;

type WorkerRuntimeDeps = {
  WebSocketImpl: WebSocketConstructor;
  clearTimeoutFn: typeof clearTimeout;
  now: () => number;
  requestAnimationFrameFn: typeof requestAnimationFrame;
  setTimeoutFn: SetTimeoutFn;
};

class AsyncOrderLock {
  #acquired = false;
  #disposed = false;
  #setTimeoutFn: SetTimeoutFn;
  #clearTimeoutFn: typeof clearTimeout;
  #waiters = new Set<{
    resolve: (acquired: boolean) => void;
    clearTimer: () => void;
  }>();

  constructor(
    setTimeoutFn: SetTimeoutFn = setTimeout,
    clearTimeoutFn: typeof clearTimeout = clearTimeout,
  ) {
    this.#setTimeoutFn = setTimeoutFn;
    this.#clearTimeoutFn = clearTimeoutFn;
  }

  acquireAsync({ timeout }: { timeout?: number } = {}): Promise<boolean> {
    if (this.#disposed) {
      return Promise.resolve(false);
    }
    if (!this.#acquired) {
      this.#acquired = true;
      return Promise.resolve(true);
    }

    if (timeout === undefined) {
      return new Promise((resolve) => {
        this.#waiters.add({ resolve, clearTimer: () => {} });
      });
    }

    let timer: ReturnType<typeof setTimeout> | undefined;
    const clearTimer = () => {
      if (timer !== undefined) {
        this.#clearTimeoutFn(timer);
        timer = undefined;
      }
    };

    return new Promise<boolean>((resolve, reject) => {
      const entry = {
        resolve: (acquired: boolean) => {
          clearTimer();
          resolve(acquired);
        },
        clearTimer,
      };
      this.#waiters.add(entry);
      timer = this.#setTimeoutFn(() => {
        timer = undefined;
        if (this.#waiters.delete(entry)) {
          reject(new Error("Timed out waiting for lock"));
        }
      }, timeout);
    });
  }

  release(): void {
    if (this.#disposed) {
      return;
    }
    const next = this.#waiters.values().next();
    if (next.done) {
      this.#acquired = false;
      return;
    }

    this.#waiters.delete(next.value);
    next.value.clearTimer();
    next.value.resolve(true);
  }

  dispose(): void {
    this.#disposed = true;
    this.#acquired = false;
    for (const waiter of this.#waiters) {
      waiter.clearTimer();
      waiter.resolve(false);
    }
    this.#waiters.clear();
  }

  hasWaiters(): boolean {
    return this.#waiters.size > 0;
  }
}

/**
 * Collect every ArrayBuffer / Uint8Array buffer in `value` so it can be
 * passed in the `transfer` list of `postMessage` (zero-copy ownership
 * transfer to the main thread).
 *
 * R2-W7.11: the previous implementation deep-walked every property of
 * every message — that's O(messages * fields) per frame for a payload
 * shape where typed-array fields exclusively live inside `msg.props`
 * or a small fixed set of top-level slots. We now bound the walk to
 * that subset of top-level keys so the transfer-set collection scales
 * linearly with the *number* of messages instead of with the size of
 * every message object.
 *
 * The key list was derived from a one-time AST scan of the
 * `_message_defs/` dataclasses (see `infra/_typescript_interface_gen.py`).
 * `_data` covers `GuiImageProps`, `ImageProps`, `ImageViewerShowMessage`,
 * etc.; `rgb_data` / `depth_data` covers `BackgroundImageMessage`;
 * `bone_indices` / `wxyzs` / `positions` covers `SetBonePosesMessage`.
 *
 * Adding a new top-level binary field requires adding it here.
 * Tests in `WebsocketServerWorker.test.ts` lock the contract.
 */
const TRANSFERABLE_TOP_LEVEL_KEYS = [
  "props",
  "payload",
  "content",
  "rgb_data",
  "depth_data",
  "_data",
  "bone_indices",
  "wxyzs",
  "positions",
] as const;

function collectFromValue(value: unknown, buffers: Set<ArrayBufferLike>): void {
  if (value === null || value === undefined) return;
  if (value instanceof ArrayBuffer) {
    buffers.add(value);
    return;
  }
  if (ArrayBuffer.isView(value)) {
    buffers.add(value.buffer);
    return;
  }
  if (Array.isArray(value)) {
    for (const item of value) {
      collectFromValue(item, buffers);
    }
    return;
  }
  if (typeof value === "object") {
    for (const key in value as Record<string, unknown>) {
      if (Object.prototype.hasOwnProperty.call(value, key)) {
        collectFromValue((value as Record<string, unknown>)[key], buffers);
      }
    }
  }
}

// Do not recurse through every row of a large collection to find the previews.
function collectThumbnails(snapshot: unknown, buffers: Set<ArrayBufferLike>) {
  if (!isRecord(snapshot) || !isRecord(snapshot.gallery)) return;
  const images = snapshot.gallery.thumbnails;
  if (!Array.isArray(images) || images.length > COLLECTION_THUMBNAIL_LIMIT) {
    return;
  }
  for (const image of images) {
    if (isRecord(image) && image.rgba instanceof Uint8Array) {
      buffers.add(image.rgba.buffer);
    }
  }
}

function collectPropertyImages(fields: unknown, buffers: Set<ArrayBufferLike>) {
  if (!Array.isArray(fields)) return;
  for (const field of fields) {
    if (isRecord(field) && field.kind === "ImagePreview" && isRecord(field.image) &&
        field.image.rgb instanceof Uint8Array) {
      buffers.add(field.image.rgb.buffer);
    }
  }
}

export function collectArrayBuffers(
  messages: ReadonlyArray<unknown>,
  buffers: Set<ArrayBufferLike>,
): Set<ArrayBufferLike> {
  for (const obj of messages) {
    if (!isRecord(obj)) continue;
    // Walk only the small fixed set of top-level slots that the message
    // schema ever uses for binary fields. This avoids the quadratic
    // pre-pass through type strings, names, scene_ids, etc. that the
    // previous deep-walk paid for every frame.
    if (obj.type === "CollectionSnapshotMessage") {
      collectThumbnails(obj.snapshot, buffers);
    } else if (obj.type === "PropertyPanelMessage") {
      collectPropertyImages(obj.fields, buffers);
    } else if (obj.type === "WorkbenchConfigMessage" && isRecord(obj.config)) {
      const views = obj.config.views;
      if (isRecord(views)) {
        for (const key in views) {
          const view = views[key];
          if (isRecord(view)) {
            collectThumbnails(view.collection, buffers);
            collectPropertyImages(view.fields, buffers);
          }
        }
      }
    }
    for (const key of TRANSFERABLE_TOP_LEVEL_KEYS) {
      if (key in obj) {
        collectFromValue(obj[key], buffers);
      }
    }
  }
  return buffers;
}

/**
 * Test-only re-export of the bounded key list so unit tests can verify
 * the schema contract is locked.
 */
export const __TRANSFERABLE_TOP_LEVEL_KEYS_FOR_TESTING =
  TRANSFERABLE_TOP_LEVEL_KEYS;

export function registerWebsocketServerWorker(
  workerSelf: WorkerScope,
  runtimeDeps: WorkerRuntimeDeps,
) {
  let server: string | null = null;
  let ws: WebSocketLike | null = null;
  let lastAppliedBroadcastGeneration: number | null = null;
  let lastSessionId: string | null = null;
  let reconnectAttempt = 0;
  let socketGeneration = 0;
  let currentOrderLock: AsyncOrderLock | null = null;
  const pendingTimers = new Set<ReturnType<typeof setTimeout>>();

  const clearPendingTimers = () => {
    for (const timer of pendingTimers) {
      runtimeDeps.clearTimeoutFn(timer);
    }
    pendingTimers.clear();
  };

  const postOutgoing = (
    data: WsWorkerOutgoing,
    transferable?: Transferable[],
  ) => {
    workerSelf.postMessage(data, transferable);
  };

  const tryConnect = () => {
    const currentSocketGeneration = ++socketGeneration;
    currentOrderLock?.dispose();
    clearPendingTimers();
    const orderLock = new AsyncOrderLock(
      runtimeDeps.setTimeoutFn,
      runtimeDeps.clearTimeoutFn,
    );
    currentOrderLock = orderLock;
    const previousWs = ws;
    if (previousWs !== null) previousWs.close();

    let targetUrl: URL;
    let currentWs: WebSocketLike;
    try {
      targetUrl = new URL(server!, workerSelf.location?.href);
      if (lastAppliedBroadcastGeneration !== null) {
        targetUrl.searchParams.set(
          "resume_broadcast_generation",
          String(lastAppliedBroadcastGeneration),
        );
      }
      if (lastSessionId !== null) {
        targetUrl.searchParams.set("resume_session_id", lastSessionId);
      }
      console.log(
        `Connecting to: ${targetUrl.origin} with protocol: ${WEBSOCKET_PROTOCOL}`,
      );
      currentWs = new runtimeDeps.WebSocketImpl(targetUrl.href, [
        WEBSOCKET_PROTOCOL,
      ]);
      currentWs.binaryType = "arraybuffer";
    } catch (err) {
      console.error("[WebsocketWorker] Invalid server URL or WebSocket constructor failed:", err);
      ws = null;
      postOutgoing({
        type: "closed",
        closeCode: 1006,
        closeReason: "Invalid server URL",
      });
      return;
    }
    ws = currentWs;

    const isCurrentSocket = () =>
      socketGeneration === currentSocketGeneration && ws === currentWs;

    // Timeout is necessary when we're connecting to an SSH/tunneled port.
    const retryTimeout = runtimeDeps.setTimeoutFn(() => {
      pendingTimers.delete(retryTimeout);
      if (isCurrentSocket()) {
        currentWs.close();
      }
    }, 5000);
    pendingTimers.add(retryTimeout);

    currentWs.onopen = () => {
      if (!isCurrentSocket()) {
        return;
      }
      reconnectAttempt = 0;
      pendingTimers.delete(retryTimeout);
      runtimeDeps.clearTimeoutFn(retryTimeout);
      console.log(`Connected! ${targetUrl.origin}`);
    };

    let privateDialog: Record<string, unknown> | undefined;
    currentWs.onclose = (event) => {
      if (!isCurrentSocket()) {
        pendingTimers.delete(retryTimeout);
        runtimeDeps.clearTimeoutFn(retryTimeout);
        return;
      }

      ws = null;
      if (privateDialog) {
        postOutgoing({
          type: "message_batch",
          messages: [{ ...privateDialog, open: false }],
        });
        privateDialog = undefined;
      }
      postOutgoing({
        type: "closed",
        closeCode: event.code,
        closeReason: event.reason,
      });

      console.log(
        `Disconnected! ${targetUrl.origin} code=${event.code}, reason: ${event.reason}`,
      );

      pendingTimers.delete(retryTimeout);
      runtimeDeps.clearTimeoutFn(retryTimeout);
      clearPendingTimers();
      // Reconnecting with the same client cannot fix a WebSocket protocol error.
      if (event.code === 1002) {
        lastAppliedBroadcastGeneration = null;
        lastSessionId = null;
      }
      if (server === null || event.code === 1002) return;

      // Wait for a repaint so hidden tabs defer reconnecting.
      const delayMs = Math.min(1000 * (2 ** reconnectAttempt), 15000);
      reconnectAttempt = Math.min(reconnectAttempt + 1, 5);
      runtimeDeps.requestAnimationFrameFn(() => {
        if (server === null || socketGeneration !== currentSocketGeneration) {
          return;
        }
        const timer = runtimeDeps.setTimeoutFn(() => {
          pendingTimers.delete(timer);
          if (server !== null && socketGeneration === currentSocketGeneration) {
            tryConnect();
          }
        }, delayMs);
        pendingTimers.add(timer);
      });
    };

    // State for tracking message timing.
    const state: {
      prevPythonTimestampMs?: number;
      lastIdealJsMs?: number;
      jsTimeMinusPythonTime: number;
    } = { jsTimeMinusPythonTime: Infinity };
    type SerializedStruct = {
      messages: Extract<
        WsWorkerOutgoing,
        { type: "message_batch" }
      >["messages"];
      timestampSec: number;
      broadcastGeneration?: number;
      replayBroadcast?: boolean;
      sessionId?: string;
    };

    currentWs.onmessage = async (event) => {
      const dataPromise = (async (): Promise<SerializedStruct> => {
        if (event.data instanceof ArrayBuffer) {
          return decode(new Uint8Array(event.data)) as SerializedStruct;
        }
        if (ArrayBuffer.isView(event.data)) {
          return decode(
            new Uint8Array(
              event.data.buffer,
              event.data.byteOffset,
              event.data.byteLength,
            ),
          ) as SerializedStruct;
        }
        const buffer = await (event.data.arrayBuffer() as Promise<ArrayBuffer>);
        return decode(new Uint8Array(buffer)) as SerializedStruct;
      })();
      dataPromise.catch(() => {});

      // Try our best to handle messages in order. If this takes more than 10 seconds, we give up. :)
      const jsReceivedMs = runtimeDeps.now();
      let lockAcquired = false;
      try {
        lockAcquired = await orderLock.acquireAsync({ timeout: 10000 });
        if (!lockAcquired) {
          return;
        }
      } catch {
        console.warn("[WebsocketWorker] Order lock timed out; closing socket to resync.");
        if (isCurrentSocket()) currentWs.close();
        return;
      }
      let delayedSendScheduled = false;
      const releaseLock = () => {
        if (lockAcquired) {
          lockAcquired = false;
          orderLock.release();
        }
      };

      try {
        let data: SerializedStruct;
        try {
          data = await dataPromise;
        } catch (err) {
          console.error("[WebsocketWorker] Failed to decode frame:", err);
          return;
        }
        if (!isCurrentSocket()) {
          return;
        }
        if (!isRecord(data) || !Array.isArray(data.messages)) {
          console.error("[WebsocketWorker] Ignoring malformed message envelope");
          return;
        }
        if (typeof data.sessionId === "string" && data.sessionId.length > 0) {
          lastSessionId = data.sessionId;
        }
        const replayBroadcast = data.replayBroadcast;
        const broadcastGeneration = typeof data.broadcastGeneration === "number"
          ? data.broadcastGeneration
          : null;

        if (typeof replayBroadcast === "boolean") {
          postOutgoing({
            type: "connected",
            replayBroadcast,
            broadcastGeneration,
          });
          if (!replayBroadcast && broadcastGeneration !== null) {
            lastAppliedBroadcastGeneration = broadcastGeneration;
          }
        }

        // Compute offset between JavaScript and Python time.
        if (typeof data.timestampSec === "number" && Number.isFinite(data.timestampSec)) {
          state.jsTimeMinusPythonTime = Math.min(
            jsReceivedMs - data.timestampSec * 1000,
            state.jsTimeMinusPythonTime,
          );
        }

        // Function to send the message and release the order lock.
        const messages = data.messages;
        // Bounded walk over `msg.{props,payload,...}` instead of the
        // whole message graph — see `collectArrayBuffers` above.
        const arrayBuffers = collectArrayBuffers(messages, new Set());
        const sendFn = () => {
          try {
            if (!isCurrentSocket()) {
              return;
            }
            if (messages.length > 0) {
              // Direct replies reuse the current generation and never enter resume history.
              const direct = replayBroadcast === undefined && broadcastGeneration !== null &&
                broadcastGeneration === lastAppliedBroadcastGeneration;
              if (direct || privateDialog) {
                for (const msg of messages) {
                  if (isRecord(msg) && msg.type === "DialogStateMessage") {
                    privateDialog = direct && msg.open === true ? msg : undefined;
                  }
                }
              }
              postOutgoing(
                { type: "message_batch", messages: messages },
                Array.from(arrayBuffers),
              );
              if (broadcastGeneration !== null) {
                lastAppliedBroadcastGeneration = broadcastGeneration;
              }
            }
          } finally {
            releaseLock();
          }
        };

        // Calculate timing deltas between Python and JavaScript.
        const jsNowMs = runtimeDeps.now();
        const hasTimestamp = typeof data.timestampSec === "number" && Number.isFinite(data.timestampSec);
        const currentPythonTimestampMs = hasTimestamp ? data.timestampSec * 1000 : 0;
        const pythonTimeDeltaMs = hasTimestamp
          ? currentPythonTimestampMs - (state.prevPythonTimestampMs ?? currentPythonTimestampMs)
          : Infinity;
        if (hasTimestamp) state.prevPythonTimestampMs = currentPythonTimestampMs;

        if (
          // Flush immediately for first message.
          state.lastIdealJsMs === undefined ||
          // Flush immediately if the Python delta is large, in this case we're
          // probably not sensitive to exact timing.
          pythonTimeDeltaMs > 100 ||
          // Flush if we're more than 100ms behind real-time.
          jsNowMs - state.jsTimeMinusPythonTime - currentPythonTimestampMs > 100
        ) {
          // First message or no expected delta, send immediately.
          sendFn();
          state.lastIdealJsMs = jsNowMs;
        } else {
          // For messages that are being sent frequently: smooth out the sending rate.
          const idealNextSendTimeMs = state.lastIdealJsMs + pythonTimeDeltaMs;
          const timeUntilIdealJsMs = idealNextSendTimeMs - jsNowMs;

          if (timeUntilIdealJsMs > 3 && !orderLock.hasWaiters()) {
            // We're early! This means the previous message was processed late...
            const dampingFactor = 0.95;
            // Order-lock handoff: when we defer the post via
            // `setTimeoutFn`, the surrounding try/finally below MUST NOT
            // release the lock — `delayedSendScheduled = true` skips that
            // release. The lock is instead released inside `sendFn`'s own
            // `finally { releaseLock(); }` block (defined above at the
            // start of this message handler). The synchronous-throw path
            // before scheduling still works because `delayedSendScheduled`
            // stays `false`, so the outer `finally` reclaims the lock.
            // The net invariant is: every `acquireAsync` is paired with
            // exactly one `release`, executed by whichever code path
            // takes ownership of the message (sync send vs deferred send).
            const sendTimer: ReturnType<typeof setTimeout> = runtimeDeps.setTimeoutFn(
              () => {
                pendingTimers.delete(sendTimer);
                sendFn();
              },
              timeUntilIdealJsMs * dampingFactor,
            );
            pendingTimers.add(sendTimer);
            delayedSendScheduled = true;
            state.lastIdealJsMs = state.lastIdealJsMs +
              pythonTimeDeltaMs * dampingFactor;
          } else {
            // Message is on-time or late: send immediately.
            sendFn();
            state.lastIdealJsMs = jsNowMs;
          }
        }
      } finally {
        // Release the order lock unless ownership has been handed off to
        // a deferred `sendFn` invocation — see the L-30 comment above.
        if (!delayedSendScheduled) {
          releaseLock();
        }
      }
    };
  };

  workerSelf.onmessage = (e) => {
    const data: WsWorkerIncoming = e.data;

    if (data.type === "send_bytes") {
      // Pre-serialized path: bytes encoded on main thread (proxy-safe).
      if (ws === null || ws.readyState !== runtimeDeps.WebSocketImpl.OPEN) {
        console.warn(
          "[WebsocketWorker] Dropping pre-serialized message (ws not open)",
        );
        postOutgoing({ type: "send_failed" });
        return;
      }
      try {
        ws.send(data.bytes);
      } catch (err) {
        console.error(
          "[WebsocketWorker] ws.send failed; dropping pre-serialized message:",
          err,
        );
        postOutgoing({ type: "send_failed" });
      }
    } else if (data.type === "set_server") {
      if (data.server !== server) {
        reconnectAttempt = 0;
      }
      server = data.server;
      tryConnect();
    } else if (data.type == "close") {
      server = null;
      lastAppliedBroadcastGeneration = null;
      lastSessionId = null;
      currentOrderLock?.dispose();
      currentOrderLock = null;
      clearPendingTimers();
      ws !== null && ws.close();
      workerSelf.close();
    } else {
      console.log(
        `WebSocket worker: got ${data}, not sure what to do with it!`,
      );
    }
  };
}

export function getWorkerScope(
  value: typeof globalThis,
): WorkerScope | null {
  // `importScripts` is only present on a `WorkerGlobalScope`, not on the
  // window-typed `typeof globalThis`. Index-probe via a structural cast so
  // `noImplicitAny` does not complain about the unknown property.
  const probe = value as unknown as {
    importScripts?: unknown;
    postMessage?: unknown;
    close?: unknown;
  };
  if (
    typeof probe.importScripts === "function" &&
    typeof probe.postMessage === "function" &&
    typeof probe.close === "function"
  ) {
    const workerValue = value as typeof globalThis & WorkerScope;
    return {
      close: () => workerValue.close(),
      location: workerValue.location,
      get onmessage() {
        return workerValue.onmessage;
      },
      set onmessage(handler) {
        workerValue.onmessage = handler;
      },
      postMessage: (data, transfer) => workerValue.postMessage(data, transfer),
    };
  }
  return null;
}

export function getWorkerRuntimeDeps(
  value: typeof globalThis,
): WorkerRuntimeDeps | null {
  if (
    typeof value.WebSocket !== "function" ||
    typeof value.clearTimeout !== "function" ||
    typeof value.requestAnimationFrame !== "function" ||
    typeof value.setTimeout !== "function" ||
    typeof value.performance?.now !== "function"
  ) {
    return null;
  }

  const workerValue = value as typeof globalThis & {
    WebSocket: WebSocketConstructor;
    clearTimeout: WorkerRuntimeDeps["clearTimeoutFn"];
    performance: { now: () => number };
    requestAnimationFrame: WorkerRuntimeDeps["requestAnimationFrameFn"];
    setTimeout: WorkerRuntimeDeps["setTimeoutFn"];
  };

  return {
    WebSocketImpl: workerValue.WebSocket,
    clearTimeoutFn: (timer) => workerValue.clearTimeout(timer),
    now: () => workerValue.performance.now(),
    requestAnimationFrameFn: (callback) =>
      workerValue.requestAnimationFrame(callback),
    setTimeoutFn: (callback, timeout) =>
      workerValue.setTimeout(callback, timeout),
  };
}

const workerScope = getWorkerScope(globalThis);
const workerRuntimeDeps = getWorkerRuntimeDeps(globalThis);
if (workerScope !== null && workerRuntimeDeps !== null) {
  registerWebsocketServerWorker(workerScope, workerRuntimeDeps);
}
