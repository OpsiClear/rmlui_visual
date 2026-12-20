import { assertAlmostEquals, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import { createSignal } from "solid-js";
import * as THREE from "three";
import { createDocumentStore } from "../../protocol/documentStore.ts";
import { createLayer1BridgeState, createLayer1Sender } from "../../protocol/layer1Handler.ts";
import { createViewerMutable } from "../../session/viewerMutable.ts";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import { type DocumentTransformValue, projectDocumentScene } from "../scene/documentSceneProjection.ts";
import { createLayer1ObjectEntry } from "./layer1/renderers.ts";
import { bindViewportSelection } from "./viewportSelection.ts";

function scene() {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const surface = win.document.createElement("div");
  surface.tabIndex = 0;
  const canvas = win.document.createElement("canvas");
  canvas.getBoundingClientRect = () => new win.DOMRect(0, 0, 200, 200);
  surface.append(canvas);
  win.document.body.append(surface);
  surface.focus();
  const camera = new THREE.PerspectiveCamera(90, 1, 0.1, 100);
  camera.position.z = 10;
  const group = new THREE.Group();
  const documentStore = createDocumentStore();
  // The camera sees a, b, child at x=100, 120, 140, respectively. The group rotates local Y onto -X.
  documentStore.applySnapshot({
    type: "DocumentSnapshotMessage", revision: 1, roots: ["root", "hidden", "behind"],
    objects: {
      root: { id: "root", parent: "", type: "group", children: ["a", "b"], properties: {
        transform: { $type: "transform", translation: [0, 0, 0], rotation: [0, 0, 90], scale: [2, 2, 2] },
      } },
      a: { id: "a", parent: "root", type: "cube", children: ["child"], properties: {} },
      child: { id: "child", parent: "a", type: "cube", children: [], properties: {
        transform: { $type: "transform", translation: [0, -2, 0], rotation: [0, 0, 0], scale: [1, 1, 1] },
      } },
      b: { id: "b", parent: "root", type: "cube", children: [], properties: {
        transform: { $type: "transform", translation: [0, -1, 0], rotation: [0, 0, 0], scale: [1, 1, 1] },
      } },
      hidden: { id: "hidden", parent: "", type: "cube", children: [], properties: { visible: false } },
      behind: { id: "behind", parent: "", type: "cube", children: [], properties: {
        transform: { $type: "transform", translation: [0, 0, 12], rotation: [0, 0, 0], scale: [1, 1, 1] },
      } },
    },
  });
  const project = () => new Map(projectDocumentScene({
    objects: documentStore.objects(), roots: documentStore.roots(), evaluatedValues: documentStore.evaluatedValues(),
    primaryId: documentStore.selectedObjectId(), selectedIds: new Set(documentStore.selectedObjectIds()),
  }).map((item) => [item.id, item] as const));
  let items = project();
  const entries = new Map(Array.from(items, ([id, item]) => {
    const entry = createLayer1ObjectEntry(item, null);
    entry.object.matrix.copy(item.worldMatrix);
    entry.object.visible = item.visible;
    group.add(entry.object);
    return [id, entry] as const;
  }));
  const [boxSelectArmed, setBoxSelectArmed] = createSignal(false);
  const state = createLayer1BridgeState();
  state.setLayer1Active(true);
  const mutable = createViewerMutable();
  const sent: unknown[] = [];
  const commits: { id: string; transform: DocumentTransformValue; gesture: number }[] = [];
  let gesture = 0;
  const [moving, setMoving] = createSignal(false);
  const binding = bindViewportSelection({
    canvas, group, camera, projection: () => items, entries,
    viewer: {
      documentStore, layer1Sender: createLayer1Sender((message) => sent.push(message)),
      workbenchStore: createWorkbenchStore(), mutable, layer1SessionActive: state.hasLayer1Session,
      boxSelectArmed, setBoxSelectArmed,
    },
    nextGesture: () => ++gesture, setMoving,
    commit: (id, transform, gesture) => commits.push({ id, transform, gesture }),
  });
  function pointer(type: string, x: number, y: number, options?: PointerEventInit) {
    canvas.dispatchEvent(new win.PointerEvent(type, {
      bubbles: true, cancelable: true, pointerId: 1, clientX: x, clientY: y, button: 0, ...options,
    }));
  }
  return {
    surface, documentStore, sent, commits, entries, moving, mutable, pointer, boxSelectArmed, setBoxSelectArmed,
    click(x: number, options?: PointerEventInit) {
      pointer("pointerdown", x, 100, options);
      pointer("pointerup", x, 100);
    },
    escape() {
      surface.dispatchEvent(new win.KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
    },
    refresh() {
      items = project();
      binding.refresh();
    },
    async close() {
      binding.dispose();
      for (const entry of entries.values()) entry.dispose();
      await browser.happyDOM.close();
    },
  };
}

Deno.test("click selection uses press modifiers; only Ctrl or Meta removes an existing hit", async () => {
  const view = scene();
  const { selectedObjectIds, selectedObjectId } = view.documentStore;
  try {
    view.click(100);
    view.click(120, { shiftKey: true });
    view.click(100, { shiftKey: true });
    assertEquals(selectedObjectIds(), ["b", "a"]);
    assertEquals(selectedObjectId(), "a");
    view.click(100, { shiftKey: true });
    view.click(15, { ctrlKey: true });
    assertEquals(view.sent.length, 3);
    view.click(100, { metaKey: true });
    assertEquals(selectedObjectIds(), ["b"]);
    view.click(120, { ctrlKey: true });
    assertEquals(selectedObjectIds(), []);
    view.click(100);
    view.click(15);
    assertEquals(selectedObjectId(), null);
  } finally {
    await view.close();
  }
});

Deno.test("reverse marquee selects visible origins in document order, adds with Shift and cancels without a click", async () => {
  const view = scene();
  const { pointer, documentStore: store } = view;
  try {
    view.setBoxSelectArmed(true);
    pointer("pointerdown", 125, 105);
    pointer("pointermove", 95, 95);
    assertEquals(view.surface.querySelector<HTMLElement>(".viewport-marquee")?.style.width, "31px");
    pointer("pointerup", 95, 95);
    assertEquals(store.selectedObjectIds(), ["a", "b"]);
    assertEquals(store.selectedObjectId(), "b");
    assertEquals(view.boxSelectArmed(), false);
    view.setBoxSelectArmed(true);
    pointer("pointerdown", 137, 90, { shiftKey: true });
    pointer("pointerup", 145, 105);
    assertEquals(store.selectedObjectIds(), ["a", "b", "child"]);
    view.setBoxSelectArmed(true);
    pointer("pointerdown", 15, 15);
    pointer("pointermove", 45, 45);
    view.escape();
    pointer("pointerup", 15, 15);
    assertEquals(view.surface.querySelector(".viewport-marquee"), null);
    assertEquals(view.sent.length, 2);
    assertEquals(view.mutable.interaction.scenePointerInfo.enabled, false);
  } finally {
    await view.close();
  }
});

Deno.test("selection drag previews descendants, cancels safely and commits the current animated local pose once", async () => {
  const view = scene();
  const { pointer, documentStore: store, commits } = view;
  const matrix = view.entries.get("child")!.object.matrix;
  store.setSelection("a", ["a", "child"]);
  const drag = () => {
    pointer("pointerdown", 100, 100, { ctrlKey: true });
    pointer("pointermove", 120, 120);
    assertEquals(view.moving(), true);
    assertAlmostEquals(matrix.elements[12], 6);
    assertAlmostEquals(matrix.elements[13], -2);
  };
  try {
    for (const interrupt of [view.escape, () => view.surface.blur(), () => pointer("lostpointercapture", 120, 120)]) {
      drag();
      interrupt();
      pointer("pointerup", 120, 120);
      assertAlmostEquals(matrix.elements[12], 4);
      assertEquals(view.moving(), false);
      assertEquals(commits, []);
    }
    drag();
    store.applyPatch({
      type: "DocumentPatchMessage", revision: 2, roots: store.roots(), replaced: false,
      changes: [], objects: {}, propertyPatches: { a: { name: "Edited elsewhere" } },
    });
    view.refresh();
    pointer("pointerup", 120, 120);
    assertEquals(commits, []);
    drag();
    store.applyEvaluated({
      type: "EvaluatedValuesMessage", revision: 3, timeFlicks: 200, values: {
        a: { transform: { $type: "transform", translation: [1, 2, 3], rotation: [5, 6, 7], scale: [1, 2, 3] } },
      },
    });
    view.refresh();
    assertEquals(commits, []);
    pointer("pointerup", 120, 120);
    assertEquals(commits.map((c) => c.id), ["a"]);
    const { translation, rotation, scale } = commits[0].transform;
    assertAlmostEquals(translation[0], 0);
    assertAlmostEquals(translation[1], 1);
    assertAlmostEquals(translation[2], 3);
    assertEquals(rotation, [5, 6, 7]);
    assertEquals(scale, [1, 2, 3]);
    store.setSelection("b", ["a", "b", "child"]);
    pointer("pointerdown", 100, 100, { metaKey: true });
    pointer("pointerup", 115, 100);
    assertEquals(commits.map((c) => c.id), ["a", "a", "b"]);
    assertEquals(commits[1].gesture, commits[2].gesture);
    assertEquals(commits[1].gesture === commits[0].gesture, false);
  } finally {
    await view.close();
  }
});
