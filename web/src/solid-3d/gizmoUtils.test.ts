import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import * as THREE from "three";
import type { TransformControls } from "three-stdlib";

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

function createCanvasHarness() {
  const listeners = new Map<string, (() => void)[]>();

  return {
    canvas: {
      addEventListener(type: string, listener: () => void) {
        listeners.set(type, [...(listeners.get(type) ?? []), listener]);
      },
      removeEventListener(type: string, listener: () => void) {
        listeners.set(
          type,
          (listeners.get(type) ?? []).filter((candidate) => candidate !== listener),
        );
      },
    },
    fire(type: string) {
      for (const listener of listeners.get(type) ?? []) {
        listener();
      }
    },
  };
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

Deno.test("installTransformControlsHoverBridge tracks hover and cleanup detaches listeners", () => {
  const harness = createCanvasHarness();
  const viewerMutable = { transformControlsHovered: false };
  const controls = {
    axis: "X",
    dragging: false,
  } as unknown as TransformControls;

  const cleanup = installTransformControlsHoverBridge(
    harness.canvas as unknown as HTMLCanvasElement,
    controls,
    viewerMutable,
  );

  harness.fire("pointermove");
  assertEquals(viewerMutable.transformControlsHovered, true);

  (controls as unknown as { dragging: boolean }).dragging = true;
  globalThis.dispatchEvent(new Event("pointercancel"));
  assertEquals(viewerMutable.transformControlsHovered, true);

  (controls as unknown as { dragging: boolean }).dragging = false;
  globalThis.dispatchEvent(new Event("blur"));
  assertEquals(viewerMutable.transformControlsHovered, false);

  cleanup();

  viewerMutable.transformControlsHovered = true;
  harness.fire("pointerleave");
  globalThis.dispatchEvent(new Event("blur"));
  assertEquals(viewerMutable.transformControlsHovered, true);
});
