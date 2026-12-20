import type { BlobDType, DocumentBlobValueJson } from "./layer1Messages.ts";

export type BlobTypedArray =
  | Uint8Array
  | Int8Array
  | Uint16Array
  | Int16Array
  | Uint32Array
  | Int32Array
  | Float32Array
  | Float64Array
  | BigInt64Array
  | BigUint64Array;

export interface BlobUploadResult {
  hash: string;
  byteSize: number;
}

export interface BlobCacheOptions {
  baseUrl: string;
  token?: string;
  maxBytes?: number;
  fetchFn?: typeof fetch;
}

export interface BlobCache {
  getBytes(hash: string): Promise<Uint8Array>;
  getTypedArray(blob: DocumentBlobValueJson): Promise<BlobTypedArray>;
  uploadBlob(data: Uint8Array | ArrayBuffer): Promise<BlobUploadResult>;
  has(hash: string): boolean;
  byteSize(): number;
  clear(): void;
}

const DEFAULT_MAX_BYTES = 256 * 1024 * 1024;
const SHA256_HEX_RE = /^[0-9a-f]{64}$/;

function dtypeElementSize(dtype: BlobDType): number {
  switch (dtype) {
    case "bytes":
    case "int8":
    case "uint8":
      return 1;
    case "int16":
    case "uint16":
      return 2;
    case "float32":
    case "int32":
    case "uint32":
      return 4;
    case "float64":
    case "int64":
    case "uint64":
      return 8;
  }
}

export function blobTypedArray(
  bytes: Uint8Array,
  dtype: BlobDType,
): BlobTypedArray {
  if (dtype === "bytes" || dtype === "uint8") return bytes;
  if (dtype === "int8") {
    return new Int8Array(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }
  const elemSize = dtypeElementSize(dtype);
  if (bytes.byteLength % elemSize !== 0) {
    throw new Error(
      `Blob byte length ${bytes.byteLength} is not divisible by ${elemSize} for dtype ${dtype}`,
    );
  }
  let aligned = bytes;
  if (bytes.byteOffset % elemSize !== 0) {
    aligned = new Uint8Array(bytes.byteLength);
    aligned.set(bytes);
  }
  const length = aligned.byteLength / elemSize;
  switch (dtype) {
    case "int16":
      return new Int16Array(aligned.buffer, aligned.byteOffset, length);
    case "uint16":
      return new Uint16Array(aligned.buffer, aligned.byteOffset, length);
    case "int32":
      return new Int32Array(aligned.buffer, aligned.byteOffset, length);
    case "uint32":
      return new Uint32Array(aligned.buffer, aligned.byteOffset, length);
    case "float32":
      return new Float32Array(aligned.buffer, aligned.byteOffset, length);
    case "float64":
      return new Float64Array(aligned.buffer, aligned.byteOffset, length);
    case "int64":
      return new BigInt64Array(aligned.buffer, aligned.byteOffset, length);
    case "uint64":
      return new BigUint64Array(aligned.buffer, aligned.byteOffset, length);
  }
}

export function createBlobCache(options: BlobCacheOptions): BlobCache {
  const baseUrl = options.baseUrl.replace(/\/+$/, "");
  const maxBytes = options.maxBytes ?? DEFAULT_MAX_BYTES;
  const fetchImpl = options.fetchFn ?? fetch;

  const cache = new Map<string, Uint8Array>();
  const inflight = new Map<string, Promise<Uint8Array>>();
  let cachedBytes = 0;
  let generation = 0;
  let abortController = new AbortController();

  function authHeaders(extra?: Record<string, string>): Record<string, string> {
    const headers: Record<string, string> = { ...extra };
    if (options.token) {
      headers["Authorization"] = `Bearer ${options.token}`;
    }
    return headers;
  }

  function touch(hash: string): Uint8Array | undefined {
    const existing = cache.get(hash);
    if (!existing) return undefined;
    cache.delete(hash);
    cache.set(hash, existing);
    return existing;
  }

  function insert(hash: string, bytes: Uint8Array): void {
    if (bytes.byteLength > maxBytes) return;
    const prev = cache.get(hash);
    if (prev) {
      cachedBytes -= prev.byteLength;
      cache.delete(hash);
    }
    while (cache.size > 0 && cachedBytes + bytes.byteLength > maxBytes) {
      const oldestKey = cache.keys().next().value;
      if (oldestKey === undefined) break;
      const oldestVal = cache.get(oldestKey)!;
      cachedBytes -= oldestVal.byteLength;
      cache.delete(oldestKey);
    }
    cache.set(hash, bytes);
    cachedBytes += bytes.byteLength;
  }

  function getBytes(hash: string): Promise<Uint8Array> {
    if (!SHA256_HEX_RE.test(hash)) {
      return Promise.reject(new Error(`Invalid SHA-256 blob hash: ${hash}`));
    }
    const cached = touch(hash);
    if (cached) return Promise.resolve(cached);
    const pending = inflight.get(hash);
    if (pending) return pending;

    const reqGen = generation;
    const signal = abortController.signal;
    const task = (async () => {
      const response = await fetchImpl(`${baseUrl}/blobs/${hash}`, {
        method: "GET",
        headers: authHeaders(),
        signal,
      });
      if (!response.ok) {
        throw new Error(
          `Failed to fetch blob ${hash}: ${response.status} ${response.statusText}`,
        );
      }
      const bytes = new Uint8Array(await response.arrayBuffer());
      if (reqGen === generation) insert(hash, bytes);
      return bytes;
    })().finally(() => {
      if (inflight.get(hash) === task) inflight.delete(hash);
    });

    inflight.set(hash, task);
    return task;
  }

  async function getTypedArray(
    blob: DocumentBlobValueJson,
  ): Promise<BlobTypedArray> {
    const bytes = await getBytes(blob.hash);
    return blobTypedArray(bytes, blob.dtype);
  }

  async function uploadBlob(
    data: Uint8Array | ArrayBuffer,
  ): Promise<BlobUploadResult> {
    const view = data instanceof Uint8Array ? data : new Uint8Array(data);
    const payload = new Uint8Array(view.byteLength);
    payload.set(view);

    const reqGen = generation;
    const response = await fetchImpl(`${baseUrl}/blobs`, {
      method: "POST",
      headers: authHeaders({ "Content-Type": "application/octet-stream" }),
      body: payload,
    });
    if (!response.ok) {
      throw new Error(
        `Failed to upload blob: ${response.status} ${response.statusText}`,
      );
    }
    const result = (await response.json()) as Partial<BlobUploadResult>;
    if (
      typeof result.hash !== "string" ||
      !SHA256_HEX_RE.test(result.hash) ||
      typeof result.byteSize !== "number"
    ) {
      throw new Error("Invalid blob upload response");
    }
    if (reqGen === generation) insert(result.hash, payload);
    return { hash: result.hash, byteSize: result.byteSize };
  }

  return {
    getBytes,
    getTypedArray,
    uploadBlob,
    has(hash: string): boolean {
      return cache.has(hash);
    },
    byteSize(): number {
      return cachedBytes;
    },
    clear(): void {
      generation++;
      abortController.abort();
      abortController = new AbortController();
      inflight.clear();
      cache.clear();
      cachedBytes = 0;
    },
  };
}
