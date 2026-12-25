import { strict as assert } from "node:assert";
import { type Window as TestWindow } from "npm:happy-dom@20.8.9";
import { batch, createSignal, onCleanup } from "solid-js";
import { createWorkbenchViewRenderer } from "../renderWorkbenchView.tsx";
import { createDocumentStore } from "../../protocol/documentStore.ts";
import { createLayer1BridgeState, createLayer1Sender, createLayer1ViewInteractions } from "../../protocol/layer1Handler.ts";
import { type ActionContext, type Viewport2DCommand, type Viewport2DState } from "../../workbench/types.ts";
import { GuiFilePicker, GuiScatter } from "../../modules/inspector/GuiDataControls.tsx";
import { Viewport2DView } from "../../modules/viewport2d/Viewport2DView.tsx";
import { type ProjectedGuiNode } from "../../modules/scene/documentGuiProjection.ts";
import { type BlobCache } from "../../protocol/blobCache.ts";
import { WorkbenchEditorArea } from "../../workbench/components/WorkbenchEditorArea.tsx";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import { EditorViewContext, moveEditorRoot } from "../../workbench/editorDocuments.ts";
import { applyUiConfigToRuntime } from "../../protocol/config/uiConfigLoader.ts";
import { mount } from "../../workbench/views/workbenchViewsHarness.tsx";

Deno.test("inspector Browse opens the inline path editor without a handler", () => {
  const node: ProjectedGuiNode = {
    id: "file", type: "gui_file_picker", label: "Output", hint: "", order: 0,
    visible: true, disabled: false, properties: { path: "output.dat" }, children: [],
  };
  const changes: unknown[] = [];
  const { host, cleanup } = mount(() => <GuiFilePicker node={node}
    commit={(property, value) => changes.push([property, value])} />);
  try {
    const input = host.querySelector("input")!;
    host.querySelector("button")!.click();
    assert.ok(document.activeElement === input);
    assert.equal(input.selectionStart, 0);
    assert.equal(input.selectionEnd, "output.dat".length);
    assert.deepEqual(changes, []);
  } finally {
    cleanup();
  }
});

Deno.test("inspector scatter supports Left, Right, Enter and Space", async () => {
  const blob = { $type: "blob" as const, hash: "a".repeat(64), dtype: "uint8" as const, shape: [2], byteSize: 2 };
  const node: ProjectedGuiNode = {
    id: "scatter", type: "gui_scatter", label: "Scatter", hint: "", order: 0,
    visible: true, disabled: false, properties: { x: blob, y: blob, point_ids: "left,right" }, children: [],
  };
  const blobCache = { getTypedArray: () => Promise.resolve(new Uint8Array([0, 1])) } as unknown as BlobCache;
  const changes: unknown[] = [];
  const { host, cleanup } = mount(() => <GuiScatter node={node} blobCache={blobCache}
    commit={(property, value) => changes.push([property, value])} />);
  try {
    await new Promise((resolve) => setTimeout(resolve, 0));
    const points = [...host.querySelectorAll("circle")];
    assert.equal(points.length, 2);
    const key = (point: SVGCircleElement, value: string) => point.dispatchEvent(
      new KeyboardEvent("keydown", { key: value, bubbles: true }));
    points[0].focus();
    key(points[0], "ArrowRight");
    assert.ok(document.activeElement === points[1]);
    key(points[1], "Enter");
    key(points[1], "ArrowLeft");
    assert.ok(document.activeElement === points[0]);
    key(points[0], " ");
    assert.deepEqual(changes, [["selected_ids", "right"], ["selected_ids", "left"]]);
  } finally {
    cleanup();
  }
});

Deno.test("a fixed editor exposes the protected 3D canvas through the tab strip without replacing it", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  function configure(title: string, defaultArea: "Editor" | "Panel" = "Editor", openByDefault = true) {
    applyUiConfigToRuntime({
      workbenchStore: store,
      config: {
        schemaVersion: 1,
        contributions: { views: [{ id: "volume", defaultArea, openByDefault, fixedContainer: true }] },
        views: { volume: { kind: "viewport3d", title } },
      },
      setServerDefaultVSCodeTheme() {},
      setColorCustomizations() {},
    });
  }
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={<canvas />} />
  ));
  try {
    configure("Volume");
    const canvas = host.querySelector("canvas");
    const tab = host.querySelector<HTMLButtonElement>('[role="tab"]');
    assert.ok(canvas && tab);
    assert.equal(tab.getAttribute("aria-label"), "Volume");
    assert.ok(host.querySelector('[aria-label="More Editor Actions"]'));
    assert.equal(host.querySelector(".workbench-editor-tab-close"), null);
    tab.focus();
    configure("Reconstruction");
    assert.equal(document.activeElement, tab);
    assert.equal(tab.getAttribute("aria-label"), "Reconstruction");
    assert.equal(host.querySelectorAll('[role="tab"]').length, 1);
    for (const apply of [
      () => configure("Reconstruction", "Editor", false),
      () => configure("Reconstruction", "Panel"),
      () => configure(""),
    ]) {
      apply();
      assert.equal(host.querySelector('[role="tab"]'), null);
      assert.equal(host.querySelector("canvas"), canvas);
    }
  } finally {
    cleanup();
  }
});

Deno.test("closing the declared scene view parks its live canvas and preserves host edits until the host retires", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const configure = (kind: "viewport3d" | "viewport2d") => applyUiConfigToRuntime({
    workbenchStore: store,
    config: {
      schemaVersion: 1,
      workbench: { editorToolbar: true },
      contributions: { views: [{ id: "volume", defaultArea: "Editor", title: "Volume" }] },
      views: { volume: { kind } },
    },
    setServerDefaultVSCodeTheme() {},
    setColorCustomizations() {},
  });
  let disposals = 0;
  function Viewport() {
    onCleanup(() => { disposals++; });
    return <canvas />;
  }
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={<Viewport />} />
  ));
  const tab = () => host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Volume"]');
  const button = (label: string) => host.querySelector<HTMLButtonElement>(`button[aria-label="${label}"]`)!;
  try {
    configure("viewport3d");
    const canvas = host.querySelector("canvas");
    assert.ok(canvas && tab());
    assert.equal(tab()!.querySelector(".workbench-icon"), null);
    store.setRemoteContextKeys({ "workbench.documentModified": true });
    assert.equal(tab()!.getAttribute("aria-description"), "Modified");
    assert.equal(tab()!.querySelector(".workbench-editor-modified")?.textContent, "*");
    button("Close Volume").click();
    assert.equal(tab(), null);
    assert.equal(store.quickPick(), null);
    assert.equal(canvas.isConnected, false);
    button("Reopen Closed Editor").click();
    assert.equal(document.activeElement, tab());
    assert.equal(tab()!.getAttribute("aria-description"), "Modified");
    assert.equal(host.querySelector(".workbench-editor-body canvas"), canvas);
    assert.ok(store.invokeAction("local.editor.closeSaved"));
    assert.ok(store.invokeAction("local.editor.showViewport"));
    assert.equal(host.querySelector(".workbench-editor-body canvas"), canvas);
    assert.equal(disposals, 0);
    assert.equal(store.invokeAction("local.editor.reopenClosed"), false);
    store.setRemoteContextKeys({ "workbench.documentModified": false });
    assert.equal(tab()!.getAttribute("aria-description"), null);
    button("Close Volume").click();
    configure("viewport3d");
    assert.equal(disposals, 1);
    assert.notEqual(host.querySelector(".workbench-editor-body canvas"), canvas);
    assert.equal(store.invokeAction("local.editor.reopenClosed"), false);
    button("Close Volume").click();
    configure("viewport2d");
    assert.equal(disposals, 2);
    assert.equal(host.querySelector("canvas"), null);
    assert.equal(store.invokeAction("local.editor.showViewport"), false);
    assert.equal(store.invokeAction("local.editor.reopenClosed"), false);
    assert.equal(store.activeEditorGroup().activeTabId, "volume");
  } finally {
    cleanup();
  }
});

Deno.test("3D viewport mounts only for its editor and survives tab switches and parking", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const imageSession = store.openEditorTab({ id: "map", title: "Image", kind: "viewport2d" });
  const group = store.activeEditorGroupId();
  let mounts = 0;
  let disposals = 0;
  function Viewport() {
    mounts++;
    onCleanup(() => { disposals++; });
    return <canvas />;
  }
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={<Viewport />} />
  ));
  try {
    assert.equal(mounts, 0);
    store.setPrimaryViewportEnabled(true);
    store.activateEditorTab(group, "viewer3d");
    const canvas = host.querySelector("canvas");
    assert.ok(canvas);
    store.activateEditorTab(group, "map");
    store.applyEditorSession(imageSession);
    store.applyEditorSession(undefined);
    store.activateEditorTab(group, "viewer3d");
    assert.equal(host.querySelector("canvas"), canvas);
    assert.equal(mounts, 1);
    assert.equal(disposals, 0);

    store.setPrimaryViewportEnabled(false);
    assert.equal(disposals, 1);
    assert.equal(host.querySelector("canvas"), null);
  } finally {
    cleanup();
  }
});

Deno.test("A viewport tab survives updates but retires its toolbar and commands before replacement", async () => {
  const store = createWorkbenchStore();
  store.openEditorTab({ id: "map", viewId: "image", title: "Image", kind: "viewport2d", closable: false });
  store.setPrimaryViewportEnabled(false);
  store.setViewKinds({ image: "viewport2d" });
  store.setViewBindings({ image: "first" });
  const first: Viewport2DState = {
    viewId: "first", revision: 1, activeTool: "select", modified: false,
    camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  };
  const second = { ...first, viewId: "second", camera: { ...first.camera, zoom: 4 } };
  store.setViewport2d({ first, second });
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, () => true);
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={null} renderTab={(tab) => renderView(tab.viewId!)} />
  ));
  const brush = () => host.querySelector<HTMLButtonElement>('.rvis-viewport2d-tools > button[aria-label="Brush"]');
  const modified = () => host.querySelector('[role="tab"][aria-description="Modified"]');
  try {
    const canvas = host.querySelector("canvas");
    assert.ok(canvas);
    store.setViewport2d({ first: { ...first, modified: true, revision: 2 }, second });
    assert.equal(host.querySelector("canvas"), canvas);
    assert.ok(modified());
    const oldTool = brush()!;
    sent.length = 0;
    batch(() => {
      store.setViewBindings({ image: "second" });
      oldTool.click();
    });
    assert.deepEqual(sent, []);
    const next = host.querySelector("canvas");
    assert.ok(next && next !== canvas);
    assert.equal(next.dataset.zoom, "4");
    assert.equal(modified(), null);
    const nextTool = brush()!;
    sent.length = 0;
    batch(() => {
      store.setViewport2d({});
      nextTool.click();
    });
    assert.deepEqual(sent, []);
    assert.equal(host.querySelector("canvas"), null);
    assert.equal(brush(), null);
    store.setViewport2d({ second });
    assert.notEqual(host.querySelector("canvas"), next);
    sent.length = 0;
    brush()!.click();
    assert.deepEqual(sent, [{ type: "WorkbenchViewport2DCommandMessage", viewId: "second", command: "setTool", tool: "brush" }]);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView tools follow the selected canvas through tab changes and splits", async () => {
  const store = createWorkbenchStore();
  const left = store.activeEditorGroupId();
  store.openEditorTab({ id: "a", viewId: "first", title: "First", kind: "viewport2d", closable: false });
  store.setPrimaryViewportEnabled(false);
  store.setToolbarTools({ second: ["in", "polygon", "actual", "scale", "out"] });
  const commands: Viewport2DCommand[] = [];
  const invoked: string[] = [];
  store.addAction({
    id: "fit", title: "$(fit_screen) Fit image", placements: [{ surface: "editor.title", group: 0, order: 0 }],
  }, ({ view }) => invoked.push(view!));
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea
      store={store}
      viewport={null}
      renderTab={(tab) => (
        <Viewport2DView
          state={{
            viewId: tab.viewId!, revision: 1, activeTool: "select",
            camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
            unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
          }}
          invalidations={{}} consumeInvalidations={() => ({})} server=""
          sendViewport2DCommand={(command) => commands.push(command)}
        />
      )}
    />
  ));
  const button = (name: string, root: Element = host) =>
    root.querySelector<HTMLButtonElement>(`button[aria-label="${name}"]`)!;
  try {
    const first = host.querySelector("canvas")!;
    button("Rectangle").click();
    assert.equal(document.activeElement, first);
    store.openEditorTab({ id: "b", viewId: "second", title: "Second", kind: "viewport2d" });
    const labels = () => Array.from(host.querySelectorAll(".rvis-viewport2d-tools > button"),
      (item) => item.getAttribute("aria-label"));
    assert.deepEqual(labels().slice(0, 6), ["Zoom in", "Polygon", "Actual size", "Show scale bar", "Zoom out", "Fit image"]);
    assert.ok(!labels().includes("Rectangle"));
    button("Fit image").click();
    button("Polygon").click();
    assert.deepEqual(commands, [
      { viewId: "first", command: "setTool", tool: "rect" },
      { viewId: "second", command: "setTool", tool: "polygon" },
    ]);
    store.setToolbarTools({ second: [] });
    assert.equal(labels()[0], "Fit image");
    button("More tools").click();
    await Promise.resolve();
    const more = document.querySelector('[role="menu"][aria-label="More tools"]')!;
    assert.equal(button("Zoom in", more).getAttribute("role"), "menuitem");
    assert.equal(button("Show scale bar", more).getAttribute("role"), "menuitemcheckbox");
    assert.equal(button("Polygon", more).getAttribute("aria-checked"), "true");
    assert.equal(host.querySelector(".workbench-editor-mode")?.textContent, "Polygon");
    for (const label of ["Rectangle", "Brush", "Measure", "Edit vertices"]) {
      const option = button(label, more);
      assert.equal(option.getAttribute("role"), "menuitemradio");
      assert.equal(option.getAttribute("aria-checked"), "false");
    }
    const brush = button("Brush", more);
    brush.focus();
    brush.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.deepEqual(commands.at(-1), { viewId: "second", command: "setTool", tool: "brush" });
    store.setToolbarTools({});
    assert.equal(button("Brush").getAttribute("aria-pressed"), "true");
    assert.ok(!labels().includes("Zoom in"));
    store.splitEditorGroup("horizontal", left, "b");
    // Maximizing a split remounts its header while retaining the canvas.
    const group = () => host.querySelector<HTMLElement>(`[data-group-id="${left}"]`)!;
    assert.equal(group().querySelector("canvas"), first);
    assert.equal(host.querySelectorAll(".rvis-viewport2d-tools").length, 1);
    assert.equal(group().querySelector(".rvis-viewport2d-tools"), null);
    store.setActiveEditorGroup(left);
    assert.equal(button("Rectangle", group()).getAttribute("aria-pressed"), "true");
    button("Fit image", group()).click();
    assert.deepEqual(invoked, ["second", "first"]);
    store.toggleMaximizedEditorGroup(left);
    store.addAction({
      id: "catalogue", title: "Catalogue", placements: [{ surface: "editor.breadcrumb", group: 0, order: 0 }],
    }, ({ view }) => invoked.push(`catalogue:${view}`));
    store.setCollections({ catalogue: { id: "catalogue", label: "Images (2)", state: "Ready", rows: [] } });
    const crumb = host.querySelector<HTMLButtonElement>('nav[aria-label="Breadcrumbs"] button')!;
    assert.equal(crumb.textContent, "Images (2)");
    crumb.click();
    assert.equal(invoked.at(-1), "catalogue:first");
    const hidden = store.preferences.values().hiddenTools;
    try {
      store.preferences.setEffective("hiddenTools", ["editor.toolbar:first:rect"]);
      assert.equal(button("Rectangle", group()).getAttribute("aria-pressed"), "true");
      button("Measure", group()).click();
      assert.equal(button("Rectangle", group()), null);
      assert.equal(host.querySelector(".workbench-editor-mode")?.textContent, "Measure");
      assert.equal(document.activeElement, first);
      assert.equal(commands.at(-1)?.viewId, "first");
    } finally {
      store.preferences.setEffective("hiddenTools", hidden);
    }
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView binds a hole to one locally armed selection and never converts a stale ring to Polygon", async () => {
  const store = createWorkbenchStore();
  store.openEditorTab({ id: "map", title: "Map", kind: "viewport2d", closable: false });
  store.setPrimaryViewportEnabled(false);
  const commands: Viewport2DCommand[] = [];
  const targets: ActionContext[] = [];
  const [checked, setChecked] = createSignal(false);
  const id = "viewport2d.drawHole";
  store.addAction({
    id, title: "$(donut_large) Draw hole", shortcut: "H", placements: [{ surface: "editor.title", group: 0, order: 1 }],
  }, (ctx) => targets.push(ctx), () => ({ checked: checked() }));
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 4, unitName: "px", unitsPerWorld: 1, activeTool: "polygon",
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    layers: [],
    vectors: [{
      id: "outer", layerId: "ann", label: "Outer", selected: true, hitTestable: true,
      geometry: { kind: "rect", points: [{ x: 0, y: 0 }, { x: 80, y: 80 }], holes: [], label: "" },
      fill: [0, 0, 0, 0], stroke: [255, 255, 255, 255], selectedFill: [0, 0, 0, 0],
      selectedStroke: [255, 255, 255, 255], strokePx: 1, radiusPx: 4,
    }],
  });
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={null} renderTab={() => (
      <Viewport2DView
        state={state()} invalidations={{}} consumeInvalidations={() => ({})} server=""
        sendViewport2DCommand={(command) => commands.push(command)}
      />
    )} />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    Object.defineProperty(canvas, "getBoundingClientRect", {
      value: () => ({ left: 0, top: 0, width: 100, height: 100, right: 100, bottom: 100 }),
    });
    const canvasExt = canvas as unknown as Record<string, unknown>;
    if (!canvasExt.setPointerCapture) canvasExt.setPointerCapture = () => {};
    const ring = [{ x: 20, y: 20 }, { x: 40, y: 20 }, { x: 40, y: 40 }];
    const trace = () => {
      for (const point of ring) {
        for (const type of ["pointerdown", "pointerup"]) {
          canvas.dispatchEvent(new PointerEvent(type, {
            clientX: point.x, clientY: point.y, button: 0, pointerId: 1, bubbles: true,
          }));
        }
      }
    };
    const finish = () => canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.ok(host.querySelector('.rvis-viewport2d-tools > button[aria-label="Brush"]'));
    assert.ok(host.querySelector('.rvis-viewport2d-tools > button[aria-label="Measure"]'));
    const hole = host.querySelector<HTMLButtonElement>('button[aria-label="Draw hole"]')!;
    const activeTool = () => [...host.querySelectorAll(".rvis-viewport2d-tools > button.selected")]
      .map((button) => button.getAttribute("aria-label"));
    setChecked(true);
    trace();
    finish();
    assert.equal(commands.pop()?.command, "createGeometry");
    setChecked(false);
    assert.equal(store.invokeAction(id, { item: "old", scope: "3" }), false);
    hole.click();
    assert.deepEqual(targets, [{ view: "map", item: "outer", scope: "4" }]);
    setChecked(true);
    assert.deepEqual(activeTool(), ["Draw hole"]);
    trace();
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    finish();
    assert.deepEqual(commands.pop(), { viewId: "map", command: "setTool", tool: "polygon" });
    assert.deepEqual(activeTool(), ["Polygon"]);
    setChecked(false);
    store.invokeAction(id);
    setChecked(true);
    trace();
    setState((s) => ({ ...s, revision: 5 }));
    finish();
    assert.deepEqual(commands, []);
    setChecked(false);
    store.invokeAction(id);
    setChecked(true);
    trace();
    setState((s) => ({ ...s, vectors: [{ ...s.vectors[0], id: "other" }] }));
    finish();
    assert.deepEqual(commands, []);
    setChecked(false);
    store.invokeAction(id);
    setChecked(true);
    trace();
    finish();
    assert.deepEqual(commands, [{
      viewId: "map", itemId: "other", command: "addHole", tool: "polygon",
      geometry: { kind: "polygon", points: ring, holes: [], label: "" },
    }]);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView parks tile work at zero size and resumes an unfocused split without losing tiles", async () => {
  const view = document.defaultView!;
  const { ResizeObserver, requestAnimationFrame, cancelAnimationFrame } = view;
  const fetch = globalThis.fetch;
  const store = createWorkbenchStore();
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, emptyMessage: "Open an image",
    camera: { centerX: 1.5, centerY: 0.5, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select", unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const requests: { url: string; signal: AbortSignal }[] = [];
  const settleTiles = () => {
    const { promise, resolve } = Promise.withResolvers<void>();
    setTimeout(resolve, 0);
    return promise;
  };
  let rect = new DOMRect(0, 0, 64, 64);
  let resize!: (width: number) => void;
  let frame: FrameRequestCallback | undefined;
  const tick = () => {
    const draw = frame;
    assert.ok(draw);
    frame = undefined;
    draw(0);
  };
  let cleanup: (() => void) | undefined;
  try {
    view.ResizeObserver = class extends ResizeObserver {
      constructor(notify: ResizeObserverCallback) {
        super(notify);
        resize = (width) => {
          rect = new DOMRect(0, 0, width, 64);
          notify([{ contentRect: rect } as ResizeObserverEntry], this);
        };
      }
    };
    view.requestAnimationFrame = (draw) => { frame = draw; return 1; };
    view.cancelAnimationFrame = () => { frame = undefined; };
    const mounted = mount(() => (
      <EditorViewContext.Provider value={{ active: () => false, secondary: false }}>
        <Viewport2DView state={state()} server="https://tiles.example"
          invalidations={store.viewport2dInvalidations().map ?? {}}
          consumeInvalidations={() => store.consumeViewport2dInvalidations("map")}
          sendViewport2DCommand={(command) => assert.fail(command.command)} />
      </EditorViewContext.Provider>
    ));
    cleanup = mounted.cleanup;
    view.ResizeObserver = ResizeObserver;
    const canvas = mounted.host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => rect;
    // Happy DOM has no WebGL. Count submitted tiles while running the actual renderer and HTTP source.
    let draws = 0;
    const resource = () => ({});
    const gl = new Proxy({ getParameter: () => 4096, drawArrays: () => draws++ }, {
      get: (target, key) => Reflect.get(target, key) ?? resource,
    });
    Object.defineProperty(canvas, "getContext", { value: () => gl });
    globalThis.fetch = (url, options) => {
      const signal = options!.signal!;
      requests.push({ url: String(url), signal });
      if (requests.length === 1) return Promise.resolve(new Response(new Uint8Array([1]), {
        headers: { "X-Tile-Format": "R8", "X-Tile-Width": "1", "X-Tile-Height": "1", "X-Tile-Revision": "1" },
      }));
      if (requests.length === 2) return Promise.reject(new Error("Tile unavailable"));
      const { promise, reject } = Promise.withResolvers<Response>();
      signal.addEventListener("abort", () => reject(signal.reason), { once: true });
      return promise;
    };
    setState({ ...state(), emptyMessage: undefined, layers: [{
      id: "image", kind: "pyramid", label: "", visible: true, opacity: 1, blend: "normal",
      width: 3, height: 1, pixelSize: 1, tileSize: 1, levelScales: [], maxLevel: 0, channels: [],
      palette: [], outlineWidthPx: 1, tileUrlTemplate: "/tiles/{x}", revision: 1,
    }] });
    tick();
    assert.equal(requests.length, 3);
    await settleTiles();
    assert.ok(frame);
    resize(0);
    assert.ok(requests[2].signal.aborted);
    setState({ ...state(), revision: 2 });
    assert.equal(frame, undefined);

    // Resume before the cancelled fetch rejects. Both it and the failed tile need new requests.
    resize(64);
    assert.equal(draws, 1);
    assert.deepEqual(requests.slice(3).map((r) => r.url), [requests[1].url, requests[2].url]);
    await settleTiles();
    assert.equal(frame, undefined);
    resize(0);
    assert.ok(requests[3].signal.aborted && requests[4].signal.aborted);
    store.setViewport2dInvalidations({ map: { image: { revision: 2, rects: [], fullLayer: true } } });
    assert.equal(frame, undefined);
    assert.ok(store.viewport2dInvalidations().map);
    resize(64);
    assert.equal(store.viewport2dInvalidations().map, undefined);
    assert.deepEqual(requests.slice(5).map((r) => new URL(r.url).searchParams.get("rev")), ["2", "2", "2"]);

    moveEditorRoot(mounted.host, document.createElement("div"));
    assert.ok(requests.slice(5).every((r) => r.signal.aborted));
    assert.equal(frame, undefined);
    moveEditorRoot(mounted.host, document.body);
    tick();
    assert.deepEqual(requests.slice(8).map((r) => r.url), requests.slice(5, 8).map((r) => r.url));
  } finally {
    cleanup?.();
    globalThis.fetch = fetch;
    Object.assign(view, { ResizeObserver, requestAnimationFrame, cancelAnimationFrame });
    await (view as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView reports only changed CSS dimensions, including across editor windows", async () => {
  const commands: Viewport2DCommand[] = [];
  const [connected, setConnected] = createSignal(true);
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, reportSize: true, emptyMessage: "Open an image",
    camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select", unitName: "um", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <Viewport2DView state={state()} connected={connected()} server="" invalidations={{}} consumeInvalidations={() => ({})}
      sendViewport2DCommand={(command) => commands.push(command)} />
  ));
  const mainView = document.defaultView!;
  const popup = mainView.open("", "_blank", "popup");
  try {
    assert.ok(popup);
    const canvas = host.querySelector("canvas")!;
    let width = 802.6;
    const height = 400.4;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, width, height);
    const tick = (view: Window = mainView) => {
      const { promise, resolve } = Promise.withResolvers<number>();
      view.requestAnimationFrame(resolve);
      return promise;
    };
    await tick();
    const first = { viewId: "map", command: "resize", width: 803, height: 400 };
    assert.deepEqual(commands, [first]);
    assert.equal(host.querySelector('[role="status"]')?.textContent, "Open an image");
    assert.equal(host.querySelector("button"), null);
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowUp" }));
    width = 803.1;
    setState({ ...state(), revision: 2, emptyMessage: undefined });
    assert.ok(host.querySelector('[aria-label="Rectangle"]'));
    await tick();
    width = 0;
    mainView.dispatchEvent(new Event("resize"));
    await tick();
    assert.deepEqual(commands, [first]);
    width = 805;
    Object.defineProperty(popup, "devicePixelRatio", { configurable: true, value: 2 });
    moveEditorRoot(host, popup.document.body);
    await tick(popup);
    width = 820;
    popup.dispatchEvent(new Event("resize"));
    await tick(popup);
    assert.deepEqual(commands, [first, { ...first, width: 805 }, { ...first, width: 820 }]);
    moveEditorRoot(host, document.body);
    setState({ ...state(), reportSize: false });
    await tick();
    assert.equal(commands.length, 3);
    setState({ ...state(), reportSize: true });
    await tick();
    setState({ ...state(), viewId: "other" });
    await tick();
    assert.deepEqual(commands.slice(3), [{ ...first, width: 820 }, { ...first, width: 820, viewId: "other" }]);
    setConnected(false);
    width = 721;
    mainView.dispatchEvent(new Event("resize"));
    await tick();
    assert.equal(commands.length, 5);
    setConnected(true);
    await tick();
    mainView.dispatchEvent(new Event("resize"));
    await tick();
    assert.deepEqual(commands.slice(5), [{ ...first, width: 721, viewId: "other" }]);
  } finally {
    cleanup();
    popup?.close();
    await (mainView as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView fits each surface independently and uses its camera for drawing", async () => {
  const layer = {
    id: "image", kind: "pyramid" as const, label: "", visible: true, opacity: 1, blend: "normal" as const,
    width: 1000, height: 800, pixelSize: 2, tileSize: 128, levelScales: [], maxLevel: 0, channels: [],
    palette: [], outlineWidthPx: 1, tileUrlTemplate: "", revision: 1,
  };
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 3, planeT: 0 },
    activeTool: "rect", unitName: "um", unitsPerWorld: 1, fitLayerId: "image",
    layers: [{ ...layer, id: "other", width: 2000 }, layer], vectors: [],
  });
  const commands: Viewport2DCommand[] = [];
  const surface = (width: number, height: number) => {
    const { host, cleanup } = mount(() => (
      <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
        sendViewport2DCommand={(command) => commands.push(command)} />
    ));
    const canvas = host.querySelector("canvas")!;
    const rect = new DOMRect(0, 0, width, height);
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, rect.width, rect.height);
    return {
      canvas, cleanup, rect,
      zoom: () => host.querySelector<HTMLElement>(".rvis-viewport2d-zoom"),
      calibration: () => host.querySelector(".rvis-viewport2d-calibration")?.textContent,
    };
  };
  const a = surface(500, 600), b = surface(1200, 800);
  const view = document.defaultView!;
  const tick = () => {
    const { promise, resolve } = Promise.withResolvers<number>();
    view.requestAnimationFrame(resolve);
    return promise;
  };
  try {
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.25");
    assert.equal(b.zoom()?.dataset.zoom, "0.5");
    a.rect.width = 750;
    view.dispatchEvent(new Event("resize"));
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.375");
    assert.equal(b.zoom()?.dataset.zoom, "0.5");
    setState({ ...state(), layers: [{ ...layer, width: 1500 }] });
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.25");
    assert.equal(commands.length, 0);
    const canvas = a.canvas;
    canvas.setPointerCapture ??= () => {};
    canvas.dispatchEvent(new PointerEvent("pointerdown", { clientX: 375, clientY: 300, pointerId: 1, bubbles: true }));
    canvas.dispatchEvent(new PointerEvent("pointerup", { clientX: 400, clientY: 325, pointerId: 1, bubbles: true }));
    assert.equal(commands[0]?.command, "createGeometry");
    assert.deepEqual(commands[0].camera, { ...state().camera, centerX: 1500, centerY: 800, zoom: 0.25 });
    assert.deepEqual(commands[0].geometry?.points, [{ x: 1500, y: 800 }, { x: 1600, y: 900 }]);
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    assert.equal(commands.at(-1)?.camera?.zoom, 0.3125);
    a.rect.width = 500.25;
    view.dispatchEvent(new Event("resize"));
    setState({ ...state(), revision: 2 });
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.3125");
    setState({ ...state(), revision: 3, cameraEpoch: 1 });
    assert.equal(Number(a.zoom()?.dataset.zoom), 500.25 / 3000);
    setState({ ...state(), fitLayerId: undefined });
    assert.equal(a.zoom()?.textContent, "100%");
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    assert.equal(commands.at(-1)?.camera?.zoom, 1.25);
    assert.equal(a.zoom()?.textContent, "125%");
    setState({ ...state(), camera: { ...state().camera, zoom: 0.015625 } });
    assert.equal(a.zoom()?.textContent, "1.56%");
    setState({ ...state(), fitLayerId: "image" });
    await tick();
    assert.equal(Number(a.zoom()?.dataset.zoom), 500.25 / 3000);
    const pixels = { ...state(), unitName: "px", unitsPerWorld: 1 };
    setState({ ...pixels, micronsPerWorld: { x: .125, y: .25 }, sourceScaleCaption: "Source 2:1" });
    assert.equal(a.calibration(), "Source 2:1 · 0.25 × 0.5 µm/px");
    assert.equal(b.calibration(), a.calibration());
    setState(pixels);
    assert.equal(a.calibration(), "Calibration unknown");
  } finally {
    a.cleanup();
    b.cleanup();
    await (view as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView host overrides supersede unacknowledged zoom and an unfinished pan", () => {
  const commands: Viewport2DCommand[] = [];
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, cameraEpoch: 0,
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select", unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
      sendViewport2DCommand={(command) => commands.push(command)} />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, 100, 100);
    canvas.setPointerCapture ??= () => {};
    canvas.hasPointerCapture ??= () => false;
    canvas.releasePointerCapture ??= () => {};
    const zoom = () => canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    zoom();
    zoom();
    setState({ ...state(), revision: 2, camera: commands[0].camera! });
    assert.equal(canvas.dataset.zoom, "1.5625");
    setState({ ...state(), revision: 3, cameraEpoch: 1 });
    assert.equal(canvas.dataset.zoom, "1.25");

    const pan = (type: string, clientX: number) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX, clientY: 50, button: 1, pointerId: 1, bubbles: true }));
    pan("pointerdown", 20);
    pan("pointermove", 40);
    setState({ ...state(), revision: 4, cameraEpoch: 2, camera: { ...state().camera, centerX: 80, zoom: 3 } });
    pan("pointerup", 45);
    assert.equal(canvas.dataset.zoom, "3");
    zoom();
    assert.deepEqual(commands.map((c) => [c.cameraEpoch, c.camera?.centerX, c.camera?.zoom]),
      [[0, 50, 1.25], [0, 50, 1.5625], [2, 80, 3.75]]);
  } finally {
    cleanup();
  }
});

Deno.test("Secondary viewport keeps its camera across primary updates and edits the shared document", () => {
  const commands: Viewport2DCommand[] = [];
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "tile:2", revision: 1,
    camera: { centerX: 50, centerY: 50, zoom: 2, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "rect", unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <EditorViewContext.Provider value={{ id: "tile:2", active: () => true, secondary: true }}>
      <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
        sendViewport2DCommand={(command) => commands.push(command)} />
    </EditorViewContext.Provider>
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, 200, 200);
    canvas.setPointerCapture ??= () => {};
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    assert.equal(canvas.dataset.zoom, "2.5");
    setState({ ...state(), revision: 2, camera: { ...state().camera, zoom: 5 } });
    assert.equal(canvas.dataset.zoom, "2.5");
    canvas.dispatchEvent(new PointerEvent("pointerdown", { clientX: 100, clientY: 100, pointerId: 1, bubbles: true }));
    canvas.dispatchEvent(new PointerEvent("pointerup", { clientX: 125, clientY: 125, pointerId: 1, bubbles: true }));
    assert.deepEqual(commands.map((c) => [c.viewId, c.command, c.camera?.zoom]), [["tile:2", "createGeometry", 2.5]]);
    assert.deepEqual(commands[0].geometry?.points, [{ x: 50, y: 50 }, { x: 60, y: 60 }]);
    setState({ ...state(), viewId: "tile:3" });
    assert.equal(canvas.dataset.zoom, "5");
  } finally {
    cleanup();
  }
});

Deno.test("Viewport2DView cancels editing on read-only snapshots without disabling navigation", () => {
  const commands: Viewport2DCommand[] = [];
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "rect", unitName: "um", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
      sendViewport2DCommand={(command) => commands.push(command)} />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, 200, 200);
    canvas.setPointerCapture ??= () => {};
    canvas.hasPointerCapture ??= () => false;
    canvas.releasePointerCapture ??= () => {};
    const pointer = (type: string, x: number, shiftKey = false) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX: x, pointerId: 1, bubbles: true, shiftKey }));
    pointer("pointerdown", 10);
    setState({ ...state(), readOnly: true });
    pointer("pointerup", 20);
    assert.equal(commands.length, 0);
    assert.equal(host.querySelector<HTMLButtonElement>('[aria-label="Rectangle"]')!.disabled, true);
    assert.equal(host.querySelector<HTMLButtonElement>('[aria-label="Edit vertices"]')!.disabled, true);
    pointer("pointerdown", 10, true);
    pointer("pointerup", 10, true);
    assert.equal(commands.length, 0);
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true }));
    assert.equal(commands.at(-1)?.command, "setCamera");
    pointer("pointerdown", 10);
    pointer("pointerup", 10);
    assert.equal(commands.at(-1)?.command, "select");
    setState({ ...state(), readOnly: false });
    pointer("pointerdown", 10);
    pointer("pointerup", 20);
    assert.equal(commands.at(-1)?.command, "createGeometry");
  } finally {
    cleanup();
  }
});

Deno.test("Viewport2DView supports middle-click pan, brush, measure and vertexEdit tools", () => {
  const commands: Viewport2DCommand[] = [];
  const state: Viewport2DState = {
    viewId: "map",
    revision: 1,
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select",
    unitName: "um",
    unitsPerWorld: 2,
    layers: [],
    vectors: [{
      id: "poly",
      layerId: "ann",
      label: "Poly",
      geometry: {
        kind: "polygon",
        points: [{ x: 10, y: 10 }, { x: 30, y: 10 }, { x: 30, y: 30 }],
        holes: [],
        label: "",
      },
      fill: [0, 0, 0, 0],
      stroke: [255, 255, 255, 255],
      selectedFill: [255, 200, 0, 64],
      selectedStroke: [255, 220, 0, 255],
      strokePx: 1,
      radiusPx: 4,
      selected: false,
      hitTestable: true,
    }],
  };
  const { host, cleanup } = mount(() => (
    <Viewport2DView
      state={state}
      invalidations={{}}
      consumeInvalidations={() => ({})}
      server=""
      sendViewport2DCommand={(command) => commands.push(command)}
    />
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

    pointer("pointerdown", 50, 50, 1);
    pointer("pointermove", 60, 50, 1);
    pointer("pointerup", 60, 50, 1);
    assert.equal(commands.at(-1)?.command, "setCamera");
    assert.equal(commands.at(-1)?.camera?.centerX, 40);

    buttonByLabel("Measure").click();
    assert.deepEqual(commands.at(-1), { viewId: "map", command: "setTool", tool: "measure" });
    pointer("pointerdown", 50, 50, 0);
    pointer("pointermove", 53, 54, 0);
    pointer("pointerup", 53, 54, 0);
    assert.equal(commands.at(-1)?.command, "createGeometry");
    assert.equal(commands.at(-1)?.tool, "measure");
    assert.equal(commands.at(-1)?.geometry?.kind, "polyline");
    assert.equal(commands.at(-1)?.geometry?.label, "10 µm");

    buttonByLabel("Brush").click();
    pointer("pointerdown", 20, 20, 0);
    pointer("pointermove", 25, 25, 0);
    pointer("pointerup", 25, 25, 0);
    assert.equal(commands.at(-1)?.command, "createGeometry");
    assert.equal(commands.at(-1)?.tool, "brush");
    assert.equal(commands.at(-1)?.geometry?.kind, "polyline");
    assert.ok((commands.at(-1)?.geometry?.points.length ?? 0) >= 2);

    buttonByLabel("Edit vertices").click();
    // With camera center (40, 50) on a 100x100 canvas, world (10, 10) sits at view (20, 10).
    pointer("pointerdown", 20, 10, 0);
    pointer("pointermove", 24, 15, 0);
    pointer("pointerup", 24, 15, 0);
    assert.equal(commands.at(-1)?.command, "editGeometry");
    assert.equal(commands.at(-1)?.itemId, "poly");
    assert.equal(commands.at(-1)?.tool, "vertexEdit");
    assert.deepEqual(commands.at(-1)?.geometry?.points[0], { x: 14, y: 15 });
  } finally {
    cleanup();
  }
});
