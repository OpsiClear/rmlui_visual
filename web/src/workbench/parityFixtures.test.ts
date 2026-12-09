import {
  assert,
  assertAlmostEquals,
  assertEquals,
  assertFalse,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { parseUiConfig } from "../protocol/config/uiConfigSchema.ts";
import { createDocumentStore } from "../protocol/documentStore.ts";
import {
  INBOUND_MESSAGE_TYPES,
  OUTBOUND_MESSAGE_TYPES,
} from "../protocol/generated/contracts.ts";
import {
  isLayer1InboundMessage,
  isLayer1Message,
} from "../protocol/layer1Messages.ts";
import {
  createLayer1BridgeState,
  createLayer1Sender,
  createLayer1ViewInteractions,
  handleLayer1Message,
  resetLayer1Session,
} from "../protocol/layer1Handler.ts";
import type {
  ActivityBarPosition,
  ContainerContribution,
  PanelAlignment,
  PanelPosition,
  SideBarPosition,
  ViewArea,
  ViewContribution,
} from "./types.ts";
import { ViewLayout } from "./viewLayout.ts";
import { evaluateWhenClause, parseWhenClause } from "./whenClause.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";

function readFixture(name: string) {
  return JSON.parse(
    Deno.readTextFileSync(
      new URL(`../../../tests/parity/${name}`, import.meta.url),
    ),
  );
}

Deno.test("shared parity: when_clause_cases.json", () => {
  const { cases } = readFixture("when_clause_cases.json") as {
    cases: Array<{
      name: string;
      expression: string;
      context: Record<string, unknown>;
      valid: boolean;
      expected: boolean;
    }>;
  };
  assert(cases.length >= 25);
  for (const entry of cases) {
    const parsed = parseWhenClause(entry.expression);
    assertEquals(
      parsed !== null,
      entry.valid,
      `Parse mismatch in ${entry.name}`,
    );
    if (!entry.valid) continue;
    assertEquals(
      evaluateWhenClause(entry.expression, entry.context),
      entry.expected,
      `Eval mismatch in ${entry.name}`,
    );
  }
});

Deno.test("shared parity: view_layout_cases.json", () => {
  const doc = readFixture("view_layout_cases.json");
  const views: ViewContribution[] = doc.views;
  const containers: ContainerContribution[] = doc.containers;
  const layout = new ViewLayout(views, containers);
  for (const container of doc.containers as Array<{ id: string; stacked?: boolean }>) {
    layout.setStacked(container.id, Boolean(container.stacked));
  }
  for (const step of doc.operations as Array<Record<string, unknown>>) {
    switch (step.op) {
      case "setActivityBarPosition":
        layout.setActivityBarPosition(step.value as ActivityBarPosition);
        break;
      case "setSideBarPosition":
        layout.setSideBarPosition(step.value as SideBarPosition);
        break;
      case "setPanelPosition":
        layout.setPanelPosition(step.value as PanelPosition);
        break;
      case "setPanelAlignment":
        layout.setPanelAlignment(step.value as PanelAlignment);
        break;
      case "resizePanel":
        layout.setExtent("Panel", {
          ...layout.extent("Panel"),
          fraction: (step.height as number) / (step.available as number),
        });
        break;
      case "setPanelMaximized":
        layout.setExtent("Panel", {
          ...layout.extent("Panel"),
          maximized: Boolean(step.value),
        });
        break;
      case "revealView":
        layout.reveal(step.id as string);
        break;
      case "setViewCollapsed":
        layout.setViewCollapsed(step.id as string, Boolean(step.value));
        break;
      case "setAreaCollapsed":
        layout.setCollapsed(step.area as ViewArea, Boolean(step.value));
        break;
    }
  }
  const serialized = layout.serialize();
  assert(serialized.startsWith("rmlui-visual-layout/4 "));
  assertEquals(serialized, doc.expectedSnapshot);
  const restored = new ViewLayout(views, containers);
  assert(restored.restore(serialized));
  assertEquals(restored.serialize(), serialized);

  const exp = doc.expectedChecks;
  assertEquals(restored.activityBarPosition(), exp.activityBarPosition);
  assertEquals(restored.sideBarPosition(), exp.sideBarPosition);
  assertEquals(restored.panelPosition(), exp.panelPosition);
  assertEquals(restored.panelAlignment(), exp.panelAlignment);
  assertEquals(restored.extent("Panel").maximized, exp.panelMaximized);
  assertAlmostEquals(
    restored.extent("Panel").fraction,
    exp.panelFractionApprox,
    1e-5,
  );
  assertEquals(restored.collapsed("PrimarySideBar"), exp.primarySideBarCollapsed);
  assertEquals(restored.preferredView("output"), exp.preferredOutputView);
  assertEquals(restored.viewCollapsed("console"), exp.consoleCollapsed);
  assertEquals(restored.visible("inspector"), exp.inspectorVisible);

  for (const bad of doc.invalidSnapshots as string[]) {
    assertFalse(restored.restore(bad));
    assertEquals(restored.serialize(), serialized);
  }
});

Deno.test("shared parity: ui_config_cases.json", () => {
  const doc = readFixture("ui_config_cases.json");
  for (
    const entry of doc.valid as Array<{
      name: string;
      input: unknown;
      expectTitle: string;
      expectMode: string;
      expectRowColor?: string;
      expectViewKinds?: Record<string, string>;
    }>
  ) {
    const res = parseUiConfig(entry.input);
    assert(res.config, `Valid ui_config failed: ${entry.name}: ${res.error}`);
    assertEquals(res.config.title, entry.expectTitle);
    assertEquals(res.config.mode, entry.expectMode);
    if (entry.expectRowColor) {
      const binding = res.config.views?.["scene.tree"];
      assert(binding?.kind === "collection" && binding.collection?.rows.length);
      assertEquals(binding.collection.rows[0].color, entry.expectRowColor);
    }
    if (entry.expectViewKinds) {
      const deps = viewDeps();
      applyToWorkbench({ type: "WorkbenchConfigMessage", config: entry.input }, deps);
      assertEquals(deps.workbenchStore.viewKinds(), entry.expectViewKinds);
      assertEquals(res.config.views?.metrics.tableBinding, "results");
      assertEquals(res.config.views?.tasks.jobsBinding, "queue");
      assertEquals(res.config.views?.map.viewport2dBinding, "overview");
      resetLayer1Session(deps);
      assertEquals(deps.workbenchStore.viewKinds(), {});
    }
  }
  for (const entry of doc.diagnosticCases as Array<{ input: unknown }>) {
    const res = parseUiConfig(entry.input);
    assert(res.config && res.diagnostics.length > 0);
  }
  for (const entry of doc.invalidCases as Array<{ name: string; input: unknown }>) {
    const res = parseUiConfig(entry.input);
    assertFalse(Boolean(res.config), `Expected failure for ${entry.name}`);
  }
});

Deno.test("shared parity: protocol_cases.json covers all Layer 1 messages and DocumentStore applies them", () => {
  const doc = readFixture("protocol_cases.json") as {
    inbound: Array<Record<string, unknown>>;
    outbound: Array<Record<string, unknown>>;
  };
  const store = createDocumentStore();
  const seenInbound = new Set<string>();
  for (const msg of doc.inbound) {
    const type = String(msg.type);
    seenInbound.add(type);
    assert(isLayer1InboundMessage(msg), `isLayer1InboundMessage rejected ${type}`);
    const typed = msg;
    if (typed.type === "DocumentSnapshotMessage") store.applySnapshot(typed);
    else if (typed.type === "DocumentPatchMessage") store.applyPatch(typed);
    else if (typed.type === "SelectionSnapshotMessage") store.applySelection(typed);
    else if (typed.type === "TimelineStateMessage") store.applyTimelineState(typed);
    else if (typed.type === "EvaluatedValuesMessage") store.applyEvaluated(typed);
    else if (typed.type === "StreamFrameMessage") store.applyStreamFrame(typed);
  }
  assertEquals(seenInbound.size, INBOUND_MESSAGE_TYPES.length);
  for (const expected of INBOUND_MESSAGE_TYPES) {
    assert(seenInbound.has(expected), `Missing inbound fixture ${expected}`);
  }
  assertEquals(store.revision(), 2);
  assertEquals(store.selectedObjectId(), "cube-1");

  const seenOutbound = new Set(doc.outbound.map((m) => String(m.type)));
  assertEquals(seenOutbound.size, OUTBOUND_MESSAGE_TYPES.length);
  for (const expected of OUTBOUND_MESSAGE_TYPES) {
    assert(seenOutbound.has(expected), `Missing outbound fixture ${expected}`);
  }
  for (const msg of doc.outbound) {
    assert(isLayer1Message(msg), `isLayer1Message rejected ${msg.type}`);
    assertFalse(isLayer1InboundMessage(msg));
  }
});

function viewDeps() {
  return {
    state: createLayer1BridgeState(),
    workbenchStore: createWorkbenchStore({}),
    documentStore: createDocumentStore(),
    setServerDefaultVSCodeTheme: () => {},
    setColorCustomizations: () => {},
  };
}

function applyToWorkbench(message: unknown, deps: ReturnType<typeof viewDeps>) {
  assert(isLayer1InboundMessage(message));
  handleLayer1Message(message, deps);
}

Deno.test("shared parity: table pages, range selection, removal and Layer 1 senders", () => {
  const fixture = readFixture("table_cases.json");
  const deps = viewDeps();
  const store = deps.workbenchStore;
  for (const { snapshot } of fixture.steps) {
    applyToWorkbench(snapshot, deps);
    const { type: _type, ...expected } = snapshot;
    assertEquals(store.tables().metrics, expected);
    assertFalse(isLayer1Message({ ...snapshot, query: { ...snapshot.query, offset: -1 } }));
  }
  let connected = true;
  const sent: unknown[] = [];
  const interactions = createLayer1ViewInteractions(
    store, deps.documentStore, deps.state, createLayer1Sender((msg) => sent.push(msg)), () => connected,
  );
  interactions.interactTable({ viewId: "metrics", rowId: "row-1", shift: true });
  interactions.sendJobCommand({ viewId: "tasks", jobId: "build", command: "cancel" });
  interactions.respondDialog({ dialogId: "save", actionId: "apply", selectedPath: "output.dat" });
  interactions.sendViewport2DCommand({
    viewId: "map", command: "setCamera",
    camera: { centerX: 256, centerY: 256, zoom: 1, rotationDeg: 45, planeZ: 0, planeT: 0 },
  });
  connected = false;
  interactions.sendJobCommand({ viewId: "tasks", jobId: "build", command: "cancel" });
  assertEquals(sent, readFixture("protocol_cases.json").outbound.slice(-4));
  assertFalse(isLayer1Message({ type: "WorkbenchTableInteractionMessage", viewId: "metrics" }));
  assertFalse(isLayer1Message({ type: "WorkbenchViewport2DCommandMessage", viewId: "map", command: "tool", tool: 42 }));
  applyToWorkbench({ ...fixture.steps.at(-1).snapshot, rows: [], removed: true }, deps);
  assertEquals(store.tables(), {});
});

Deno.test("shared parity: viewport invalidation and view session cleanup", () => {
  const fixture = readFixture("viewport2d_cases.json");
  const deps = viewDeps();
  const store = deps.workbenchStore;
  applyToWorkbench(fixture.state, deps);
  assertEquals(store.viewport2d().map.vectors[0].geometry.holes[0][0], { x: 1, y: 1 });
  assertEquals(store.viewport2d().map.camera.planeT, 4);
  applyToWorkbench(fixture.invalidation, deps);
  assertEquals(store.viewport2d().map.layers[0].revision, 3);
  const first = fixture.invalidation.dirtyWorldBounds;
  const second = { minX: 8, minY: 9, maxX: 10, maxY: 11 };
  applyToWorkbench({ ...fixture.invalidation, dirtyWorldBounds: second }, deps);
  applyToWorkbench(fixture.state, deps);
  applyToWorkbench({ ...fixture.invalidation, revision: 2 }, deps);
  assertEquals(store.viewport2d().map.layers[0].revision, 3);
  assertEquals(store.consumeViewport2dInvalidations("map").base, {
    revision: 3, rects: [first, second], fullLayer: false,
  });
  assertEquals(store.consumeViewport2dInvalidations("map"), {});
  applyToWorkbench({ ...fixture.invalidation, dirtyWorldBounds: undefined }, deps);
  applyToWorkbench({ ...fixture.invalidation, dirtyWorldBounds: second }, deps);
  assertEquals(store.consumeViewport2dInvalidations("map").base, {
    revision: 3, rects: [], fullLayer: true,
  });
  applyToWorkbench({ ...fixture.state, layers: [] }, deps);
  applyToWorkbench(fixture.state, deps);
  assertEquals(store.viewport2d().map.layers[0].revision, 1);
  assertFalse(isLayer1Message({ ...fixture.invalidation, dirtyWorldBounds: [0, 0, 1, 1] }));

  const messages = readFixture("protocol_cases.json").inbound as Array<Record<string, unknown>>;
  const dialog = messages.find((msg) => msg.type === "DialogStateMessage")!;
  applyToWorkbench(dialog, deps);
  assertEquals(store.dialog()?.id, "save");
  applyToWorkbench({ ...dialog, open: false }, deps);
  assertEquals(store.dialog(), null);
  for (const type of ["TableSnapshotMessage", "JobsSnapshotMessage", "DialogStateMessage"]) {
    applyToWorkbench(messages.find((msg) => msg.type === type), deps);
  }
  resetLayer1Session(deps);
  assertEquals(store.tables(), {});
  assertEquals(store.jobs(), {});
  assertEquals(store.dialog(), null);
  assertEquals(store.viewport2d(), {});
  assertEquals(store.viewport2dInvalidations(), {});
});
