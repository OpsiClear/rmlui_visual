import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import type { ColorCustomizations } from "../theme/colorResolver.ts";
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
  const workbenchStore = createWorkbenchStore({}, { createSignal });
  const documentStore = createDocumentStore({
    batch,
    createSignal,
  });
  const state = createLayer1BridgeState();
  const themes: (string | null)[] = [];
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
    assertEquals(bridge.outgoing, [{
      type: "WorkbenchLayoutUpdateMessage",
      snapshot: store.serializeLayout(),
    }]);
    store.invokeAction("workbench.action.togglePanel");
    assertEquals(bridge.outgoing.at(-1), {
      type: "WorkbenchLayoutUpdateMessage",
      snapshot: store.serializeLayout(),
    });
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
      type: "PropertyPanelMessage",
      viewId: "inspector.properties",
      fields: [{ id: "broken" }],
    });
    assertEquals(bridge.diagnostics.length, 1);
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
