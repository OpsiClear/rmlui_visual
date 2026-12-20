import { decode, encode } from "@msgpack/msgpack";
import { assert, assertEquals, assertRejects, assertThrows } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { isWorkbenchAgentToolMessage, type WorkbenchAgentToolMessage } from "../protocol/agent.ts";
import { PROTOCOL_VERSION } from "../protocol/version.ts";
import {
  type AgentCommand,
  type AgentSnapshot,
  type AgentToolInfo,
  type AgentToolOptions,
  type AgentToolResult,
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
  readonly agentCommands: AgentCommand[] = [];
  readonly toolMessages: WorkbenchAgentToolMessage[] = [];
  private onToolMessage?: (message: WorkbenchAgentToolMessage) => void;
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

  constructor(private readonly initialReplay?: unknown[]) {}

  addEventListener(type: string, listener: (event: unknown) => void): void {
    const arr = this.listeners.get(type) ?? [];
    arr.push(listener);
    this.listeners.set(type, arr);
    if (type === "open") {
      queueMicrotask(() => {
        listener({});
        if (this.initialReplay) {
          this.emitBatch(this.initialReplay, true);
          return;
        }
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

  nextToolMessage(): Promise<WorkbenchAgentToolMessage> {
    const { promise, resolve } = Promise.withResolvers<WorkbenchAgentToolMessage>();
    this.onToolMessage = resolve;
    return promise;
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
      command?: AgentCommand;
      params?: Record<string, unknown>;
      operation?: "undo" | "redo";
      object?: string;
      property?: string;
      value?: unknown;
      clear?: boolean;
    };

    if (raw.type === "WorkbenchAgentToolMessage") {
      assert(isWorkbenchAgentToolMessage(raw));
      this.toolMessages.push(raw);
      this.onToolMessage?.(raw);
      this.onToolMessage = undefined;
    } else if (raw.type === "WorkbenchAgentCommandMessage") {
      assert(raw.command);
      this.agentCommands.push(raw.command);
    } else if (raw.type === "WorkbenchOperatorInvokeMessage") {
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
    socket.emitBatch([lastTable, jobs, dialog, { ...state, reportSize: true, readOnly: true, modified: true }], true);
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
    assertEquals(updated.viewport2d.map.reportSize, true);
    assertEquals(updated.viewport2d.map.readOnly, true);
    assertEquals(updated.viewport2d.map.modified, true);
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

function agentMessage(revision: number, update: Partial<AgentSnapshot> = {}) {
  const state: AgentSnapshot = {
    revision,
    conversation: "chat-1",
    conversations: [{ id: "chat-1", title: "Measurements" }],
    provider: "lab",
    providers: [{ id: "lab", label: "Lab", login: true }],
    model: "",
    models: ["local"],
    phase: "idle",
    status: "",
    account: "",
    connected: false,
    canUndo: false,
    messages: [],
    approval: null,
    ...update,
  };
  return { type: "AgentSnapshotMessage", state };
}

Deno.test("SDK assistant coalesces updates and resets the revision floor on replay", async () => {
  const socket = new MockWebSocket();
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  const { agent } = client;
  const changes: Array<AgentSnapshot | null> = [];
  const unsubscribe = agent.subscribe((state) => changes.push(state));
  const revisions: Array<number | null> = [];
  client.subscribe(({ agent }) => revisions.push(agent?.revision ?? null));
  try {
    assertEquals(agent.snapshot(), null);
    const approval = { id: "call-1", name: "add_cube", arguments: "{}" };
    socket.emitBatch([agentMessage(3), agentMessage(4, { phase: "approval", approval })], true);
    socket.emitBatch([agentMessage(2), { type: "AgentSnapshotMessage", state: { revision: 5 } }]);
    assertEquals(changes.map((state) => state?.approval), [approval]);
    assertEquals(client.snapshot().agent?.phase, "approval");
    changes[0]!.approval!.id = "edited";
    assertEquals(agent.snapshot()?.approval?.id, "call-1");
    socket.emitBatch([agentMessage(4, { phase: "error", status: "Approval expired" })]);
    assertEquals(agent.snapshot()?.status, "Approval expired");

    socket.emitBatch([agentMessage(0)], true);
    assertEquals(agent.snapshot()?.approval, null);
    socket.emitBatch([], true);
    assertEquals(agent.snapshot(), null);
    socket.emitBatch([agentMessage(1)]);
    socket.close();
    socket.emitBatch([agentMessage(2)]);
    assertEquals(changes.map((state) => state?.revision ?? null), [4, 4, 0, null, 1, null]);
    assertEquals(revisions, [4, 4, 0, null, 1, null]);
    assertEquals(client.snapshot().agent, null);
  } finally {
    unsubscribe();
    client.close();
  }
});

Deno.test("SDK assistant keeps context opt-in and routes approvals and undo to the assistant", async () => {
  const socket = new MockWebSocket();
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  const { agent } = client;
  const updates: Array<AgentSnapshot | null> = [];
  const unsubscribe = agent.subscribe((state) => updates.push(state));
  try {
    assertThrows(() => agent.send("private"), Error, "unavailable");
    socket.emitBatch([agentMessage(1)]);
    unsubscribe();
    const provider = agent.snapshot()!.providers[0];
    agent.configure(provider.id);
    agent.status();
    agent.login();
    const images = [
      "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=",
    ];
    assertThrows(() => agent.send("invalid", { images: ["file:///sample.png"] }), TypeError);
    agent.send("Compare", { selection: true, images });
    agent.cancel();
    agent.send("Summarize");
    socket.emitBatch([agentMessage(2, {
      phase: "approval",
      approval: { id: "call-1", name: "document_summary", arguments: "{}" },
    })]);
    agent.approve(agent.snapshot()!.approval!.id);
    agent.undo();
    assertEquals(socket.agentCommands, [
      { op: "configure", provider: "lab", model: "" },
      { op: "status" },
      { op: "login" },
      { op: "send", text: "Compare", selection: true, images },
      { op: "cancel" },
      { op: "send", text: "Summarize" },
      { op: "approve", approval: "call-1" },
      { op: "undo" },
    ]);
  } finally {
    client.close();
  }
  assertEquals(updates.map((state) => state?.revision), [1]);
  assertEquals(agent.snapshot(), null);
  assertThrows(() => agent.logout(), Error, "closed");
});

function measurementTool(execute: AgentToolOptions["execute"]): AgentToolOptions {
  return {
    name: "measure",
    description: "Double a measurement",
    schema: { type: "object", properties: { value: { type: "number" } } },
    execute,
  };
}

function toolAck(id: string, op: "registered" | "unregistered" = "registered", error = "") {
  return { type: "AgentToolMessage", op, id, ok: !error, text: error };
}

function toolCall(id: string, callId: string, args = "{}") {
  return { type: "AgentToolMessage", op: "call", id, callId, arguments: args };
}

const measureInfo: AgentToolInfo = {
  id: "host-1", name: "measure", description: "Double a measurement", source: "remote",
  rule: "default", effective: "ask", alwaysAsk: false,
};

Deno.test("SDK permissions target the latest host registration, not a callback ID or stale snapshot", async () => {
  const socket = new MockWebSocket([agentMessage(1, { access: "standard", tools: [] })]);
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  const { agent } = client;
  try {
    assertThrows(() => agent.setToolPermission("measure", "ask"), Error, "Unknown");
    const registration = agent.registerTool(measurementTool(() => 2));
    const id = socket.toolMessages[0].id;
    socket.emitBatch([toolAck(id)]);
    socket.emitBatch([agentMessage(2, { access: "standard", tools: [measureInfo] })]);
    const unregister = await registration;
    const snapshot = agent.snapshot()!;
    snapshot.tools![0].id = "changed-by-consumer";
    agent.setToolPermission("measure", "deny");
    agent.setAccess("off");
    agent.resetPermissions();
    assertEquals(agent.snapshot()?.tools, [measureInfo]);
    assertEquals(agent.snapshot()?.access, "standard");

    const removal = unregister();
    const replacement: AgentToolInfo = { ...measureInfo, id: "host-2", source: "python" };
    socket.emitBatch([agentMessage(3, { access: "standard", tools: [replacement] })]);
    socket.emitBatch([toolAck(id, "unregistered")]);
    await removal;
    socket.emitBatch([agentMessage(2, { access: "standard", tools: [measureInfo] })]);
    agent.setToolPermission("measure", "allow");
    assertThrows(() => agent.setToolPermission("measure", "off" as never), TypeError);
    assertThrows(() => agent.setAccess("allow" as never), TypeError);
    assertEquals(socket.agentCommands, [
      { op: "permission", tool: "host-1", rule: "deny" }, { op: "access", access: "off" },
      { op: "resetPermissions" }, { op: "permission", tool: "host-2", rule: "allow" },
    ]);
  } finally {
    client.close();
  }
});

Deno.test("SDK requires explicit host opt-in and a dedicated idle command to skip approvals", async () => {
  const initial = { access: "standard" as const, tools: [measureInfo] };
  const socket = new MockWebSocket([agentMessage(1, initial)]);
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  const { agent } = client;
  try {
    assertThrows(() => agent.dangerouslySkipPermissions(), Error, "unavailable");
    socket.emitBatch([agentMessage(2, { ...initial, dangerousAvailable: false })]);
    assertThrows(() => agent.dangerouslySkipPermissions(), Error, "unavailable");
    const available = { ...initial, dangerousAvailable: true };
    socket.emitBatch([agentMessage(3, { ...available, phase: "running" })]);
    assertThrows(() => agent.dangerouslySkipPermissions(), Error, "during");
    socket.emitBatch([agentMessage(4, available)]);
    assertThrows(() => agent.setAccess("dangerous" as never), TypeError);
    agent.dangerouslySkipPermissions();
    assertEquals(agent.snapshot()?.access, "standard");
    const restricted = { ...measureInfo, source: "host" as const, alwaysAsk: true, effective: "allow" as const };
    const active = { access: "dangerous" as const, dangerousAvailable: true, tools: [restricted] };
    socket.emitBatch([agentMessage(5, active)]);
    assertEquals(agent.snapshot()?.access, "dangerous");
    assertThrows(() => agent.setToolPermission("measure", "allow"), Error, "session grant");
    socket.emitBatch([agentMessage(6, { ...active, dangerousAvailable: false })]);
    assertEquals(agent.snapshot()?.revision, 5);
    agent.setAccess("standard");
    socket.emitBatch([agentMessage(7, { ...initial, dangerousAvailable: false })]);
    assertThrows(() => agent.dangerouslySkipPermissions(), Error, "unavailable");
    assertEquals(socket.agentCommands, [{ op: "dangerouslySkipPermissions" }, { op: "access", access: "standard" }]);
  } finally {
    client.close();
  }
});

Deno.test("SDK session approval requires the current eligible request and standard access", async () => {
  const fixed = { ...measureInfo, source: "host" as const, alwaysAsk: true };
  const socket = new MockWebSocket([agentMessage(1, { access: "standard", tools: [fixed] })]);
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  const { agent } = client;
  try {
    assertThrows(() => agent.setToolPermission("measure", "allow"), Error, "session grant");
    const pending = { phase: "approval" as const, approval: { id: "approval-1", name: "measure", arguments: "{}" } };
    socket.emitBatch([agentMessage(2, { ...pending, access: "standard", tools: [fixed] })]);
    assertThrows(() => agent.allowForSession("approval-1"), Error, "unavailable");
    socket.emitBatch([agentMessage(3, { ...pending, access: "ask", tools: [measureInfo] })]);
    assertThrows(() => agent.allowForSession("approval-1"), Error, "unavailable");
    assertThrows(() => agent.setAccess("standard"), Error, "during");
    assertThrows(() => agent.resetPermissions(), Error, "during");
    socket.emitBatch([agentMessage(4, { ...pending, access: "standard", tools: [measureInfo] })]);
    assertThrows(() => agent.allowForSession("stale"), Error, "unavailable");
    agent.allowForSession("approval-1");
    assertEquals(socket.agentCommands, [{ op: "allow", approval: "approval-1" }]);
    assertEquals(agent.snapshot()?.approval, pending.approval);
  } finally {
    client.close();
  }
});

Deno.test("SDK revokes an acknowledged registration if its catalog publication never arrives", async () => {
  const socket = new MockWebSocket([agentMessage(1, { access: "standard", tools: [measureInfo] })]);
  const client = await connect("ws://localhost", { webSocketFactory: () => socket, timeoutMs: 10 });
  try {
    const registration = client.agent.registerTool(measurementTool(() => 1));
    const id = socket.toolMessages[0].id;
    socket.emitBatch([toolAck(id)]);
    await assertRejects(() => registration, Error, "Timed out");
    assertEquals(socket.toolMessages[1], { type: "WorkbenchAgentToolMessage", op: "unregister", id });
  } finally {
    client.close();
  }
});

Deno.test("SDK applies review argument bounds to trusted callbacks under ask-every-time access", async () => {
  const socket = new MockWebSocket([agentMessage(1, { access: "ask", tools: [] })]);
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  try {
    const registration = client.agent.registerTool({ ...measurementTool(() => 1), approval: false });
    const id = socket.toolMessages[0].id;
    socket.emitBatch([agentMessage(2, { access: "ask", tools: [measureInfo] }), toolAck(id)]);
    await registration;
    const args = JSON.stringify({ value: "é".repeat(32768) });
    const rejected = socket.nextToolMessage();
    socket.emitBatch([toolCall(id, "review", args)]);
    assertEquals(await rejected, {
      type: "WorkbenchAgentToolMessage", op: "result", id, callId: "review", ok: false,
      text: "Tool arguments are too large",
    });
    socket.emitBatch([agentMessage(3, { access: "standard", tools: [{ ...measureInfo, effective: "allow" }] })]);
    const accepted = socket.nextToolMessage();
    socket.emitBatch([toolCall(id, "trusted", args)]);
    assertEquals(await accepted, {
      type: "WorkbenchAgentToolMessage", op: "result", id, callId: "trusted", ok: true, text: "1",
    });
  } finally {
    client.close();
  }
});

Deno.test("SDK connects and runs tools on an assistant-only replay without a document", async () => {
  const initial = agentMessage(0);
  const socket = new MockWebSocket([initial]);
  const client = await connect("ws://localhost", { webSocketFactory: () => socket, timeoutMs: 100 });
  try {
    assertEquals(client.agent.snapshot(), initial.state);
    assertEquals(client.roots(), []);
    assertThrows(() => client.agent.setAccess("off"), Error, "unavailable");
    assertThrows(() => client.agent.dangerouslySkipPermissions(), Error, "unavailable");
    assertThrows(() => client.agent.setToolPermission("measure", "allow"), Error, "unavailable");
    assertThrows(() => client.agent.resetPermissions(), Error, "unavailable");
    assertThrows(() => client.agent.allowForSession("approval-1"), Error, "unavailable");
    assertEquals(socket.agentCommands, []);
    const registration = client.agent.registerTool(measurementTool(({ value }) => Number(value) * 2));
    const id = socket.toolMessages[0].id;
    socket.emitBatch([toolAck(id)]);
    const unregister = await registration;
    const reply = socket.nextToolMessage();
    socket.emitBatch([toolCall(id, "measurement", '{"value":6}')]);
    const result = await reply;
    assert(result.op === "result" && result.ok);
    assertEquals(result.text, "12");

    socket.emitBatch([{ type: "DocumentSnapshotMessage", revision: 7, roots: [], objects: {} }]);
    assertEquals(client.documentRevision(), 7);
    assertEquals(client.agent.snapshot(), initial.state);
    socket.close();
    await unregister();
    assertEquals(client.agent.snapshot(), null);
    assertThrows(() => client.agent.status(), Error, "closed");
  } finally {
    client.close();
  }
});

Deno.test("SDK rejects a close after an invalid assistant-only replay", async () => {
  const socket = new MockWebSocket([{ type: "AgentSnapshotMessage", state: { revision: 1 } }]);
  const connecting = connect("ws://localhost", { webSocketFactory: () => socket });
  queueMicrotask(() => socket.close());
  await assertRejects(() => connecting, Error, "WebSocket closed");
});

Deno.test("SDK dispatches acknowledged tools privately and unregisters exactly once", async () => {
  const socket = new MockWebSocket();
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  const calls: Record<string, unknown>[] = [];
  const options = measurementTool(async (args, signal) => {
    calls.push(args);
    await Promise.resolve();
    return { doubled: Number(args.value) * 2, aborted: signal.aborted };
  });
  const { agent } = client;
  try {
    await assertRejects(() => agent.registerTool(options), Error, "unavailable");
    socket.emitBatch([agentMessage(1)]);
    let updates = 0;
    agent.subscribe(() => updates++);
    client.subscribe(() => updates++);

    const registration = agent.registerTool(options);
    const request = socket.toolMessages[0];
    assert(request.op === "register");
    const { id } = request;
    assertEquals(request.approval, true);
    assertEquals(JSON.parse(request.schema), options.schema);
    await assertRejects(() => agent.registerTool(options), Error, "already registered");
    socket.emitBatch([toolAck(id, "unregistered"), toolCall(id, "early")]);

    const result = socket.nextToolMessage();
    const call = toolCall(id, "compute", '{"value":7}');
    socket.emitBatch([toolAck(id), call, call]);
    const unregister = await registration;
    assertEquals(await result, {
      type: "WorkbenchAgentToolMessage", op: "result", id, callId: "compute", ok: true,
      text: '{"doubled":14,"aborted":false}',
    });
    socket.emitBatch([call, toolCall("other", "foreign")]);
    await assertRejects(() => agent.registerTool(options), Error, "already registered");
    const disposals = [unregister(), unregister()];
    socket.emitBatch([toolAck(id, "registered", "stale"), toolCall(id, "late"), toolAck(id, "unregistered")]);
    await Promise.all(disposals);
    await unregister();
    socket.emitBatch([toolCall(id, "removed")]);
    await Promise.resolve();
    assertEquals(calls, [{ value: 7 }]);
    assertEquals(socket.toolMessages.map((message) => message.op), ["register", "result", "unregister"]);
    assertEquals(socket.agentCommands, []);
    assertEquals(updates, 0);
  } finally {
    client.close();
  }
  await assertRejects(() => agent.registerTool(options), Error, "closed");
});

Deno.test("SDK rejects invalid or refused tools and revokes timed-out registrations", async () => {
  const socket = new MockWebSocket();
  const client = await connect("ws://localhost", { webSocketFactory: () => socket, timeoutMs: 10 });
  const { agent } = client;
  try {
    socket.emitBatch([agentMessage(1)]);
    const options = measurementTool(() => "private");
    const invalid: Partial<AgentToolOptions>[] = [
      { name: "bad name" }, { description: "é".repeat(2049) }, { execute: undefined },
      { schema: { type: "array" } }, { schema: { type: "object", minimum: Infinity } },
    ];
    for (const fields of invalid) {
      await assertRejects(() => agent.registerTool({ ...options, ...fields }), TypeError);
    }
    assertEquals(socket.toolMessages, []);

    const denied = agent.registerTool(options);
    socket.emitBatch([toolAck(socket.toolMessages[0].id, "registered", "Tool sharing disabled")]);
    await assertRejects(() => denied, Error, "disabled");
    await assertRejects(() => agent.registerTool(options), Error, "Timed out");
    const expired = socket.toolMessages[1].id;
    assertEquals(socket.toolMessages[2], { type: "WorkbenchAgentToolMessage", op: "unregister", id: expired });

    const retry = agent.registerTool(options);
    const current = socket.toolMessages[3].id;
    assert(current !== expired);
    socket.emitBatch([toolAck(expired), toolCall(expired, "late"), toolAck(current)]);
    const unregister = await retry;
    await assertRejects(unregister, Error, "Timed out");
    assertEquals(socket.toolMessages.map((message) => message.op), [
      "register", "register", "unregister", "register", "unregister",
    ]);
  } finally {
    client.close();
  }
});

Deno.test("SDK disconnects when explicit or timeout-driven tool removal cannot be delivered", async () => {
  for (const acknowledged of [true, false]) {
    const socket = new MockWebSocket();
    const client = await connect("ws://localhost", { webSocketFactory: () => socket, timeoutMs: 10 });
    let disconnected = false;
    socket.addEventListener("close", () => disconnected = true);
    try {
      socket.emitBatch([agentMessage(1)]);
      const registration = client.agent.registerTool(measurementTool(() => "result"));
      socket.send = () => {
        throw new Error("Removal delivery failed");
      };
      if (acknowledged) {
        socket.emitBatch([toolAck(socket.toolMessages[0].id)]);
        const unregister = await registration;
        await assertRejects(unregister, Error, "Removal delivery failed");
      } else {
        await assertRejects(() => registration, Error);
      }
      assert(disconnected);
      assertEquals(client.agent.snapshot(), null);
    } finally {
      client.close();
    }
  }
});

Deno.test("SDK tools bound UTF-8 results and report invalid data without exposing exceptions", async () => {
  const socket = new MockWebSocket();
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  try {
    socket.emitBatch([agentMessage(1)]);
    const limit = "é".repeat(32768);
    const cycle: Record<string, AgentToolResult> = {};
    cycle.self = cycle;
    const values: Record<string, AgentToolResult> = {
      raw: "raw\ntext", limit, oversize: limit + "x", cycle, invalid: [NaN],
    };
    let executions = 0;
    const options = measurementTool(({ pick }) => {
      executions++;
      if (pick === "throw") throw new Error("private details");
      if (pick === "reject") return Promise.reject(new Error("private details"));
      return values[String(pick)];
    });
    const registration = client.agent.registerTool({ ...options, approval: false });
    const request = socket.toolMessages[0];
    assert(request.op === "register" && !request.approval);
    const { id } = request;
    socket.emitBatch([toolAck(id)]);
    await registration;
    const call = async (callId: string, args = JSON.stringify({ pick: callId })) => {
      const reply = socket.nextToolMessage();
      socket.emitBatch([toolCall(id, callId, args)]);
      const message = await reply;
      assert(message.op === "result");
      assertEquals([message.id, message.callId], [id, callId]);
      return message;
    };
    const raw = await call("raw", JSON.stringify({ pick: "raw", data: limit }));
    assert(raw.ok);
    assertEquals(raw.text, values.raw);
    const maximum = await call("limit");
    assert(maximum.ok);
    assertEquals(maximum.text, limit);
    for (const key of ["oversize", "cycle", "invalid", "missing", "throw", "reject"]) {
      const { ok, text } = await call(key);
      assert(!ok && text.length > 0 && text.length < 256 && !text.includes("private"));
    }
    const before = executions;
    assert(!(await call("broken", "{")).ok);
    assert(!(await call("array", "[]")).ok);
    assertEquals(executions, before);
  } finally {
    client.close();
  }
});

Deno.test("SDK aborts only matching calls and drops late results on cancellation, disposal and close", async () => {
  const socket = new MockWebSocket();
  const client = await connect("ws://localhost", { webSocketFactory: () => socket });
  try {
    socket.emitBatch([agentMessage(1)]);
    let started = Promise.withResolvers<AbortSignal>();
    let finish = Promise.withResolvers<string>();
    let executions = 0;
    const options = measurementTool((_args, signal) => {
      executions++;
      started.resolve(signal);
      return finish.promise;
    });
    const register = async () => {
      const registration = client.agent.registerTool(options);
      const id = socket.toolMessages.at(-1)!.id;
      socket.emitBatch([toolAck(id)]);
      return { id, unregister: await registration };
    };
    const { id, unregister } = await register();
    const cancel = { type: "AgentToolMessage", op: "cancel", id, callId: "first" };
    socket.emitBatch([toolCall(id, "replay"), agentMessage(2)], true);
    socket.emitBatch([toolCall(id, "skip"), { ...cancel, callId: "skip" }, toolCall(id, "first")]);
    const first = await started.promise;
    socket.emitBatch([{ ...cancel, id: "other" }, { ...cancel, callId: "other" }]);
    assert(!first.aborted);
    socket.emitBatch([cancel]);
    assert(first.aborted);
    finish.resolve("stale");

    started = Promise.withResolvers<AbortSignal>();
    finish = Promise.withResolvers<string>();
    socket.emitBatch([toolCall(id, "second")]);
    const second = await started.promise;
    socket.emitBatch([cancel]);
    assert(!second.aborted);
    const removed = unregister();
    assert(second.aborted);
    finish.resolve("removed");
    socket.emitBatch([toolAck(id, "unregistered")]);
    await removed;

    const next = await register();
    started = Promise.withResolvers<AbortSignal>();
    finish = Promise.withResolvers<string>();
    socket.emitBatch([toolCall(next.id, "third")]);
    const third = await started.promise;
    const other = client.agent.registerTool({ ...options, name: "other" });
    socket.emitBatch([toolAck(socket.toolMessages.at(-1)!.id)]);
    const removeOther = await other;
    const cleanup: Promise<void>[] = [];
    third.addEventListener("abort", () => cleanup.push(next.unregister(), removeOther()));
    const pending = client.agent.registerTool({ ...options, name: "pending" });
    socket.close();
    assert(third.aborted);
    finish.reject(new Error("late failure"));
    await assertRejects(() => pending, Error, "closed");
    await Promise.all(cleanup);
    await next.unregister();
    assertEquals(executions, 3);
    assertEquals(socket.toolMessages.map((message) => message.op), [
      "register", "unregister", "register", "register", "register",
    ]);
  } finally {
    client.close();
  }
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
    webSocketFactory: (_url, protocols) => {
      assertEquals(protocols, [`rmlui-visual-v${PROTOCOL_VERSION}`]);
      return new MockWebSocket();
    },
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
