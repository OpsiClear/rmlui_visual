import { decode } from "@msgpack/msgpack";
import {
  type AgentSnapshot,
  isAgentCommand,
  isAgentSnapshot,
  isAgentToolMessage,
  type WorkbenchAgentToolMessage,
} from "../protocol/agent.ts";
import { encodeMessagePack } from "../protocol/messagePack.ts";
import { WEBSOCKET_PROTOCOL } from "../protocol/version.ts";
import { isLayer1ViewMessage } from "../protocol/layer1Messages.ts";
import { applyLayer1ViewMessage, emptyLayer1ViewState } from "../protocol/layer1ViewState.ts";
import type {
  BlobDType,
  DocumentBlobValueJson,
  DocumentObjectJson,
  DocumentValueJson,
  Layer1InboundMessage,
  WorkbenchOperatorResultMessage,
} from "../protocol/layer1Messages.ts";
import { AgentApi, type AgentListener } from "./agentApi.ts";
import { AgentToolRegistry } from "./agentTools.ts";
import { GuiApi, SceneApi } from "./sceneApi.ts";
import type {
  BlobInput,
  BlobSpec,
  ClientOptions,
  ClientStateSnapshot,
  DocumentListener,
  OperatorResult,
  SceneSchema,
  TypedArrayInput,
  WebSocketLike,
} from "./types.ts";

interface NormalizedBlob {
  bytes: Uint8Array;
  dtype: BlobDType;
  shape: number[];
  mime?: string;
}

interface Waiter {
  resolve: () => void;
  reject: (err: Error) => void;
  predicate: () => boolean;
}

function isBlobSpec(value: unknown): value is BlobSpec {
  return (
    typeof value === "object" &&
    value !== null &&
    "data" in value &&
    !("$type" in value)
  );
}

function isArrayBufferViewInput(value: unknown): value is TypedArrayInput {
  return ArrayBuffer.isView(value) && !(value instanceof DataView);
}

function inferDtype(arr: TypedArrayInput): BlobDType {
  if (arr instanceof Float32Array) return "float32";
  if (arr instanceof Float64Array) return "float64";
  if (arr instanceof Int8Array) return "int8";
  if (arr instanceof Uint8Array) return "bytes";
  if (arr instanceof Int16Array) return "int16";
  if (arr instanceof Uint16Array) return "uint16";
  if (arr instanceof Int32Array) return "int32";
  if (arr instanceof Uint32Array) return "uint32";
  if (arr instanceof BigInt64Array) return "int64";
  if (arr instanceof BigUint64Array) return "uint64";
  return "bytes";
}

export function normalizeBlobInput(
  input: BlobInput,
  defaultMime = "",
): NormalizedBlob {
  let data: TypedArrayInput | ArrayBuffer;
  let explicitDtype: BlobDType | undefined;
  let explicitShape: number[] | undefined;
  let mime = defaultMime;

  if (isBlobSpec(input)) {
    data = input.data;
    explicitDtype = input.dtype;
    explicitShape = input.shape;
    if (input.mime !== undefined) mime = input.mime;
  } else {
    data = input;
  }

  if (data instanceof ArrayBuffer) {
    const bytes = new Uint8Array(data);
    return {
      bytes,
      dtype: explicitDtype ?? "bytes",
      shape: explicitShape ? [...explicitShape] : [bytes.byteLength],
      ...(mime ? { mime } : {}),
    };
  }

  const dtype = explicitDtype ?? inferDtype(data);
  const shape = explicitShape ? [...explicitShape] : [data.length];
  const bytes = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
  return {
    bytes,
    dtype,
    shape,
    ...(mime ? { mime } : {}),
  };
}

export function isBlobInput(value: unknown): value is BlobInput {
  return value instanceof ArrayBuffer || isArrayBufferViewInput(value) ||
    isBlobSpec(value);
}

function asArrayBufferBytes(bytes: Uint8Array): Uint8Array<ArrayBuffer> {
  if (bytes.buffer instanceof ArrayBuffer) {
    return bytes as Uint8Array<ArrayBuffer>;
  }
  const copy = new Uint8Array(bytes.byteLength);
  copy.set(bytes);
  return copy;
}

function asExactArrayBuffer(bytes: Uint8Array): ArrayBuffer {
  if (
    bytes.buffer instanceof ArrayBuffer &&
    bytes.byteOffset === 0 &&
    bytes.byteLength === bytes.buffer.byteLength
  ) {
    return bytes.buffer;
  }
  const copy = new Uint8Array(bytes.byteLength);
  copy.set(bytes);
  return copy.buffer;
}

async function sha256Hex(bytes: Uint8Array): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", asArrayBufferBytes(bytes));
  const view = new Uint8Array(digest);
  let hex = "";
  for (let i = 0; i < view.length; i++) {
    hex += view[i].toString(16).padStart(2, "0");
  }
  return hex;
}

export function resolveEndpointUrls(
  rawUrl: string,
  explicitToken?: string,
): { httpBase: string; wsUrl: string; token: string } {
  const normalized = /^[a-z]+:\/\//i.test(rawUrl)
    ? rawUrl
    : `http://${rawUrl}`;
  const parsed = new URL(normalized);
  const queryToken = parsed.searchParams.get("token") ?? "";
  const token = explicitToken ?? queryToken;
  const httpProto = parsed.protocol === "wss:" || parsed.protocol === "https:"
    ? "https:"
    : "http:";
  const wsProto = httpProto === "https:" ? "wss:" : "ws:";
  const httpBase = `${httpProto}//${parsed.host}`;
  const wsUrl = token
    ? `${wsProto}//${parsed.host}/?token=${encodeURIComponent(token)}`
    : `${wsProto}//${parsed.host}/`;
  return { httpBase, wsUrl, token };
}

export class RmluiVisualClient {
  readonly scene: SceneApi;
  readonly gui: GuiApi;
  readonly agent: AgentApi;

  private readonly httpBase: string;
  private readonly wsUrl: string;
  private readonly token: string;
  private readonly timeoutMs: number;
  private readonly fetchFn: typeof fetch;
  private readonly wsFactory: (
    url: string,
    protocols: string[],
  ) => WebSocketLike;

  private ws: WebSocketLike | null = null;
  private closed = false;
  private hasSnapshot = false;
  private docRevision = 0;
  private streamSeq = 0;
  private rootIds: string[] = [];
  private objectMap: Record<string, DocumentObjectJson> = {};
  private evaluatedMap: Record<string, Record<string, DocumentValueJson>> = {};
  private streamMap: Record<string, Record<string, DocumentValueJson>> = {};
  private views = emptyLayer1ViewState();
  private agentState: AgentSnapshot | null = null;
  private cachedViews?: ReturnType<typeof emptyLayer1ViewState>;
  private cachedObjects?: Record<string, DocumentObjectJson>;
  private cachedAgent?: AgentSnapshot | null;
  private readonly closeAbort = new AbortController();
  private agentTools?: AgentToolRegistry;
  private readonly agentListeners = new Set<AgentListener>();
  private readonly uploadedHashes = new Map<string, string>();
  private readonly inFlightUploads = new Map<string, Promise<string>>();
  private readonly waiters = new Set<Waiter>();
  private readonly listeners = new Set<DocumentListener>();
  private readonly pendingRequests = new Set<string>();
  private readonly pendingResults = new Map<
    string,
    WorkbenchOperatorResultMessage
  >();
  private idCounter = 0;
  private nextRequestId = 0;

  private constructor(url: string, options: ClientOptions) {
    const resolved = resolveEndpointUrls(url, options.token);
    this.httpBase = resolved.httpBase;
    this.wsUrl = resolved.wsUrl;
    this.token = resolved.token;
    this.timeoutMs = options.timeoutMs ?? 5_000;
    this.fetchFn = options.fetchFn ?? globalThis.fetch.bind(globalThis);
    this.wsFactory = options.webSocketFactory ??
      ((u, protocols) => new WebSocket(u, protocols));
    this.scene = new SceneApi(this);
    this.gui = new GuiApi(this);
    const requireAssistant = () => {
      if (this.closed || !this.agentState) {
        throw new Error(this.closed
          ? "Client WebSocket is closed"
          : "Assistant unavailable: no assistant shared by this session");
      }
    };
    this.agent = new AgentApi(
      (command) => {
        requireAssistant();
        const { op } = command;
        if (!isAgentCommand(command)) {
          throw new TypeError(op === "send"
            ? "Provide nonblank text and only PNG or JPEG data URLs within the assistant limits"
            : `Invalid assistant ${op} request`);
        }
        this.sendPayload({ type: "WorkbenchAgentCommandMessage", command });
      },
      () => this.agentState,
      this.agentListeners,
      (options) => {
        requireAssistant();
        this.agentTools ??= new AgentToolRegistry(
          (message) => this.sendToolMessage(message),
          (ready, label) => this.waitForCondition(ready, label),
          () => this.agentState?.tools,
        );
        return this.agentTools.register(options);
      },
    );
  }

  static async connect(
    url: string,
    options: ClientOptions = {},
  ): Promise<RmluiVisualClient> {
    const client = new RmluiVisualClient(url, options);
    await client.openAndWaitForSnapshot();
    return client;
  }

  private async openAndWaitForSnapshot(): Promise<void> {
    const ws = this.wsFactory(this.wsUrl, [WEBSOCKET_PROTOCOL]);
    ws.binaryType = "arraybuffer";
    this.ws = ws;

    const snapshotReady = this.waitForCondition(
      () => this.hasSnapshot || this.agentState !== null,
      "initial DocumentSnapshotMessage or AgentSnapshotMessage",
    );
    snapshotReady.catch(() => {});

    try {
      await new Promise<void>((resolve, reject) => {
        let settled = false;
        const timer = setTimeout(() => {
          if (!settled) {
            settled = true;
            reject(new Error("Timed out waiting for WebSocket open"));
          }
        }, this.timeoutMs);

        ws.addEventListener("open", () => {
          if (!settled) {
            settled = true;
            clearTimeout(timer);
            resolve();
          }
        });

        ws.addEventListener("error", () => {
          if (!settled) {
            settled = true;
            clearTimeout(timer);
            reject(new Error("WebSocket error during connection"));
          }
        });

        ws.addEventListener("close", () => {
          if (this.closed) return;
          this.closed = true;
          this.ws = null;
          this.rejectAllWaiters(new Error("WebSocket closed"));
          this.resetSessionState();
          if (!settled) {
            settled = true;
            clearTimeout(timer);
            reject(new Error("WebSocket closed before opening"));
          }
        });

        ws.addEventListener("message", (rawEvent: unknown) => {
          const event = rawEvent as { data?: unknown };
          this.handleBinaryFrame(event.data);
        });
      });

      await snapshotReady;
    } catch (error) {
      this.close();
      throw error;
    }
  }

  private handleBinaryFrame(data: unknown): void {
    if (this.closed || (!(data instanceof ArrayBuffer) && !ArrayBuffer.isView(data))) {
      return;
    }
    const bytes = data instanceof ArrayBuffer
      ? new Uint8Array(data)
      : new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    let decoded: { messages?: unknown[]; replayBroadcast?: boolean } | null;
    try {
      decoded = decode(bytes) as { messages?: unknown[]; replayBroadcast?: boolean } | null;
    } catch {
      return;
    }
    if (!decoded || !Array.isArray(decoded.messages)) return;
    const previousAgent = this.agentState;
    let changed = decoded.replayBroadcast === true;
    if (changed) {
      this.views = emptyLayer1ViewState();
      this.agentState = null;
      this.cachedViews = undefined;
      this.cachedAgent = undefined;
    }
    for (const msg of decoded.messages) {
      if (isLayer1ViewMessage(msg)) {
        this.views = applyLayer1ViewMessage(this.views, msg);
        this.cachedViews = undefined;
        changed = true;
      } else if (this.applyMessage(msg as Layer1InboundMessage, decoded.replayBroadcast)) {
        changed = true;
      }
    }
    this.flushWaiters();
    if (changed) this.publishState(previousAgent !== this.agentState);
  }

  private resetSessionState(): void {
    this.agentTools?.clear();
    this.pendingRequests.clear();
    this.pendingResults.clear();
    this.uploadedHashes.clear();
    this.views = emptyLayer1ViewState();
    this.cachedViews = undefined;
    this.cachedObjects = undefined;
    if (this.agentState) {
      this.agentState = null;
      this.cachedAgent = undefined;
      this.publishState(true);
    } else {
      this.cachedAgent = undefined;
    }
  }

  private publishState(agentChanged: boolean): void {
    if (agentChanged && this.agentListeners.size > 0) {
      const state = this.agent.snapshot();
      for (const listener of this.agentListeners) listener(state);
    }
    if (this.listeners.size > 0) {
      const snap = this.snapshot();
      for (const listener of this.listeners) {
        listener(snap);
      }
    }
  }

  private applyMessage(msg: Layer1InboundMessage, replayBroadcast?: boolean): boolean {
    if (!msg || typeof msg !== "object" || !("type" in msg)) return false;
    switch (msg.type) {
      case "AgentToolMessage":
        if (!replayBroadcast && this.agentTools && isAgentToolMessage(msg)) this.agentTools.receive(msg);
        return false;
      case "AgentSnapshotMessage":
        if (!isAgentSnapshot(msg.state)) return false;
        // A refusal can update this client's status without advancing shared state.
        if (this.agentState && msg.state.revision < this.agentState.revision) return false;
        this.agentState = msg.state;
        this.cachedAgent = undefined;
        return true;
      case "DocumentSnapshotMessage":
        this.docRevision = Number(msg.revision ?? 0);
        this.rootIds = [...msg.roots];
        this.objectMap = Object.fromEntries(
          Object.entries(msg.objects).map(([k, v]) => [k, { ...v }]),
        );
        this.cachedObjects = undefined;
        this.evaluatedMap = {};
        this.streamSeq = 0;
        this.streamMap = {};
        this.hasSnapshot = true;
        return true;
      case "DocumentPatchMessage":
        this.docRevision = Number(msg.revision ?? this.docRevision);
        this.rootIds = [...msg.roots];
        this.cachedObjects = undefined;
        if (msg.replaced) {
          this.objectMap = Object.fromEntries(
            Object.entries(msg.objects).map(([k, v]) => [k, { ...v }]),
          );
          this.evaluatedMap = {};
          this.streamSeq = 0;
          this.streamMap = {};
          return true;
        }
        for (const ch of msg.changes) {
          if (ch.removed) {
            delete this.objectMap[ch.id];
            delete this.evaluatedMap[ch.id];
            delete this.streamMap[ch.id];
          }
        }
        for (const [oid, obj] of Object.entries(msg.objects)) {
          this.objectMap[oid] = { ...obj };
        }
        if (msg.propertyPatches) {
          for (const [oid, patch] of Object.entries(msg.propertyPatches)) {
            const existing = this.objectMap[oid];
            if (!existing) continue;
            const nextProps = { ...existing.properties };
            for (const [propName, propVal] of Object.entries(patch)) {
              if (propVal === null) {
                delete nextProps[propName];
              } else {
                nextProps[propName] = propVal;
              }
            }
            existing.properties = nextProps;
          }
        }
        return true;
      case "EvaluatedValuesMessage":
        this.evaluatedMap = { ...msg.values };
        return true;
      case "StreamFrameMessage":
        this.streamSeq = Number(msg.sequence ?? this.streamSeq);
        this.streamMap = { ...msg.overrides };
        return true;
      case "WorkbenchOperatorResultMessage":
        if (msg.requestId && this.pendingRequests.has(msg.requestId)) {
          this.pendingResults.set(msg.requestId, msg);
        }
        return true;
      default:
        return false;
    }
  }

  private waitForCondition(
    predicate: () => boolean,
    label: string,
  ): Promise<void> {
    if (predicate()) return Promise.resolve();
    if (this.closed) {
      return Promise.reject(new Error(`WebSocket closed before ${label}`));
    }
    return new Promise<void>((resolve, reject) => {
      const timer = setTimeout(() => {
        this.waiters.delete(waiter);
        reject(new Error(`Timed out waiting for ${label}`));
      }, this.timeoutMs);
      const waiter: Waiter = {
        predicate,
        resolve: () => {
          clearTimeout(timer);
          this.waiters.delete(waiter);
          resolve();
        },
        reject: (err: Error) => {
          clearTimeout(timer);
          this.waiters.delete(waiter);
          reject(err);
        },
      };
      this.waiters.add(waiter);
    });
  }

  private flushWaiters(): void {
    for (const waiter of [...this.waiters]) {
      if (waiter.predicate()) {
        waiter.resolve();
      }
    }
  }

  private rejectAllWaiters(err: Error): void {
    for (const waiter of [...this.waiters]) {
      waiter.reject(err);
    }
  }

  private fetchSignal(): AbortSignal {
    const timeout = AbortSignal.timeout(this.timeoutMs);
    return typeof AbortSignal.any === "function"
      ? AbortSignal.any([this.closeAbort.signal, timeout])
      : timeout;
  }

  private authHeaders(
    extra: Record<string, string> = {},
  ): Record<string, string> {
    if (!this.token) return extra;
    return { ...extra, Authorization: `Bearer ${this.token}` };
  }

  private sendToolMessage(message: WorkbenchAgentToolMessage): void {
    try {
      this.sendPayload(message);
    } catch (error) {
      // Only disconnect reliably revokes a registration when delivery is uncertain.
      this.close();
      if (message.op !== "result") throw error;
    }
  }

  private sendPayload(payload: Record<string, unknown> | WorkbenchAgentToolMessage): void {
    if (!this.ws || this.closed) {
      throw new Error("Client WebSocket is closed");
    }
    const record = payload as Record<string, unknown>;
    const forceIntegerToFloat =
      (record.type === "WorkbenchOperatorInvokeMessage" &&
        (record.id === "doc.setProperty" || record.id === "scene.set_property") &&
        typeof (record.params as Record<string, unknown> | undefined)?.value === "number") ||
      (record.type === "WorkbenchStreamOverrideMessage" && typeof record.value === "number");
    this.ws.send(encodeMessagePack(payload, { ignoreUndefined: true, ...(forceIntegerToFloat ? { forceIntegerToFloat: true } : {}) }));
  }

  nextId(prefix: string): string {
    while (true) {
      this.idCounter += 1;
      const candidate = `${prefix}-${this.idCounter}`;
      if (!this.contains(candidate)) {
        return candidate;
      }
    }
  }

  async encodeWireValue(value: unknown): Promise<unknown> {
    if (!isBlobInput(value)) return value;
    const normalized = normalizeBlobInput(value);
    const localHash = await sha256Hex(normalized.bytes);
    const cachedServerHash = this.uploadedHashes.get(localHash);
    let serverHash = cachedServerHash ?? localHash;
    if (cachedServerHash === undefined) {
      let pending = this.inFlightUploads.get(localHash);
      if (!pending) {
        pending = (async () => {
          const response = await this.fetchFn(`${this.httpBase}/blobs`, {
            method: "POST",
            headers: this.authHeaders({
              "Content-Type": "application/octet-stream",
            }),
            body: asExactArrayBuffer(normalized.bytes),
            signal: this.fetchSignal(),
          });
          if (!response.ok) {
            throw new Error(`POST /blobs failed with HTTP ${response.status}`);
          }
          const json = (await response.json()) as { hash: string };
          if (!this.closed && json.hash) {
            if (this.uploadedHashes.has(localHash)) {
              this.uploadedHashes.delete(localHash);
            } else if (this.uploadedHashes.size >= 4096) {
              const oldest = this.uploadedHashes.keys().next().value;
              if (oldest !== undefined) this.uploadedHashes.delete(oldest);
            }
            this.uploadedHashes.set(localHash, json.hash);
          }
          return json.hash;
        })().finally(() => {
          this.inFlightUploads.delete(localHash);
        });
        this.inFlightUploads.set(localHash, pending);
      }
      serverHash = await pending;
    }

    const blobRef: DocumentBlobValueJson = {
      $type: "blob",
      hash: serverHash,
      dtype: normalized.dtype,
      shape: normalized.shape,
      byteSize: normalized.bytes.byteLength,
      ...(normalized.mime ? { mime: normalized.mime } : {}),
    };
    return blobRef;
  }

  private async sendWithAck(
    payload: Record<string, unknown>,
    label: string,
  ): Promise<OperatorResult> {
    const reqId = `js-${++this.nextRequestId}`;
    this.pendingRequests.add(reqId);
    try {
      this.sendPayload({ ...payload, requestId: reqId });
      try {
        await this.waitForCondition(
          () => this.pendingResults.has(reqId),
          label,
        );
      } catch {
        this.pendingResults.delete(reqId);
        return {
          done: false,
          reason: "Timed out waiting for operator confirmation",
          error: "",
          created: [],
        };
      }
      const res = this.pendingResults.get(reqId)!;
      this.pendingResults.delete(reqId);
      return {
        done: Boolean(res.done),
        reason: res.reason ?? "",
        error: res.error ?? "",
        created: [...(res.created ?? [])],
      };
    } finally {
      this.pendingRequests.delete(reqId);
    }
  }

  async runOperator(
    operatorId: string,
    params: Record<string, unknown> = {},
  ): Promise<OperatorResult> {
    const encodedEntries = await Promise.all(
      Object.entries(params).map(async (
        [k, v],
      ) => [k, await this.encodeWireValue(v)] as const),
    );
    const encoded = Object.fromEntries(encodedEntries);
    return await this.sendWithAck(
      {
        type: "WorkbenchOperatorInvokeMessage",
        id: operatorId,
        params: encoded,
      },
      `result ack for ${operatorId}`,
    );
  }

  async requireOperator(
    operatorId: string,
    params: Record<string, unknown> = {},
  ): Promise<OperatorResult> {
    const result = await this.runOperator(operatorId, params);
    if (!result.done) {
      throw new Error(
        result.reason || result.error || `Operator ${operatorId} refused`,
      );
    }
    return result;
  }

  async setStreamOverride(
    objectId: string,
    propertyName: string,
    value: unknown,
  ): Promise<void> {
    const encoded = await this.encodeWireValue(value);
    const prevSeq = this.streamSeq;
    this.sendPayload({
      type: "WorkbenchStreamOverrideMessage",
      object: objectId,
      property: propertyName,
      value: encoded,
    });
    await this.waitForCondition(
      () => this.streamSeq > prevSeq,
      `stream override on ${objectId}.${propertyName}`,
    );
  }

  async clearStreamOverride(
    objectId: string,
    propertyName: string,
  ): Promise<boolean> {
    if (
      !Object.hasOwn(this.streamMap, objectId) ||
      !Object.hasOwn(this.streamMap[objectId], propertyName)
    ) {
      return false;
    }
    const prevSeq = this.streamSeq;
    this.sendPayload({
      type: "WorkbenchStreamOverrideMessage",
      object: objectId,
      property: propertyName,
      clear: true,
    });
    await this.waitForCondition(
      () => this.streamSeq > prevSeq,
      `clear stream override on ${objectId}.${propertyName}`,
    );
    return true;
  }

  async clearStreamOverrides(objectId: string): Promise<void> {
    if (!Object.hasOwn(this.streamMap, objectId)) return;
    const prevSeq = this.streamSeq;
    this.sendPayload({
      type: "WorkbenchStreamOverrideMessage",
      object: objectId,
      clear: true,
    });
    await this.waitForCondition(
      () => this.streamSeq > prevSeq,
      `clear stream overrides on ${objectId}`,
    );
  }

  async clearAllStreamOverrides(): Promise<void> {
    if (Object.keys(this.streamMap).length === 0) return;
    const prevSeq = this.streamSeq;
    this.sendPayload({
      type: "WorkbenchStreamOverrideMessage",
      object: "",
      clear: true,
    });
    await this.waitForCondition(
      () => this.streamSeq > prevSeq,
      "clear all stream overrides",
    );
  }

  async schema(): Promise<SceneSchema> {
    const response = await this.fetchFn(`${this.httpBase}/schema.json`, {
      method: "GET",
      headers: this.authHeaders(),
      signal: AbortSignal.timeout(this.timeoutMs),
    });
    if (!response.ok) {
      throw new Error(`GET /schema.json failed with HTTP ${response.status}`);
    }
    return (await response.json()) as SceneSchema;
  }

  contains(objectId: string): boolean {
    return Object.hasOwn(this.objectMap, objectId);
  }

  typeOf(objectId: string): string {
    return this.objectMap[objectId]?.type ?? "";
  }

  roots(): string[] {
    return [...this.rootIds];
  }

  objects(): Record<string, DocumentObjectJson> {
    return (this.cachedObjects ??= Object.fromEntries(
      Object.entries(this.objectMap).map(([k, v]) => [k, { ...v }]),
    ));
  }

  documentRevision(): number {
    return this.docRevision;
  }

  streamSequence(): number {
    return this.streamSeq;
  }

  effectiveProperty(
    objectId: string,
    propertyName: string,
  ): DocumentValueJson | undefined {
    const stream = this.streamMap[objectId];
    if (stream && Object.hasOwn(stream, propertyName)) {
      return stream[propertyName];
    }
    const evaluated = this.evaluatedMap[objectId];
    if (evaluated && Object.hasOwn(evaluated, propertyName)) {
      return evaluated[propertyName];
    }
    return this.objectMap[objectId]?.properties?.[propertyName];
  }

  async getPropertyBlob(
    objectId: string,
    propertyName: string,
  ): Promise<Uint8Array | null> {
    const meta = this.effectiveProperty(objectId, propertyName);
    if (
      typeof meta !== "object" ||
      meta === null ||
      !("$type" in meta) ||
      meta.$type !== "blob" ||
      typeof meta.hash !== "string"
    ) {
      return null;
    }
    const response = await this.fetchFn(`${this.httpBase}/blobs/${meta.hash}`, {
      method: "GET",
      headers: this.authHeaders(),
      signal: this.fetchSignal(),
    });
    if (!response.ok) {
      throw new Error(
        `GET /blobs/${meta.hash} failed with HTTP ${response.status}`,
      );
    }
    return new Uint8Array(await response.arrayBuffer());
  }

  async undo(): Promise<boolean> {
    const res = await this.sendWithAck(
      { type: "WorkbenchUndoRedoMessage", operation: "undo" },
      "undo ack",
    );
    return res.done;
  }

  async redo(): Promise<boolean> {
    const res = await this.sendWithAck(
      { type: "WorkbenchUndoRedoMessage", operation: "redo" },
      "redo ack",
    );
    return res.done;
  }

  snapshot(): ClientStateSnapshot {
    const views = (this.cachedViews ??= structuredClone(this.views));
    const agent = this.cachedAgent === undefined ? (this.cachedAgent = this.agent.snapshot()) : this.cachedAgent;
    return {
      agent,
      documentRevision: this.docRevision,
      streamSequence: this.streamSeq,
      roots: [...this.rootIds],
      objects: this.objects(),
      evaluatedValues: { ...this.evaluatedMap },
      streamValues: { ...this.streamMap },
      ...views,
    };
  }

  subscribe(listener: DocumentListener): () => void {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  }

  close(): void {
    if (this.closed) return;
    this.closed = true;
    this.closeAbort.abort(new Error("Client closed"));
    this.rejectAllWaiters(new Error("Client closed"));
    try {
      this.ws?.close(1000);
    } catch {
      // Ignore already-closed WebSocket errors during teardown.
    }
    this.ws = null;
    this.resetSessionState();
  }
}

export function connect(
  url: string,
  options?: ClientOptions,
): Promise<RmluiVisualClient> {
  return RmluiVisualClient.connect(url, options);
}
