import { decode, encode } from "@msgpack/msgpack";
import { assert, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import type { ColorCustomizations } from "../theme/colorResolver.ts";
import { shouldShowEditorTabBar } from "../workbench/editorGroups.ts";
import type { CollectionGallery } from "../workbench/types.ts";
import { createWorkbenchStore } from "../workbench/workbenchStore.ts";
import { createDocumentStore } from "./documentStore.ts";
import {
  bindLayer1Workbench,
  createLayer1BridgeState,
  createLayer1Sender,
  createLayer1ViewInteractions,
  handleLayer1Message,
  resetLayer1Session,
} from "./layer1Handler.ts";
import {
  type DocumentSnapshotMessage,
  isLayer1InboundMessage,
  isLayer1Message,
  type Layer1InboundMessage,
} from "./layer1Messages.ts";
import { PROPERTY_IMAGE_LIMIT } from "./generated/contracts.ts";

function testBridge(run: (bridge: ReturnType<typeof harness>) => void) {
  return () =>
    createRoot((dispose: () => void) => {
      const bridge = harness();
      try {
        run(bridge);
      } finally {
        bridge.unsubscribe();
        dispose();
      }
    });
}

function harness() {
  const workbenchStore = createWorkbenchStore({ initialPrimaryViewport: false }, { createSignal });
  const documentStore = createDocumentStore({
    batch,
    createSignal,
  });
  const state = createLayer1BridgeState();
  const themes: (string | null)[] = [];
  const liveThemes: (string | null)[] = [];
  const operatorResults: string[] = [];
  const overrides: ColorCustomizations[] = [];
  const diagnostics: string[] = [];
  const outgoing: unknown[] = [];
  const sender = createLayer1Sender((msg) => outgoing.push(msg));
  const [connected, setConnected] = createSignal(true);
  const deps = {
    workbenchStore,
    documentStore,
    state,
    setServerDefaultVSCodeTheme: (theme: string | null) => themes.push(theme),
    setServerLiveTheme: (theme: string | null) => liveThemes.push(theme),
    onOperatorResult: (msg: { id: string; done: boolean; error: string; reason: string }) => {
      operatorResults.push(`${msg.id}:${msg.done}:${msg.error || msg.reason}`);
    },
    setColorCustomizations: (colors: ColorCustomizations) =>
      overrides.push(colors),
    onDiagnostic: (message: string) => diagnostics.push(message),
  };
  const unsubscribe = bindLayer1Workbench(
    workbenchStore,
    state,
    sender,
    connected,
    documentStore,
  );
  return {
    ...deps,
    themes,
    liveThemes,
    operatorResults,
    overrides,
    diagnostics,
    outgoing,
    unsubscribe,
    sender,
    setConnected,
    views: createLayer1ViewInteractions(
      workbenchStore,
      documentStore,
      state,
      sender,
      connected,
    ),
    handle: (message: Layer1InboundMessage) => {
      assertEquals(isLayer1Message(message), true);
      handleLayer1Message(message, deps);
    },
    reset: () => resetLayer1Session(deps),
  };
}

function dockUpdate(message: unknown) {
  assert(isLayer1Message(message) && message.type === "WorkbenchLayoutUpdateMessage" && message.requestId);
  return message;
}

const config: Layer1InboundMessage = {
  type: "WorkbenchConfigMessage",
  config: {
    schemaVersion: 1,
    title: "Remote",
    contributions: {
      views: [{ id: "scene.tree", defaultArea: "PrimarySideBar" }],
      actions: [{ id: "studio.test", title: "Test" }, {
        id: "edit.undo",
        title: "Undo",
      }],
    },
    views: {
      "scene.tree": { kind: "collection", title: "Live Scene" },
      "inspector.properties": { kind: "propertyPanel" },
    },
  },
};

const snapshot: DocumentSnapshotMessage = {
  type: "DocumentSnapshotMessage",
  revision: 1,
  roots: ["world"],
  objects: {
    world: {
      id: "world",
      type: "scene",
      parent: "",
      children: ["camera"],
      properties: {},
    },
    camera: {
      id: "camera",
      type: "camera",
      parent: "world",
      children: [],
      properties: {
        lens: 35,
        target: { $type: "ref", id: "world" },
        start: { $type: "time", flicks: 1 },
      },
    },
  },
};

const scene: DocumentSnapshotMessage = {
  type: "DocumentSnapshotMessage",
  revision: 1,
  roots: ["cube"],
  objects: {
    cube: { id: "cube", type: "cube", parent: "", children: [], properties: {} },
  },
};

const mapConfig = {
  schemaVersion: 1,
  contributions: { views: [{ id: "map", defaultArea: "Editor", fixedContainer: true }] },
  views: { map: { kind: "viewport2d" } },
};

Deno.test(
  "Cold live sessions and 2D replays never acquire a 3D editor from unrelated messages",
  testBridge(({ handle, reset, workbenchStore: store, outgoing }) => {
    const tabs = () => store.editorLeaves().flatMap((group) => group.tabs.map((tab) => tab.id));
    const empty = { ...scene, roots: [], objects: {} };
    assertEquals(tabs(), []);
    handle({ type: "ThemeTokensMessage", theme: { colors: {} } });
    handle({ type: "LayoutSnapshotMessage", snapshot: store.serializeLayout() });
    handle({ type: "SelectionSnapshotMessage", primary: "cube", objects: ["cube"] });
    handle(empty);
    handle({ type: "WorkbenchConfigMessage", config: { schemaVersion: 2 } });
    assertEquals(tabs(), []);
    handle(config);
    handle({
      ...scene,
      roots: ["controls"],
      objects: { controls: { id: "controls", type: "gui_folder", parent: "", children: [], properties: {} } },
    });
    assertEquals(tabs(), []);
    for (let replay = 0; replay < 2; replay++) {
      handle({ type: "WorkbenchConfigMessage", config: mapConfig });
      assertEquals(tabs(), ["map"]);
      handle(scene);
      assertEquals(tabs(), ["map"]);
      assertEquals(store.activeEditorGroup().activeTabId, "map");
      reset();
      assertEquals(tabs(), []);
      assertEquals(store.activeEditorGroup().activeTabId, null);
      assertEquals(store.parkedEditorLeaves(), []);
      handle(empty);
      assertEquals(tabs(), []);
    }
    assertEquals(outgoing, []);
  }),
);

Deno.test(
  "Explicit 3D and mixed bindings take precedence over the document and retire on reset",
  testBridge(({ handle, reset, workbenchStore: store }) => {
    const model = { kind: "viewport3d" };
    handle({ type: "WorkbenchConfigMessage", config: { schemaVersion: 1, views: { model } } });
    handle({ ...scene, roots: [], objects: {} });
    assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
    for (const views of [{ ...mapConfig.views, model }, { model, ...mapConfig.views }]) {
      handle({ type: "WorkbenchConfigMessage", config: { ...mapConfig, views } });
      assertEquals(store.activeEditorGroup().tabs.map(({ id }) => id), ["viewer3d", "map"]);
      assertEquals(store.activeEditorGroup().activeTabId, "map");
    }
    handle({ type: "WorkbenchConfigMessage", config: mapConfig });
    assertEquals(store.primaryViewportEnabled(), false);
    handle({ type: "WorkbenchConfigMessage", config: { schemaVersion: 1, views: { model } } });
    assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
    reset();
    assertEquals(store.primaryViewportEnabled(), false);
  }),
);

Deno.test(
  "A named 3D editor keeps its singleton placement and drops host metadata on return to a document-only scene",
  testBridge(({ handle, workbenchStore: store }) => {
    const configure = (id: string, title: string) => handle({
      type: "WorkbenchConfigMessage",
      config: {
        schemaVersion: 1,
        contributions: { views: [{ id, title, defaultArea: "Editor" }] },
        views: { auxiliary: { kind: "viewport3d" }, [id]: { kind: "viewport3d" } },
      },
    });
    configure("model.a", "Perspective");
    handle(scene);
    const group = store.activeEditorGroup();
    assert(shouldShowEditorTabBar(group));
    assertEquals(group.tabs.map(({ id, viewId, title }) => [id, viewId, title]), [
      ["viewer3d", "model.a", "Perspective"],
    ]);
    assert(store.invokeAction("local.editor.close"));
    handle(scene);
    assertEquals(store.activeEditorGroup().tabs, []);
    assert(store.invokeAction("local.editor.reopenClosed"));
    assertEquals(store.activeEditorGroup().tabs[0].viewId, "model.a");
    assert(store.invokeAction("local.editor.pin"));
    store.openEditorTab({ id: "notes", title: "Notes", kind: "custom", dirty: true });
    store.splitEditorGroup("horizontal", group.id, "viewer3d");
    const second = store.activeEditorGroupId();
    store.activateEditorTab(group.id, "notes");
    configure("model.a", "Top");
    assertEquals(store.editorPrompt(second).items.map((item) => item.title), ["Top"]);
    configure("model.b", "Front");
    assertEquals(store.activeEditorGroup().activeTabId, "notes");
    assertEquals(store.editorLeaves().map((leaf) => leaf.tabs.map((tab) => tab.id)), [["notes"], ["viewer3d"]]);
    const viewer = store.editorLeaves()[1].tabs[0];
    assertEquals([viewer.viewId, viewer.title, viewer.pinned], ["model.b", "Front", true]);
    handle(config);
    const fallback = store.editorLeaves()[1].tabs[0];
    assertEquals([fallback.viewId, fallback.title, fallback.pinned], [undefined, "3D Viewport", true]);
    assertEquals(store.activeEditorGroup().activeTabId, "notes");
  }),
);

Deno.test(
  "View restores a closed scene group but cannot resurrect it after a fixed or 2D replacement",
  testBridge(({ handle, workbenchStore: store, reset }) => {
    const configure = (fixedContainer: boolean) => handle({
      type: "WorkbenchConfigMessage",
      config: {
        schemaVersion: 1,
        workbench: { editorToolbar: true },
        contributions: { views: [{ id: "model", defaultArea: "Editor", fixedContainer }] },
        views: { model: { kind: "viewport3d" } },
      },
    });
    const show = "local.editor.showViewport";
    configure(false);
    const left = store.activeEditorGroupId();
    store.openEditorTab({ id: "notes", title: "Notes", kind: "custom", dirty: true });
    store.splitEditorGroup("horizontal", left, "viewer3d");
    const right = store.activeEditorGroupId();
    store.closeEditorGroup(right);
    handle(scene);
    assertEquals(store.editorLeaves().map(({ id }) => id), [left]);
    assertEquals(store.activeEditorGroup().activeTabId, "notes");
    assert(store.invokeAction(show));
    assertEquals(store.activeEditorGroupId(), right);
    assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
    assertEquals(store.invokeAction("local.editor.reopenClosed"), false);
    store.closeEditorGroup(right);
    configure(true);
    store.activateEditorTab(left, "viewer3d");
    assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
    assertEquals(store.invokeAction("local.editor.close"), false);
    assertEquals(store.invokeAction("local.editor.reopenClosed"), false);
    handle({ type: "WorkbenchConfigMessage", config: mapConfig });
    handle(scene);
    assertEquals(store.primaryViewportEnabled(), false);
    assertEquals(store.invokeAction(show), false);
    configure(false);
    assert(store.invokeAction(show));
    assert(store.invokeAction("local.editor.close"));
    reset();
    assertEquals(store.invokeAction(show), false);
    assertEquals(store.invokeAction("local.editor.reopenClosed"), false);
    assertEquals(store.activeEditorGroup().activeTabId, "notes");
  }),
);

Deno.test(
  "Document-only scenes open 3D from snapshots and patches without leaking across hosts",
  testBridge(({ handle, reset, workbenchStore: store }) => {
    handle(scene);
    assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
    handle(config);
    assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
    handle({ type: "WorkbenchConfigMessage", config: mapConfig });
    assertEquals(store.activeEditorGroup().tabs.map(({ id }) => id), ["map"]);
    reset();
    handle(config);
    assertEquals(store.primaryViewportEnabled(), false);
    handle({
      ...scene,
      type: "DocumentPatchMessage",
      replaced: false,
      changes: [{ id: "cube", created: true, removed: false, moved: false, properties: [] }],
    });
    assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
    reset();
    handle(scene);
    assertEquals(store.primaryViewportEnabled(), true);
    reset();
    assertEquals(store.activeEditorGroup().tabs, []);
    handle({ type: "WorkbenchConfigMessage", config: mapConfig });
    assertEquals(store.activeEditorGroup().activeTabId, "map");
  }),
);

Deno.test(
  "Layer 1 applies config and theme and suppresses remote layout echoes only",
  testBridge((bridge) => {
    const { state, workbenchStore: store } = bridge;
    assertEquals(state.hasLayer1Session(), false);
    store.toggleArea("Panel");
    assertEquals(bridge.outgoing, []);
    bridge.handle(config);
    assertEquals(state.hasLayer1Session(), true);
    assertEquals(store.titleBar().title, "Remote");
    assertEquals(store.viewLayout().hasView("scene.tree"), true);
    assertEquals(bridge.outgoing, []);
    bridge.handle({
      type: "WorkbenchConfigMessage",
      config: { schemaVersion: 2 },
    });
    assertEquals(bridge.diagnostics.length, 1);
    assertEquals(store.titleBar().title, "Remote");

    const theme = {
      name: "Native",
      type: "hcLight" as const,
      colors: { "editor.background": "#ffffff" },
      presetColors: { "dark-2026": { "editor.background": "#112233" } },
    };
    const customizations = {
      "sideBar.background": null,
      "editor.foreground": "#000000",
    };
    bridge.handle({ type: "ThemeTokensMessage", theme, customizations });
    assertEquals(bridge.themes.at(-1), JSON.stringify(theme));
    assertEquals(bridge.overrides.at(-1), customizations);
    bridge.handle({ type: "ThemeTokensMessage", theme });
    assertEquals(bridge.overrides.at(-1), {});

    const layout = store.viewLayout();
    layout.setPanelPosition("Right");
    const observed: boolean[] = [];
    const unsubscribe = store.onLayoutChange(() =>
      observed.push(state.isApplyingRemoteLayout())
    );
    bridge.handle({
      type: "LayoutSnapshotMessage",
      snapshot: layout.serialize(),
    });
    assertEquals(store.panelPosition(), "Right");
    assertEquals(bridge.outgoing, []);
    assertEquals(observed, [true]);
    assertEquals(state.isApplyingRemoteLayout(), false);

    store.toggleArea("Panel");
    assertEquals(dockUpdate(bridge.outgoing[0]).snapshot, store.serializeLayout());
    store.invokeAction("workbench.action.togglePanel");
    assertEquals(dockUpdate(bridge.outgoing[1]).snapshot, store.serializeLayout());
    assertEquals(bridge.outgoing.length, 2);
    store.invokeAction("studio.test", { view: "scene.tree" });
    store.invokeAction("edit.undo");
    assertEquals(bridge.outgoing.slice(2), [
      {
        type: "WorkbenchActionInvokeMessage",
        id: "studio.test",
        context: { view: "scene.tree" },
      },
      { type: "WorkbenchActionInvokeMessage", id: "edit.undo", context: {} },
    ]);
    bridge.setConnected(false);
    store.toggleArea("Panel");
    store.invokeAction("studio.test");
    assertEquals(bridge.outgoing.length, 4);
    unsubscribe();
  }),
);

Deno.test(
  "Interleaved dock acknowledgements never reverse the next Toggle Panel command",
  testBridge(({ handle, workbenchStore: store, documentStore, outgoing }) => {
    handle({
      type: "WorkbenchConfigMessage",
      config: {
        schemaVersion: 1,
        contributions: { views: [{ id: "timeline", defaultArea: "Panel", openByDefault: true }] },
        views: { timeline: { kind: "custom" } },
      },
    });
    handle({ type: "LayoutSnapshotMessage", snapshot: store.serializeLayout() });
    handle({
      type: "TimelineStateMessage", sequenceId: "seq", timeFlicks: 0, startFlicks: 0,
      durationFlicks: 705_600_000, rateNumerator: 24, rateDenominator: 1, playing: false, loop: true, keyTimesFlicks: [0],
    });
    const toggle = () => assert(store.invokeAction("workbench.action.togglePanel"));
    const ack = (index: number) => {
      const { requestId, snapshot } = dockUpdate(outgoing[index]);
      handle({ type: "LayoutSnapshotMessage", requestId, snapshot: `  ${snapshot} ` });
    };
    store.setAreaCollapsed("Panel", true);
    toggle();
    ack(0);
    assertEquals(store.panelCollapsed(), false);
    toggle();
    ack(1);
    assertEquals(store.panelCollapsed(), true);
    assertEquals(documentStore.timelineState()?.keyTimesFlicks, [0]);
    toggle();
    ack(2);
    ack(3);
    assertEquals(store.panelCollapsed(), false);
    assertEquals(store.selectedContainer("Panel"), "timeline");
    assertEquals(outgoing.length, 4);
  }),
);

Deno.test(
  "Native and peer layouts apply between local edits; only the newest reply can correct them",
  testBridge(({ handle, workbenchStore: store, outgoing }) => {
    handle(config);
    const host = store.viewLayout();
    handle({ type: "LayoutSnapshotMessage", snapshot: host.serialize() });
    store.setPanelPosition("Top");
    store.setPanelPosition("Right");
    const first = dockUpdate(outgoing[0]), last = dockUpdate(outgoing[1]);
    host.setPanelPosition("Left");
    handle({ type: "LayoutSnapshotMessage", snapshot: host.serialize() });
    assertEquals(store.panelPosition(), "Left");
    handle({ type: "LayoutSnapshotMessage", requestId: first.requestId, snapshot: first.snapshot });
    assertEquals(store.panelPosition(), "Left");
    handle({ type: "LayoutSnapshotMessage", requestId: last.requestId, snapshot: last.snapshot });
    assertEquals(store.panelPosition(), "Right");
    store.setPanelPosition("Top");
    handle({ type: "LayoutSnapshotMessage", requestId: dockUpdate(outgoing[2]).requestId, snapshot: host.serialize() });
    assertEquals(store.panelPosition(), "Left");
    assertEquals(outgoing.length, 3);
  }),
);

Deno.test(
  "Dropped dock edits roll back to the last commit on resume, not the pre-session layout",
  testBridge(({ handle, reset, state, workbenchStore: store, outgoing }) => {
    const local = store.serializeLayout();
    handle(config);
    handle({ type: "LayoutSnapshotMessage", snapshot: store.serializeLayout() });
    store.setPanelPosition("Top");
    store.setPanelPosition("Right");
    const first = dockUpdate(outgoing[0]);
    handle({ type: "LayoutSnapshotMessage", requestId: first.requestId, snapshot: first.snapshot });
    state.setLayer1Active(false);
    state.withRemoteLayout(() => state.layout.disconnect(store));
    state.setLayer1Active(true);
    assertEquals(store.panelPosition(), "Top");
    handle({ type: "LayoutSnapshotMessage", snapshot: dockUpdate(outgoing[1]).snapshot });
    assertEquals(store.panelPosition(), "Right");
    store.setPanelPosition("Left");
    handle(config);
    const replacement = store.serializeLayout();
    const dropped = dockUpdate(outgoing[2]);
    handle({ type: "LayoutSnapshotMessage", requestId: dropped.requestId, snapshot: dropped.snapshot });
    assertEquals(store.serializeLayout(), replacement);
    reset();
    assertEquals(store.serializeLayout(), local);
    assertEquals(outgoing.length, 3);
  }),
);

Deno.test(
  "Delayed dialog updates and dismissals cannot replace the active request",
  testBridge(({ handle, workbenchStore: store }) => {
    handle(config);
    const prompt = {
      type: "DialogStateMessage" as const, id: "rename", revision: 3, open: true,
      kind: "prompt" as const, title: "Rename", message: "Name", actions: [],
      promptValue: "Current", placeholder: "", defaultPath: "", filters: "", fileMode: "openFile" as const,
    };
    handle(prompt);
    handle({ ...prompt, revision: 2, promptValue: "Stale" });
    handle({ ...prompt, revision: 2, open: false });
    handle({ ...prompt, id: "other", open: false });
    assertEquals(store.dialog()?.promptValue, "Current");
    handle({ ...prompt, open: false });
    assertEquals(store.dialog(), null);
    handle({ ...prompt, revision: 0 });
    assertEquals(store.dialog()?.revision, 0);
    handle({ ...prompt, id: "", revision: 0, open: false });
    assertEquals(store.dialog(), null);
  }),
);

const mapViewport = {
  type: "Viewport2DStateMessage" as const, viewId: "a", revision: 1,
  camera: { centerX: 45, centerY: 55, rotationDeg: 0, planeZ: 0, planeT: 0, zoom: 3 },
  activeTool: "select" as const, unitName: "px", unitsPerWorld: 1, vectors: [],
  layers: [{
    id: "tile", label: "Image", kind: "pyramid" as const, visible: true, opacity: 1, blend: "normal" as const,
    width: 512, height: 384, pixelSize: 1, tileSize: 256, levelScales: [1], maxLevel: 0,
    channels: [], palette: [], outlineWidthPx: 1, tileUrlTemplate: "/tiles/{level}/{x}/{y}", revision: 1,
  }],
};

Deno.test(
  "A fixed editor names only the document in its bound viewport, clearing the caption with the image",
  testBridge(({ handle, workbenchStore: store }) => {
    handle({ type: "WorkbenchConfigMessage", config: {
      ...mapConfig, title: "Lab",
      views: { map: { kind: "viewport2d", title: "Canvas", viewport2dBinding: "a" } },
    } });
    handle({ ...mapViewport, viewId: "map" });
    assertEquals(store.windowTitle("Viewer", true), "Lab");
    handle({ ...mapViewport, modified: true, layers: [{ ...mapViewport.layers[0], label: "Sample.svs" }] });
    assertEquals(store.windowTitle("Viewer", true), "• Sample.svs — Lab");
    assertEquals(store.windowTitle("Viewer", false), "Lab");
    handle({ ...mapViewport, revision: 2, layers: [], emptyMessage: "Nothing open" });
    assertEquals(store.windowTitle("Viewer", true), "Lab");
  }),
);

Deno.test(
  "Window captions follow the active host document without renaming the launcher or exposing view IDs",
  testBridge(({ handle, workbenchStore: store, reset }) => {
    const title = () => store.windowTitle("Viewer", true);
    const workbench = { titleBar: { title: "Find images" } };
    handle({ type: "WorkbenchConfigMessage", config: { ...mapConfig, title: "$(add) Lab", workbench } });
    assertEquals(store.titleBar().title, "Find images");
    assertEquals(title(), "Lab");
    const tab = (id: string, title: string, modified: boolean) => ({
      id, title, modified, selected: modified, pinned: false, preview: false, closable: true,
      sourceItem: "", split: "" as const,
    });
    handle({
      type: "LayoutSnapshotMessage", snapshot: "",
      editorSession: {
        viewId: "map", sourceView: "", revision: 1, grid: "rmlui-visual-grid/1 L 30",
        focused: 0, maximized: false,
        groups: [{
          active: "slide:1", locked: false,
          tabs: [tab("slide:1", "$(add).svs", true), tab("slide:2", "Tissue.svs", false), tab("slide:3", "slide:3", false)],
        }],
      },
    });
    assertEquals(title(), "• $(add).svs — Lab");
    store.activateEditorTab("group-0", "slide:2");
    assertEquals(title(), "Tissue.svs — Lab");
    handle({ type: "ContextKeysSnapshotMessage", keys: {
      "workbench.documentTitle": "• Plan", "workbench.documentModified": true,
    } });
    store.activateEditorTab("group-0", "slide:3");
    assertEquals(title(), "• Plan — Lab");
    handle({ type: "ContextKeysSnapshotMessage", keys: {} });
    assertEquals(title(), "Lab");
    reset();
    assertEquals(title(), "Viewer");
    handle({ type: "WorkbenchConfigMessage", config: { ...mapConfig, workbench } });
    assertEquals(title(), "Viewer");
    assertEquals(store.windowTitle("Viewer", false), "Find images");
  }),
);

Deno.test(
  "Host editors route by id, serialize rapid edits, and recover authoritative focus without altering docks",
  testBridge(({ handle, workbenchStore: store, outgoing, views, reset, setConnected, sender }) => {
    handle({ type: "WorkbenchConfigMessage", config: mapConfig });
    const docks = store.serializeLayout();
    const document = (id: string, selected: boolean) => ({
      id, title: "Same $(label)", selected, pinned: false, preview: false, modified: true,
      closable: true, sourceItem: id.toUpperCase(), split: "" as const,
      breadcrumbLabels: { location: id.toUpperCase() },
    });
    const snapshot = {
      viewId: "map", sourceView: "index", revision: 8, grid: "rmlui-visual-grid/1 L 30",
      focused: 0, maximized: false,
      groups: [{ active: "a", locked: false, tabs: [document("a", true), document("b", false)] }],
    };
    const message = { type: "LayoutSnapshotMessage" as const, snapshot: "", editorSession: snapshot };
    const wire = decode(encode(message));
    assert(isLayer1InboundMessage(wire));
    handle(wire);
    assertEquals(outgoing, []);
    assertEquals(store.activeEditorGroup().activeTabId, "a");
    assertEquals(store.activeEditorGroup().tabs[0].title, "Same \\$(label)");
    assertEquals(store.activeEditorGroup().tabs[1].source, { view: "index", item: "B" });
    assertEquals(views.editorTarget("map", "b"), "b");
    assertEquals(views.editorTarget("unrelated", "a"), undefined);
    assert(!isLayer1InboundMessage({
      ...message, editorSession: { ...snapshot, groups: [{
        ...snapshot.groups[0], tabs: [{ ...document("a", true), breadcrumbLabels: { location: 1 } }],
      }] },
    }));
    assert(!isLayer1InboundMessage({
      ...message, editorSession: { ...snapshot, groups: [...snapshot.groups, snapshot.groups[0]] },
    }));
    handle({ ...message, editorSession: { ...snapshot, revision: 9, grid: "rmlui-visual-grid/1 L 31" } });
    assertEquals(store.activeEditorGroup().activeTabId, "a");
    store.activateEditorTab("group-0", "b");
    sender.undoRedo("undo");
    sender.invokeAction("object.delete");
    sender.sendAgentCommand({ op: "allow", approval: "review-b" });
    assertEquals(outgoing.splice(1), [
      { type: "WorkbenchUndoRedoMessage", operation: "undo", editorId: "b" },
      { type: "WorkbenchActionInvokeMessage", id: "object.delete", editorId: "b" },
      { type: "WorkbenchAgentCommandMessage", command: { op: "allow", approval: "review-b" }, editorId: "b" },
    ]);
    store.invokeAction("local.editor.pin");
    const captions = () => store.activeEditorGroup().tabs.map((tab) => [tab.id, tab.breadcrumbLabels?.location]);
    assertEquals(captions(), [["b", "B"], ["a", "A"]]);
    assertEquals(outgoing.length, 1);
    const change = outgoing[0];
    assert(isLayer1Message(change) && change.type === "WorkbenchLayoutUpdateMessage" && change.editorSession);
    assertEquals(change.editorId, "b");
    assertEquals(change.editorSession.groups[0].active, "b");
    assertEquals(change.editorSession.revision, 8);
    assert(!Object.hasOwn(change.editorSession.groups[0].tabs[0], "breadcrumbLabels"));
    assertEquals(change.snapshot, "");
    const activated = {
      ...snapshot, revision: 9,
      groups: [{ active: "b", locked: false, tabs: [
        document("a", false), { ...document("b", true), breadcrumbLabels: { location: "New B" } },
      ] }],
    };
    handle({ ...message, editorSession: activated });
    assertEquals(captions(), [["b", "New B"], ["a", "A"]]);
    const pin = outgoing[1];
    assert(isLayer1Message(pin) && pin.type === "WorkbenchLayoutUpdateMessage" && pin.editorSession);
    assertEquals(pin.editorSession.revision, 9);
    assertEquals(pin.editorSession.groups[0].tabs.map((tab) => [tab.id, tab.pinned]), [["b", true], ["a", false]]);
    // The host rejects the second change by sending the unmodified session.
    handle({ ...message, editorSession: activated });
    assertEquals(captions(), [["a", "A"], ["b", "New B"]]);
    handle(message);
    assertEquals(store.activeEditorGroup().activeTabId, "b");
    setConnected(false);
    store.activateEditorTab("group-0", "a");
    assertEquals(store.activeEditorGroup().activeTabId, "b");
    setConnected(true);
    assert(store.invokeAction("local.editor.close"));
    assertEquals(store.activeEditorGroup().tabs.map((tab) => tab.id), ["a"]);
    assertEquals(outgoing.length, 3);
    handle({ ...message, editorSession: null });
    assertEquals(store.activeEditorGroup().activeTabId, "map");
    assertEquals(views.editorTarget("map", "a"), undefined);
    assertEquals(store.serializeLayout(), docks);
    handle(message);
    handle(scene);
    assertEquals(store.parkedEditorLeaves().flatMap((group) => group.tabs.map((tab) => tab.id)), ["map"]);
    reset();
    assertEquals(store.activeEditorGroup().activeTabId, null);
    assertEquals(store.parkedEditorLeaves(), []);
    assertEquals(outgoing.length, 3);
  }),
);

Deno.test(
  "A split session preserves native weights and removes only the closed document's viewport cache",
  testBridge(({ handle, workbenchStore: store, outgoing }) => {
    handle({ type: "WorkbenchConfigMessage", config: mapConfig });
    const grid = "rmlui-visual-grid/1 B V 3 1 L 31 1 L 32 2 L 30";
    const session = {
      viewId: "map", sourceView: "", revision: 1, grid, focused: 1, maximized: false,
      groups: ["a", "b", "c"].map((id) => ({
        active: id, locked: id === "a", tabs: [{
          id, title: id, pinned: false, preview: false, selected: id === "b", modified: false,
          closable: true, sourceItem: "", split: "" as const,
        }],
      })),
    };
    handle({ type: "LayoutSnapshotMessage", snapshot: "", editorSession: session });
    const root = store.editorGroups();
    assert(root.kind === "split" && root.second.kind === "split");
    assertEquals([root.orientation, root.ratio, root.second.ratio], ["vertical", 0.25, 1 / 3]);
    assertEquals(store.editorLeaves().map(({ activeTabId }) => activeTabId), ["b", "c", "a"]);
    store.setActiveEditorGroup("group-0");
    const change = outgoing[0];
    assert(isLayer1Message(change) && change.type === "WorkbenchLayoutUpdateMessage" && change.editorSession);
    assertEquals(change.editorSession.grid, grid);
    assertEquals(change.editorSession.focused, 0);
    const view = mapViewport;
    handle(view);
    handle({ ...view, viewId: "b", camera: { ...view.camera, zoom: 6 } });
    handle({ type: "Viewport2DInvalidateMessage", viewId: "a", revision: 2, layerId: "tile" });
    handle({ type: "Viewport2DInvalidateMessage", viewId: "b", revision: 3, layerId: "tile" });
    assertEquals(store.viewport2dInvalidations().a.tile.revision, 2);
    handle({ ...view, removed: true });
    assertEquals(store.viewport2dInvalidations(), { b: { tile: { revision: 3, fullLayer: true, rects: [] } } });
    assertEquals(Object.keys(store.viewport2d()), ["b"]);
    assertEquals(store.viewport2d().b.camera.zoom, 6);
  }),
);

Deno.test(
  "Layer 1 mirrors document snapshots, selection, and patches into configured views",
  testBridge((bridge) => {
    bridge.handle(snapshot);
    assertEquals(bridge.workbenchStore.collections(), {});
    bridge.handle(config);
    const tree = () => bridge.workbenchStore.collections()["scene.tree"];
    const inspector = () =>
      bridge.workbenchStore.propertyPanels()["inspector.properties"];
    assertEquals(tree().label, "Live Scene");
    assertEquals(tree().rows.map(({ id }) => id), ["world", "camera"]);
    assertEquals(bridge.views.selectedRow("scene.tree"), "world");
    bridge.views.interact("scene.tree", "camera", false);
    bridge.views.interact("scene.tree", "world", true);
    assertEquals(bridge.documentStore.selectedObjectId(), "camera");
    assertEquals(inspector()[0].draft, "35");
    bridge.views.changeProperty("inspector.properties", "lens", 50, "50");
    bridge.views.changeProperty(
      "inspector.properties",
      "target",
      "camera",
      "camera",
    );
    bridge.views.changeProperty("inspector.properties", "start", 0, "0");
    bridge.views.changeProperty("inspector.properties", "lens", undefined, "");
    assertEquals(bridge.outgoing, [
      {
        type: "WorkbenchCollectionInteractionMessage",
        viewId: "scene.tree",
        rowId: "camera",
      },
      {
        type: "WorkbenchCollectionInteractionMessage",
        viewId: "scene.tree",
        rowId: "world",
        expandToggle: true,
      },
      {
        type: "WorkbenchOperatorInvokeMessage",
        id: "doc.setProperty",
        params: { id: "camera", property: "lens", value: 50 },
      },
      {
        type: "WorkbenchOperatorInvokeMessage",
        id: "doc.setProperty",
        params: {
          id: "camera",
          property: "target",
          value: { $type: "ref", id: "camera" },
        },
      },
      {
        type: "WorkbenchOperatorInvokeMessage",
        id: "doc.setProperty",
        params: {
          id: "camera",
          property: "start",
          value: { $type: "time", flicks: 0 },
        },
      },
    ]);
    bridge.handle({
      type: "DocumentPatchMessage",
      revision: 2,
      replaced: false,
      roots: ["world"],
      changes: [{
        id: "camera",
        created: false,
        removed: false,
        moved: false,
        properties: ["lens"],
      }],
      objects: {
        camera: { ...snapshot.objects.camera, properties: { lens: 50 } },
      },
    });
    assertEquals(inspector()[0].value, 50);
    assertEquals(bridge.documentStore.revision(), 2);
    bridge.reset();
    assertEquals([
      bridge.state.hasLayer1Session(),
      bridge.documentStore.revision(),
      bridge.workbenchStore.collections(),
    ], [false, 0, {}]);
    assertEquals(bridge.outgoing.length, 5);
  }),
);

Deno.test(
  "MessagePack collection galleries preserve pixels and reject malformed replacements",
  testBridge((bridge) => {
    const thumbnail = {
      row: "b",
      width: 2,
      height: 1,
      rgba: new Uint8Array([0, 32, 255, 128, 7, 8, 9, 0]),
    };
    const gallery: CollectionGallery = {
      title: "Assets",
      filterHint: "Filter assets",
      section: "Images",
      detailsTitle: "Information",
      details: [["", "Second"], ["Type", "Lens"]],
      thumbnails: [thumbnail],
      search: [["b", "lens zoom"]],
    };
    const collection = {
      id: "assets",
      label: "Assets",
      state: "Ready",
      rows: [{ id: "b", title: "Second" }],
      activityBadge: "1",
      activityBadgeAlert: true,
      gallery,
    };
    const publish = (snapshot: unknown) => {
      const message = decode(encode({
        type: "CollectionSnapshotMessage",
        viewId: "assets",
        snapshot,
      }));
      assert(isLayer1InboundMessage(message));
      bridge.handle(message);
    };
    publish(collection);
    const current = () => bridge.workbenchStore.collections().assets;
    assertEquals(current().gallery, gallery);
    assertEquals(current().activityBadge, "1");
    assertEquals(current().activityBadgeAlert, true);
    const tooWide = { ...thumbnail, width: 65, rgba: new Uint8Array(65 * 4) };
    for (const thumbnails of [
      [{ ...thumbnail, rgba: new Uint8Array(7) }],
      [tooWide],
      [{ ...thumbnail, width: 0, rgba: new Uint8Array() }],
      Array(65).fill(thumbnail),
    ]) {
      publish({ ...collection, label: "Invalid", gallery: { ...gallery, thumbnails } });
      assertEquals(current().label, "Assets");
      assertEquals(current().gallery, gallery);
    }
    assertEquals(bridge.diagnostics.length, 4);
    publish({ id: "assets", label: "List" });
    assertEquals(current().gallery, undefined);
    assertEquals(current().activityBadge, undefined);
  }),
);

Deno.test(
  "MessagePack property images retain the last valid panel on malformed updates",
  testBridge((bridge) => {
    const image = { width: 2, height: 1, rgb: new Uint8Array([0, 128, 255, 255, 0, 0]), alt: "Blue and red" };
    const field = { id: "sample", label: "Sample", kind: "ImagePreview" as const, enabled: false, draft: "", image };
    const publish = (fields: unknown[]) => {
      const message = decode(encode({ type: "PropertyPanelMessage", viewId: "panel", fields }));
      assert(isLayer1InboundMessage(message));
      bridge.handle(message);
    };
    const current = () => bridge.workbenchStore.propertyPanels().panel;
    publish([field]);
    assertEquals(current(), [field]);
    for (const invalid of [
      [{ ...field, image: undefined }],
      [{ ...field, enabled: true }],
      [{ ...field, image: { ...image, rgb: new Uint8Array(5) } }],
      [{ ...field, image: { ...image, height: 241, rgb: new Uint8Array(2 * 241 * 3) } }],
      Array.from({ length: PROPERTY_IMAGE_LIMIT + 1 }, (_, index) => ({ ...field, id: String(index) })),
    ]) {
      publish(invalid);
      assertEquals(current(), [field]);
    }
    assertEquals(bridge.diagnostics.length, 5);
    publish([]);
    assertEquals(current(), []);
  }),
);

Deno.test(
  "Layer 1 activation targets the enabled outliner row without changing document selection",
  testBridge((bridge) => {
    bridge.handle(config);
    bridge.handle(snapshot);
    const viewId = "inspector.outliner";
    const collection = {
      id: viewId, label: "Objects", state: "Ready", rowActivation: true, scope: "project:7",
      rows: [{ id: "world", title: "World" }, { id: "camera", title: "Camera" },
        { id: "offline", title: "Offline", disabledReason: "Unavailable" }],
    };
    const publication = { type: "CollectionSnapshotMessage" as const, viewId, snapshot: collection };
    const received = decode(encode(publication));
    assert(isLayer1InboundMessage(received));
    bridge.handle(received);
    bridge.views.activateRow(viewId, "offline");
    bridge.views.activateRow(viewId, "removed");
    bridge.views.activateRow(viewId, "camera", true, true);
    const activation = {
      type: "WorkbenchCollectionInteractionMessage", viewId, rowId: "camera",
      activate: true, scope: "project:7", ctrl: true, shift: true,
    };
    assert(isLayer1Message(activation));
    assertEquals(decode(encode(bridge.outgoing)), [activation]);
    assertEquals(bridge.documentStore.selectedObjectId(), "world");
    assert(!isLayer1InboundMessage({ ...publication, snapshot: { ...collection, rowActivation: "true" } }));
    for (const patch of [{ activate: "true" }, { activate: 1 }, { expandToggle: true }, { scope: 7 }, { rowId: "" }]) {
      assert(!isLayer1Message({ ...activation, ...patch }));
    }
    bridge.setConnected(false);
    bridge.views.activateRow(viewId, "camera");
    bridge.setConnected(true);
    bridge.handle({ ...publication, snapshot: { ...collection, rowActivation: false } });
    bridge.views.activateRow(viewId, "camera");
    assertEquals(bridge.outgoing, [activation]);
  }),
);

Deno.test(
  "explicit collection and property snapshots normalize and remain authoritative",
  testBridge((bridge) => {
    bridge.handle(config);
    const fields = [{
      id: "flag",
      kind: "Boolean" as const,
      label: "Flag",
      draft: "false",
      value: false,
    }];
    bridge.handle({
      type: "PropertyPanelMessage",
      viewId: "inspector.properties",
      fields,
    });
    bridge.handle({
      type: "CollectionSnapshotMessage",
      viewId: "scene.tree",
      snapshot: {
        id: "scene.tree",
        label: "Server list",
        rows: [{ id: "override", title: "Override", color: "#AbC" }],
      },
    });
    bridge.handle(snapshot);
    assertEquals(
      bridge.workbenchStore.propertyPanels()["inspector.properties"],
      fields,
    );
    const { state, rows } = bridge.workbenchStore.collections()["scene.tree"];
    assertEquals(state, "Empty");
    assertEquals(rows, [{
      id: "override",
      title: "Override",
      depth: 0,
      color: "#aabbcc",
    }]);
    bridge.handle({
      type: "CollectionSnapshotMessage",
      viewId: "scene.tree",
      snapshot: {
        id: "scene.tree",
        label: "Invalid",
        rows: [{ id: "a", title: "A", color: "red" }, { id: "", title: "B" }],
      },
    });
    assertEquals(bridge.workbenchStore.collections()["scene.tree"].rows, rows);
    bridge.handle({
      type: "PropertyPanelMessage",
      viewId: "inspector.properties",
      fields: [{ id: "broken" }],
    });
    assertEquals(bridge.diagnostics, [
      "UI config.views.scene.tree.collection.rows[0].color contains an invalid hex color",
      "UI config.views.scene.tree.collection.rows[1].id must be a nonempty string",
      "UI config.views.inspector.properties.fields[0].label must be a string",
    ]);
    assertEquals(
      bridge.workbenchStore.propertyPanels()["inspector.properties"],
      fields,
    );
    bridge.views.changeProperty("inspector.properties", "flag", true, "true");
    bridge.views.interact("scene.tree", "override", false);
    assertEquals(bridge.outgoing, [
      {
        type: "WorkbenchPropertyChangeMessage",
        viewId: "inspector.properties",
        fieldId: "flag",
        value: true,
        draft: "true",
      },
      {
        type: "WorkbenchCollectionInteractionMessage",
        viewId: "scene.tree",
        rowId: "override",
      },
    ]);
    bridge.handle({
      type: "PropertyPanelMessage",
      viewId: "inspector.properties",
      fields: [],
    });
    assertEquals(
      bridge.workbenchStore.propertyPanels()["inspector.properties"],
      [],
    );
  }),
);

Deno.test(
  "Assistant drops stale approvals, accepts same-revision errors and isolates host replays",
  testBridge(({ handle, reset, state }) => {
    const pending: Layer1InboundMessage = {
      type: "AgentSnapshotMessage",
      state: {
        revision: 5, provider: "host.local", model: "", connected: true, account: "", canUndo: false,
        providers: [{ id: "host.local", label: "Local", login: false }], models: [],
        conversation: "a", conversations: [{ id: "a", title: "First" }],
        messages: [{ role: "user", text: "Summarize", images: 1 }], phase: "approval", status: "",
        approval: { id: "req-1", name: "document_summary", arguments: "{}" },
      },
    };
    const wire = decode(encode(pending));
    assert(isLayer1InboundMessage(wire));
    handle(wire);
    assertEquals(state.agentSnapshot()?.approval?.id, "req-1");
    const completed: Layer1InboundMessage = {
      ...pending, state: { ...pending.state, revision: 6, phase: "idle", approval: null },
    };
    handle(completed);
    handle(pending);
    assertEquals(state.agentSnapshot()?.approval, null);
    handle({ ...completed, state: { ...completed.state, phase: "error", status: "Approval expired" } });
    assertEquals(state.agentSnapshot()?.status, "Approval expired");
    state.setLayer1Active(false);
    assertEquals(state.agentSnapshot(), null);
    state.setLayer1Active(true);
    assertEquals(state.agentSnapshot()?.revision, 6);
    reset();
    handle(config);
    assertEquals(state.agentSnapshot(), null);
    handle({ ...completed, state: { ...completed.state, revision: 0 } });
    assertEquals(state.agentSnapshot()?.revision, 0);

    const tool = {
      id: "registration-1", name: "document_summary", description: "Summarize the document",
      source: "builtin", rule: "default", effective: "ask", alwaysAsk: false,
    };
    const permissions = { access: "standard", tools: [tool] };
    const snapshot = (fields: unknown) => isLayer1InboundMessage({
      ...pending, state: { ...pending.state, ...permissions, tools: fields },
    });
    assert(snapshot([tool]));
    assert(!snapshot([]));
    assert(!snapshot([{ ...tool, effective: "allow" }]));
    assert(!snapshot([tool, { ...tool, name: "other" }]));
    assert(!snapshot([tool, { ...tool, id: "other" }]));
    assert(!snapshot(Array.from({ length: 65 }, (_, index) =>
      index ? { ...tool, name: `tool${index}`, id: `id${index}` } : tool
    )));
    for (const invalid of [
      { id: "bad/id" }, { name: "bad name" }, { description: "é".repeat(2049) }, { source: "provider" },
      { rule: "always" }, { effective: "default" }, { alwaysAsk: 0 }, { rule: "allow", alwaysAsk: true },
      { rule: "deny" }, { schema: "{}" },
    ]) assert(!snapshot([{ ...tool, ...invalid }]));
    assert(isLayer1InboundMessage({
      ...completed, state: { ...completed.state, access: "off", tools: [{ ...tool, rule: "allow", effective: "deny" }] },
    }));
    const dangerous = { access: "dangerous", dangerousAvailable: true };
    const auto = { ...tool, effective: "allow" };
    const active = (entry: unknown) => isLayer1InboundMessage({
      ...completed, state: { ...completed.state, ...dangerous, tools: [entry] },
    });
    assert(active(auto));
    assert(active({ ...auto, alwaysAsk: true }));
    assert(active({ ...tool, alwaysAsk: true }));
    assert(active({ ...tool, rule: "ask" }));
    assert(active({ ...tool, rule: "deny", effective: "deny" }));
    assert(!active(tool));
    assert(!active({ ...auto, alwaysAsk: true, rule: "allow" }));
    assert(!active({ ...auto, rule: "ask" }));
    assert(!active({ ...auto, rule: "deny" }));
    for (const fields of [
      { dangerousAvailable: false }, { dangerousAvailable: 1 }, { dangerousAvailable: "true" },
    ]) {
      assert(!isLayer1InboundMessage({
        ...completed, state: { ...completed.state, ...dangerous, tools: [auto], ...fields },
      }));
    }
    assert(!isLayer1InboundMessage({
      ...completed, state: { ...completed.state, access: "dangerous", tools: [] },
    }));
    for (const invalid of [
      { revision: -1 }, { phase: "idle" }, { approval: null },
      { access: "ask" }, { tools: [tool] }, { access: "full", tools: [tool] }, { access: "off", tools: [tool] },
      { dangerousAvailable: true }, { ...permissions, dangerousAvailable: "false" },
      { approval: { ...pending.state.approval, arguments: {} } },
      { providers: [{ id: "host.local", label: "Local", login: "false" }] },
      { messages: [{ role: "user", text: "Summarize", images: ["data:image/png"] }] },
      { messages: [{ role: "system", text: "Summarize", images: 0 }] },
    ]) assert(!isLayer1InboundMessage({ ...pending, state: { ...pending.state, ...invalid } }));
  }),
);

Deno.test(
  "Assistant tool traffic is directional and cannot activate the shared workbench",
  testBridge(({ handle, state }) => {
    const host = { type: "AgentToolMessage", id: "tool-1" };
    const call = { ...host, op: "call", callId: "run-1", arguments: '{"count":42}' };
    for (const message of [
      call, { ...host, op: "cancel", callId: "run-1" },
      { ...host, op: "unregistered", ok: false, text: "Unknown tool" },
    ]) {
      const wire = decode(encode(message));
      assert(isLayer1InboundMessage(wire));
      handle(wire);
    }
    assert(!state.hasLayer1Session());
    for (const invalid of [
      { ...call, arguments: {} }, { ...call, callId: "" }, { ...call, id: "bad/id" },
      { ...host, op: "cancel" }, { ...host, op: "registered", ok: "false", text: "" },
    ]) assert(!isLayer1Message(invalid));

    const client = { type: "WorkbenchAgentToolMessage", id: "tool-1" };
    const result = { ...client, op: "result", callId: "run-1", ok: true, text: "é".repeat(32768) };
    assert(isLayer1Message(result));
    assert(!isLayer1InboundMessage(result));
    assert(isLayer1Message({ ...client, op: "unregister" }));
    const register = { ...client, op: "register", name: "count", description: "Count", approval: true, schema: "{}" };
    assert(isLayer1Message(register));
    assert(!isLayer1Message({ ...register, rule: "allow" }));
    assert(!isLayer1Message({ ...register, source: "host" }));
    assert(!isLayer1Message({ ...result, text: result.text + "x" }));
    assert(!isLayer1Message({ ...result, callId: undefined }));
    assert(!isLayer1Message({ ...call, type: client.type }));
    assert(!isLayer1Message({ ...result, type: host.type }));
  }),
);

Deno.test("Assistant rejects misplaced command fields and invalid attachments before sending", () => {
  const png = "data:image/png;base64,iVBORw0KGgo=";
  const send = { op: "send", text: "Inspect", selection: false, images: [png] } as const;
  for (const command of [
    { op: "login", token: "unexpected" }, { op: "cancel", selection: true },
    { op: "approve" }, { op: "switch", conversation: "a/b" },
    { op: "allow" }, { op: "allow", approval: "id", selection: false },
    { op: "resetPermissions", text: "" }, { op: "access", access: "allow" }, { op: "access" },
    { op: "access", access: "dangerous" }, { op: "dangerouslySkipPermissions", access: "dangerous" },
    { op: "dangerouslySkipPermissions", selection: false }, { op: "dangerouslySkipPermissions", approval: "" },
    { op: "permission", tool: "bad/id", rule: "ask" }, { op: "permission", tool: "id" },
    { op: "permission", tool: "id", rule: "off" }, { op: "permission", tool: "id", rule: "allow", access: "ask" },
    { op: "approve", approval: "id", tool: "" }, { ...send, access: "" }, { op: "undo", rule: "" },
    { op: "configure", provider: "host", model: "a\nb" },
    { ...send, text: " " }, { ...send, text: "é".repeat(32769) },
    { ...send, images: Array(5).fill(png) }, { ...send, images: ["file:///image.png"] },
    { ...send, images: ["data:image/jpeg;base64,iVBORw0KGgo="] },
    { ...send, images: ["data:image/png;base64,iVBORw0KGgp="] },
  ]) assert(!isLayer1Message({ type: "WorkbenchAgentCommandMessage", command }));

  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => {
    sent.push(decode(encode(message)));
    return true;
  });
  assert(!sender.sendAgentCommand({ op: "reject", approval: "" }));
  assert(sender.sendAgentCommand({ ...send, images: [png] }));
  assertEquals(sent, [{ type: "WorkbenchAgentCommandMessage", command: send }]);
});

Deno.test(
  "Layer 1 sender omits absent optionals and keeps valid falsy values",
  testBridge(({ sender, outgoing }) => {
    sender.invokeAction("custom");
    sender.invokeOperator("doc.createObject");
    sender.undoRedo("undo");
    sender.undoRedo("redo");
    sender.changeProperty("inspector", "color", null, "");
    sender.changeProperty("inspector", "number", undefined, "-");
    sender.interactCollection("scene", "world", false);
    assertEquals(outgoing, [
      { type: "WorkbenchActionInvokeMessage", id: "custom" },
      { type: "WorkbenchOperatorInvokeMessage", id: "doc.createObject" },
      { type: "WorkbenchUndoRedoMessage", operation: "undo" },
      { type: "WorkbenchUndoRedoMessage", operation: "redo" },
      {
        type: "WorkbenchPropertyChangeMessage",
        viewId: "inspector",
        fieldId: "color",
        value: null,
        draft: "",
      },
      {
        type: "WorkbenchPropertyChangeMessage",
        viewId: "inspector",
        fieldId: "number",
        draft: "-",
      },
      {
        type: "WorkbenchCollectionInteractionMessage",
        viewId: "scene",
        rowId: "world",
        expandToggle: false,
      },
    ]);
  }),
);

Deno.test("Layer 1 inbound guard rejects legacy messages, outbound messages, and malformed inbound shapes", () => {
  for (
    const message of [
      null,
      [],
      "LayoutSnapshotMessage",
      { type: "GuiUpdateMessage" },
      { type: "LayoutSnapshotMessage", snapshot: {} },
      { type: "LayoutSnapshotMessage", snapshot: "layout", requestId: 3 },
      { type: "WorkbenchConfigMessage" },
      { type: "WorkbenchLayoutUpdateMessage", snapshot: "{}" },
      {
        type: "DocumentSnapshotMessage",
        revision: 1,
        roots: [],
        objects: { broken: {} },
      },
      {
        type: "DocumentPatchMessage",
        revision: 1,
        roots: [],
        objects: {},
        changes: [],
        replaced: 0,
      },
      { type: "ThemeTokensMessage", theme: { colors: { background: 1 } } },
      { type: "ThemeTokensMessage", theme: { colors: {}, presetColors: [] } },
      { type: "ThemeTokensMessage", theme: { colors: {}, presetColors: { "dark-2026": { background: null } } } },
      { type: "PropertyPanelMessage", viewId: "inspector", fields: {} },
    ]
  ) assertEquals(isLayer1InboundMessage(message), false);
});

Deno.test(
  "Layer 1 clears a theme-only session and restores its original layout",
  testBridge((bridge) => {
    const store = bridge.workbenchStore;
    const original = store.serializeLayout();
    const remote = store.viewLayout();
    remote.setPanelPosition("Left");
    bridge.handle({
      type: "LayoutSnapshotMessage",
      snapshot: remote.serialize(),
    });
    bridge.handle({
      type: "ThemeTokensMessage",
      theme: { colors: {} },
      customizations: { "editor.background": "#112233" },
    });
    assertEquals(store.panelPosition(), "Left");
    bridge.reset();
    assertEquals(bridge.themes.at(-1), null);
    assertEquals(bridge.overrides.at(-1), {});
    assertEquals(store.serializeLayout(), original);
    assertEquals(bridge.outgoing, []);
  }),
);

Deno.test(
  "A live outliner without a document follows the host through selection and clear",
  testBridge((bridge) => {
    bridge.handle(config);
    const viewId = "inspector.outliner";
    const rows = [{ id: "a", title: "First" }, { id: "b", title: "Second" }];
    const outliner = { id: viewId, label: "Outliner", state: "Ready" as const, rows };
    bridge.handle({
      type: "CollectionSnapshotMessage",
      viewId,
      snapshot: { ...outliner, primaryId: "b" },
    });
    assertEquals(bridge.views.selectedRows(viewId), new Set(["b"]));
    bridge.handle({ type: "CollectionSnapshotMessage", viewId, snapshot: outliner });
    assertEquals(bridge.views.selectedRows(viewId), new Set<string>());
  }),
);

Deno.test(
  "Outliner Shift selection keeps visible range order and refreshes document-backed properties",
  testBridge((bridge) => {
    bridge.handle(config);
    bridge.handle(snapshot);
    const view = "inspector.outliner";
    const panel = "inspector.properties";
    bridge.views.interact(view, "camera", false);
    assertEquals(bridge.views.propertySelection(panel), ["camera"]);
    assertEquals(bridge.workbenchStore.propertyPanels()[panel][0].draft, "35");

    bridge.views.interact(view, "world", false, false, true, ["camera", "world"]);
    assertEquals(bridge.documentStore.selectedObjectIds(), ["camera", "world"]);
    assertEquals(bridge.views.propertySelection(panel), ["world"]);
    assertEquals(bridge.workbenchStore.propertyPanels()[panel], []);
    assertEquals(bridge.outgoing.at(-1), {
      type: "WorkbenchSelectionUpdateMessage",
      primary: "world",
      objects: ["camera", "world"],
    });
  }),
);

Deno.test(
  "Layer 1 handles Studio selection, evaluated values, timeline state, and outliner multi-select",
  testBridge((bridge) => {
    bridge.setConnected(true);
    bridge.handle({
      type: "WorkbenchConfigMessage",
      config: {
        schemaVersion: 1,
        views: {
          "inspector.outliner": { kind: "collection", collection: { id: "inspector.outliner", label: "Outliner", state: "Ready", tree: true, multiple: true, rows: [] } },
          "inspector.properties": { kind: "propertyPanel", fields: [] },
        },
      },
    });
    bridge.handle({
      type: "DocumentSnapshotMessage",
      revision: 1,
      roots: ["cube-1", "cube-2"],
      objects: {
        "cube-1": {
          id: "cube-1",
          type: "cube",
          parent: "",
          children: [],
          properties: {
            transform: {
              $type: "transform",
              translation: [1, 2, 3],
              rotation: [0, 0, 0],
              scale: [1, 1, 1],
            },
          },
        },
        "cube-2": {
          id: "cube-2",
          type: "cube",
          parent: "",
          children: [],
          properties: {},
        },
      },
    });
    // Publish explicit inspector panel from Studio; subsequent SelectionSnapshot/Evaluated must not overwrite it.
    bridge.handle({
      type: "PropertyPanelMessage",
      viewId: "inspector.properties",
      fields: [{ id: "inspector-name", label: "Name", kind: "Text", draft: "Cube 1" }],
    });
    assertEquals(bridge.views.isExplicitPanel("inspector.properties"), true);

    bridge.handle({
      type: "SelectionSnapshotMessage",
      primary: "cube-2",
      objects: ["cube-1", "cube-2"],
    });
    assertEquals(bridge.documentStore.selectedObjectId(), "cube-2");
    assertEquals(bridge.documentStore.selectedObjectIds(), ["cube-1", "cube-2"]);
    assertEquals(
      bridge.views.selectedRows("inspector.outliner"),
      new Set(["cube-1", "cube-2"]),
    );
    assertEquals(
      bridge.workbenchStore.propertyPanels()["inspector.properties"]?.[0]?.id,
      "inspector-name",
    );

    bridge.handle({
      type: "EvaluatedValuesMessage",
      revision: 3,
      timeFlicks: 29_400_000,
      values: {
        "cube-1": {
          transform: {
            $type: "transform",
            translation: [5, 0, 0],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
          },
        },
      },
    });
    assertEquals(bridge.documentStore.evaluatedRevision(), 3);
    assertEquals(
      bridge.workbenchStore.propertyPanels()["inspector.properties"]?.[0]?.id,
      "inspector-name",
    );

    bridge.handle({
      type: "TimelineStateMessage",
      sequenceId: "seq-1",
      timeFlicks: 0,
      startFlicks: 0,
      durationFlicks: 705_600_000,
      rateNumerator: 24,
      rateDenominator: 1,
      playing: false,
      loop: true,
      keyTimesFlicks: [0],
    });
    assertEquals(bridge.documentStore.timelineState()?.sequenceId, "seq-1");

    // Additive click on outliner sends ONLY WorkbenchSelectionUpdateMessage (never WorkbenchCollectionInteractionMessage).
    bridge.outgoing.length = 0;
    bridge.views.interact("inspector.outliner", "cube-2", false, true);
    assertEquals(bridge.documentStore.selectedObjectIds(), ["cube-1"]);
    assertEquals(bridge.documentStore.selectedObjectId(), "cube-1");
    assertEquals(bridge.outgoing, [{
      type: "WorkbenchSelectionUpdateMessage",
      primary: "cube-1",
      objects: ["cube-1"],
    }]);

    bridge.outgoing.length = 0;
    bridge.views.keyProperty("inspector.properties", "inspector-location-x-key");
    bridge.sender.timelineCommand("seek", { timeFlicks: 58_800_000 });
    assertEquals(bridge.outgoing, [
      {
        type: "WorkbenchPropertyChangeMessage",
        viewId: "inspector.properties",
        fieldId: "inspector-location-x-key",
        draft: "",
      },
      {
        type: "WorkbenchTimelineCommandMessage",
        command: "seek",
        timeFlicks: 58_800_000,
      },
    ]);
  }),
);

Deno.test(
  "Timeline picks are sequence-scoped and never replace the document selection",
  testBridge(({ handle, documentStore, sender, outgoing }) => {
    const sequenceId = "sequence-a";
    const selection = { primary: "key-a", objects: ["key-a", "key-b"] };
    const state = {
      type: "TimelineStateMessage" as const, sequenceId, timeFlicks: 0, startFlicks: 0,
      durationFlicks: 1000, rateNumerator: 24, rateDenominator: 1, playing: false, loop: true, keyTimesFlicks: [0],
    };
    handle({ type: "SelectionSnapshotMessage", primary: "cube", objects: ["cube"] });
    handle({ ...state, selection });
    assertEquals(documentStore.timelineState()?.selection, selection);
    assertEquals(documentStore.selectedObjectIds(), ["cube"]);
    sender.timelineCommand("selectItems", { sequenceId, selection: { primary: "", objects: [] } });
    sender.timelineCommand("chooseSequence", { sequenceId: "sequence-b" });
    const type = "WorkbenchTimelineCommandMessage";
    assertEquals(outgoing, [
      { type, command: "selectItems", sequenceId, selection: { primary: "", objects: [] } },
      { type, command: "chooseSequence", sequenceId: "sequence-b" },
    ]);
    assert(outgoing.every(isLayer1Message));
    assertEquals(documentStore.timelineState()?.selection, selection);
    handle(state);
    assertEquals(documentStore.timelineState()?.selection, undefined);
    for (const invalid of [null, {}, { primary: "", objects: [3] }, { ...selection, primary: "absent" }]) {
      assert(!isLayer1InboundMessage({ ...state, selection: invalid }));
      assert(!isLayer1Message({ type, command: "selectItems", sequenceId, selection: invalid }));
    }
    assert(!isLayer1Message({ type, command: "selectItems", selection }));
    assert(!isLayer1Message({ type, command: "selectItems", sequenceId }));
    assert(!isLayer1Message({ type, command: "chooseSequence", sequenceId: "" }));
    assert(!isLayer1Message({ type, command: "deleteItems", selection, sequenceId }));
  }),
);

Deno.test(
  "Layer 1 mirrors StatusBarSnapshotMessage and clears it on reset",
  testBridge((bridge) => {
    bridge.setConnected(true);
    bridge.handle({
      type: "StatusBarSnapshotMessage",
      items: [
        {
          id: "studio.last_operator",
          text: "$(undo) Add Cube",
          tooltip: "Undo",
          command: "edit.undo",
          priority: 100,
        },
        {
          id: "studio.alert",
          text: "$(warning) Bad input",
          tooltip: "Dismiss",
          command: "studio.dismiss_alert",
          warning: true,
          priority: 10,
        },
      ],
    });
    assertEquals(bridge.workbenchStore.statusBarItems(), [
      {
        id: "studio.last_operator",
        text: "$(undo) Add Cube",
        tooltip: "Undo",
        command: "edit.undo",
        priority: 100,
        alignment: "left",
      },
      {
        id: "studio.alert",
        text: "$(warning) Bad input",
        tooltip: "Dismiss",
        command: "studio.dismiss_alert",
        warning: true,
        priority: 10,
        alignment: "left",
      },
    ]);
    bridge.reset();
    assertEquals(bridge.workbenchStore.statusBarItems(), []);
  }),
);

Deno.test(
  "Layer 1 validates propertyPatches and rejects invalid patch entries",
  testBridge((bridge) => {
    bridge.handle({
      type: "DocumentSnapshotMessage",
      revision: 1,
      roots: ["cube-1"],
      objects: {
        "cube-1": {
          id: "cube-1",
          type: "cube",
          parent: "",
          children: [],
          properties: { name: "Cube", visible: true },
        },
      },
    });
    bridge.handle({
      type: "DocumentPatchMessage",
      revision: 2,
      replaced: false,
      roots: ["cube-1"],
      changes: [{
        id: "cube-1",
        created: false,
        removed: false,
        moved: false,
        properties: ["name", "visible"],
      }],
      objects: {},
      propertyPatches: {
        "cube-1": {
          name: "Renamed",
          visible: null,
        },
      },
    });
    assertEquals(bridge.documentStore.objects()["cube-1"]?.properties, {
      name: "Renamed",
    });
    assertEquals(
      isLayer1Message({
        type: "DocumentPatchMessage",
        revision: 3,
        replaced: false,
        roots: [],
        changes: [],
        objects: {},
        propertyPatches: { "cube-1": { broken: { bad: true } } },
      }),
      false,
    );
  }),
);

Deno.test(
  "Layer 1 routes StreamFrameMessage to documentStore without churning PropertyPanel and sends stream overrides",
  testBridge((bridge) => {
    bridge.setConnected(true);
    bridge.handle({
      type: "WorkbenchConfigMessage",
      config: {
        schemaVersion: 1,
        views: {
          "inspector.properties": { kind: "propertyPanel", fields: [] },
        },
      },
    });
    bridge.handle({
      type: "DocumentSnapshotMessage",
      revision: 1,
      roots: ["cube-1"],
      objects: {
        "cube-1": {
          id: "cube-1",
          type: "cube",
          parent: "",
          children: [],
          properties: { name: "Cube", opacity: 1.0 },
        },
      },
    });
    const initialFields = bridge.workbenchStore.propertyPanels()["inspector.properties"];
    bridge.handle({
      type: "StreamFrameMessage",
      sequence: 5,
      overrides: { "cube-1": { opacity: 0.25 } },
    });
    assertEquals(bridge.documentStore.streamSequence(), 5);
    assertEquals(bridge.documentStore.evaluatedProperty("cube-1", "opacity"), 0.25);
    assertEquals(
      bridge.workbenchStore.propertyPanels()["inspector.properties"],
      initialFields,
    );

    bridge.outgoing.length = 0;
    bridge.sender.sendStreamOverride("cube-1", "opacity", 0.5);
    bridge.sender.clearStreamOverride("cube-1", "opacity");
    assertEquals(bridge.outgoing, [
      {
        type: "WorkbenchStreamOverrideMessage",
        object: "cube-1",
        property: "opacity",
        value: 0.5,
      },
      {
        type: "WorkbenchStreamOverrideMessage",
        object: "cube-1",
        property: "opacity",
        clear: true,
      },
    ]);
  }),
);

Deno.test(
  "Layer 1 syncs ActionState, ContextKeys, Collection selection/modifiers, live theme, and operator feedback",
  testBridge((bridge) => {
    bridge.setConnected(true);
    bridge.handle({
      type: "WorkbenchConfigMessage",
      config: {
        schemaVersion: 1,
        contributions: {
          actions: [{
            id: "qupathxx.web.deleteSelected",
            title: "Delete Selected",
            placements: [{ surface: "menubar.view", group: 0, order: 0 }],
          }],
        },
        views: {
          "qupathxx.annotations": { kind: "collection" },
        },
      },
    });
    assertEquals(bridge.state.sessionEstablished, true);

    bridge.handle({
      type: "ActionStateSnapshotMessage",
      states: {
        "qupathxx.web.deleteSelected": {
          visible: true,
          enabled: false,
          checked: true,
          disabledReason: "Pick an object first.",
        },
      },
    });
    const action = bridge.workbenchStore.describeAction("qupathxx.web.deleteSelected");
    assertEquals(action?.status.enabled, false);
    assertEquals(action?.status.checked, true);
    assertEquals(action?.status.disabledReason, "Pick an object first.");

    bridge.workbenchStore.setContextKey("workbench.documentTitle", "Local");
    bridge.workbenchStore.setContextKey("workbench.documentModified", false);
    bridge.handle({
      type: "ContextKeysSnapshotMessage",
      keys: {
        activeTool: "rect",
        zoomLevel: 2,
        "workbench.documentTitle": "• Specimen",
        "workbench.documentModified": true,
      },
    });
    assertEquals(bridge.workbenchStore.documentTitle(), "• Specimen");
    assertEquals(bridge.workbenchStore.documentModified(), true);
    assertEquals(bridge.workbenchStore.contextKeys().activeTool, "rect");
    assertEquals(bridge.workbenchStore.contextKeys().zoomLevel, 2);

    bridge.handle({
      type: "CollectionSnapshotMessage",
      viewId: "qupathxx.annotations",
      snapshot: {
        id: "qupathxx.annotations",
        label: "Annotations",
        state: "Ready",
        selectedIds: ["row-2"],
        primaryId: "row-2",
        rows: [{ id: "row-1", title: "One" }, { id: "row-2", title: "Two" }],
      },
    });
    assertEquals(
      bridge.workbenchStore.collections()["qupathxx.annotations"]?.selectedIds,
      ["row-2"],
    );

    bridge.handle({
      type: "CollectionSnapshotMessage",
      viewId: "qupathxx.annotations",
      snapshot: {
        id: "qupathxx.annotations",
        label: "Annotations",
        state: "Ready",
        rows: [{ id: "row-1", title: "One" }, { id: "row-2", title: "Two" }],
      },
    });
    assertEquals(
      bridge.workbenchStore.collections()["qupathxx.annotations"]?.selectedIds,
      [],
    );
    bridge.outgoing.length = 0;
    bridge.views.interact("qupathxx.annotations", "row-1", false, true, true);
    assertEquals(bridge.outgoing, [{
      type: "WorkbenchCollectionInteractionMessage",
      viewId: "qupathxx.annotations",
      rowId: "row-1",
      ctrl: true,
      shift: true,
    }]);

    bridge.handle({
      type: "ThemeTokensMessage",
      theme: { name: "Dark", type: "dark", colors: {} },
    });
    bridge.handle({
      type: "ThemeTokensMessage",
      theme: { name: "Light", type: "light", colors: {} },
    });
    assertEquals(bridge.themes.length, 2);
    assertEquals(bridge.liveThemes.length, 1);

    bridge.handle({
      type: "WorkbenchOperatorResultMessage",
      id: "doc.setProperty",
      done: false,
      reason: "Invalid target",
      error: "",
      created: [],
    });
    assertEquals(bridge.operatorResults, ["doc.setProperty:false:Invalid target"]);
    assertEquals(bridge.diagnostics.at(-1), "Operator doc.setProperty: Invalid target");

    resetLayer1Session(bridge);
    assertEquals(bridge.state.sessionEstablished, false);
    assertEquals(bridge.workbenchStore.contextKeys().activeTool, undefined);
    assertEquals(bridge.workbenchStore.documentTitle(), undefined);
    assertEquals(bridge.workbenchStore.documentModified(), false);
  }),
);
