import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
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
import { createTimelineBarSharedState } from "./createTimelineBarSharedState.ts";
import { bindTimelineKeyboard } from "./TimelineKeyboard.ts";
import {
  collectLayer1TimelineChannels,
  createLayer1TimelineController,
  FLICKS_PER_SECOND,
  formatLayer1ChannelLabel,
} from "./layer1TimelineController.ts";
import { selectPseudoLocale } from "../../workbench/locale.ts";

Deno.test("Channel labels keep the property only for components without a name, in any language", () => {
  assertEquals(formatLayer1ChannelLabel("Color", "r"), "Red");
  assertEquals(formatLayer1ChannelLabel("Path", "x"), "Path · x");
  selectPseudoLocale((source) => source === "Red" ? "红" : `[${source}]`);
  try {
    assertEquals(formatLayer1ChannelLabel("Color", "r"), "红");
    assertEquals(formatLayer1ChannelLabel("Transform", "translation.x"), "[Location X]");
    assertEquals(formatLayer1ChannelLabel("Path", "x"), "Path · x");
  } finally {
    selectPseudoLocale();
  }
});

Deno.test("createLayer1TimelineController reflects Layer 1 timeline state and dispatches transport commands", () => {
  createRoot((dispose: () => void) => {
    try {
      const documentStore = createDocumentStore({ batch, createSignal });
      const layer1State = createLayer1BridgeState();
      const outgoing: Layer1OutboundMessage[] = [];
      const layer1Sender = createLayer1Sender((msg) =>
        outgoing.push(msg as Layer1OutboundMessage)
      );
      const [connected, setConnected] = createSignal(false);

      const controller = createLayer1TimelineController({
        documentStore,
        layer1State,
        layer1Sender,
        websocketConnected: connected,
      });

      // Inactive while disconnected or missing session/sequence.
      assertEquals(controller(), null);

      layer1State.setLayer1Active(true);
      setConnected(true);
      assertEquals(controller(), null);

      documentStore.applyTimelineState({
        type: "TimelineStateMessage",
        sequenceId: "seq-1",
        timeFlicks: FLICKS_PER_SECOND,
        startFlicks: FLICKS_PER_SECOND / 2,
        durationFlicks: 0,
        rateNumerator: 24,
        rateDenominator: 1,
        playing: false,
        loop: true,
        keyTimesFlicks: [],
      });
      assertEquals(controller(), null);

      documentStore.applySnapshot({
        type: "DocumentSnapshotMessage",
        revision: 1,
        roots: ["cube-1"],
        objects: {
          "cube-1": {
            id: "cube-1",
            type: "cube",
            parent: "",
            children: [],
            properties: {},
          },
        },
      });
      documentStore.applyTimelineState({
        type: "TimelineStateMessage",
        sequenceId: "seq-1",
        timeFlicks: FLICKS_PER_SECOND, // 0.5s after startFlicks
        startFlicks: FLICKS_PER_SECOND / 2,
        durationFlicks: 2 * FLICKS_PER_SECOND,
        rateNumerator: 24,
        rateDenominator: 1,
        playing: true,
        loop: false,
        keyTimesFlicks: [FLICKS_PER_SECOND / 2, (3 * FLICKS_PER_SECOND) / 2],
      });

      const active = controller();
      assertEquals(active !== null, true);
      if (!active) return;

      assertEquals(active.visible(), true);
      assertEquals(active.duration(), 2);
      assertEquals(active.fps(), 24);
      assertEquals(active.time(), 0.5);
      assertEquals(active.playing(), true);
      assertEquals(active.loop(), false);
      assertEquals(active.setFps, undefined);
      assertEquals(active.setSpeed, undefined);
      assertEquals(active.toggleRecordArmed, undefined);
      assertEquals(active.markers?.(), [0, 1]);
      assertEquals(active.canAddKey?.(), true);

      active.play();
      active.pause();
      active.toggleLoop?.();
      active.seek(1.25);
      active.seek(-5);
      active.seek(99);
      active.stepForward();
      active.stepBackward();
      active.jumpToPreviousMarker?.();
      active.jumpToNextMarker?.();
      active.addKey?.();

      assertEquals(outgoing, [
        { type: "WorkbenchTimelineCommandMessage", command: "play" },
        { type: "WorkbenchTimelineCommandMessage", command: "pause" },
        { type: "WorkbenchTimelineCommandMessage", command: "toggleLoop" },
        {
          type: "WorkbenchTimelineCommandMessage",
          command: "seek",
          timeFlicks: FLICKS_PER_SECOND / 2 + Math.round(1.25 * FLICKS_PER_SECOND),
        },
        {
          type: "WorkbenchTimelineCommandMessage",
          command: "seek",
          timeFlicks: FLICKS_PER_SECOND / 2,
        },
        {
          type: "WorkbenchTimelineCommandMessage",
          command: "seek",
          timeFlicks: FLICKS_PER_SECOND / 2 + 2 * FLICKS_PER_SECOND,
        },
        {
          type: "WorkbenchTimelineCommandMessage",
          command: "step",
          frames: 1,
        },
        {
          type: "WorkbenchTimelineCommandMessage",
          command: "step",
          frames: -1,
        },
        { type: "WorkbenchTimelineCommandMessage", command: "previousKey" },
        { type: "WorkbenchTimelineCommandMessage", command: "nextKey" },
        { type: "WorkbenchTimelineCommandMessage", command: "keyTransform" },
      ]);
    } finally {
      dispose();
    }
  });
});

Deno.test("Play and Pause follow the controller, not send attempts or unchanged replies", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const store = createDocumentStore({ batch, createSignal });
  const layer1State = createLayer1BridgeState();
  layer1State.setLayer1Active(true);
  const [connected, setConnected] = createSignal(true);
  const sent: unknown[] = [];
  let writable = false;
  const source = createLayer1TimelineController({
    documentStore: store,
    layer1State,
    layer1Sender: createLayer1Sender((message) => {
      if (!writable) return false;
      sent.push(message);
      return true;
    }),
    websocketConnected: connected,
  }, { createSignal });
  const paused: TimelineStateMessage = {
    type: "TimelineStateMessage",
    sequenceId: "seq",
    startFlicks: 0,
    timeFlicks: 0,
    durationFlicks: FLICKS_PER_SECOND,
    rateNumerator: 24_000,
    rateDenominator: 1001,
    playing: false,
    loop: false,
    keyTimesFlicks: [],
  };
  store.applyTimelineState(paused);
  const controller = source()!;
  const bridge = createTimelineControllerBridge(source);
  const { bar, dispose } = createRoot((dispose: () => void) => ({
    bar: createTimelineBarSharedState(bridge()!, win.document),
    dispose,
  }));
  const unbind = bindTimelineKeyboard({
    props: bar.props,
    displayPlaying: bar.displayPlaying,
    requestPlayback: bar.requestPlayback,
    selectedLaneSegment: bar.selectedLaneSegment,
    stepByFrames: bar.stepByFrames,
    timelineRootElement: () => undefined,
  }, win.document)!;
  const space = () => {
    const event = new win.KeyboardEvent("keydown", {
      key: " ", code: "Space", bubbles: true, cancelable: true,
    });
    win.document.body.dispatchEvent(event);
    return event.defaultPrevented;
  };
  try {
    assertEquals(bar.props.canPlay?.(), true);
    bar.requestPlayback(true);
    assertEquals(bar.displayPlaying(), false);
    writable = true;
    assertEquals(space(), true);
    assertEquals(bar.displayPlaying(), false);
    store.applyTimelineState({ ...paused });
    assertEquals(bar.displayPlaying(), false);

    store.applyTimelineState({ ...paused, canPlay: false });
    assertEquals(bar.props.canPlay?.(), false);
    assertEquals(space(), false);
    bar.requestPlayback(true);
    controller.play();
    for (const rate of [
      { rateNumerator: 11, rateDenominator: 1 },
      { rateNumerator: 1, rateDenominator: 14_000_000_000 },
    ]) {
      store.applyTimelineState({ ...paused, ...rate });
      assertEquals(bar.props.canPlay?.(), false);
      controller.play();
    }
    assertEquals(sent, [{ type: "WorkbenchTimelineCommandMessage", command: "play" }]);

    store.applyTimelineState({ ...paused, canPlay: true });
    bar.requestPlayback(true);
    store.applyTimelineState({ ...paused, playing: true, canPlay: false });
    assertEquals(bar.displayPlaying(), true);
    assertEquals(space(), true);
    assertEquals(bar.displayPlaying(), true);
    store.applyTimelineState(paused);
    assertEquals(bar.displayPlaying(), false);

    store.applyTimelineState({ ...paused, startFlicks: 2 ** 52 });
    assertEquals(source(), null);
    controller.play();
    store.applyTimelineState(paused);
    setConnected(false);
    controller.play();
    controller.pause();
    assertEquals(sent, [
      { type: "WorkbenchTimelineCommandMessage", command: "play" },
      { type: "WorkbenchTimelineCommandMessage", command: "play" },
      { type: "WorkbenchTimelineCommandMessage", command: "pause" },
    ]);
  } finally {
    unbind();
    dispose();
    await browser.happyDOM.close();
  }
});

Deno.test("createLayer1TimelineController projects channel lanes and edits keyframes and interpolation", () => {
  createRoot((dispose: () => void) => {
    try {
      const documentStore = createDocumentStore({ batch, createSignal });
      const layer1State = createLayer1BridgeState();
      const outgoing: Layer1OutboundMessage[] = [];
      const layer1Sender = createLayer1Sender((msg) =>
        outgoing.push(msg as Layer1OutboundMessage)
      );
      const [connected] = createSignal(true);
      layer1State.setLayer1Active(true);

      const startFlicks = 29_400_000;
      const frame2Flicks = 58_800_000;
      const docObjects: Record<string, DocumentObjectJson> = {
        "cube-1": {
          id: "cube-1",
          type: "cube",
          parent: "",
          children: [],
          properties: { name: "Hero Cube" },
        },
        "seq-1": {
          id: "seq-1",
          type: "sequence",
          parent: "",
          children: ["track-1"],
          properties: {},
        },
        "track-1": {
          id: "track-1",
          type: "track",
          parent: "seq-1",
          children: ["clip-1"],
          properties: { kind: "animation", mute: false },
        },
        "clip-1": {
          id: "clip-1",
          type: "clip",
          parent: "track-1",
          children: ["ch-x", "ch-y"],
          properties: {
            start: { $type: "time", flicks: startFlicks },
            duration: { $type: "time", flicks: FLICKS_PER_SECOND },
            offset: { $type: "time", flicks: 0 },
          },
        },
        "ch-x": {
          id: "ch-x",
          type: "channel",
          parent: "clip-1",
          children: ["k-1", "k-2"],
          properties: {
            target: { $type: "ref", id: "cube-1" },
            property: "transform",
            component: "translation.x",
          },
        },
        "ch-y": {
          id: "ch-y",
          type: "channel",
          parent: "clip-1",
          children: ["k-3"],
          properties: {
            target: { $type: "ref", id: "cube-1" },
            property: "transform",
            component: "translation.y",
          },
        },
        "k-1": {
          id: "k-1",
          type: "key",
          parent: "ch-x",
          children: [],
          properties: {
            time: { $type: "time", flicks: 0 },
            value: 4,
            interpolation: "linear",
          },
        },
        "k-2": {
          id: "k-2",
          type: "key",
          parent: "ch-x",
          children: [],
          properties: {
            time: { $type: "time", flicks: frame2Flicks - startFlicks },
            value: 14,
            interpolation: "bezier",
          },
        },
        "k-3": {
          id: "k-3",
          type: "key",
          parent: "ch-y",
          children: [],
          properties: {
            time: { $type: "time", flicks: 0 },
            value: 2,
            interpolation: "constant",
          },
        },
      };

      const channels = collectLayer1TimelineChannels(
        docObjects,
        "seq-1",
        startFlicks,
      );
      assertEquals(channels.length, 2);
      assertEquals(channels[0].label, "Location X");
      assertEquals(channels[0].keys.map((k) => k.id), ["k-1", "k-2"]);
      assertEquals(channels[0].keys[1].interpolation, "cubic");
      assertEquals(channels[1].label, "Location Y");
      assertEquals(channels[1].keys[0].interpolation, "step");

      documentStore.applySnapshot({
        type: "DocumentSnapshotMessage",
        revision: 2,
        roots: ["cube-1", "seq-1"],
        objects: docObjects,
      });
      documentStore.applyTimelineState({
        type: "TimelineStateMessage",
        sequenceId: "seq-1",
        timeFlicks: startFlicks,
        startFlicks,
        durationFlicks: FLICKS_PER_SECOND,
        rateNumerator: 24,
        rateDenominator: 1,
        playing: false,
        loop: true,
        keyTimesFlicks: [startFlicks, frame2Flicks],
      });

      const controller = createLayer1TimelineController(
        {
          documentStore,
          layer1State,
          layer1Sender,
          websocketConnected: connected,
        },
        { createSignal },
      );

      const active = controller()!;
      assertEquals(active.activeBindingLabel?.(), "Hero Cube · Location X");
      assertEquals(active.activeBindingValue?.(), 4);
      assertEquals(active.activeKeyframeInterpolation?.(), "linear");
      assertEquals(active.activeKeyframeInterpolationOptions?.(), [
        "step",
        "linear",
        "cubic",
      ]);

      const sections = active.bindingRowSections?.() ?? [];
      assertEquals(sections.length, 1);
      assertEquals(sections[0].label, "Hero Cube");
      assertEquals(sections[0].items.map((row) => row.id), ["ch-x", "ch-y"]);

      active.selectBindingOption?.("ch-y");
      assertEquals(active.activeBindingLabel?.(), "Hero Cube · Location Y");
      assertEquals(active.activeBindingValue?.(), 2);
      assertEquals(active.activeKeyframeInterpolation?.(), "step");

      active.selectBindingOption?.("ch-x");
      active.setKeyframeValue?.(9.5);
      active.setKeyframeInterpolation?.("step");
      active.overwriteKey?.();
      active.addBindingKey?.("ch-y");
      active.deleteBindingKey?.("ch-x");
      active.jumpToNextBindingMarker?.("ch-x");

      assertEquals(outgoing, [
        {
          type: "WorkbenchOperatorInvokeMessage",
          id: "key.set_value",
          params: { key: "k-1", value: 9.5 },
        },
        {
          type: "WorkbenchOperatorInvokeMessage",
          id: "key.set_interpolation",
          params: { key: "k-1", interpolation: "constant" },
        },
        {
          type: "WorkbenchOperatorInvokeMessage",
          id: "animation.key_property",
          params: {
            object: "cube-1",
            property: "transform",
            component: "translation.x",
            time: { $type: "time", flicks: startFlicks },
          },
        },
        {
          type: "WorkbenchOperatorInvokeMessage",
          id: "animation.key_property",
          params: {
            object: "cube-1",
            property: "transform",
            component: "translation.y",
            time: { $type: "time", flicks: startFlicks },
          },
        },
        {
          type: "WorkbenchOperatorInvokeMessage",
          id: "timeline.delete",
          params: { item: "k-1" },
        },
        {
          type: "WorkbenchTimelineCommandMessage",
          command: "seek",
          timeFlicks: frame2Flicks,
        },
      ]);
    } finally {
      dispose();
    }
  });
});
