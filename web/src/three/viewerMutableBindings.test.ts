import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  bindCameraControlToViewerMutable,
  bindThreeStateToViewerMutable,
  clearCameraControlFromViewerMutable,
  clearThreeStateFromViewerMutable,
  type ViewerCameraControlBindings,
} from "./viewerMutableBindings.ts";

Deno.test("clearThreeStateFromViewerMutable only clears matching canvas bindings", () => {
  const firstCanvas = { id: "first-canvas" } as HTMLCanvasElement;
  const secondCanvas = { id: "second-canvas" } as HTMLCanvasElement;
  const firstState = {
    camera: { id: "first-camera" } as never,
    gl: { domElement: firstCanvas } as never,
    scene: { id: "first-scene" } as never,
  };
  const secondState = {
    camera: { id: "second-camera" } as never,
    gl: { domElement: secondCanvas } as never,
    scene: { id: "second-scene" } as never,
  };
  const mutable = {
    viewport: {
      canvas: null,
      camera: null,
      gl: null,
      scene: null,
    },
  };

  bindThreeStateToViewerMutable(mutable, firstState);
  bindThreeStateToViewerMutable(mutable, secondState);
  clearThreeStateFromViewerMutable(mutable, firstState);

  assertEquals(mutable.viewport.canvas, secondCanvas);
  assertEquals(mutable.viewport.camera, secondState.camera);
  assertEquals(mutable.viewport.gl, secondState.gl);
  assertEquals(mutable.viewport.scene, secondState.scene);

  clearThreeStateFromViewerMutable(mutable, secondState);

  assertEquals(mutable.viewport.canvas, null);
  assertEquals(mutable.viewport.camera, null);
  assertEquals(mutable.viewport.gl, null);
  assertEquals(mutable.viewport.scene, null);
});

Deno.test("clearCameraControlFromViewerMutable only clears matching control bindings", () => {
  const firstBindings: ViewerCameraControlBindings = {
    cameraControl: { id: "first-control" },
    sendCamera: () => {},
    resetCameraView: () => {},
  };
  const secondBindings: ViewerCameraControlBindings = {
    cameraControl: { id: "second-control" },
    sendCamera: () => {},
    resetCameraView: () => {},
  };
  const mutable = {
    viewport: {
      cameraControl: null,
      sendCamera: null,
      resetCameraView: null,
    },
  };

  bindCameraControlToViewerMutable(mutable, firstBindings);
  bindCameraControlToViewerMutable(mutable, secondBindings);
  clearCameraControlFromViewerMutable(mutable, firstBindings);

  assertEquals(
    mutable.viewport.cameraControl,
    secondBindings.cameraControl,
  );
  assertEquals(mutable.viewport.sendCamera, secondBindings.sendCamera);
  assertEquals(
    mutable.viewport.resetCameraView,
    secondBindings.resetCameraView,
  );

  clearCameraControlFromViewerMutable(mutable, secondBindings);

  assertEquals(mutable.viewport.cameraControl, null);
  assertEquals(mutable.viewport.sendCamera, null);
  assertEquals(mutable.viewport.resetCameraView, null);
});
