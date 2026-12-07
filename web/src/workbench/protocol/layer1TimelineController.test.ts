import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import { createDocumentStore } from "./documentStore.ts";
import {
  createLayer1BridgeState,
  createLayer1Sender,
} from "./layer1Handler.ts";
import type { Layer1OutboundMessage } from "./layer1Messages.ts";
import {
  createLayer1TimelineController,
  FLICKS_PER_SECOND,
} from "./layer1TimelineController.ts";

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
      assertEquals(active.markers?.(), [0, 1]);
      assertEquals(active.canAddKey?.(), true);

      active.play();
      active.pause();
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
