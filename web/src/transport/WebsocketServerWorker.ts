import { decode, encode } from "@msgpack/msgpack";
import { VISER_VERSION } from "../VersionInfo.ts";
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

type WorkerRuntimeDeps = {
  WebSocketImpl: WebSocketConstructor;
  clearTimeoutFn: typeof clearTimeout;
  now: () => number;
  requestAnimationFrameFn: typeof requestAnimationFrame;
  setTimeoutFn: typeof setTimeout;
};

class AsyncOrderLock {
  #acquired = false;
  #waitingResolvers = new Set<() => void>();

  acquireAsync({ timeout }: { timeout?: number } = {}): Promise<void> {
    if (!this.#acquired) {
      this.#acquired = true;
      return Promise.resolve();
    }

    if (timeout === undefined) {
      return new Promise((resolve) => {
        this.#waitingResolvers.add(resolve);
      });
    }

    let resolver: (() => void) | undefined;
    let timer: ReturnType<typeof setTimeout> | undefined;

    return Promise.race([
      new Promise<void>((resolve) => {
        resolver = () => {
          if (timer !== undefined) {
            clearTimeout(timer);
          }
          resolve();
        };
        this.#waitingResolvers.add(resolver);
      }),
      new Promise<void>((_resolve, reject) => {
        timer = setTimeout(() => {
          if (resolver !== undefined) {
            this.#waitingResolvers.delete(resolver);
          }
          reject(new Error("Timed out waiting for lock"));
        }, timeout);
      }),
    ]);
  }

  release(): void {
    const next = this.#waitingResolvers.values().next();
    if (next.done) {
      this.#acquired = false;
      return;
    }

    this.#waitingResolvers.delete(next.value);
    next.value();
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

export function collectArrayBuffers(
  messages: ReadonlyArray<unknown>,
  buffers: Set<ArrayBufferLike>,
): Set<ArrayBufferLike> {
  for (const message of messages) {
    if (message === null || typeof message !== "object") continue;
    // Walk only the small fixed set of top-level slots that the message
    // schema ever uses for binary fields. This avoids the quadratic
    // pre-pass through type strings, names, scene_ids, etc. that the
    // previous deep-walk paid for every frame.
    const obj = message as Record<string, unknown>;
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
  let socketGeneration = 0;
  const orderLock = new AsyncOrderLock();

  const postOutgoing = (
    data: WsWorkerOutgoing,
    transferable?: Transferable[],
  ) => {
    workerSelf.postMessage(data, transferable);
  };

  const tryConnect = () => {
    const currentSocketGeneration = ++socketGeneration;
    const previousWs = ws;
    if (previousWs !== null) previousWs.close();

    // Use a single protocol that includes both client identification and version.
    const protocol = `viser-v${VISER_VERSION}`;
    const targetUrl = new URL(server!, workerSelf.location?.href);
    if (lastAppliedBroadcastGeneration !== null) {
      targetUrl.searchParams.set(
        "resume_broadcast_generation",
        String(lastAppliedBroadcastGeneration),
      );
    }
    console.log(
      `Connecting to: ${targetUrl.toString()} with protocol: ${protocol}`,
    );
    const currentWs = new runtimeDeps.WebSocketImpl(targetUrl.toString(), [
      protocol,
    ]);
    ws = currentWs;

    const isCurrentSocket = () =>
      socketGeneration === currentSocketGeneration && ws === currentWs;

    // Timeout is necessary when we're connecting to an SSH/tunneled port.
    const retryTimeout = runtimeDeps.setTimeoutFn(() => {
      if (isCurrentSocket()) {
        currentWs.close();
      }
    }, 5000);

    currentWs.onopen = () => {
      if (!isCurrentSocket()) {
        return;
      }
      runtimeDeps.clearTimeoutFn(retryTimeout);
      console.log(`Connected! ${server}`);
    };

    currentWs.onclose = (event) => {
      if (!isCurrentSocket()) {
        runtimeDeps.clearTimeoutFn(retryTimeout);
        return;
      }

      ws = null;

      // Check for explicit close (code 1002 = protocol error, which we use for version mismatch).
      const versionMismatch = event.code === 1002;

      // Send close notification.
      postOutgoing({
        type: "closed",
        versionMismatch: versionMismatch,
        clientVersion: VISER_VERSION,
        closeReason: event.reason || "Connection closed",
      });

      console.log(
        `Disconnected! ${server} code=${event.code}, reason: ${event.reason}`,
      );

      if (versionMismatch) {
        console.warn(
          `Connection rejected due to version mismatch. Client version: ${VISER_VERSION}`,
        );
      }

      runtimeDeps.clearTimeoutFn(retryTimeout);

      // Try to reconnect on next repaint.
      // requestAnimationFrame() helps us avoid reconnecting from tabs that are
      // hidden or minimized.
      if (server !== null) {
        runtimeDeps.requestAnimationFrameFn(() => {
          runtimeDeps.setTimeoutFn(tryConnect, 1000);
        });
      }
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
    };

    currentWs.onmessage = async (event) => {
      const dataPromise = new Promise<SerializedStruct>((resolve) => {
        (event.data.arrayBuffer() as Promise<ArrayBuffer>).then((buffer) => {
          resolve(decode(new Uint8Array(buffer)) as SerializedStruct);
        });
      });

      // Try our best to handle messages in order. If this takes more than 10 seconds, we give up. :)
      const jsReceivedMs = runtimeDeps.now();
      let lockAcquired = false;
      try {
        await orderLock.acquireAsync({ timeout: 10000 });
        lockAcquired = true;
      } catch {
        console.log("Order lock timed out.");
        // Don't release - we never acquired the lock
      }
      let delayedSendScheduled = false;
      const releaseLock = () => {
        if (lockAcquired) {
          lockAcquired = false;
          orderLock.release();
        }
      };

      try {
        const data = await dataPromise;
        if (!isCurrentSocket()) {
          return;
        }
        const replayBroadcast = data.replayBroadcast;
        const broadcastGeneration = data.broadcastGeneration ?? null;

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
        state.jsTimeMinusPythonTime = Math.min(
          jsReceivedMs - data.timestampSec * 1000,
          state.jsTimeMinusPythonTime,
        );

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
        const currentPythonTimestampMs = data.timestampSec * 1000;
        const pythonTimeDeltaMs = currentPythonTimestampMs -
          (state.prevPythonTimestampMs ?? currentPythonTimestampMs);
        state.prevPythonTimestampMs = currentPythonTimestampMs;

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

          if (timeUntilIdealJsMs > 3) {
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
            runtimeDeps.setTimeoutFn(
              sendFn,
              timeUntilIdealJsMs * dampingFactor,
            );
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

    if (data.type === "send") {
      // Legacy path: message object sent from main thread (may fail with proxies).
      if (ws === null || ws.readyState !== runtimeDeps.WebSocketImpl.OPEN) {
        console.warn("[WebsocketWorker] Dropping message (ws not open)");
        return;
      }
      try {
        ws.send(encode(data.message));
      } catch (err) {
        console.error(
          "[WebsocketWorker] ws.send failed; dropping message:",
          data.message.type,
          err,
        );
      }
    } else if (data.type === "send_bytes") {
      // Pre-serialized path: bytes encoded on main thread (proxy-safe).
      if (ws === null || ws.readyState !== runtimeDeps.WebSocketImpl.OPEN) {
        console.warn(
          "[WebsocketWorker] Dropping pre-serialized message (ws not open)",
        );
        return;
      }
      try {
        ws.send(data.bytes);
      } catch (err) {
        console.error(
          "[WebsocketWorker] ws.send failed; dropping pre-serialized message:",
          err,
        );
      }
    } else if (data.type === "set_server") {
      server = data.server;
      tryConnect();
    } else if (data.type == "close") {
      server = null;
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
