import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createTimelineStore } from "./timelineStore.ts";

Deno.test("createTimelineStore reset clears configured playback state", () => {
  const store = createTimelineStore();

  store.actions.configure({
    duration: 5,
    fps: 24,
    loop: true,
    speed: 0.5,
    visible: true,
  });
  store.actions.updatePlayback(true, 2.25, 0.5);

  assertEquals(store.state.configured, true);
  assertEquals(store.state.config.duration, 5);
  assertEquals(store.state.playback.playing, true);

  store.actions.reset();

  assertEquals(store.state.configured, false);
  assertEquals(store.state.config.duration, 0);
  assertEquals(store.state.config.fps, 30);
  assertEquals(store.state.config.loop, false);
  assertEquals(store.state.config.editorMode, "advanced");
  assertEquals(store.state.playback.playing, false);
  assertEquals(store.state.playback.serverTime, 0);
  assertEquals(store.state.playback.serverSpeed, 1);
});

Deno.test("createTimelineStore preserves timeline editor mode", () => {
  const store = createTimelineStore();

  store.actions.configure({
    duration: 5,
    fps: 24,
    loop: false,
    speed: 1,
    visible: true,
    editorMode: "camera",
  });

  assertEquals(store.state.config.editorMode, "camera");
});
