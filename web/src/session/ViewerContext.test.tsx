import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  createComponent,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";

import type { ViewerContextValue } from "./ViewerContext.tsx";
import { useViewer, ViewerProvider } from "./ViewerContext.tsx";
import type { TimelineController } from "./timelineTypes.ts";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import { bindLayer1Shortcuts } from "../protocol/layer1Shortcuts.ts";
import { bindWorkbenchShortcuts } from "../workbench/shortcutDispatcher.ts";
import { useViewportTools } from "../modules/viewport/viewportTools.ts";

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

async function withMockBrowserGlobals(callback: () => void | Promise<void>) {
  const originalLocationDescriptor = Object.getOwnPropertyDescriptor(
    globalThis,
    "location",
  );
  const originalLocalStorageDescriptor = Object.getOwnPropertyDescriptor(
    globalThis,
    "localStorage",
  );
  const storage = new Map<string, string>();

  Object.defineProperty(globalThis, "location", {
    configurable: true,
    value: new URL("https://example.test/") as unknown as Location,
  });
  Object.defineProperty(globalThis, "localStorage", {
    configurable: true,
    value: {
      getItem(key: string) {
        return storage.get(key) ?? null;
      },
      setItem(key: string, value: string) {
        storage.set(key, value);
      },
      removeItem(key: string) {
        storage.delete(key);
      },
      clear() {
        storage.clear();
      },
    },
  });

  try {
    await callback();
  } finally {
    if (originalLocationDescriptor) {
      Object.defineProperty(globalThis, "location", originalLocationDescriptor);
    } else {
      delete (globalThis as Record<string, unknown>).location;
    }
    if (originalLocalStorageDescriptor) {
      Object.defineProperty(
        globalThis,
        "localStorage",
        originalLocalStorageDescriptor,
      );
    } else {
      delete (globalThis as Record<string, unknown>).localStorage;
    }
  }
}

function makeController(label: string, time: number): TimelineController {
  return {
    duration: () => 10,
    fps: () => 30,
    loop: () => false,
    speed: () => 1,
    visible: () => true,
    time: () => time,
    playing: () => false,
    activeBindingLabel: () => label,
    play: () => {},
    pause: () => {},
    seek: () => {},
    stepForward: () => {},
    stepBackward: () => {},
    setFps: () => {},
    setSpeed: () => {},
  };
}

Deno.test("viewport commands share checked state and shortcut ownership with the command palette", async () => {
  await withMockBrowserGlobals(async () => {
    const browser = new BrowserWindow();
    const win = browser as unknown as Window & typeof globalThis;
    const doc = win.document;
    const surface = doc.createElement("div");
    surface.className = "rvis-viewport3d";
    surface.tabIndex = 0;
    const canvas = doc.createElement("canvas");
    surface.append(canvas);
    const opener = doc.createElement("button");
    doc.body.append(surface, opener);
    let viewer!: ViewerContextValue;
    let saved = 0;
    let resets = 0;
    function Scene() {
      viewer = useViewer();
      viewer.mutable.viewport.canvas = canvas;
      viewer.mutable.viewport.resetCameraView = () => resets++;
      const store = viewer.workbenchStore;
      store.setPrimaryViewportEnabled(true);
      viewer.layer1State.setLayer1Active(true);
      viewer.setWebsocketConnected(true);
      useViewportTools(viewer, () => store.hasView("timeline") ? store.viewLayout() : undefined, () => saved++);
      return null;
    }
    const dispose = createRoot((cleanup: () => void) => {
      createComponent(ViewerProvider, { get children() { return createComponent(Scene, {}); } });
      return cleanup;
    });
    const { workbenchStore: store, documentStore, layer1State, layer1Sender, websocketConnected } = viewer;
    const unbind = bindLayer1Shortcuts({
      workbenchStore: store, documentStore, layer1State, layer1Sender, connected: websocketConnected,
    }, doc);
    const release = bindWorkbenchShortcuts(store, doc, websocketConnected);
    function press(key: string, options: KeyboardEventInit = {}) {
      const event = new win.KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
      doc.activeElement!.dispatchEvent(event);
      return event.defaultPrevented;
    }
    const checked = () => store.actionsAt("viewport.tools").filter((a) => a.status.checked)
      .map((a) => a.definition.id);
    try {
      assertEquals(press("b"), false);
      surface.focus();
      assertEquals(checked(), ["local.gizmo.select"]);
      assertEquals(press("b"), true);
      assertEquals(viewer.boxSelectArmed(), true);
      assertEquals(press("w"), true);
      assertEquals(viewer.boxSelectArmed(), false);
      assertEquals(checked(), ["local.gizmo.translate"]);
      store.invokeAction("local.viewport.grid");
      store.invokeAction("local.viewport.orbitOrigin");
      const orbitWithGrid = ["local.viewport.grid", "local.viewport.orbitOrigin"];
      assertEquals(checked(), orbitWithGrid);
      assertEquals(press("b"), true);
      assertEquals(checked(), ["local.viewport.boxSelect", "local.viewport.grid"]);
      assertEquals(press("b"), true);
      assertEquals(checked(), orbitWithGrid);
      assertEquals(press("b"), true);
      assertEquals(store.invokeAction("local.viewport.orbitOrigin"), true);
      assertEquals(checked(), orbitWithGrid);
      assertEquals(press("e"), true);
      assertEquals(checked(), ["local.gizmo.rotate", "local.viewport.grid"]);
      store.invokeAction("workbench.action.showCommands");
      assertEquals(press("Escape"), false);
      assertEquals(viewer.layer1GizmoMode(), "rotate");
      store.setQuickPickQuery("screenshot");
      assertEquals(store.acceptQuickPick(), true);
      assertEquals(saved, 1);
      assertEquals(press("Escape"), true);
      assertEquals(checked(), ["local.gizmo.select", "local.viewport.grid"]);
      store.invokeAction("local.viewport.grid");
      assertEquals(checked(), ["local.gizmo.select"]);
      assertEquals(press("Escape"), false);

      store.configureLayout([{ id: "timeline", title: "Timeline", defaultArea: "Panel" }]);
      store.setEditorToolbar(true);
      assertEquals(store.actionsAt("viewport.tools").map(({ definition }) => definition.id), [
        "local.gizmo.select", "local.gizmo.translate", "local.gizmo.rotate", "local.gizmo.scale",
        "local.viewport.boxSelect", "local.viewport.grid", "local.viewport.axes", "local.viewport.orbitOrigin",
        "local.viewport.resetView", "local.viewport.saveImage", "local.viewport.stats",
      ]);
      assertEquals(store.invokeAction("local.viewport.timeline"), false);
      store.openEditorTab({ id: "notes", title: "Notes", kind: "custom" });
      const stats = viewer.devSettingsStore.state.showStats;
      for (const [command, key, mode] of [
        ["grid", "w", "translate"], ["axes", "e", "rotate"], ["stats", "r", "scale"], ["resetView", "w", "translate"],
      ] as const) {
        opener.focus();
        const id = `local.viewport.${command}`;
        if (command === "grid" || command === "stats") {
          assertEquals(press("F1"), true);
          store.setQuickPickQuery(`3D viewport ${command}`);
          const result = store.quickPick()?.results[0].item;
          assertEquals(result?.id, id);
          assertEquals(result?.category, "Viewport");
          assertEquals(store.acceptQuickPick(), true);
        } else {
          assertEquals(store.invokeAction(id), true);
        }
        assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
        assertStrictEquals(doc.activeElement, surface);
        assertEquals(press(key), true);
        assertEquals(viewer.layer1GizmoMode(), mode);
      }
      assertEquals(viewer.showGrid(), true);
      assertEquals(viewer.showAxes(), true);
      assertEquals(viewer.devSettingsStore.state.showStats, !stats);
      assertEquals(resets, 1);

      const map = doc.createElement("canvas");
      map.tabIndex = 0;
      doc.body.append(map);
      store.openEditorTab({ id: "map", title: "Map", kind: "viewport2d" });
      map.focus();
      // Exercise both the scene listener and the direct workbench path used without live routing.
      const releaseDirect = bindWorkbenchShortcuts(store, doc, () => false);
      try {
        for (const key of ["w", "e", "r", "b", "Escape"]) assertEquals(press(key), false);
        store.preferences.setShortcut("local.gizmo.rotate", "Alt+R");
        assertEquals(press("r", { altKey: true }), false);
        assertEquals(store.activeEditorGroup().activeTabId, "map");
        assertStrictEquals(doc.activeElement, map);
        assertEquals(viewer.layer1GizmoMode(), "translate");
        assertEquals(viewer.boxSelectArmed(), false);
      } finally {
        releaseDirect();
      }
      assertEquals(press("F1"), true);
      store.setQuickPickQuery("3D viewport scale");
      assertEquals(store.acceptQuickPick(), true);
      assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
      assertStrictEquals(doc.activeElement, surface);
      assertEquals(viewer.layer1GizmoMode(), "scale");
      assertEquals(press("r", { altKey: true }), true);
      assertEquals(viewer.layer1GizmoMode(), "rotate");
      store.preferences.resetShortcut("local.gizmo.rotate");

      store.setEditorToolbar(false);
      store.setAreaCollapsed("Panel", true);
      assertEquals(store.invokeAction("local.viewport.timeline"), true);
      assertEquals(store.panelCollapsed(), false);
      store.configureLayout([]);
      store.setEditorToolbar(true);
      const controller = makeController("Overlay", 0);
      viewer.setTimelineOverlayControllerSource(() => controller);
      const open = viewer.timelinePanelOpen();
      assertEquals(store.invokeAction("local.viewport.timeline"), true);
      assertEquals(viewer.timelinePanelOpen(), !open);

      viewer.setWebsocketConnected(false);
      assertEquals(store.actionsAt("viewport.tools"), []);
      assertEquals(store.invokeAction("local.viewport.grid"), false);
      assertEquals(press("e"), false);
      viewer.setWebsocketConnected(true);
      assertEquals(store.invokeAction("local.viewport.grid"), true);
      store.setPrimaryViewportEnabled(false);
      assertEquals(store.actionsAt("viewport.tools"), []);
      assertEquals(store.invokeAction("local.viewport.grid"), false);
      assertEquals(press("w"), false);
    } finally {
      release();
      unbind();
      dispose();
      await browser.happyDOM.close();
    }
  });
});

Deno.test("ViewerProvider exposes Layer 1 stores and bridges timeline overlay controller", async () => {
  await withMockBrowserGlobals(async () => {
    const viewerRef: { current: ViewerContextValue | null } = { current: null };
    const CaptureViewer = () => {
      viewerRef.current = useViewer();
      return null;
    };

    const dispose = createRoot((rootDispose: () => void) => {
      createComponent(ViewerProvider, {
        get children() {
          return createComponent(CaptureViewer, {});
        },
      });

      return rootDispose;
    });

    try {
      await flushEffects();
      const viewerContext = viewerRef.current;
      if (viewerContext === null) {
        throw new Error("Expected ViewerProvider to expose a viewer context");
      }

      assertEquals(viewerContext.layer1SessionActive(), false);
      assertEquals(viewerContext.workbenchStore.primaryViewportEnabled(), false);
      assertEquals(viewerContext.workbenchStore.activeEditorGroup().activeTabId, null);
      assertEquals(viewerContext.workbenchStore.editorPrompt().items, []);

      const [controller, setController] = createSignal<
        TimelineController | null
      >(null);
      viewerContext.setTimelineOverlayControllerSource(controller);
      await flushEffects();

      assertEquals(viewerContext.timelineOverlayController(), null);

      setController(makeController("first", 1.25));
      await flushEffects();

      const first = viewerContext.timelineOverlayController();
      if (first === null) {
        throw new Error("Expected first timeline controller");
      }
      assertEquals(first.activeBindingLabel?.(), "first");
      assertEquals(first.time(), 1.25);

      setController(makeController("second", 3.5));
      await flushEffects();

      const second = viewerContext.timelineOverlayController();
      if (second === null) {
        throw new Error("Expected second timeline controller");
      }
      assertStrictEquals(second, first);
      assertEquals(second.activeBindingLabel?.(), "second");
      assertEquals(second.time(), 3.5);

      viewerContext.setTimelineOverlayControllerSource(null);
      await flushEffects();
      assertEquals(viewerContext.timelineOverlayController(), null);
    } finally {
      dispose();
    }
  });
});
