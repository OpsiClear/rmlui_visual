import {
  assert,
  assertAlmostEquals,
  assertEquals,
  assertFalse,
  assertStringIncludes,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { parseUiConfig, serializeUiConfig } from "../protocol/config/uiConfigSchema.ts";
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

Deno.test("shared parity: view docking and stack restoration", () => {
  const doc = readFixture("view_layout_cases.json").docking;
  const { config, error } = parseUiConfig(doc.config);
  assert(config, error);
  const saved = JSON.parse(serializeUiConfig(config));
  const { views, containers } = saved.contributions;
  assertEquals(containers[0].policy.sidebarsOnly, true);
  assertFalse(Object.hasOwn(containers[2].policy, "sidebarsOnly"));
  assertFalse(Object.hasOwn(containers[2].policy, "hostManaged"));
  assertEquals(containers[3].policy.hostManaged, true);
  const layout = new ViewLayout(views, containers);
  assert(layout.restore(saved.workbench.layoutSnapshot));
  assertEquals(layout.area("tree"), "PrimarySideBar");
  assertEquals(layout.panelPosition(), "Right");
  assert(layout.canPlaceContainer("explorer", "PrimarySideBar"));
  assertFalse(layout.canPlaceContainer("explorer", "PrimarySideBar", ""));
  assertEquals(layout.containers("Panel"), ["output"]);
  assertEquals(layout.revealContainer("setup"), "");
  layout.reveal("account");
  layout.reveal("billing");
  assertEquals(layout.selected("Panel"), "billing");
  assert(layout.hostManaged("account"));
  assertFalse(layout.availableViews().includes("billing"));
  assertFalse(layout.canPlaceView("account", "setup", "billing", true));
  assertFalse(layout.canPlaceView("log", "setup"));
  assertFalse(layout.canPlaceContainer("setup", "Panel"));
  assertFalse(layout.canResetViewLocation("billing"));
  const live = layout.serialize();
  layout.close("account");
  layout.close("billing");
  const closed = layout.serialize();
  assert(layout.restore(live));
  assertEquals(layout.selected("Panel"), "billing");
  assert(layout.restore(closed));
  assertEquals(layout.containers("Panel"), ["output"]);
  assertEquals(layout.viewDestinations("stats"), ["tools"]);
  layout.close("notes");
  assertFalse(layout.canPlaceView("layers", "tools"));
  assertFalse(layout.canPlaceView("stats", "tools", "notes"));
  layout.reveal("notes");
  layout.setContainerAvailable("tools", false);
  assertEquals(layout.viewDestinations("stats"), []);
  assertFalse(layout.canPlaceView("stats", "tools"));
  assertFalse(layout.canPlaceContainer("explorer", "SecondarySideBar", "tools"));
  layout.setContainerAvailable("tools", true);
  layout.setViewCollapsed("notes", true);
  layout.setViewCollapsed("stats", true);
  for (const drop of doc.drops) {
    const { view, container, area, anchor = "", after, accept } = drop;
    const before = layout.serialize();
    const message = JSON.stringify(drop);
    const valid = view
      ? layout.canPlaceView(view, container, anchor, after)
      : layout.canPlaceContainer(container, area, anchor, after);
    assertEquals(valid, accept, message);
    assertEquals(layout.serialize(), before, message);
    const moved = view
      ? layout.placeView(view, container, anchor, after)
      : layout.placeContainer(container, area, anchor, after);
    assertEquals(moved, accept, message);
    if (!accept) assertEquals(layout.serialize(), before, message);
  }
  assertEquals(layout.homeIn("stats", "Panel"), "output");
  assertEquals(layout.viewDestinations("stats"), ["output"]);
  assert(layout.resizeStackPair("layers", "stats", 0.25));
  const snapshot = layout.serialize();
  assertEquals(snapshot, doc.expectedSnapshot);
  assert(layout.canResetViewLocation("stats"));
  layout.resetViewLocation("stats");
  assertEquals(layout.views("output"), ["log", "stats"]);
  assertFalse(layout.canResetViewLocation("stats"));
  assert(layout.canResetContainerLocation("explorer"));
  layout.reset();
  assertFalse(layout.canResetContainerLocation("explorer"));
  assertEquals(layout.area("tree"), "PrimarySideBar");
  assertEquals(layout.stackWeight("stats"), 1);
  assert(layout.restore(snapshot));
  assertEquals(layout.serialize(), snapshot);
  assertEquals(layout.containers("SecondarySideBar"), doc.expectedSideBar);
  assertEquals(layout.views("tools"), doc.expectedStack);
  assertEquals(layout.views("output"), doc.expectedOutput);
  assertEquals(layout.selected("SecondarySideBar"), "notes");
  assert(layout.viewCollapsed("notes"));
  assertFalse(layout.viewCollapsed("stats"));
  assertEquals(layout.stackWeight("stats"), 1.5);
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
      expectPolicy?: {
        menuControls: boolean;
        insetSidebars: boolean;
        quickOpenCollection: string;
        editorToolbar: boolean;
        toolbarTools: Readonly<Record<string, readonly string[]>>;
        toolbar: Record<string, unknown>;
      };
      expectSettings?: string[];
    }>
  ) {
    const res = parseUiConfig(entry.input);
    assert(res.config, `Valid ui_config failed: ${entry.name}: ${res.error}`);
    assertEquals(res.config.title, entry.expectTitle);
    assertEquals(res.config.mode, entry.expectMode);
    if (entry.expectSettings) {
      assertEquals(res.config.contributions?.settings?.map(({ id }) => id) ?? [], entry.expectSettings);
      const input = entry.input as Partial<Record<"contributions" | "workbench", { settings?: unknown }>>;
      const saved = JSON.parse(serializeUiConfig(res.config));
      assertEquals(saved.contributions?.settings, input.contributions?.settings, entry.name);
      assertEquals(saved.workbench?.settings, input.workbench?.settings, entry.name);
    }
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
    if (entry.expectPolicy) {
      const deps = viewDeps();
      applyToWorkbench({ type: "WorkbenchConfigMessage", config: entry.input }, deps);
      const store = deps.workbenchStore;
      assertEquals({
        menuControls: store.menuControls(),
        insetSidebars: store.insetSidebars(),
        quickOpenCollection: store.quickOpenCollection(),
        editorToolbar: store.editorToolbar(),
        toolbarTools: store.toolbarTools(),
        toolbar: Object.fromEntries(store.actionsAt("editor.title").map(({ definition }) =>
          [definition.id, definition.toolbar ?? null]
        )),
      }, entry.expectPolicy);
      assert(store.collections()[store.quickOpenCollection()]?.gallery);
      const saved = JSON.parse(serializeUiConfig(res.config));
      assertEquals(saved.contributions.actions, res.config.contributions?.actions);
      resetLayer1Session(deps);
      assertFalse(store.editorToolbar());
    }
  }
  for (const entry of doc.diagnosticCases as Array<{ input: unknown }>) {
    const res = parseUiConfig(entry.input);
    assert(res.config && res.diagnostics.length > 0);
  }
  for (const entry of doc.invalidCases as Array<{ name: string; input: unknown; expectSetting?: string }>) {
    const res = parseUiConfig(entry.input);
    assertFalse(Boolean(res.config), `Expected failure for ${entry.name}`);
    if (entry.expectSetting) assertStringIncludes(res.error ?? "", `"${entry.expectSetting}"`, entry.name);
  }
});

Deno.test("shared parity: protocol_cases.json covers all Layer 1 messages and DocumentStore applies them", () => {
  const doc = readFixture("protocol_cases.json") as {
    inbound: { type: unknown }[];
    outbound: { type: unknown }[];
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
  const scoped = { type: "WorkbenchTableInteractionMessage", viewId: "metrics", scope: "series:2", rowId: "row-1" };
  assert(isLayer1Message(scoped));
  assertFalse(isLayer1Message({ ...scoped, scope: 2 }));
  assertFalse(isLayer1Message({ type: "WorkbenchViewport2DCommandMessage", viewId: "map", command: "tool", tool: 42 }));
  applyToWorkbench({ ...fixture.steps.at(-1).snapshot, rows: [], removed: true }, deps);
  assertEquals(store.tables(), {});
});

Deno.test("viewport state opts into bounded CSS resize reports and interaction modes", () => {
  const { state, invalidation } = readFixture("viewport2d_cases.json");
  const deps = viewDeps();
  const flags = {
    reportSize: true, readOnly: true, emptyMessage: "Open an image", fitLayerId: "base", modified: true, cameraEpoch: 0,
  };
  applyToWorkbench({ ...state, ...flags }, deps);
  applyToWorkbench(invalidation, deps);
  const view = deps.workbenchStore.viewport2d().map;
  assertEquals(view.reportSize, true);
  assertEquals(view.readOnly, true);
  assertEquals(view.emptyMessage, flags.emptyMessage);
  assertEquals(view.fitLayerId, "base");
  assertEquals(view.cameraEpoch, 0);
  assertEquals(view.modified, true);
  applyToWorkbench(state, deps);
  assertEquals(deps.workbenchStore.viewport2d().map.reportSize, undefined);
  assertEquals(deps.workbenchStore.viewport2d().map.modified, undefined);
  assert(isLayer1Message({ ...state, modified: false }));
  assertFalse(isLayer1Message({ ...state, modified: "yes" }));
  assertFalse(isLayer1Message({ ...state, reportSize: "yes" }));
  assertFalse(isLayer1Message({ ...state, readOnly: 1 }));
  assertFalse(isLayer1Message({ ...state, emptyMessage: false }));
  assertFalse(isLayer1Message({ ...state, fitLayerId: 1 }));
  const move = { type: "WorkbenchViewport2DCommandMessage", viewId: "map", command: "setCamera", camera: state.camera };
  assert(isLayer1Message({ ...move, cameraEpoch: 0 }));
  for (const cameraEpoch of [-1, 1.5, 2 ** 32, "1", null]) {
    assertFalse(isLayer1Message({ ...state, cameraEpoch }));
    assertFalse(isLayer1Message({ ...move, cameraEpoch }));
  }
  const resize = { type: "WorkbenchViewport2DCommandMessage", viewId: "map", command: "resize", width: 821, height: 412 };
  assert(isLayer1Message(resize));
  for (const invalid of [undefined, 0, -1, 42.5, 65536, "640", NaN]) {
    assertFalse(isLayer1Message({ ...resize, width: invalid }));
    assertFalse(isLayer1Message({ ...resize, height: invalid }));
  }
});

Deno.test("viewport calibration is a complete physical axis pair or absent", () => {
  const { state, invalidation } = readFixture("viewport2d_cases.json");
  const deps = viewDeps();
  const spacing = { x: .25, y: .5 };
  const calibrated = {
    ...state, unitName: "px", unitsPerWorld: 1, micronsPerWorld: spacing, sourceScaleCaption: "Source 2:1",
  };
  assertFalse(isLayer1Message({ ...calibrated, sourceScaleCaption: 2 }));
  assert(isLayer1Message(calibrated));
  applyToWorkbench(calibrated, deps);
  applyToWorkbench(invalidation, deps);
  assertEquals(deps.workbenchStore.viewport2d().map.micronsPerWorld, spacing);
  assertEquals(deps.workbenchStore.viewport2d().map.sourceScaleCaption, "Source 2:1");
  applyToWorkbench(state, deps);
  assertEquals(deps.workbenchStore.viewport2d().map.micronsPerWorld, undefined);
  assertEquals(deps.workbenchStore.viewport2d().map.sourceScaleCaption, undefined);
  for (const invalid of [undefined, 0, -1, "2", null, NaN, Infinity]) {
    assertFalse(isLayer1Message({ ...state, micronsPerWorld: { x: invalid, y: .5 } }));
    assertFalse(isLayer1Message({ ...state, micronsPerWorld: { x: .25, y: invalid } }));
  }
});

Deno.test("viewport layers accept only bounded whole-pixel navigator budgets", () => {
  const { state, invalidation } = readFixture("viewport2d_cases.json");
  const withBudget = (overviewSourcePixelLimit: unknown) => ({
    ...state, layers: [{ ...state.layers[0], overviewSourcePixelLimit }],
  });
  assert(isLayer1Message(withBudget(1)));
  assert(isLayer1Message(withBudget(64 * 1024 * 1024)));
  for (const invalid of [0, -1, 1.5, 64 * 1024 * 1024 + 1, "8000000", null, NaN, Infinity]) {
    assertFalse(isLayer1Message(withBudget(invalid)));
  }
  const deps = viewDeps();
  applyToWorkbench(withBudget(8 * 1024 * 1024), deps);
  applyToWorkbench(invalidation, deps);
  assertEquals(deps.workbenchStore.viewport2d().map.layers[0].overviewSourcePixelLimit, 8 * 1024 * 1024);
  applyToWorkbench(state, deps);
  assertEquals(deps.workbenchStore.viewport2d().map.layers[0].overviewSourcePixelLimit, undefined);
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
