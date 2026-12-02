import type { ViewerMutable } from "../context/ViewerContext.tsx";
import type { ThreeState } from "./ThreeContext.tsx";

type ThreeViewerMutable = {
  viewport: Pick<
    ViewerMutable["viewport"],
    "canvas" | "scene" | "camera" | "gl"
  >;
};

type CameraControlViewerMutable = {
  viewport: Pick<
    ViewerMutable["viewport"],
    "cameraControl" | "sendCamera" | "resetCameraView"
  >;
};

export interface ViewerCameraControlBindings {
  cameraControl: ViewerMutable["viewport"]["cameraControl"];
  sendCamera: NonNullable<ViewerMutable["viewport"]["sendCamera"]>;
  resetCameraView: NonNullable<ViewerMutable["viewport"]["resetCameraView"]>;
}

export function bindThreeStateToViewerMutable(
  mutable: ThreeViewerMutable,
  state: Pick<ThreeState, "camera" | "gl" | "scene">,
) {
  mutable.viewport.canvas = state.gl.domElement;
  mutable.viewport.scene = state.scene;
  mutable.viewport.camera = state.camera;
  mutable.viewport.gl = state.gl;
}

export function clearThreeStateFromViewerMutable(
  mutable: ThreeViewerMutable,
  state: Pick<ThreeState, "camera" | "gl" | "scene">,
) {
  if (mutable.viewport.canvas === state.gl.domElement) {
    mutable.viewport.canvas = null;
  }
  if (mutable.viewport.scene === state.scene) {
    mutable.viewport.scene = null;
  }
  if (mutable.viewport.camera === state.camera) {
    mutable.viewport.camera = null;
  }
  if (mutable.viewport.gl === state.gl) {
    mutable.viewport.gl = null;
  }
}

export function bindCameraControlToViewerMutable(
  mutable: CameraControlViewerMutable,
  bindings: ViewerCameraControlBindings,
) {
  mutable.viewport.cameraControl = bindings.cameraControl;
  mutable.viewport.sendCamera = bindings.sendCamera;
  mutable.viewport.resetCameraView = bindings.resetCameraView;
}

export function clearCameraControlFromViewerMutable(
  mutable: CameraControlViewerMutable,
  bindings: ViewerCameraControlBindings,
) {
  if (mutable.viewport.cameraControl === bindings.cameraControl) {
    mutable.viewport.cameraControl = null;
  }
  if (mutable.viewport.sendCamera === bindings.sendCamera) {
    mutable.viewport.sendCamera = null;
  }
  if (mutable.viewport.resetCameraView === bindings.resetCameraView) {
    mutable.viewport.resetCameraView = null;
  }
}
