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

  private emitBatch(messages: unknown[]): void {
    const payload = encode({ messages });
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
      params?: Record<string, unknown>;
      operation?: "undo" | "redo";
      object?: string;
      property?: string;
      value?: unknown;
      clear?: boolean;
    };

    if (raw.type === "WorkbenchOperatorInvokeMessage") {
      this.history.splice(this.historyIndex + 1);
      this.history.push(this.cloneObjects());
      this.historyIndex = this.history.length - 1;

      const params = raw.params ?? {};
      if (raw.id === "scene.add_object") {
        const id = String(params.id);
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
      } else if (raw.id === "scene.set_property") {
        const obj = this.objects[String(params.object)];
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
      } else if (raw.operation === "redo") {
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
