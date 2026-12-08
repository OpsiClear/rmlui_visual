import * as THREE from "three";

import {
  KeyboardEditableElementLike,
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

export interface KeyboardNavigableCameraControl {
  truck: (x: number, y: number, enableTransition: boolean) => void;
  forward: (distance: number, enableTransition: boolean) => void;
  elevate: (height: number, enableTransition: boolean) => void;
  rotate: (
    azimuthAngle: number,
    polarAngle: number,
    enableTransition: boolean,
  ) => void;
}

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
const ANGULAR_SPEED = 50 * THREE.MathUtils.DEG2RAD;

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

  if (
    shouldIgnoreKeyboardTargets({
      activeElement: params.activeElement,
      target: params.target,
    })
  ) {
    return false;
  }

  if (params.pressedKeys.has(params.code)) {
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
  if (pressedKeys.has("ArrowLeft")) {
    control.rotate(-ANGULAR_SPEED * deltaSeconds, 0, true);
  }
  if (pressedKeys.has("ArrowRight")) {
    control.rotate(ANGULAR_SPEED * deltaSeconds, 0, true);
  }
  if (pressedKeys.has("ArrowUp")) {
    control.rotate(0, -ANGULAR_SPEED * deltaSeconds, true);
  }
  if (pressedKeys.has("ArrowDown")) {
    control.rotate(0, ANGULAR_SPEED * deltaSeconds, true);
  }
}
