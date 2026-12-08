import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  applyPressedCameraKeys,
  type CameraKeyboardCode,
  clearPressedCameraKeys,
  releasePressedCameraKey,
  trackPressedCameraKey,
} from "./keyboardControlUtils.ts";

Deno.test("trackPressedCameraKey only tracks recognized non-editable keys once", () => {
  const pressedKeys = new Set<CameraKeyboardCode>();

  assertEquals(
    trackPressedCameraKey({
      code: "KeyW",
      pressedKeys,
      target: { tagName: "div" },
    }),
    true,
  );
  assertEquals(
    trackPressedCameraKey({
      code: "KeyW",
      pressedKeys,
      repeat: true,
      target: { tagName: "div" },
    }),
    false,
  );
  assertEquals(
    trackPressedCameraKey({
      code: "KeyA",
      pressedKeys,
      target: { tagName: "input" },
    }),
    false,
  );
  assertEquals(Array.from(pressedKeys), ["KeyW"]);
});

Deno.test("trackPressedCameraKey ignores shortcuts when the active element is editable", () => {
  const pressedKeys = new Set<CameraKeyboardCode>();

  assertEquals(
    trackPressedCameraKey({
      activeElement: { tagName: "textarea" },
      code: "KeyS",
      pressedKeys,
      target: { tagName: "div" },
    }),
    false,
  );
  assertEquals(Array.from(pressedKeys), []);
});

Deno.test("releasePressedCameraKey and clearPressedCameraKeys update tracked keys", () => {
  const pressedKeys = new Set<CameraKeyboardCode>(["KeyW", "ArrowLeft"]);

  assertEquals(
    releasePressedCameraKey({
      code: "KeyW",
      pressedKeys,
    }),
    true,
  );
  assertEquals(Array.from(pressedKeys), ["ArrowLeft"]);
  assertEquals(clearPressedCameraKeys(pressedKeys), true);
  assertEquals(Array.from(pressedKeys), []);
});

Deno.test("applyPressedCameraKeys maps pressed keys to camera control commands", () => {
  const calls: string[] = [];
  const pressedKeys = new Set<CameraKeyboardCode>([
    "KeyW",
    "KeyD",
    "ArrowLeft",
    "ArrowUp",
  ]);

  applyPressedCameraKeys({
    control: {
      truck: (x, y, enableTransition) =>
        calls.push(`truck:${x.toFixed(2)}:${y.toFixed(2)}:${enableTransition}`),
      forward: (distance, enableTransition) =>
        calls.push(`forward:${distance.toFixed(2)}:${enableTransition}`),
      elevate: (height, enableTransition) =>
        calls.push(`elevate:${height.toFixed(2)}:${enableTransition}`),
      rotate: (azimuthAngle, polarAngle, enableTransition) =>
        calls.push(
          `rotate:${azimuthAngle.toFixed(4)}:${
            polarAngle.toFixed(4)
          }:${enableTransition}`,
        ),
    },
    deltaSeconds: 0.5,
    pressedKeys,
  });

  assertEquals(calls, [
    "truck:1.00:0.00:false",
    "forward:1.00:false",
    `rotate:${(-25 * THREE.MathUtils.DEG2RAD).toFixed(4)}:0.0000:true`,
    `rotate:0.0000:${(-25 * THREE.MathUtils.DEG2RAD).toFixed(4)}:true`,
  ]);
});
