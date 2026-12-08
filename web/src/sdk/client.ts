import { decode, encode } from "@msgpack/msgpack";
import { VISER_VERSION } from "../VersionInfo.ts";
import type {
  BlobDType,
  DocumentBlobValueJson,
  DocumentObjectJson,
  DocumentValueJson,
  Layer1InboundMessage,
} from "../workbench/protocol/layer1Messages.ts";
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

async function sha256Hex(bytes: Uint8Array): Promise<string> {
  const copy = new Uint8Array(bytes.byteLength);
  copy.set(bytes);
  const digest = await crypto.subtle.digest("SHA-256", copy.buffer);
  const view = new Uint8Array(digest);
  let hex = "";
  for (let i = 0; i < view.length; i++) {
    hex += view[i].toString(16).padStart(2, "0");
  }
  return hex;
}

function deepEqualJson(a: unknown, b: unknown): boolean {
  if (Object.is(a, b)) return true;
  if (typeof a !== typeof b || a === null || b === null) return false;
  if (typeof a !== "object") return false;
  if (Array.isArray(a) || Array.isArray(b)) {
    if (!Array.isArray(a) || !Array.isArray(b) || a.length !== b.length) {
      return false;
    }
    for (let i = 0; i < a.length; i++) {
      if (!deepEqualJson(a[i], b[i])) return false;
    }
    return true;
  }
  const objA = a as Record<string, unknown>;
  const objB = b as Record<string, unknown>;
  const keysA = Object.keys(objA);
  const keysB = Object.keys(objB);
  if (keysA.length !== keysB.length) return false;
  for (const key of keysA) {
    if (!Object.hasOwn(objB, key) || !deepEqualJson(objA[key], objB[key])) {
      return false;
    }
  }
  return true;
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
  private readonly uploadedHashes = new Set<string>();
  private readonly inFlightUploads = new Map<string, Promise<string>>();
  private readonly waiters = new Set<Waiter>();
  private readonly listeners = new Set<DocumentListener>();
  private idCounter = 0;

  private constructor(
    url: string,
    options: ClientOptions = {},
  ) {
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
    const ws = this.wsFactory(this.wsUrl, [`viser-v${VISER_VERSION}`]);
    ws.binaryType = "arraybuffer";
    this.ws = ws;

    const snapshotReady = this.waitForCondition(
      () => this.hasSnapshot,
      "initial DocumentSnapshotMessage",
    );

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
        this.closed = true;
        this.rejectAllWaiters(new Error("WebSocket closed"));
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
  }

  private handleBinaryFrame(data: unknown): void {
    if (!(data instanceof ArrayBuffer) && !ArrayBuffer.isView(data)) {
      return;
    }
    const bytes = data instanceof ArrayBuffer
      ? new Uint8Array(data)
      : new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    const decoded = decode(bytes) as { messages?: unknown[] } | null;
    if (!decoded || !Array.isArray(decoded.messages)) return;
    let changed = false;
    for (const msg of decoded.messages) {
      if (this.applyMessage(msg as Layer1InboundMessage)) {
        changed = true;
      }
    }
    this.flushWaiters();
    if (changed && this.listeners.size > 0) {
      const snap = this.snapshot();
      for (const listener of this.listeners) {
        listener(snap);
      }
    }
  }

  private applyMessage(msg: Layer1InboundMessage): boolean {
    if (!msg || typeof msg !== "object" || !("type" in msg)) return false;
    switch (msg.type) {
      case "DocumentSnapshotMessage":
        this.docRevision = Number(msg.revision ?? 0);
        this.rootIds = [...msg.roots];
        this.objectMap = Object.fromEntries(
          Object.entries(msg.objects).map(([k, v]) => [k, { ...v }]),
        );
        this.streamSeq = 0;
        this.streamMap = {};
        this.hasSnapshot = true;
        return true;
      case "DocumentPatchMessage":
        this.docRevision = Number(msg.revision ?? this.docRevision);
        this.rootIds = [...msg.roots];
        if (msg.replaced) {
          this.objectMap = Object.fromEntries(
            Object.entries(msg.objects).map(([k, v]) => [k, { ...v }]),
          );
          this.streamSeq = 0;
          this.streamMap = {};
          return true;
        }
        for (const ch of msg.changes) {
          if (ch.removed && Object.hasOwn(this.objectMap, ch.id)) {
            delete this.objectMap[ch.id];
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

  private authHeaders(
    extra: Record<string, string> = {},
  ): Record<string, string> {
    if (!this.token) return extra;
    return { ...extra, Authorization: `Bearer ${this.token}` };
  }

  private sendPayload(payload: Record<string, unknown>): void {
    if (!this.ws || this.closed) {
      throw new Error("Client WebSocket is closed");
    }
    this.ws.send(encode(payload, { ignoreUndefined: true }));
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
    let serverHash = localHash;
    if (!this.uploadedHashes.has(localHash)) {
      let pending = this.inFlightUploads.get(localHash);
      if (!pending) {
        pending = (async () => {
          const bodyCopy = new Uint8Array(normalized.bytes.byteLength);
          bodyCopy.set(normalized.bytes);
          const response = await this.fetchFn(`${this.httpBase}/blobs`, {
            method: "POST",
            headers: this.authHeaders({
              "Content-Type": "application/octet-stream",
            }),
            body: bodyCopy.buffer,
            signal: AbortSignal.timeout(this.timeoutMs),
          });
          if (!response.ok) {
            throw new Error(`POST /blobs failed with HTTP ${response.status}`);
          }
          const json = (await response.json()) as { hash: string };
          this.uploadedHashes.add(localHash);
          this.uploadedHashes.add(json.hash);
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

    const prevRev = this.docRevision;
    const beforeIds = new Set(Object.keys(this.objectMap));

    if (
      operatorId === "scene.add_object" &&
      typeof encoded.id === "string" &&
      Object.hasOwn(this.objectMap, encoded.id)
    ) {
      return {
        done: false,
        reason: "The object already exists.",
        error: "",
        created: [],
      };
    }

    if (
      operatorId === "object.delete" &&
      typeof encoded.object === "string" &&
      !Object.hasOwn(this.objectMap, encoded.object)
    ) {
      return {
        done: false,
        reason: "Nothing to delete.",
        error: "",
        created: [],
      };
    }

    let expectRevisionBump = true;
    if (operatorId === "scene.set_visible") {
      const obj = this.objectMap[String(encoded.object ?? "")];
      if (obj && obj.properties.visible === encoded.visible) {
        expectRevisionBump = false;
      }
    } else if (operatorId === "scene.set_property") {
      const obj = this.objectMap[String(encoded.object ?? "")];
      const prop = String(encoded.property ?? "");
      if (obj && deepEqualJson(obj.properties[prop], encoded.value)) {
        expectRevisionBump = false;
      }
    }

    this.sendPayload({
      type: "WorkbenchOperatorInvokeMessage",
      id: operatorId,
      params: encoded,
    });

    if (!expectRevisionBump) {
      return { done: true, reason: "", error: "", created: [] };
    }

    try {
      await this.waitForCondition(
        () => this.docRevision > prevRev,
        `revision bump for ${operatorId}`,
      );
    } catch {
      return {
        done: this.docRevision > prevRev,
        reason: "Timed out waiting for operator confirmation",
        error: "",
        created: [],
      };
    }

    const created = Object.keys(this.objectMap)
      .filter((id) => !beforeIds.has(id))
      .sort();
    return {
      done: this.docRevision > prevRev,
      reason: "",
      error: "",
      created,
    };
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
    return Object.fromEntries(
      Object.entries(this.objectMap).map(([k, v]) => [k, { ...v }]),
    );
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
      signal: AbortSignal.timeout(this.timeoutMs),
    });
    if (!response.ok) {
      throw new Error(
        `GET /blobs/${meta.hash} failed with HTTP ${response.status}`,
      );
    }
    return new Uint8Array(await response.arrayBuffer());
  }

  async undo(): Promise<boolean> {
    const prevRev = this.docRevision;
    this.sendPayload({
      type: "WorkbenchUndoRedoMessage",
      operation: "undo",
    });
    try {
      await this.waitForCondition(
        () => this.docRevision !== prevRev,
        "undo revision change",
      );
    } catch {
      return false;
    }
    return this.docRevision !== prevRev;
  }

  async redo(): Promise<boolean> {
    const prevRev = this.docRevision;
    this.sendPayload({
      type: "WorkbenchUndoRedoMessage",
      operation: "redo",
    });
    try {
      await this.waitForCondition(
        () => this.docRevision !== prevRev,
        "redo revision change",
      );
    } catch {
      return false;
    }
    return this.docRevision !== prevRev;
  }

  snapshot(): ClientStateSnapshot {
    return {
      documentRevision: this.docRevision,
      streamSequence: this.streamSeq,
      roots: [...this.rootIds],
      objects: this.objects(),
      evaluatedValues: { ...this.evaluatedMap },
      streamValues: { ...this.streamMap },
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
    this.rejectAllWaiters(new Error("Client closed"));
    try {
      this.ws?.close(1000);
    } catch {
      // Ignore already-closed WebSocket errors during teardown.
    }
    this.ws = null;
  }
}

export function connect(
  url: string,
  options?: ClientOptions,
): Promise<RmluiVisualClient> {
  return RmluiVisualClient.connect(url, options);
}
