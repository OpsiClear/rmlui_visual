import { strict as assert } from "node:assert";
import { createSignal } from "solid-js";
import { createWorkbenchViewRenderer } from "../renderWorkbenchView.tsx";
import { createDocumentStore } from "../../protocol/documentStore.ts";
import { createLayer1BridgeState, createLayer1Sender, createLayer1ViewInteractions } from "../../protocol/layer1Handler.ts";
import { type Viewport2DCommand, type Viewport2DState } from "../../workbench/types.ts";
import { Viewport2DView } from "../../modules/viewport2d/Viewport2DView.tsx";
import { JobsView } from "../../workbench/views/JobsView.tsx";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import { applyUiConfigToRuntime } from "../../protocol/config/uiConfigLoader.ts";
import { parseUiConfig } from "../../protocol/config/uiConfigSchema.ts";
import { mount, waitFor } from "../../workbench/views/workbenchViewsHarness.tsx";

Deno.test("Jobs uses host empty actions only when available and routes running commands to the bound queue", async () => {
  const store = createWorkbenchStore();
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const [connected, setConnected] = createSignal(true);
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, connected);
  const { config, error } = parseUiConfig({
    schemaVersion: 1,
    contributions: { actions: [{ id: "launch", title: "Start processing" }] },
    views: {
      queue: {
        kind: "jobs", jobsBinding: "worker",
        collection: {
          id: "queue", label: "Queue", scope: "session", message: "No pending work.",
          emptyAction: { id: "launch", label: "Start a run..." },
        },
      },
    },
  });
  assert.ok(config, error);
  applyUiConfigToRuntime({
    config, workbenchStore: store, onAction: sender.invokeAction,
    setServerDefaultVSCodeTheme() {}, setColorCustomizations() {},
  });
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => renderView("queue"));
  try {
    const button = () => host.querySelector("button");
    await waitFor(button, "empty action button");
    assert.equal(host.querySelector('[role="status"]')?.textContent, "No pending work.");
    assert.equal(button()?.textContent, "Start a run...");
    store.setRemoteActionStatuses({ launch: { enabled: false, disabledReason: "Busy" } });
    assert.ok(button()?.disabled);
    assert.equal(button()?.title, "Busy");
    button()!.click();
    assert.deepEqual(sent, []);
    store.setRemoteActionStatuses({ launch: { visible: false } });
    assert.equal(button(), null);
    store.clearRemoteActionStatuses();
    setConnected(false);
    assert.equal(button(), null);
    setConnected(true);
    button()!.click();
    assert.deepEqual(sent.pop(), {
      type: "WorkbenchActionInvokeMessage", id: "launch", context: { view: "queue", scope: "session", item: undefined },
    });
    store.setJobs({ worker: {
      viewId: "worker", revision: 1,
      entries: [{
        id: "run", label: "Build", phase: "", error: "", fraction: 0,
        running: true, finished: false, cancelled: false, cancellable: true,
      }],
    } });
    assert.equal(button()?.textContent, "Cancel");
    button()!.click();
    assert.deepEqual(sent.pop(), { type: "WorkbenchJobCommandMessage", viewId: "worker", jobId: "run", command: "cancel" });
    store.removeAction("launch");
    store.setJobs({ worker: { viewId: "worker", revision: 2, entries: [] } });
    assert.equal(host.querySelector('[role="status"]')?.textContent, "No pending work.");
    assert.equal(button(), null);
  } finally {
    cleanup();
  }
});

Deno.test("Jobs row open targets the displayed job, never a replacement row or queue", () => {
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const store = createWorkbenchStore({ onActionInvoke: sender.invokeAction });
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const [connected, setConnected] = createSignal(true);
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, connected);
  store.setViewKinds({ queue: "jobs" });
  store.setViewBindings({ queue: "worker" });
  store.setCollections({
    queue: { id: "queue", label: "Jobs", state: "Ready", scope: "session", primaryId: "other", rows: [] },
  });
  const job = {
    id: "run-1", label: "Build", phase: "", error: "", fraction: 0,
    running: true, finished: false, cancelled: false, cancellable: true,
  };
  store.setJobs({ worker: { viewId: "worker", revision: 1, entries: [job] } });
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => renderView("queue"));
  try {
    const open = () => host.querySelector<HTMLButtonElement>('button[aria-label="Open task Build"]');
    assert.equal(open(), null);
    store.addAction({
      id: "inspect", title: "Open task",
      placements: [{ surface: "jobs.queue.open", group: 0, order: 0 }],
    });
    store.openQuickAccess(">");
    assert.equal(store.quickPick()!.prompt.items.some(({ id }) => id === "inspect"), false);
    store.dismissQuickPick();
    const first = open()!;
    first.focus();
    store.setJobs({ worker: { viewId: "worker", revision: 2, entries: [{ ...job, fraction: 0.5 }] } });
    assert.equal(document.activeElement, first);
    const replacement = { ...job, id: "run-2", running: false, finished: true };
    store.setJobs({
      worker: { viewId: "worker", revision: 3, entries: [replacement] },
      archive: { viewId: "archive", revision: 1, entries: [replacement] },
    });
    first.click();
    const second = open()!;
    second.click();
    assert.deepEqual(sent, [{
      type: "WorkbenchActionInvokeMessage", id: "inspect",
      context: { view: "queue", scope: "session", item: "run-2" },
    }]);
    sent.length = 0;
    store.setViewBindings({ queue: "archive" });
    second.click();
    store.setRemoteActionStatuses({ inspect: { enabled: false, disabledReason: "Busy" } });
    assert.ok(open()!.disabled);
    assert.equal(open()!.title, "Busy");
    open()!.click();
    store.setRemoteActionStatuses({ inspect: { visible: false } });
    assert.equal(open(), null);
    store.clearRemoteActionStatuses();
    assert.ok(open());
    setConnected(false);
    assert.equal(open(), null);
    assert.deepEqual(sent, []);
    setConnected(true);
    host.querySelector<HTMLButtonElement>('[aria-label="Dismiss Build"]')!.click();
    assert.deepEqual(sent, [{ type: "WorkbenchJobCommandMessage", viewId: "archive", jobId: "run-2", command: "dismiss" }]);
  } finally {
    cleanup();
  }
});

Deno.test("JobsView renders empty state when there are no jobs", () => {
  const { host, cleanup } = mount(() => (
    <JobsView
      snapshot={{ viewId: "tasks", revision: 1, entries: [] }}
      sendJobCommand={() => {}}
    />
  ));
  try {
    assert.equal(host.querySelector(".workbench-view-empty")?.textContent, "No jobs.");
    assert.equal(host.querySelector("ul.wb-jobs"), null);
  } finally {
    cleanup();
  }
});

Deno.test("Viewport2DView samples slow brush drags, renders measure HUD, distinguishes right-click vs right-drag, and ignores remote camera echoes during pan", () => {
  const commands: Viewport2DCommand[] = [];
  const baseState: Viewport2DState = {
    viewId: "map",
    revision: 1,
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select",
    unitName: "um",
    unitsPerWorld: 2,
    layers: [],
    vectors: [],
  };
  const [state, setState] = createSignal(baseState);
  let contextBubbled = false;
  let contextDefaultPrevented: boolean | null = null;
  const { host, cleanup } = mount(() => (
    <div
      onContextMenu={(event) => {
        contextBubbled = true;
        contextDefaultPrevented = event.defaultPrevented;
      }}
    >
      <Viewport2DView
        state={state()}
        invalidations={{}}
        consumeInvalidations={() => ({})}
        server=""
        sendViewport2DCommand={(command) => commands.push(command)}
      />
    </div>
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    Object.defineProperty(canvas, "getBoundingClientRect", {
      value: () => ({ left: 0, top: 0, width: 100, height: 100, right: 100, bottom: 100 }),
    });
    const canvasExt = canvas as unknown as Record<string, unknown>;
    if (!canvasExt.setPointerCapture) canvasExt.setPointerCapture = () => {};
    if (!canvasExt.hasPointerCapture) canvasExt.hasPointerCapture = () => false;
    if (!canvasExt.releasePointerCapture) canvasExt.releasePointerCapture = () => {};
    const pointer = (type: string, clientX: number, clientY: number, button = 0) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX, clientY, button, pointerId: 1, bubbles: true }));
    const buttonByLabel = (label: string) =>
      host.querySelector<HTMLButtonElement>(`button[aria-label="${label}"]`)!;

    // 1. Slow brush drag moving 1px per move event still accumulates points every >=2px from lastSample.
    buttonByLabel("Brush").click();
    pointer("pointerdown", 10, 10, 0);
    pointer("pointermove", 11, 10, 0);
    pointer("pointermove", 12, 10, 0);
    pointer("pointermove", 13, 10, 0);
    pointer("pointermove", 14, 10, 0);
    pointer("pointerup", 14, 10, 0);
    const brushCmd = commands.at(-1)!;
    assert.equal(brushCmd.command, "createGeometry");
    assert.equal(brushCmd.tool, "brush");
    assert.equal(brushCmd.geometry?.points.length, 3);

    // 2. Measure tool renders visible HUD readout and clears on Escape.
    buttonByLabel("Measure").click();
    pointer("pointerdown", 50, 50, 0);
    pointer("pointermove", 53, 54, 0);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "10 µm");
    pointer("pointerup", 53, 54, 0);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "10 µm");
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    assert.equal(host.querySelector(".rvis-viewport2d-measure"), null);

    const pixels: Viewport2DState = { ...baseState, activeTool: "measure", unitName: "px", unitsPerWorld: 1 };
    setState({ ...pixels, micronsPerWorld: { x: .25, y: .5 } });
    pointer("pointerdown", 50, 50);
    pointer("pointermove", 62, 58);
    pointer("pointerup", 62, 58);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "5 µm");
    setState(pixels);
    assert.equal(host.querySelector(".rvis-viewport2d-measure"), null);
    pointer("pointerdown", 50, 50);
    pointer("pointermove", 53, 54);
    pointer("pointerup", 53, 54);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "5 px");

    // 3. Stationary right-click bubbles contextmenu without preventDefault; right-drag prevents contextmenu.
    contextBubbled = false;
    contextDefaultPrevented = null;
    pointer("pointerdown", 40, 40, 2);
    pointer("pointerup", 40, 40, 2);
    canvas.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    assert.equal(contextBubbled, true);
    assert.equal(contextDefaultPrevented, false);

    contextBubbled = false;
    contextDefaultPrevented = null;
    pointer("pointerdown", 40, 40, 2);
    pointer("pointermove", 50, 40, 2);
    pointer("pointerup", 50, 40, 2);
    canvas.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    assert.equal(contextBubbled, true);
    assert.equal(contextDefaultPrevented, true);

    // 4. A remote snapshot changes tool and calibration without interrupting a local pan.
    pointer("pointerdown", 50, 50, 1);
    pointer("pointermove", 65, 50, 1);
    setState({ ...baseState, revision: 2 });
    assert.equal(canvas.dataset.tool, "select");
    assert.equal(host.querySelector(".rvis-viewport2d-measure"), null);
    pointer("pointerup", 65, 50, 1);
    assert.equal(commands.at(-1)?.command, "setCamera");
    assert.equal(commands.at(-1)?.camera?.centerX, 25);
  } finally {
    cleanup();
  }
});
