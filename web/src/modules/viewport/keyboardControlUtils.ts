import type CameraControls from "camera-controls";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";
import { zoomViewport } from "./viewportCamera.ts";

import {
  isPlainKeyboardShortcut,
  type KeyboardEditableElementLike,
  shouldIgnoreKeyboardTargets,
} from "../../utils/keyboardEventUtils.ts";

export type CameraKeyboardCode =
  | "KeyW"
  | "KeyA"
  | "KeyS"
  | "KeyD"
  | "KeyQ"
  | "KeyE"
  | "ArrowUp"
  | "ArrowDown"
  | "ArrowLeft"
  | "ArrowRight";

export type KeyboardNavigableCameraControl = Pick<
  CameraControls,
  "truck" | "forward" | "elevate" | "rotate" | "distance" | "dollyTo"
>;

const cameraKeyboardCodes = new Set<CameraKeyboardCode>([
  "KeyW",
  "KeyA",
  "KeyS",
  "KeyD",
  "KeyQ",
  "KeyE",
  "ArrowUp",
  "ArrowDown",
  "ArrowLeft",
  "ArrowRight",
]);

const LINEAR_SPEED = 2;
const ORBIT_PER_KEY = 15 * Math.PI / 180;

function isCameraKeyboardCode(code: string): code is CameraKeyboardCode {
  return cameraKeyboardCodes.has(code as CameraKeyboardCode);
}

export function trackPressedCameraKey(params: {
  activeElement?: KeyboardEditableElementLike | null;
  code: string;
  pressedKeys: Set<CameraKeyboardCode>;
  repeat?: boolean;
  target?: KeyboardEditableElementLike | null;
}) {
  if (params.repeat || !isCameraKeyboardCode(params.code)) {
    return false;
  }

  if (params.pressedKeys.has(params.code) || shouldIgnoreKeyboardTargets(params)) {
    return false;
  }

  params.pressedKeys.add(params.code);
  return true;
}

export function releasePressedCameraKey(params: {
  code: string;
  pressedKeys: Set<CameraKeyboardCode>;
}) {
  if (!isCameraKeyboardCode(params.code)) {
    return false;
  }

  return params.pressedKeys.delete(params.code);
}

export function clearPressedCameraKeys(pressedKeys: Set<CameraKeyboardCode>) {
  if (pressedKeys.size === 0) {
    return false;
  }

  pressedKeys.clear();
  return true;
}

export function bindCameraKeyboard(
  surface: HTMLElement,
  pressedKeys: Set<CameraKeyboardCode>,
  setPressedCount: (count: number) => void,
  getControl?: () => KeyboardNavigableCameraControl | null,
) {
  const clear = () => {
    if (clearPressedCameraKeys(pressedKeys)) setPressedCount(0);
  };
  const keyDown = (event: KeyboardEvent) => {
    if (event.target !== surface || surface.ownerDocument.activeElement !== surface) return;
    const zoom = event.key === "+" || event.key === "-";
    if (!isPlainKeyboardShortcut(event, zoom)) {
      if (!event.defaultPrevented) clear();
      return;
    }
    const control = getControl?.();
    if (zoom) {
      if (!control || shouldIgnoreKeyboardTargets({ target: surface })) return;
      event.preventDefault();
      zoomViewport(control, event.key === "+" ? 1 : -1);
      return;
    }
    if (event.repeat) {
      if (
        !isCameraKeyboardCode(event.code) || !pressedKeys.has(event.code) ||
        shouldIgnoreKeyboardTargets({ target: surface })
      ) return;
    } else {
      if (!trackPressedCameraKey({ code: event.code, pressedKeys, target: surface })) return;
      setPressedCount(pressedKeys.size);
    }
    event.preventDefault();
    // Orbit once per keystroke, including OS repeats, not once per animation frame.
    switch (event.code) {
      case "ArrowLeft": control?.rotate(-ORBIT_PER_KEY, 0, false); break;
      case "ArrowRight": control?.rotate(ORBIT_PER_KEY, 0, false); break;
      case "ArrowUp": control?.rotate(0, -ORBIT_PER_KEY, false); break;
      case "ArrowDown": control?.rotate(0, ORBIT_PER_KEY, false); break;
    }
  };
  const keyUp = (event: KeyboardEvent) => {
    if (releasePressedCameraKey({ code: event.code, pressedKeys })) {
      setPressedCount(pressedKeys.size);
    }
  };

  // Bubble last: widgets, Layer 1 and timeline all get first refusal at or
  // below document, independent of mount order or timeline visibility changes.
  return onEditorWindow(surface, (view) => {
    view.addEventListener("keydown", keyDown);
    view.addEventListener("keyup", keyUp, true);
    view.addEventListener("blur", clear);
    surface.addEventListener("blur", clear);
    return () => {
      view.removeEventListener("keydown", keyDown);
      view.removeEventListener("keyup", keyUp, true);
      view.removeEventListener("blur", clear);
      surface.removeEventListener("blur", clear);
      clear();
    };
  });
}

export function applyPressedCameraKeys(params: {
  control: KeyboardNavigableCameraControl | null | undefined;
  deltaSeconds: number;
  pressedKeys: ReadonlySet<CameraKeyboardCode>;
}) {
  const { control, deltaSeconds, pressedKeys } = params;
  if (!control) {
    return;
  }

  if (pressedKeys.has("KeyA")) {
    control.truck(-LINEAR_SPEED * deltaSeconds, 0, false);
  }
  if (pressedKeys.has("KeyD")) {
    control.truck(LINEAR_SPEED * deltaSeconds, 0, false);
  }
  if (pressedKeys.has("KeyW")) {
    control.forward(LINEAR_SPEED * deltaSeconds, false);
  }
  if (pressedKeys.has("KeyS")) {
    control.forward(-LINEAR_SPEED * deltaSeconds, false);
  }
  if (pressedKeys.has("KeyQ")) {
    control.elevate(-LINEAR_SPEED * deltaSeconds, false);
  }
  if (pressedKeys.has("KeyE")) {
    control.elevate(LINEAR_SPEED * deltaSeconds, false);
  }
}
