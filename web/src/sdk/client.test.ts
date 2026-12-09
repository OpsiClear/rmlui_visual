import { decode, encode } from "@msgpack/msgpack";
import { assert, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  connect,
  normalizeBlobInput,
  resolveEndpointUrls,
  toColor,
  toInt,
  toTransform,
  toVec3,
} from "./index.ts";
import type { WebSocketLike } from "./types.ts";

class MockWebSocket implements WebSocketLike {
  readonly readyState = 1;
  binaryType = "arraybuffer";
  private readonly listeners = new Map<
    string,
    Array<(event: unknown) => void>
  >();
  private revision = 1;
  private streamSeq = 0;
  private readonly roots: string[] = [];
  private readonly objects: Record<string, {
    id: string;
    type: string;
    parent: string;
    children: string[];
    properties: Record<string, unknown>;
  }> = {};
  private readonly history: Array<typeof this.objects> = [];
  private historyIndex = -1;

  addEventListener(type: string, listener: (event: unknown) => void): void {
    const arr = this.listeners.get(type) ?? [];
    arr.push(listener);
    this.listeners.set(type, arr);
    if (type === "open") {
      queueMicrotask(() => {
        listener({});
        this.emitBatch([
          {
            type: "DocumentSnapshotMessage",
            revision: this.revision,
            roots: [],
            objects: {},
          },
        ]);
      });
    }
  }

  emitBatch(messages: unknown[], replayBroadcast?: boolean): void {
    const payload = encode({ messages, replayBroadcast }, { ignoreUndefined: true });
    const bytes = new Uint8Array(payload);
    for (const cb of this.listeners.get("message") ?? []) {
      cb({ data: bytes.buffer });
    }
  }

  private cloneObjects() {
    return Object.fromEntries(
      Object.entries(this.objects).map(([k, v]) => [
        k,
        {
          ...v,
          children: [...v.children],
          properties: { ...v.properties },
        },
      ]),
    );
  }

  send(data: string | ArrayBuffer | Uint8Array): void {
    const raw = decode(data as Uint8Array) as {
      type: string;
      id?: string;
      requestId?: string;
      params?: Record<string, unknown>;
      operation?: "undo" | "redo";
      object?: string;
      property?: string;
      value?: unknown;
      clear?: boolean;
    };

    if (raw.type === "WorkbenchOperatorInvokeMessage") {
      const params = raw.params ?? {};
      const emitAck = (
        done: boolean,
        reason = "",
        error = "",
        created: string[] = [],
      ) => {
        if (!raw.requestId) return;
        this.emitBatch([
          {
            type: "WorkbenchOperatorResultMessage",
            requestId: raw.requestId,
            id: raw.id ?? "",
            done,
            reason,
            error,
            created,
          },
        ]);
      };

      if (raw.id === "scene.add_object") {
        const id = String(params.id);
        if (Object.hasOwn(this.objects, id)) {
          emitAck(false, "The object already exists.");
          return;
        }
        this.history.splice(this.historyIndex + 1);
        this.history.push(this.cloneObjects());
        this.historyIndex = this.history.length - 1;

        const type = String(params.type);
        const parent = typeof params.parent === "string" ? params.parent : "";
        const props = { ...params };
        delete props.id;
        delete props.type;
        delete props.parent;
        this.objects[id] = { id, type, parent, children: [], properties: props };
        if (parent && this.objects[parent]) {
          this.objects[parent].children.push(id);
        } else {
          this.roots.push(id);
        }
        this.revision++;
        this.emitBatch([
          {
            type: "DocumentPatchMessage",
            revision: this.revision,
            replaced: false,
            roots: [...this.roots],
            changes: [{
              id,
              created: true,
              removed: false,
              moved: false,
              properties: [],
            }],
            objects: { [id]: this.objects[id] },
          },
        ]);
        emitAck(true, "", "", [id]);
      } else if (raw.id === "scene.set_property") {
        const obj = this.objects[String(params.object)];
        if (!obj) {
          emitAck(false, "Object not found.");
          return;
        }
        this.history.splice(this.historyIndex + 1);
        this.history.push(this.cloneObjects());
        this.historyIndex = this.history.length - 1;

        const prop = String(params.property);
        obj.properties[prop] = params.value;
        this.revision++;
        this.emitBatch([
          {
            type: "DocumentPatchMessage",
            revision: this.revision,
            replaced: false,
            roots: [...this.roots],
            changes: [{
              id: obj.id,
              created: false,
              removed: false,
              moved: false,
              properties: [prop],
            }],
            objects: {},
            propertyPatches: { [obj.id]: { [prop]: params.value } },
          },
        ]);
        emitAck(true);
      } else if (raw.id === "object.delete") {
        const id = String(params.object ?? "");
        if (!Object.hasOwn(this.objects, id)) {
          emitAck(false, "Nothing to delete.");
          return;
        }
        delete this.objects[id];
        this.revision++;
        this.emitBatch([
          {
            type: "DocumentPatchMessage",
            revision: this.revision,
            replaced: false,
            roots: this.roots.filter((r) => r !== id),
            changes: [{
              id,
              created: false,
              removed: true,
              moved: false,
              properties: [],
            }],
            objects: {},
          },
        ]);
        emitAck(true);
      } else {
        emitAck(false, `Unknown operator ${raw.id ?? ""}`);
      }
    } else if (raw.type === "WorkbenchUndoRedoMessage") {
      if (raw.operation === "undo" && this.historyIndex >= 0) {
        const snap = this.history[this.historyIndex];
        this.revision++;
        this.emitBatch([
          {
            type: "DocumentPatchMessage",
            revision: this.revision,
            replaced: true,
            roots: Object.keys(snap).filter((k) => !snap[k].parent),
            changes: [],
            objects: snap,
          },
        ]);
        if (raw.requestId) {
          this.emitBatch([
            {
              type: "WorkbenchOperatorResultMessage",
              requestId: raw.requestId,
              id: "undo",
              done: true,
              reason: "",
              error: "",
              created: [],
            },
          ]);
        }
      } else if (raw.operation === "redo" && this.historyIndex >= 0) {
        this.revision++;
        this.emitBatch([
          {
            type: "DocumentPatchMessage",
            revision: this.revision,
            replaced: true,
            roots: [...this.roots],
            changes: [],
            objects: this.cloneObjects(),
          },
        ]);
        if (raw.requestId) {
          this.emitBatch([
            {
              type: "WorkbenchOperatorResultMessage",
              requestId: raw.requestId,
              id: "redo",
              done: true,
              reason: "",
              error: "",
              created: [],
            },
          ]);
        }
      } else if (raw.requestId) {
        this.emitBatch([
          {
            type: "WorkbenchOperatorResultMessage",
            requestId: raw.requestId,
            id: raw.operation ?? "",
            done: false,
            reason: raw.operation === "undo"
              ? "Nothing to undo."
              : "Nothing to redo.",
            error: "",
            created: [],
          },
        ]);
      }
    } else if (raw.type === "WorkbenchStreamOverrideMessage") {
      this.streamSeq++;
      const overrides: Record<string, Record<string, unknown>> = raw.clear
        ? {}
        : { [String(raw.object)]: { [String(raw.property)]: raw.value } };
      this.emitBatch([
        {
          type: "StreamFrameMessage",
          sequence: this.streamSeq,
          overrides,
        },
      ]);
    }
  }

  close(): void {
    for (const cb of this.listeners.get("close") ?? []) {
      cb({ code: 1000, wasClean: true });
    }
  }
}

Deno.test("SDK helper encoders and endpoint parser", () => {
  assertEquals(toInt(4.9), { $type: "int", value: 4 });
  assertEquals(toVec3([1, 2, 3]), { $type: "vec3", value: [1, 2, 3] });
  assertEquals(toColor([1, 0, 0.5]), { $type: "color", value: "#FF0080FF" });
  assertEquals(toTransform([1, 2, 3]).translation, [1, 2, 3]);
  assertEquals(resolveEndpointUrls("ws://127.0.0.1:9000/?token=abc"), {
    httpBase: "http://127.0.0.1:9000",
    wsUrl: "ws://127.0.0.1:9000/?token=abc",
    token: "abc",
  });

  const norm = normalizeBlobInput(new Float32Array([1, 2, 3, 4]));
  assertEquals(norm.dtype, "float32");
  assertEquals(norm.shape, [4]);
  assertEquals(norm.bytes.byteLength, 16);
});

Deno.test("SDK tracks view state through replay, incremental updates, and close", async () => {
  const socket = new MockWebSocket();
  const client = await connect("http://127.0.0.1:7777", {
    webSocketFactory: () => socket,
  });
  const readFixture = (name: string) =>
    JSON.parse(Deno.readTextFileSync(new URL(`../../../tests/parity/${name}`, import.meta.url)));
  try {
    const { state, invalidation } = readFixture("viewport2d_cases.json");
    const { steps } = readFixture("table_cases.json");
    const { inbound } = readFixture("protocol_cases.json");
    const jobs = inbound.find((message: { type: string }) =>
      message.type === "JobsSnapshotMessage"
    );
    const dialog = inbound.find((message: { type: string }) =>
      message.type === "DialogStateMessage"
    );
    assert(jobs && dialog);
    const lastTable = steps.at(-1).snapshot;
    const published: ReturnType<typeof client.snapshot>[] = [];
    const unsubscribe = client.subscribe((snapshot) => published.push(snapshot));
    socket.emitBatch([lastTable, jobs, dialog, state], true);
    const initial = client.snapshot();
    assertEquals(initial.tables.metrics.selectedIds, ["a", "b", "c"]);
    assertEquals(initial.jobs.tasks.revision, 1);
    assertEquals(initial.dialog?.id, "save");
    assertEquals(initial.viewport2d.map.layers[0].revision, 1);
    assertEquals(
      initial.viewport2d.map.layers[0].tileUrlTemplate,
      "/tiles/base/{level}/{x}/{y}",
    );

    socket.emitBatch([invalidation, { ...dialog, open: false }, { ...lastTable, removed: true }]);
    const updated = client.snapshot();
    assertEquals(initial.viewport2d.map.layers[0].revision, 1);
    assertEquals(updated.viewport2d.map.layers[0].revision, 3);
    assertEquals(updated.viewport2dInvalidations.map.base.rects, [invalidation.dirtyWorldBounds]);
    assertEquals(updated.tables, {});
    assertEquals(updated.dialog, null);
    assertEquals(published.length, 2);
    socket.emitBatch([{ ...invalidation, revision: 2 }]);
    assertEquals(client.snapshot().viewport2d.map.layers[0].revision, 3);
    socket.emitBatch([], true);
    assertEquals(client.snapshot().jobs, {});
    assertEquals(client.snapshot().viewport2d, {});
    assertEquals(client.snapshot().viewport2dInvalidations, {});
    socket.emitBatch([dialog]);
    unsubscribe();
  } finally {
    client.close();
  }
  assertEquals(client.snapshot().dialog, null);
});

Deno.test("RmluiVisualClient handles schema, blob upload dedup, button click, stream, and undo", async () => {
  const storedBlobs = new Map<string, Uint8Array>();
  let postCount = 0;

  const fetchMock: typeof fetch = ((input, init) => {
    const url = String(input);
    if (url.endsWith("/schema.json")) {
      return Promise.resolve(
        new Response(
          JSON.stringify({ types: [{ id: "cube" }, { id: "gui_button" }] }),
          { status: 200 },
        ),
      );
    }
    if (url.endsWith("/blobs") && init?.method === "POST") {
      postCount++;
      const bytes = new Uint8Array(init.body as ArrayBuffer);
      const hash = `h_${postCount}_${bytes.byteLength}`;
      storedBlobs.set(hash, bytes);
      return Promise.resolve(new Response(JSON.stringify({ hash }), { status: 200 }));
    }
    const idx = url.indexOf("/blobs/");
    if (idx !== -1) {
      const hash = url.slice(idx + "/blobs/".length);
      const bytes = storedBlobs.get(hash);
      return Promise.resolve(
        bytes
          ? new Response(new Uint8Array(bytes).buffer, { status: 200 })
          : new Response("not found", { status: 404 }),
      );
    }
    return Promise.resolve(new Response("not found", { status: 404 }));
  }) as typeof fetch;

  const client = await connect("http://127.0.0.1:7777", {
    token: "tok",
    fetchFn: fetchMock,
    webSocketFactory: () => new MockWebSocket(),
  });

  try {
    const schema = await client.schema();
    assertEquals(schema.types.length, 2);

    const pts = new Float32Array([0, 0, 0, 1, 2, 3]);
    const cloud1 = await client.scene.addPointCloud({
      name: "Cloud1",
      points: { data: pts, shape: [2, 3] },
    });
    const cloud2 = await client.scene.addPointCloud({
      name: "Cloud2",
      points: { data: pts, shape: [2, 3] },
    });
    assertEquals(postCount, 1);
    const downloaded = await cloud1.getBlob("points");
    assert(downloaded && downloaded.byteLength === pts.byteLength);
    assert(client.contains(cloud2.id));

    const btn = await client.gui.addButton({ label: "Step" });
    assertEquals(btn.clicks(), 0);
    assertEquals(await btn.click(), 1);
    assertEquals(btn.clicks(), 1);

    const revBeforeStream = client.documentRevision();
    await cloud1.stream("points", new Float32Array([9, 9, 9, 8, 8, 8]));
    assertEquals(client.documentRevision(), revBeforeStream);
    await cloud1.clearStream();

    assertEquals(await client.undo(), true);
    assertEquals(btn.clicks(), 0);
    assertEquals(await client.redo(), true);

    const refused = await client.runOperator("object.delete", {
      object: "missing-id",
    });
    assertEquals(refused.done, false);
    assertEquals(refused.reason, "Nothing to delete.");
    const c2 = await connect("http://127.0.0.1:7777", {
      token: "tok",
      fetchFn: fetchMock,
      webSocketFactory: () => new MockWebSocket(),
    });
    try {
      assertEquals(await c2.undo(), false);
    } finally {
      c2.close();
    }
  } finally {
    client.close();
  }
});

Deno.test("web/src/sdk has zero SolidJS or Three.js dependencies", async () => {
  const sdkDir = new URL("./", import.meta.url);
  for await (const entry of Deno.readDir(sdkDir)) {
    if (!entry.isFile || !entry.name.endsWith(".ts")) continue;
    const text = await Deno.readTextFile(new URL(entry.name, sdkDir));
    assert(!text.includes("from \"solid-js\""), `${entry.name} imports solid-js`);
    assert(!text.includes("from \"three\""), `${entry.name} imports three`);
  }
});

Deno.test("SceneClient clears evaluatedMap on snapshot, replaced patch, and removed object", async () => {
  const client = await connect("ws://127.0.0.1:1", {
    webSocketFactory: () => new MockWebSocket(),
  });
  const apply = (msg: Record<string, unknown>) =>
    (client as unknown as { applyMessage(m: Record<string, unknown>): boolean })
      .applyMessage(msg);
  try {
    apply({
      type: "DocumentSnapshotMessage",
      revision: 1,
      roots: ["a"],
      objects: {
        a: { id: "a", type: "cube", parent: "", children: [], properties: { scale: 1 } },
      },
    });
    apply({
      type: "EvaluatedValuesMessage",
      timeFlicks: 0,
      values: { a: { scale: 99 } },
    });
    assertEquals(client.snapshot().evaluatedValues.a?.scale, 99);

    apply({
      type: "DocumentPatchMessage",
      revision: 2,
      roots: [],
      changes: [{ id: "a", removed: true }],
      objects: {},
    });
    assertEquals(client.snapshot().evaluatedValues.a, undefined);

    apply({
      type: "EvaluatedValuesMessage",
      timeFlicks: 1,
      values: { a: { scale: 50 } },
    });
    apply({
      type: "DocumentPatchMessage",
      revision: 3,
      replaced: true,
      roots: ["b"],
      changes: [],
      objects: {
        b: { id: "b", type: "cube", parent: "", children: [], properties: { scale: 2 } },
      },
    });
    assertEquals(client.snapshot().evaluatedValues, {});

    apply({
      type: "EvaluatedValuesMessage",
      timeFlicks: 2,
      values: { b: { scale: 75 } },
    });
    apply({
      type: "DocumentSnapshotMessage",
      revision: 4,
      roots: [],
      objects: {},
    });
    assertEquals(client.snapshot().evaluatedValues, {});
  } finally {
    client.close();
  }
});
