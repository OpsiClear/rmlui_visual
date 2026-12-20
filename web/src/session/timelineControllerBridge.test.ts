import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { createRoot, createSignal } from "npm:solid-js@^1.9.10/dist/solid.js";

import type { TimelineController } from "./timelineTypes.ts";
import { createTimelineControllerBridge } from "./timelineControllerBridge.ts";

function makeController(
  label: string,
  time: number,
  calls: string[],
): TimelineController {
  return {
    duration: () => 10,
    fps: () => 24,
    loop: () => false,
    speed: () => 1,
    visible: () => true,
    editorMode: () => label === "second" ? "camera" : "advanced",
    time: () => time,
    timeReceiptTimestamp: () => time + 100,
    playing: () => false,
    activeBindingLabel: () => label,
    play: () => calls.push(`${label}:play`),
    pause: () => calls.push(`${label}:pause`),
    seek: (nextTime) => calls.push(`${label}:seek:${nextTime}`),
    stepForward: () => calls.push(`${label}:stepForward`),
    stepBackward: () => calls.push(`${label}:stepBackward`),
    setFps: (fps) => calls.push(`${label}:setFps:${fps}`),
    setSpeed: (speed) => calls.push(`${label}:setSpeed:${speed}`),
  };
}

Deno.test("timeline controller bridge keeps stable identity while forwarding to the latest controller", () => {
  createRoot((dispose: () => void) => {
    try {
      const calls: string[] = [];
      const [source, setSource] = createSignal<TimelineController | null>(null);
      const bridge = createTimelineControllerBridge(source);

      assertEquals(bridge(), null);

      const first = makeController("first", 1.5, calls);
      setSource(first);

      const bridgedFirst = bridge();
      if (bridgedFirst === null) {
        throw new Error("Expected bridge to expose a controller");
      }

      assertEquals(bridgedFirst.time(), 1.5);
      assertEquals(bridgedFirst.timeReceiptTimestamp?.(), 101.5);
      assertEquals(bridgedFirst.activeBindingLabel?.(), "first");
      assertEquals(bridgedFirst.displayRate?.() ?? bridgedFirst.fps(), 24);
      assertEquals(bridgedFirst.toggleRecordArmed, undefined);
      assertEquals(bridgedFirst.bindingOptions, undefined);
      bridgedFirst.seek(2);
      assertEquals(calls, ["first:seek:2"]);

      const second = makeController("second", 3.25, calls);
      delete second.setFps;
      delete second.setSpeed;
      second.displayRate = () => 30;
      second.toggleLoop = () => calls.push("second:toggleLoop");
      setSource(second);

      const bridgedSecond = bridge();
      if (bridgedSecond === null) {
        throw new Error("Expected bridge to keep exposing a controller");
      }

      assertStrictEquals(bridgedSecond, bridgedFirst);
      assertEquals(bridgedSecond.time(), 3.25);
      assertEquals(bridgedSecond.timeReceiptTimestamp?.(), 103.25);
      assertEquals(bridgedSecond.activeBindingLabel?.(), "second");
      assertEquals(bridgedSecond.editorMode?.(), "camera");
      assertEquals(bridgedFirst.displayRate?.(), 30);
      assertEquals(bridgedFirst.setFps, undefined);
      assertEquals(bridgedFirst.setSpeed, undefined);
      bridgedFirst.toggleLoop?.();
      bridgedSecond.stepForward();
      assertEquals(calls, [
        "first:seek:2",
        "second:toggleLoop",
        "second:stepForward",
      ]);

      setSource(null);
      assertEquals(bridge(), null);
    } finally {
      dispose();
    }
  });
});
