import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import * as THREE from "three";
import { TransformControls } from "three-stdlib";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import { asTransformControlsInternal } from "./gizmoTypes.ts";
import { moveEditorRoot } from "../../workbench/editorDocuments.ts";

import {
  cleanupGizmoControls,
  installTransformControlsHoverBridge,
  setupGizmoDragHandlers,
} from "./gizmoUtils.ts";

function createTransformControlsHarness() {
  const listeners = new Map<string, ((event: { value: boolean }) => void)[]>();

  const controls = {
    addEventListener(type: string, listener: (event: { value: boolean }) => void) {
      listeners.set(type, [...(listeners.get(type) ?? []), listener]);
    },
    removeEventListener(
      type: string,
      listener: (event: { value: boolean }) => void,
    ) {
      listeners.set(
        type,
        (listeners.get(type) ?? []).filter((candidate) => candidate !== listener),
      );
    },
    detach() {
      /* no-op in harness */
    },
    dispose() {
      /* no-op in harness */
    },
    emit(type: string, value: boolean) {
      for (const listener of listeners.get(type) ?? []) {
        listener({ value });
      }
    },
    listenerCount(type: string) {
      return (listeners.get(type) ?? []).length;
    },
  };

  return controls;
}

Deno.test("setupGizmoDragHandlers toggles camera controls and resets hovered state", () => {
  const controls = createTransformControlsHarness();
  const cameraControl = { enabled: true };
  const viewerMutable = { transformControlsHovered: true };
  const transitions: string[] = [];

  const handlers = setupGizmoDragHandlers({
    controls: controls as unknown as TransformControls,
    getCameraControl: () => cameraControl,
    onDragStart: () => transitions.push("start"),
    onDragEnd: () => transitions.push("end"),
    resetHoveredOnEnd: true,
    viewerMutable,
  });

  controls.emit("dragging-changed", true);
  assertEquals(cameraControl.enabled, false);
  assertEquals(handlers.isDragging(), true);
  assertEquals(transitions, ["start"]);

  controls.emit("dragging-changed", false);
  assertEquals(cameraControl.enabled, true);
  assertEquals(handlers.isDragging(), false);
  assertEquals(viewerMutable.transformControlsHovered, false);
  assertEquals(transitions, ["start", "end"]);

  handlers.cleanup();
  assertEquals(controls.listenerCount("dragging-changed"), 0);
});

Deno.test("setupGizmoDragHandlers cleanup restores camera control if disposed mid-drag", () => {
  const controls = createTransformControlsHarness();
  const cameraControl = { enabled: true };

  const handlers = setupGizmoDragHandlers({
    controls: controls as unknown as TransformControls,
    getCameraControl: () => cameraControl,
  });

  controls.emit("dragging-changed", true);
  assertEquals(cameraControl.enabled, false);

  handlers.cleanup();
  assertEquals(cameraControl.enabled, true);
  assertEquals(controls.listenerCount("dragging-changed"), 0);
});

Deno.test("cleanupGizmoControls detaches before removing and disposing controls", () => {
  const calls: string[] = [];
  const controls = {
    detach() {
      calls.push("detach");
    },
    dispose() {
      calls.push("dispose");
    },
  } as unknown as TransformControls;
  const scene = {
    remove(target: unknown) {
      calls.push(target === controls ? "remove" : "remove-other");
    },
  } as unknown as THREE.Scene;

  cleanupGizmoControls(controls, scene);

  assertEquals(calls, ["detach", "remove", "dispose"]);
});

Deno.test("gizmo hover and drag release follow the canvas between windows", async () => {
  const opener = new BrowserWindow();
  const child = new BrowserWindow();
  const doc = opener.document as unknown as Document;
  const other = child.document as unknown as Document;
  const canvas = doc.createElement("canvas");
  doc.body.append(canvas);
  const controls = new TransformControls(new THREE.PerspectiveCamera(), undefined);
  const internal = asTransformControlsInternal(controls);
  const viewerMutable = { transformControlsHovered: false };
  const cleanup = installTransformControlsHoverBridge(canvas, controls, viewerMutable);
  try {
    internal.axis = "X";
    canvas.dispatchEvent(new opener.PointerEvent("pointermove") as unknown as Event);
    assertEquals(viewerMutable.transformControlsHovered, true);
    canvas.dispatchEvent(new opener.PointerEvent("pointerleave") as unknown as Event);
    assertEquals(internal.axis, null);
    assertEquals(viewerMutable.transformControlsHovered, false);
    internal.axis = "X";
    internal.dragging = true;
    canvas.dispatchEvent(new opener.PointerEvent("pointermove") as unknown as Event);
    canvas.dispatchEvent(new opener.PointerEvent("pointerleave") as unknown as Event);
    assertEquals(internal.axis, "X");
    assertEquals(viewerMutable.transformControlsHovered, true);
    opener.dispatchEvent(new opener.Event("pointercancel"));
    assertEquals(internal.dragging, false);
    assertEquals(viewerMutable.transformControlsHovered, false);

    internal.axis = "X";
    internal.dragging = true;
    canvas.dispatchEvent(new opener.PointerEvent("pointermove") as unknown as Event);
    moveEditorRoot(canvas, other.body);
    assertEquals(internal.dragging, false);
    assertEquals(viewerMutable.transformControlsHovered, false);
    internal.axis = "Y";
    canvas.dispatchEvent(new child.PointerEvent("pointermove") as unknown as Event);
    opener.dispatchEvent(new opener.Event("blur"));
    assertEquals(viewerMutable.transformControlsHovered, true);
    child.dispatchEvent(new child.Event("blur"));
    assertEquals(viewerMutable.transformControlsHovered, false);

    cleanup();
    viewerMutable.transformControlsHovered = true;
    canvas.dispatchEvent(new child.Event("pointerleave") as unknown as Event);
    child.dispatchEvent(new child.Event("blur"));
    assertEquals(viewerMutable.transformControlsHovered, true);
  } finally {
    controls.dispose();
    await Promise.all([opener.happyDOM.close(), child.happyDOM.close()]);
  }
});
