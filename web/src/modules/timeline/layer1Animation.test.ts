import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { batch, createSignal } from "npm:solid-js@^1.9.10/dist/solid.js";
import { createDocumentStore } from "../../protocol/documentStore.ts";
import {
  createLayer1BridgeState,
  createLayer1Sender,
} from "../../protocol/layer1Handler.ts";
import type {
  DocumentObjectJson,
  Layer1OutboundMessage,
  TimelineStateMessage,
} from "../../protocol/layer1Messages.ts";
import { createTimelineControllerBridge } from "../../session/timelineControllerBridge.ts";
import {
  createLayer1TimelineController,
  FLICKS_PER_SECOND,
} from "./layer1TimelineController.ts";

const at = (flicks: number) => ({ $type: "time", flicks } as const);

function fixture() {
  const objects: Record<string, DocumentObjectJson> = {};
  function add(
    id: string,
    type: string,
    parent: string,
    children: string[],
    properties: DocumentObjectJson["properties"] = {},
  ) {
    objects[id] = { id, type, parent, children, properties };
  }
  add("walk", "sequence", "", ["track", "muted", "notes"], { name: "Walk" });
  add("other", "sequence", "", ["empty"]);
  add("empty", "track", "other", []);
  add("hero", "cube", "", [], { name: "Hero" });
  add("notes", "track", "walk", [], { kind: "notes" });
  add("track", "track", "walk", ["a", "missing", "invalid", "b"]);
  add("muted", "track", "walk", ["m"], { mute: true, kind: "animation" });
  add("invalid", "clip", "track", [], { start: at(100), duration: at(0) });
  add("a", "clip", "track", ["x", "red", "orphan"], {
    name: "Intro", start: at(110), duration: at(40), offset: at(50),
  });
  add("b", "clip", "track", ["y", "bad-channel"], {
    start: at(100), duration: at(45), offset: at(8),
  });
  add("m", "clip", "muted", ["z"], { start: at(100), duration: at(100) });
  const target = { $type: "ref", id: "hero" } as const;
  add("bad-channel", "channel", "b", [], { property: "opacity" });
  add("x", "channel", "a", ["end", "late", "x1", "early", "bad"], {
    target, property: "transform", component: "translation.x",
  });
  add("red", "channel", "a", ["color1"], {
    target, property: "color", component: "r",
  });
  add("orphan", "channel", "a", ["orphan1"], {
    target: { $type: "ref", id: "gone" }, property: "exposure",
  });
  add("y", "channel", "b", ["y1"], {
    target, property: "transform", component: "rotation_degrees.y",
  });
  add("z", "channel", "m", ["silent"], {
    target, property: "transform", component: "scale.z",
  });
  add("bad", "key", "x", [], { time: at(80) });
  add("end", "key", "x", [], { value: 4, time: at(90) });
  add("late", "key", "x", [], { value: 2, time: at(80), interpolation: "old" });
  add("early", "key", "x", [], { value: 0, time: at(49) });
  add("x1", "key", "x", [], {
    value: 1, time: at(60), interpolation: "bezier",
    left_time: at(-3), left_value: -0.5, right_time: at(5), right_value: 1.5,
  });
  add("color1", "key", "red", [], { value: 2, time: at(60) });
  add("orphan1", "key", "orphan", [], { value: 3, time: at(69) });
  add("y1", "key", "y", [], { value: 4, time: at(28) });
  add("silent", "key", "z", [], { value: 5, time: at(40) });

  const store = createDocumentStore({ batch, createSignal });
  const roots = ["hero", "other", "walk"];
  store.applySnapshot({ type: "DocumentSnapshotMessage", revision: 1, roots, objects });
  const timeline: TimelineStateMessage = {
    type: "TimelineStateMessage",
    sequenceId: "walk",
    startFlicks: 100,
    durationFlicks: 100,
    timeFlicks: 120,
    rateNumerator: 24_000,
    rateDenominator: 1001,
    playing: false,
    loop: true,
    keyTimesFlicks: [120, 129, 140],
    selection: { primary: "x1", objects: ["track", "x1"] },
  };
  store.applyTimelineState(timeline);
  const layer1State = createLayer1BridgeState();
  layer1State.setLayer1Active(true);
  const sent: Layer1OutboundMessage[] = [];
  const [connected, setConnected] = createSignal(true);
  const controller = createTimelineControllerBridge(createLayer1TimelineController({
    documentStore: store,
    layer1State,
    layer1Sender: createLayer1Sender((msg) => sent.push(msg as Layer1OutboundMessage)),
    websocketConnected: connected,
  }, { createSignal }));
  const animation = controller()!.animation!;
  return { store, timeline, roots, controller, animation, sent, setConnected };
}

Deno.test("animation rows preserve clip and channel order when grouping exact sequence times", () => {
  const { animation, controller } = fixture();
  assertEquals(animation.sequences(), [
    { id: "other", label: "other" }, { id: "walk", label: "Walk" },
  ]);
  const [notes, muted, track] = animation.tracks();
  assertEquals([notes.id, muted.id, track.id], ["notes", "muted", "track"]);
  assertEquals(notes.animation, false);
  assertEquals(muted.muted, true);
  assertEquals(muted.targets[0].markers[0].keys[0].label, "Scale Z");
  assertEquals(track.clips.map((c) => c.label), ["Intro", "b"]);
  const [hero, missing] = track.targets;
  assertEquals([hero.label, missing.label], ["Hero", "gone"]);
  assertEquals(missing.properties[0].label, "Exposure");
  assertEquals(hero.properties.map((p) => p.label), ["Transform", "Color"]);
  assertEquals(hero.markers.map((m) => [m.time, m.keys.map((k) => k.id)]), [
    [120, ["x1", "color1", "y1"]], [140, ["late"]],
  ]);
  const group = hero.properties[0].markers[0].keys;
  assertStrictEquals(animation.keyGroup("y1"), group);
  assertEquals(group.map((key) => key.label), ["Location X", "Rotation Y"]);
  const key = group[0];
  assertEquals(key.caption, "Hero · Transform · Location X");
  assertEquals([key.leftTime, key.leftValue, key.rightTime, key.rightValue], [-3, -0.5, 5, 1.5]);
  assertStrictEquals(key.clip, track.clips[0]);
  assertEquals(animation.key("late")?.interpolation, "linear");
  assertEquals(animation.trimTargets("a")[0].markers.map((m) => m.time), [109, 120, 140, 150]);
  assertEquals(animation.keyAtPlayhead(), undefined);
  assertStrictEquals(animation.keyAtPlayhead("x"), key);
  assertEquals(controller()!.canDeleteKey?.(), false);
  assertEquals(controller()!.bindingOptions?.().map((option) => option.id), ["x", "red", "orphan", "y"]);
});

Deno.test("playback preserves rows and selection, but not the previous playhead's key", () => {
  const { animation, store, timeline, controller } = fixture();
  const active = controller()!;
  const tracks = animation.tracks();
  const selected = animation.selected();
  const rows = active.bindingRowSections!();
  const markers = active.markers!();
  assertEquals(rows[0].items[0].markers, [20 / FLICKS_PER_SECOND, 40 / FLICKS_PER_SECOND]);
  assertEquals(rows[0].items[1].hasKeyAtCurrentTime, true);
  store.applyTimelineState({
    ...timeline,
    selection: { primary: "x1", objects: ["track", "x1"] },
    keyTimesFlicks: [...timeline.keyTimesFlicks],
    timeFlicks: 140,
    playing: true,
  });
  assertStrictEquals(controller()!.animation, animation);
  assertStrictEquals(animation.tracks(), tracks);
  assertStrictEquals(animation.selected(), selected);
  assertStrictEquals(active.bindingRowSections!(), rows);
  assertStrictEquals(active.markers!(), markers);
  assertEquals(rows[0].items[1].hasKeyAtCurrentTime, false);
  assertEquals(rows[0].items[0].canJumpToPreviousKey, true);
  assertEquals(animation.keyAtPlayhead()?.id, "late");
  assertEquals(animation.keyAtPlayhead("z"), undefined);
  assertEquals(active.time(), 40 / FLICKS_PER_SECOND);
  assertEquals(animation.time(), 140);
});

Deno.test("animation edits address the current sequence and convert absolute key times to content flicks", () => {
  const { animation, sent, store } = fixture();
  animation.select(["track", "y1", "x1"], "y1");
  animation.selectObject("hero");
  animation.selectObject("gone");
  animation.chooseSequence("other");
  animation.addSequence();
  animation.addTrack();
  animation.addClip();
  animation.mute("muted", false);
  animation.setKeyTime("x1", 128);
  animation.setKeyValue("y1", -0.5);
  animation.setKeyInterpolation("x1", "constant");
  animation.setKeyHandle("x1", "leftTime", -7);
  animation.setKeyHandle("x1", "leftValue", -1);
  animation.setKeyHandle("x1", "rightTime", 3);
  animation.setKeyHandle("x1", "rightValue", 0.5);
  animation.moveKeys(["x1"], 5);
  animation.moveClips(["b"], -3);
  animation.setClipRange("a", 115, 35, 55);
  animation.remove(["x1"]);
  animation.first();
  animation.last();
  assertEquals(store.selectedObjectIds(), ["hero"]);
  assertEquals(store.timelineState()?.selection?.objects, ["track", "x1"]);
  assertEquals(animation.selected(), ["track", "y1", "x1"]);
  const type = "WorkbenchTimelineCommandMessage";
  const operator = (id: string, params: Record<string, unknown>): Layer1OutboundMessage => ({
    type: "WorkbenchOperatorInvokeMessage", id, params,
    context: { view: "timeline", scope: "walk" },
  });
  assertEquals(sent, [
    { type, command: "selectItems", sequenceId: "walk", selection: { primary: "y1", objects: ["track", "y1", "x1"] } },
    { type: "WorkbenchSelectionUpdateMessage", primary: "hero", objects: ["hero"] },
    { type, command: "chooseSequence", sequenceId: "other" },
    operator("sequence.add", {}),
    operator("track.add", { sequence: "walk" }),
    operator("clip.add", { track: "track", start: at(120), duration: at(80) }),
    operator("track.set_mute", { track: "muted", mute: false }),
    operator("key.set_time", { key: "x1", time: at(68) }),
    operator("key.set_value", { key: "y1", value: -0.5 }),
    operator("key.set_interpolation", { key: "x1", interpolation: "constant" }),
    operator("key.set_handles", { key: "x1", left_time: at(-7) }),
    operator("key.set_handles", { key: "x1", left_value: -1 }),
    operator("key.set_handles", { key: "x1", right_time: at(3) }),
    operator("key.set_handles", { key: "x1", right_value: 0.5 }),
    operator("key.move", { key: "x1", delta: at(5) }),
    operator("clip.move", { clip: "b", delta: at(-3) }),
    operator("clip.set_range", { clip: "a", start: at(115), duration: at(35), offset: at(55) }),
    operator("timeline.delete", { item: "x1" }),
    { type, command: "first" },
    { type, command: "last" },
  ]);
});

Deno.test("group edits bind the operator to the exact ordered timeline selection", () => {
  const { animation, sent } = fixture();
  animation.moveKeys(["x1", "y1"], -5);
  animation.remove(["a", "b"]);
  const type = "WorkbenchTimelineCommandMessage";
  assertEquals(sent, [
    { type, command: "selectItems", sequenceId: "walk", selection: { primary: "x1", objects: ["track", "x1", "y1"] } },
    {
      type: "WorkbenchOperatorInvokeMessage", id: "key.move", params: { delta: at(-5) },
      context: { view: "timeline", scope: "walk", item: '["track","x1","y1"]' },
    },
    { type, command: "selectItems", sequenceId: "walk", selection: { primary: "b", objects: ["a", "b"] } },
    {
      type: "WorkbenchOperatorInvokeMessage", id: "timeline.delete", params: {},
      context: { view: "timeline", scope: "walk", item: '["a","b"]' },
    },
  ]);
});

Deno.test("delete, toggle and add clip use the latest pick before a selection echo", () => {
  const { animation, sent } = fixture();
  animation.select(["y1"]);
  animation.remove(animation.selected());
  animation.select(["muted"]);
  animation.select([...animation.selected(), "y1"]);
  animation.addClip();
  animation.select([]);
  animation.remove(animation.selected());
  assertEquals(animation.primary(), "");
  assertEquals(animation.selected(), []);
  assertEquals(sent.filter((m) => m.type === "WorkbenchOperatorInvokeMessage"), [
    {
      type: "WorkbenchOperatorInvokeMessage", id: "timeline.delete",
      params: { item: "y1" }, context: { view: "timeline", scope: "walk" },
    },
    {
      type: "WorkbenchOperatorInvokeMessage", id: "clip.add",
      params: { track: "muted", start: at(120), duration: at(80) },
      context: { view: "timeline", scope: "walk" },
    },
  ]);
});

Deno.test("playback and earlier echoes cannot undo a newer pick; a peer can replace it", () => {
  const { animation, store, timeline } = fixture();
  const echo = (id: string) => store.applyTimelineState({
    ...timeline, selection: { primary: id, objects: [id] },
  });
  animation.select(["y1"]);
  animation.select(["color1"]);
  const latest = animation.selected();
  store.applyTimelineState({ ...timeline, playing: true, timeFlicks: 121 });
  assertStrictEquals(animation.selected(), latest);
  echo("y1");
  assertEquals(animation.primary(), "color1");
  assertStrictEquals(animation.selected(), latest);
  echo("color1");
  assertStrictEquals(animation.selected(), latest);
  animation.select(["track"]);
  echo("late");
  assertEquals(animation.primary(), "late");
  animation.select(["x1"]);
  animation.select([]);
  echo("x1");
  assertEquals(animation.selected(), []);
  assertEquals(animation.primary(), "");
});

Deno.test("a coalesced final pick releases earlier choices for a peer to select again", () => {
  const { animation, store, timeline, sent } = fixture();
  animation.select(["y1"]);
  animation.select(["late"]);
  for (let i = 0; i < 100; i++) animation.select(["late"]);
  assertEquals(sent.length, 2);
  const latest = animation.selected();
  store.applyTimelineState({ ...timeline, selection: { primary: "late", objects: ["late"] } });
  assertStrictEquals(animation.selected(), latest);
  animation.select(["late"]);
  assertEquals(sent.length, 2);
  store.applyTimelineState({ ...timeline, selection: { primary: "y1", objects: ["y1"] } });
  assertEquals(animation.primary(), "y1");
  assertEquals(animation.selected(), ["y1"]);
});

Deno.test("an unread pick echo followed by a peer clear does not leave a phantom selection", () => {
  const { animation, store, timeline, sent } = fixture();
  const cleared = { ...timeline, selection: { primary: "", objects: [] } };
  const ids = ["x1", "y1"];
  store.applyTimelineState(cleared);
  animation.select(ids, "x1");
  store.applyTimelineState({ ...timeline, selection: { primary: "x1", objects: ids } });
  store.applyTimelineState(cleared);

  // No UI accessor ran between the two received packets. Moving the same
  // explicit group must establish it again before the guarded operator runs.
  animation.moveKeys(ids, 3);
  assertEquals(sent.slice(1), [
    {
      type: "WorkbenchTimelineCommandMessage", command: "selectItems", sequenceId: "walk",
      selection: { primary: "y1", objects: ids },
    },
    {
      type: "WorkbenchOperatorInvokeMessage", id: "key.move", params: { delta: at(3) },
      context: { view: "timeline", scope: "walk", item: '["x1","y1"]' },
    },
  ]);
});

Deno.test("an unchanged playback selection cannot acknowledge a later return to the same pick", () => {
  const { animation, store, timeline } = fixture();
  animation.select(["y1"]);
  animation.select(["track", "x1"], "x1");
  store.applyTimelineState({
    ...timeline, playing: true, timeFlicks: 130,
    selection: { primary: "x1", objects: ["track", "x1"] },
  });
  assertEquals(animation.primary(), "x1");
  store.applyTimelineState({ ...timeline, selection: { primary: "y1", objects: ["y1"] } });
  assertEquals(animation.selected(), ["track", "x1"]);
  store.applyTimelineState(timeline);
  assertEquals(animation.primary(), "x1");
  store.applyTimelineState({ ...timeline, selection: { primary: "y1", objects: ["y1"] } });
  assertEquals(animation.selected(), ["y1"]);
});

Deno.test("moving a picked group preserves the non-top destination track and the primary", () => {
  const { animation, store, timeline, sent } = fixture();
  store.applyTimelineState({
    ...timeline,
    selection: { primary: "track", objects: ["y1", "track", "x1"] },
  });
  animation.moveKeys(["x1", "y1"], 3);
  animation.addClip();
  assertEquals(animation.primary(), "track");
  assertEquals(sent, [
    {
      type: "WorkbenchOperatorInvokeMessage", id: "key.move", params: { delta: at(3) },
      context: { view: "timeline", scope: "walk", item: '["y1","track","x1"]' },
    },
    {
      type: "WorkbenchOperatorInvokeMessage", id: "clip.add",
      params: { track: "track", start: at(120), duration: at(80) },
      context: { view: "timeline", scope: "walk" },
    },
  ]);
});

Deno.test("pending picks cannot outlive removed items, the active sequence or a disconnect", () => {
  const { animation, store, timeline, roots, sent, setConnected } = fixture();
  animation.select(["y1"]);
  store.applyPatch({
    type: "DocumentPatchMessage", revision: 2, roots, replaced: false,
    changes: [{ id: "y1", created: false, removed: true, moved: false, properties: [] }],
    objects: {},
  });
  assertEquals(animation.selected(), []);
  animation.remove(animation.selected());
  animation.select(["y1"]);
  animation.select(["x1", "x1"]);
  animation.select(["x1"], "a");
  assertEquals(sent.length, 1);
  animation.select(["x1"]);
  store.applyTimelineState({ ...timeline, sequenceId: "other", selection: { primary: "empty", objects: ["empty"] } });
  assertEquals(animation.selected(), ["empty"]);
  animation.select(["track"]);
  assertEquals(animation.primary(), "empty");
  animation.select([]);
  setConnected(false);
  assertEquals(animation.selected(), []);
  setConnected(true);
  assertEquals(animation.selected(), ["empty"]);
});

Deno.test("stale or ambiguous timeline gestures never fall back to another selection", () => {
  const { animation, controller, store, roots, timeline, sent, setConnected } = fixture();
  controller()!.deleteKey?.();
  animation.setKeyTime("x1", 150);
  animation.moveKeys(["x1", "y1"], 25);
  animation.setKeyValue("x1", NaN);
  store.applyPatch({
    type: "DocumentPatchMessage", revision: 2, roots, replaced: false,
    changes: [{ id: "x1", created: false, removed: true, moved: false, properties: [] }],
    objects: {},
  });
  assertEquals(animation.key("x1"), undefined);
  assertEquals(animation.keyGroup("y1").map((key) => key.id), ["y1"]);
  animation.setKeyValue("x1", 8);
  animation.remove(["y1", "x1"]);
  store.applyTimelineState({ ...timeline, sequenceId: "other", selection: { primary: "", objects: [] } });
  assertEquals(animation.tracks().map((track) => track.id), ["empty"]);
  animation.select(["a"]);
  animation.moveClips(["a"], 1);
  animation.remove(["y1"]);
  animation.mute("track", true);
  store.applyTimelineState({ ...timeline, selection: undefined });
  assertEquals(controller()!.animation, undefined);
  assertEquals(controller()!.activeBindingLabel?.(), "Hero · Location X");
  animation.addTrack();
  store.applyTimelineState({ ...timeline, sequenceId: "hero" });
  assertEquals(controller()!.animation, undefined);
  store.applyTimelineState(timeline);
  setConnected(false);
  assertEquals(controller(), null);
  animation.remove(["a"]);
  animation.undo();
  assertEquals(sent, []);
});
