import {
  assertEquals,
  assertRejects,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { blobTypedArray, createBlobCache } from "./blobCache.ts";
import { isLayer1Message } from "./layer1Messages.ts";

const HASH_A = "a".repeat(64);
const HASH_B = "b".repeat(64);
const HASH_C = "c".repeat(64);

Deno.test("blobCache deduplicates in-flight fetches and hits cache", async () => {
  let calls = 0;
  let capturedAuth: string | null = null;
  const payload = new Uint8Array([1, 2, 3, 4]);

  const cache = createBlobCache({
    baseUrl: "http://127.0.0.1:8080/",
    token: "secret-token",
    fetchFn: (async (input: RequestInfo | URL, init?: RequestInit) => {
      calls++;
      assertEquals(String(input), `http://127.0.0.1:8080/blobs/${HASH_A}`);
      capturedAuth = new Headers(init?.headers).get("Authorization");
      await Promise.resolve();
      return new Response(payload, { status: 200 });
    }) as typeof fetch,
  });

  const [first, second] = await Promise.all([
    cache.getBytes(HASH_A),
    cache.getBytes(HASH_A),
  ]);
  assertEquals(calls, 1);
  assertEquals(capturedAuth, "Bearer secret-token");
  assertEquals(first, payload);
  assertEquals(second, payload);
  assertEquals(cache.has(HASH_A), true);
  assertEquals(cache.byteSize(), 4);

  const cached = await cache.getBytes(HASH_A);
  assertEquals(calls, 1);
  assertEquals(cached, payload);
});

Deno.test("blobCache enforces LRU byte budget eviction", async () => {
  const store = new Map([
    [HASH_A, new Uint8Array(6).fill(1)],
    [HASH_B, new Uint8Array(6).fill(2)],
    [HASH_C, new Uint8Array(6).fill(3)],
  ]);

  const cache = createBlobCache({
    baseUrl: "http://127.0.0.1:8080",
    maxBytes: 12,
    fetchFn: ((input: RequestInfo | URL) => {
      const hash = String(input).split("/").pop() ?? "";
      const data = store.get(hash);
      return Promise.resolve(
        data ? new Response(data, { status: 200 }) : new Response("Not Found", {
          status: 404,
        }),
      );
    }) as typeof fetch,
  });

  await cache.getBytes(HASH_A);
  await cache.getBytes(HASH_B);
  assertEquals(cache.byteSize(), 12);

  // Touch HASH_A so HASH_B becomes least recently used.
  await cache.getBytes(HASH_A);
  await cache.getBytes(HASH_C);
  assertEquals(cache.byteSize(), 12);
  assertEquals(cache.has(HASH_A), true);
  assertEquals(cache.has(HASH_B), false);
  assertEquals(cache.has(HASH_C), true);

  cache.clear();
  assertEquals(cache.byteSize(), 0);
  assertEquals(cache.has(HASH_A), false);
});

Deno.test("blobCache uploads binary blobs and decodes typed arrays", async () => {
  const floats = new Float32Array([1.5, -2.5, 3.25]);
  const floatBytes = new Uint8Array(
    floats.buffer,
    floats.byteOffset,
    floats.byteLength,
  );
  let postedBody: Uint8Array | null = null;

  const cache = createBlobCache({
    baseUrl: "http://127.0.0.1:8080",
    fetchFn: (async (input: RequestInfo | URL, init?: RequestInit) => {
      assertEquals(String(input), "http://127.0.0.1:8080/blobs");
      assertEquals(init?.method, "POST");
      postedBody = new Uint8Array(
        await new Response(init?.body ?? null).arrayBuffer(),
      );
      return new Response(
        JSON.stringify({ hash: HASH_A, byteSize: postedBody.byteLength }),
        { status: 200, headers: { "Content-Type": "application/json" } },
      );
    }) as typeof fetch,
  });

  const uploaded = await cache.uploadBlob(floatBytes);
  assertEquals(uploaded, { hash: HASH_A, byteSize: 12 });
  assertEquals(postedBody, floatBytes);
  assertEquals(cache.has(HASH_A), true);

  const decoded = await cache.getTypedArray({
    $type: "blob",
    hash: HASH_A,
    dtype: "float32",
    shape: [3],
    byteSize: 12,
  });
  assertEquals(decoded, floats);

  // Unaligned slice still yields valid Float32Array via aligned copy fallback.
  const padded = new Uint8Array(13);
  padded.set(floatBytes, 1);
  const unalignedView = padded.subarray(1, 13);
  assertEquals(blobTypedArray(unalignedView, "float32"), floats);

  // Invalid hash rejected before fetch.
  await assertRejects(() => cache.getBytes("not-a-hash"));
});

Deno.test("layer1Messages validates $type blob property values", () => {
  assertEquals(
    isLayer1Message({
      type: "DocumentSnapshotMessage",
      revision: 1,
      roots: ["cloud-1"],
      objects: {
        "cloud-1": {
          id: "cloud-1",
          type: "point_cloud",
          parent: "",
          children: [],
          properties: {
            points: {
              $type: "blob",
              hash: HASH_A,
              dtype: "float32",
              shape: [2, 3],
              byteSize: 24,
              mime: "application/octet-stream",
            },
          },
        },
      },
    }),
    true,
  );

  assertEquals(
    isLayer1Message({
      type: "DocumentPatchMessage",
      revision: 2,
      replaced: false,
      roots: ["cloud-1"],
      changes: [],
      objects: {},
      propertyPatches: {
        "cloud-1": {
          points: {
            $type: "blob",
            hash: HASH_B,
            dtype: "invalid_dtype",
            shape: [2, 3],
            byteSize: 24,
          },
        },
      },
    }),
    false,
  );
});
