import { decode } from "@msgpack/msgpack";
import { fileURLToPath } from "node:url";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import * as THREE from "three";
import { parseUiConfig } from "../src/protocol/config/index.ts";
import { encodeMessagePack } from "../src/protocol/messagePack.ts";
import { WEBSOCKET_PROTOCOL } from "../src/protocol/version.ts";
import { createWorkbenchStore } from "../src/workbench/index.ts";
import {
  createDocumentStore,
  createLayer1BridgeState,
  createLayer1Sender,
  createLayer1ViewInteractions,
  handleLayer1Message,
  isLayer1InboundMessage,
  type Layer1HandlerDeps,
  type Layer1InboundMessage,
} from "../src/protocol/index.ts";
import {
  createLayer1TimelineController,
  FLICKS_PER_SECOND,
} from "../src/modules/timeline/layer1TimelineController.ts";
import { projectDocumentScene } from "../src/modules/scene/documentSceneProjection.ts";

function assert(condition: unknown, message: string): asserts condition {
  if (!condition) throw new Error(message);
}

async function withTimeout<T>(
  operation: Promise<T>,
  description: string,
  milliseconds = 8_000,
): Promise<T> {
  let timer: ReturnType<typeof setTimeout> | undefined;
  try {
    return await Promise.race([
      operation,
      new Promise<never>((_, reject) => {
        timer = setTimeout(
          () => reject(new Error(`Timed out waiting for ${description}`)),
          milliseconds,
        );
      }),
    ]);
  } finally {
    clearTimeout(timer);
  }
}

async function readPort(
  stdout: ReadableStream<Uint8Array<ArrayBuffer>>,
): Promise<number> {
  const reader = stdout.getReader();
  const decoder = new TextDecoder();
  let pending = "";
  try {
    while (true) {
      const { value, done } = await reader.read();
      pending += decoder.decode(value, { stream: !done });
      const lines = pending.split("\n");
      pending = done ? "" : lines.pop()!;
      for (const line of lines) {
        const prefix = "WEB_BRIDGE_PORT=";
        if (!line.startsWith(prefix)) continue;
        const text = line.slice(prefix.length).trimEnd();
        const port = Number(text);
        assert(
          /^\d+$/.test(text) && port > 0 && port <= 65_535,
          `Invalid port in Studio stdout: ${line}`,
        );
        return port;
      }
      assert(!done, "Studio stdout ended before WEB_BRIDGE_PORT was printed");
    }
  } finally {
    await reader.cancel();
  }
}

function decodeBatch(data: unknown) {
  assert(data instanceof ArrayBuffer, "Expected a binary WebSocket frame");
  const raw = decode(data);
  assert(
    typeof raw === "object" && raw !== null && "messages" in raw &&
      Array.isArray(raw.messages),
    "Expected a MessagePack batch with a messages array",
  );
  const messages = raw.messages.map((message: unknown, index: number) => {
    assert(
      isLayer1InboundMessage(message),
      `Invalid Layer 1 message at batch index ${index}`,
    );
    return message;
  });
  return {
    messages,
    replay: "replayBroadcast" in raw && raw.replayBroadcast === true,
  };
}

async function openPeer(ws: WebSocket) {
  ws.binaryType = "arraybuffer";
  const frames = new ReadableStream<unknown>({
    start(controller) {
      ws.addEventListener("message", (event) => controller.enqueue(event.data));
      ws.addEventListener("close", () => controller.close(), { once: true });
    },
  }).getReader();
  const closed = new Promise<CloseEvent>((resolve) =>
    ws.addEventListener("close", resolve, { once: true })
  );
  const opened = new Promise<Event>((resolve) =>
    ws.addEventListener("open", resolve, { once: true })
  );
  await withTimeout(
    Promise.race([
      opened,
      closed.then(({ code, reason }) => {
        throw new Error(
          `WebSocket closed during handshake (${code} ${reason})`,
        );
      }),
    ]),
    "the Studio WebSocket handshake",
  );
  assert(
    ws.protocol === WEBSOCKET_PROTOCOL,
    `Expected ${WEBSOCKET_PROTOCOL}, got "${ws.protocol}"`,
  );

  const readBatch = async () => {
    const { done, value } = await frames.read();
    assert(!done, "WebSocket closed before the expected batch arrived");
    return decodeBatch(value);
  };

  return {
    readBatch,
    sender: createLayer1Sender((message) =>
      ws.send(encodeMessagePack(message))
    ),
    close: async () => {
      ws.close(1000);
      const close = await withTimeout(closed, "the WebSocket close handshake");
      assert(
        close.wasClean && close.code === 1000,
        `WebSocket did not close cleanly (code ${close.code})`,
      );
    },
  };
}

async function verifySession(
  ws: WebSocket,
  expectedTitle: string,
  phase: "initial" | "reconnect",
) {
  const { readBatch, sender, close } = await openPeer(ws);
  await createRoot(async (dispose: () => void) => {
    try {
      const workbenchStore = createWorkbenchStore({}, { createSignal });
      const documentStore = createDocumentStore({ batch, createSignal });
      const state = createLayer1BridgeState();
      const [theme, setTheme] = createSignal<string | null>(null);
      const [connected, setConnected] = createSignal(true);
      const diagnostics: string[] = [];
      const deps: Layer1HandlerDeps = {
        state,
        workbenchStore,
        documentStore,
        setServerDefaultVSCodeTheme: setTheme,
        setColorCustomizations: () => {},
        onDiagnostic: (message) => diagnostics.push(message),
      };
      const views = createLayer1ViewInteractions(
        workbenchStore,
        documentStore,
        state,
        sender,
        connected,
      );
      const timeline = createLayer1TimelineController({
        documentStore,
        layer1State: state,
        layer1Sender: sender,
        websocketConnected: connected,
      });

      const applyBatch = (messages: Layer1InboundMessage[]) => {
        for (const message of messages) {
          assert(message.type !== "WorkbenchConfigMessage" || !state.hasConfig,
            "Studio replaced the workbench config while editing");
          if (message.type === "ContextKeysSnapshotMessage") {
            const keys = message.keys;
            const modified = keys["workbench.documentModified"];
            assert(
              Object.keys(keys).length === 2 && typeof modified === "boolean" &&
                keys["workbench.documentTitle"] === (modified ? "• Untitled" : "Untitled"),
              "Studio published private context keys or an inconsistent document title",
            );
          }
          handleLayer1Message(message, deps);
        }
      };
      const showsDocument = (modified: boolean) =>
        workbenchStore.documentTitle() === (modified ? "• Untitled" : "Untitled") &&
        workbenchStore.documentModified() === modified;
      const lastOperation = () =>
        workbenchStore.statusBarItems().find((item) => item.id === "studio.last_operator");
      const noChanges = () => {
        const item = lastOperation();
        return item?.text === "No changes" && !item.command && !item.tooltip;
      };
      const addedCube = () => {
        const item = lastOperation();
        return item?.text === "Add Cube" && item.command === "edit.undo" && item.tooltip === "Undo";
      };

      const waitUntil = async (
        description: string,
        predicate: () => boolean,
      ) => {
        const seen: string[] = [];
        try {
          while (!predicate()) {
            const next = await withTimeout(readBatch(), description);
            for (const msg of next.messages) seen.push(msg.type);
            applyBatch(next.messages);
          }
        } catch (err) {
          throw new Error(
            `${err instanceof Error ? err.message : String(err)} (received: ${
              seen.join(", ") || "none"
            })`,
          );
        }
      };

      const requestNew = async () => {
        sender.invokeAction("studio.new");
        await waitUntil("New Document confirmation", () => !!workbenchStore.dialog()?.open);
        const dialog = workbenchStore.dialog();
        assert(
          dialog?.kind === "confirm" && dialog.actions.length === 2 &&
            dialog.actions[0].id === "cancel" && dialog.actions[0].label === "Cancel" &&
            dialog.actions[0].primary && !dialog.actions[0].destructive &&
            dialog.actions[1].id === "discard" && dialog.actions[1].label === "Discard" &&
            dialog.actions[1].destructive,
          "New must offer Cancel by default and require an explicit Discard",
        );
        return { dialogId: dialog.id, revision: dialog.revision };
      };

      const replay = await withTimeout(readBatch(), "the initial Studio replay");
      assert(replay.replay === true, "First batch is missing replayBroadcast");
      applyBatch(replay.messages);
      assert(!workbenchStore.dialog(), "Studio replayed a disconnected peer's confirmation");
      assert(diagnostics.length === 0, diagnostics.join("\n"));

      for (
        const requiredType of [
          "WorkbenchConfigMessage",
          "ThemeTokensMessage",
          "LayoutSnapshotMessage",
          "ActionStateSnapshotMessage",
          "ContextKeysSnapshotMessage",
          "DocumentSnapshotMessage",
          "CollectionSnapshotMessage",
          "PropertyPanelMessage",
          "SelectionSnapshotMessage",
          "TimelineStateMessage",
          "StatusBarSnapshotMessage",
          "EvaluatedValuesMessage",
        ]
      ) {
        assert(
          replay.messages.some(({ type }) => type === requiredType),
          `Initial Studio replay is missing ${requiredType}`,
        );
      }
      assert(
        state.hasConfig && workbenchStore.titleBar().title === expectedTitle && workbenchStore.editorToolbar(),
        "Studio replay did not apply its application title and editor toolbar",
      );
      assert(showsDocument(phase === "reconnect"), "Replay lost the current document title or modified state");
      if (phase === "reconnect") {
        assert(
          addedCube() && workbenchStore.describeAction("edit.undo")?.status.enabled === true &&
            workbenchStore.describeAction("edit.redo")?.status.enabled === false &&
            workbenchStore.describeAction("object.set_parent")?.status.enabled === true,
          "Studio replay lost the latest undo history or multi-selection action state",
        );
        assert(
          !workbenchStore.describeAction("object.rename") &&
            !workbenchStore.describeAction("object.set_color"),
          "Studio replay exposed an action requiring a native-only prompt",
        );
        const before = documentStore.revision();
        const cancelled = await requestNew();
        sender.respondDialog({ ...cancelled, actionId: "cancel", cancelled: true });
        await waitUntil("Cancel closes New", () => !workbenchStore.dialog());
        sender.respondDialog({ ...cancelled, actionId: "discard" });
        const stale = await requestNew();
        assert(documentStore.revision() === before && showsDocument(true), "Cancel discarded changes");

        // Undo returns to the same history entry, but it cannot revive an old confirmation.
        sender.invokeAction("object.add");
        await waitUntil("edit during confirmation", () => documentStore.revision() > before);
        const edited = documentStore.revision();
        sender.invokeAction("edit.undo");
        await waitUntil("undo during confirmation", () => documentStore.revision() > edited);
        const afterUndo = documentStore.revision();
        sender.respondDialog({ ...stale, actionId: "discard" });
        await waitUntil("stale confirmation closes", () => !workbenchStore.dialog());
        const current = await requestNew();
        assert(
          documentStore.revision() === afterUndo && showsDocument(true),
          "Stale confirmation discarded the edited document",
        );
        sender.respondDialog({ ...current, actionId: "discard" });
        await waitUntil(
          "explicit Discard resets the document, selection and history",
          () =>
            !workbenchStore.dialog() && documentStore.revision() > afterUndo &&
            documentStore.roots().length === 0 && documentStore.selectedObjectIds().length === 0 &&
            !workbenchStore.describeAction("edit.undo")?.status.enabled &&
            !workbenchStore.describeAction("edit.redo")?.status.enabled &&
            showsDocument(false) && noChanges(),
        );
        return;
      }
      assert(noChanges(), "Initial status bar did not report No changes");
      assert(
        theme() !== null && state.hasTheme,
        "Studio replay did not apply ThemeTokensMessage",
      );
      assert(
        views.isExplicitPanel("inspector.properties"),
        "Studio replay did not register inspector.properties panel",
      );
      assert(
        workbenchStore.containersInArea("SecondarySideBar").includes(
          "inspector.controls",
        ) &&
          workbenchStore.viewLayout().hasView("inspector.controls"),
        "Studio replay did not register inspector.controls in SecondarySideBar",
      );

      assert(
        workbenchStore.panelPosition() === "Bottom" &&
          !workbenchStore.panelCollapsed() &&
          workbenchStore.selectedContainer("Panel") === "timeline" &&
          !workbenchStore.containerStacked("timeline") &&
          workbenchStore.viewLayout().open("timeline") &&
          workbenchStore.viewKinds().timeline === "custom",
        "Studio did not open the Timeline in the bottom Panel",
      );
      const toolbar = workbenchStore.actionsAt("toolbar");
      assert(
        toolbar.map(({ definition }) => definition.id).join(",") ===
            "object.add,edit.undo,edit.redo" &&
          toolbar.map(({ definition }) => definition.title).join(",") === "Add Cube,Undo,Redo" &&
          toolbar[0].status.enabled && !toolbar[1].status.enabled &&
          !toolbar[2].status.enabled,
        "Studio toolbar order or initial undo/redo availability differs from native",
      );
      for (const surface of ["menubar.view", "palette"]) {
        assert(
          workbenchStore.actionsAt(surface).some(({ definition, status }) =>
            definition.id === "studio.timeline" && status.enabled
          ),
          `Missing Timeline command on ${surface}`,
        );
      }

      workbenchStore.setAreaCollapsed("Panel", true);
      sender.updateLayout(workbenchStore.serializeLayout());
      sender.invokeAction("studio.timeline");
      await waitUntil(
        "studio.timeline reopens the collapsed Panel",
        () =>
          !workbenchStore.panelCollapsed() &&
          workbenchStore.selectedContainer("Panel") === "timeline",
      );

      // Undo the explicit sequence to also exercise automatic creation on first key.
      sender.invokeAction("sequence.add");
      await waitUntil(
        "sequence creation and live Undo availability",
        () =>
          !!documentStore.timelineState()?.sequenceId && showsDocument(true) &&
          lastOperation()?.text === "Add Sequence" && workbenchStore.describeAction("edit.undo")?.status.enabled === true,
      );
      sender.invokeAction("edit.undo");
      await waitUntil(
        "empty timeline and live Redo availability",
        () =>
          documentStore.timelineState()?.sequenceId === "" && showsDocument(false) && noChanges() &&
          workbenchStore.describeAction("edit.undo")?.status.enabled === false &&
          workbenchStore.describeAction("edit.redo")?.status.enabled === true,
      );

      // Verify invoking studio.controls switches SecondarySideBar to inspector.controls via Studio LayoutSnapshot.
      sender.invokeAction("studio.controls");
      await waitUntil(
        "Studio studio.controls action reveals inspector.controls",
        () =>
          workbenchStore.selectedContainer("SecondarySideBar") ===
            "inspector.controls",
      );
      workbenchStore.revealContainer(
        "SecondarySideBar",
        "inspector.properties",
      );

      // Add a cube, wait for document + outliner sync, then select it via the outliner interaction.
      const prevRev = documentStore.revision();
      const findCube = () => Object.values(documentStore.objects()).find((obj) => obj.type === "cube");
      const cubeCreated = () => {
        if (documentStore.revision() <= prevRev || !showsDocument(true) || !addedCube()) return false;
        return workbenchStore.describeAction("edit.undo")?.status.enabled === true &&
          workbenchStore.describeAction("edit.redo")?.status.enabled === false && !!findCube();
      };
      sender.invokeAction("object.add");
      await waitUntil("cube creation and status bar update in Studio", cubeCreated);
      sender.invokeAction("edit.undo");
      await waitUntil(
        "clean title and empty history after undoing Add Cube",
        () =>
          showsDocument(false) && noChanges() && !findCube() &&
          workbenchStore.describeAction("edit.undo")?.status.enabled === false &&
          workbenchStore.describeAction("edit.redo")?.status.enabled === true,
      );
      sender.invokeAction("edit.redo");
      await waitUntil("restored cube, title and operation after redo", cubeCreated);
      const cubeId = findCube()!.id;
      views.interact("inspector.outliner", cubeId, false);
      await waitUntil(
        "cube selection and inspector fields in Studio",
        () =>
          documentStore.selectedObjectId() === cubeId &&
          (workbenchStore.propertyPanels()["inspector.properties"]?.length ?? 0) >
            0,
      );
      const initialScene = projectDocumentScene({
        roots: documentStore.roots(),
        objects: documentStore.objects(),
        evaluatedValues: documentStore.evaluatedValues(),
        selectedIds: new Set(documentStore.selectedObjectIds()),
        primaryId: cubeId,
      });
      assert(
        initialScene.length === 1 && initialScene[0].id === cubeId &&
          initialScene[0].selected,
        "Expected 1 selected projected cube after object.add and outliner select",
      );

      // Edit transform directly via object.set_transform (gizmo operator path with gesture merge).
      sender.invokeOperator("object.set_transform", {
        object: cubeId,
        transform: {
          $type: "transform",
          translation: [2, 1, 0],
          rotation: [0, 0, 0],
          scale: [1, 1, 1],
        },
        gesture: { $type: "int", value: 1 },
      });
      await waitUntil(
        "gizmo stored object.set_transform update to x=2",
        () => {
          const items = projectDocumentScene({
            roots: documentStore.roots(),
            objects: documentStore.objects(),
            evaluatedValues: documentStore.evaluatedValues(),
            selectedIds: new Set(documentStore.selectedObjectIds()),
            primaryId: cubeId,
          });
          if (items.length !== 1) return false;
          const pos = new THREE.Vector3().setFromMatrixPosition(
            items[0].worldMatrix,
          );
          return Math.abs(pos.x - 2) < 1e-4 && Math.abs(pos.y - 1) < 1e-4;
        },
      );

      // Edit X location via Studio inspector.properties and verify scene projection moves to x = 4.
      sender.changeProperty("inspector.properties", "inspector-location-x", 4, "4");
      await waitUntil(
        "cube X position update to 4",
        () => {
          const items = projectDocumentScene({
            roots: documentStore.roots(),
            objects: documentStore.objects(),
            evaluatedValues: documentStore.evaluatedValues(),
            selectedIds: new Set(documentStore.selectedObjectIds()),
            primaryId: cubeId,
          });
          if (items.length !== 1) return false;
          const pos = new THREE.Vector3().setFromMatrixPosition(
            items[0].worldMatrix,
          );
          return Math.abs(pos.x - 4) < 1e-4;
        },
      );

      // Keyframe at current frame, seek +10 frames, move to x = 14, key, then seek +5 frames and check interpolation.
      sender.timelineCommand("keyTransform");
      await waitUntil(
        "initial timeline sequence and keyframe",
        () => {
          const tl = documentStore.timelineState();
          return tl !== null &&
            tl.sequenceId !== "" &&
            tl.durationFlicks > 0 &&
            tl.keyTimesFlicks.length >= 1;
        },
      );
      const activeTimeline = timeline();
      assert(
        activeTimeline !== null && activeTimeline.visible() &&
          activeTimeline.duration() > 0,
        "Layer 1 timeline controller did not activate",
      );

      const tl0 = documentStore.timelineState()!;
      const fps = tl0.rateNumerator / tl0.rateDenominator;
      const frame10Flicks = tl0.startFlicks +
        Math.round((10 * FLICKS_PER_SECOND) / fps);
      const frame5Flicks = tl0.startFlicks +
        Math.round((5 * FLICKS_PER_SECOND) / fps);

      sender.timelineCommand("seek", { timeFlicks: frame10Flicks });
      await waitUntil(
        "seek to frame 10",
        () => documentStore.timelineState()?.timeFlicks === frame10Flicks,
      );

      sender.changeProperty(
        "inspector.properties",
        "inspector-location-x",
        14,
        "14",
      );
      sender.timelineCommand("keyTransform");
      await waitUntil(
        "second keyframe and move to X=14",
        () => {
          const tl = documentStore.timelineState();
          if (!tl || tl.keyTimesFlicks.length < 2) return false;
          const items = projectDocumentScene({
            roots: documentStore.roots(),
            objects: documentStore.objects(),
            evaluatedValues: documentStore.evaluatedValues(),
            selectedIds: new Set(documentStore.selectedObjectIds()),
            primaryId: cubeId,
          });
          if (items.length !== 1) return false;
          const pos = new THREE.Vector3().setFromMatrixPosition(
            items[0].worldMatrix,
          );
          return Math.abs(pos.x - 14) < 1e-4;
        },
      );

      sender.timelineCommand("seek", { timeFlicks: frame5Flicks });
      await waitUntil(
        "evaluated interpolated transform at frame 5",
        () => {
          if (documentStore.evaluatedTimeFlicks() !== frame5Flicks) {
            return false;
          }
          const items = projectDocumentScene({
            roots: documentStore.roots(),
            objects: documentStore.objects(),
            evaluatedValues: documentStore.evaluatedValues(),
            selectedIds: new Set(documentStore.selectedObjectIds()),
            primaryId: cubeId,
          });
          if (items.length !== 1) return false;
          const pos = new THREE.Vector3().setFromMatrixPosition(
            items[0].worldMatrix,
          );
          return pos.x > 4.5 && pos.x < 13.5;
        },
      );

      // Verify channel lane controller populates bindings, supports key.set_value & key.set_interpolation,
      // and animation.set_transform updates animated objects with gesture.
      const channelSections = activeTimeline.bindingRowSections?.() ?? [];
      assert(
        channelSections.length > 0 &&
          channelSections[0].items.length >= 1,
        "Layer 1 timeline controller did not expose channel binding rows",
      );
      const xRow = channelSections[0].items.find((row) =>
        row.label === "Location X"
      );
      assert(xRow !== undefined, "Missing Location X channel binding row");
      activeTimeline.selectBindingOption?.(xRow.id);

      sender.timelineCommand("seek", { timeFlicks: tl0.startFlicks });
      await waitUntil(
        "seek back to start frame",
        () => documentStore.timelineState()?.timeFlicks === tl0.startFlicks,
      );
      assert(
        activeTimeline.canSetKeyframeValue?.() === true,
        "Expected keyframe value to be editable at keyframe",
      );
      activeTimeline.setKeyframeInterpolation?.("step");
      activeTimeline.setKeyframeValue?.(8);
      await waitUntil(
        "constant interpolation and updated key value=8 at start frame",
        () => {
          if (documentStore.evaluatedTimeFlicks() !== tl0.startFlicks) {
            return false;
          }
          const items = projectDocumentScene({
            roots: documentStore.roots(),
            objects: documentStore.objects(),
            evaluatedValues: documentStore.evaluatedValues(),
            selectedIds: new Set(documentStore.selectedObjectIds()),
            primaryId: cubeId,
          });
          if (items.length !== 1) return false;
          const pos = new THREE.Vector3().setFromMatrixPosition(
            items[0].worldMatrix,
          );
          return Math.abs(pos.x - 8) < 1e-4;
        },
      );

      const animation = activeTimeline.animation;
      assert(animation, "Studio did not expose the editable timeline");
      const marker = animation.tracks().flatMap((track) => track.targets)
        .find((target) => target.id === cubeId)?.markers.find((m) => m.time === tl0.startFlicks);
      assert(marker && marker.keys.length >= 2, "Expected a grouped transform marker");
      const ids = marker.keys.slice(0, 2).map((key) => key.id);
      const sequenceId = tl0.sequenceId;
      const beforePick = documentStore.revision();
      animation.select(ids, ids[0]);
      await waitUntil("timeline pick without an edit", () =>
        documentStore.timelineState()?.selection?.primary === ids[0]);
      assert(
        documentStore.revision() === beforePick && documentStore.selectedObjectId() === cubeId,
        "Timeline selection edited the scene",
      );

      const peer = await openPeer(new WebSocket(ws.url, WEBSOCKET_PROTOCOL));
      try {
        const remote = createDocumentStore({ batch, createSignal });
        const peerDeps: Layer1HandlerDeps = {
          ...deps,
          state: createLayer1BridgeState(),
          workbenchStore: createWorkbenchStore({}, { createSignal }),
          documentStore: remote,
        };
        const receive = async (description: string) => {
          const next = await withTimeout(peer.readBatch(), description);
          for (const message of next.messages) handleLayer1Message(message, peerDeps);
          return next.replay;
        };
        const both = async (description: string, ready: (store: typeof remote) => boolean) => {
          await waitUntil(description, () => ready(documentStore));
          while (!ready(remote)) await receive(`second peer: ${description}`);
          for (const store of [remote, documentStore]) {
            assert(
              store.selectedObjectId() === cubeId && store.selectedObjectIds().length === 1,
              `${description} changed the scene selection`,
            );
          }
        };
        assert(await receive("late peer replay"), "Missing second peer replay");
        const replayed = remote.timelineState()?.selection;
        assert(
          replayed?.primary === ids[0] && replayed.objects.length === 2 &&
            replayed.objects.every((id, i) => id === ids[i]) && remote.selectedObjectId() === cubeId,
          "Late peer lost ordered timeline or scene selection",
        );
        peer.sender.timelineCommand("selectItems", { sequenceId, selection: { primary: "", objects: [] } });
        await both("peer timeline clear", (store) => store.timelineState()?.selection?.objects.length === 0);

        const delta = frame5Flicks - tl0.startFlicks;
        const keyTime = (store: typeof remote, id: string, property = "time") => {
          const time = store.objects()[id]?.properties[property];
          return time && typeof time === "object" && "$type" in time && time.$type === "time"
            ? time.flicks : undefined;
        };
        const handle = marker.keys.find((key) => key.interpolation === "bezier");
        assert(handle, "Expected a Bezier transform key");
        // Send both drafts from the same snapshot, without handling an echo between them.
        animation.setKeyHandle(handle.id, "leftTime", -delta);
        animation.setKeyHandle(handle.id, "leftValue", 2.5);
        await both("retain both consecutive handle edits", (store) =>
          keyTime(store, handle.id, "left_time") === -delta &&
          store.objects()[handle.id].properties.left_value === 2.5);
        const moved = ids.map((id) => {
          const time = keyTime(documentStore, id);
          assert(time !== undefined, "Missing key content time");
          return time + delta;
        });
        animation.moveKeys(ids, delta);
        await both("move both selected keys", (store) =>
          ids.every((id, i) => keyTime(store, id) === moved[i] && store.timelineState()?.selection?.objects.includes(id)) &&
          !!store.timelineState()?.keyTimesFlicks.includes(frame5Flicks));
        animation.remove(ids);
        await both("delete and prune both selected keys", (store) =>
          ids.every((id) => !store.objects()[id]) && store.timelineState()?.selection?.objects.length === 0 &&
          !store.timelineState()?.keyTimesFlicks.includes(frame5Flicks));
        peer.sender.undoRedo("undo");
        await both("undo restores the moved keys", (store) =>
          ids.every((id, i) => keyTime(store, id) === moved[i]) &&
          !!store.timelineState()?.keyTimesFlicks.includes(frame5Flicks));
        sender.undoRedo("undo");
        await both("undo restores both original times", (store) =>
          ids.every((id, i) => keyTime(store, id) === moved[i] - delta) &&
          !store.timelineState()?.keyTimesFlicks.includes(frame5Flicks));

        animation.addSequence();
        await both("choose the new sequence and its first track", (store) => {
          const state = store.timelineState();
          const track = store.objects()[state?.selection?.primary ?? ""];
          return !!state?.sequenceId && state.sequenceId !== sequenceId && track?.type === "track" &&
            track.parent === state.sequenceId && !state.keyTimesFlicks.length && !store.evaluatedValues()[cubeId];
        });
        const secondSequence = animation.sequenceId();
        const firstTrack = animation.primary();
        animation.addTrack();
        await both("select the appended track", (store) => {
          const track = store.objects()[store.timelineState()?.selection?.primary ?? ""];
          return track?.type === "track" && track.id !== firstTrack && track.parent === secondSequence;
        });
        const addedTrack = animation.primary();
        animation.addClip();
        await both("create a clip on the chosen track", (store) => {
          const clip = store.objects()[store.timelineState()?.selection?.primary ?? ""];
          return clip?.type === "clip" && clip.parent === addedTrack;
        });
        animation.chooseSequence(sequenceId);
        await both("switch back to the keyed sequence", (store) => {
          const state = store.timelineState();
          return state?.sequenceId === sequenceId && state.selection?.objects.length === 0 &&
            state.keyTimesFlicks.includes(frame10Flicks) && !!store.evaluatedValues()[cubeId];
        });
      } finally {
        await peer.close();
      }

      // Clear selection and restore selection over WebSocket.
      sender.updateSelection("", []);
      await waitUntil(
        "cleared selection echo",
        () =>
          documentStore.selectedObjectIds().length === 0 &&
          documentStore.selectedObjectId() === null,
      );
      sender.updateSelection(cubeId, [cubeId]);
      await waitUntil(
        "restored selection echo",
        () =>
          documentStore.selectedObjectId() === cubeId &&
          documentStore.selectedObjectIds().includes(cubeId),
      );

      const beforeSecondCube = documentStore.revision();
      sender.invokeAction("object.add");
      await waitUntil(
        "a second cube for multi-selection",
        () => documentStore.revision() > beforeSecondCube,
      );
      const secondId = Object.values(documentStore.objects()).find((obj) =>
        obj.type === "cube" && obj.id !== cubeId
      )?.id;
      assert(secondId, "Studio did not create a second cube");
      sender.updateSelection(secondId, [cubeId, secondId]);
      await waitUntil(
        "both selected cubes and the new primary from Studio",
        () =>
          documentStore.selectedObjectId() === secondId &&
          documentStore.selectedObjectIds().length === 2 &&
          documentStore.selectedObjectIds().includes(cubeId) &&
          documentStore.selectedObjectIds().includes(secondId),
      );

      await requestNew();
      setConnected(false);
    } finally {
      dispose();
    }
  });

  await close();
}

async function verify(executable: string) {
  const staticDir = fileURLToPath(new URL("../build", import.meta.url));
  const fontPath = fileURLToPath(
    new URL(
      "../../examples/notes/resources/IBMPlexSans-Regular.ttf",
      import.meta.url,
    ),
  );
  const child = new Deno.Command(executable, {
    args: [
      fontPath,
      "--offscreen",
      "--web-bridge",
      "0",
      "--print-port",
      "--web-static",
      staticDir,
      "--max-seconds",
      "30",
    ],
    stdout: "piped",
    stderr: "inherit",
    stdin: "piped",
  }).spawn();
  let exited = false;
  const status = child.status.then((result) => {
    exited = true;
    return result;
  });
  let ws: WebSocket | undefined;
  try {
    const port = await withTimeout(
      readPort(child.stdout),
      "Studio WEB_BRIDGE_PORT",
      15_000,
    );
    const origin = `http://127.0.0.1:${port}`;
    const get = async (path: string) => {
      const response = await fetch(origin + path, {
        redirect: "manual",
        signal: AbortSignal.timeout(5_000),
      });
      assert(
        response.status === 200,
        `GET ${path} returned HTTP ${response.status}`,
      );
      return response;
    };
    const html = await (await get("/")).text();
    assert(html.includes('<div id="root">'), "GET / is missing the app root");
    const { config, error, diagnostics } = parseUiConfig(
      await (await get("/ui-config.json")).json(),
    );
    assert(
      config?.schemaVersion === 1 && !error && diagnostics.length === 0,
      `Invalid GET /ui-config.json: ${
        error ?? (diagnostics.join("; ") || "expected schemaVersion 1")
      }`,
    );
    assert(
      Object.hasOwn(config.views ?? {}, "inspector.outliner") &&
        Object.hasOwn(config.views ?? {}, "inspector.properties") &&
        Object.hasOwn(config.views ?? {}, "inspector.controls") &&
        config.views?.timeline?.kind === "custom" &&
        Object.hasOwn(config.views ?? {}, "viewport"),
      "Studio UiConfig is missing expected views",
    );

    const contributions = config.contributions;
    assert(
      contributions?.views?.some((view) =>
        view.id === "timeline" && view.defaultArea === "Panel" &&
        view.container === "timeline" && view.openByDefault !== false
      ) && contributions.containers?.some((container) =>
        container.id === "timeline" && container.defaultArea === "Panel" &&
        !container.stacked && container.views?.includes("timeline")
      ),
      "Studio UiConfig did not contribute a flat Timeline panel",
    );
    const actions = contributions?.actions ?? [];
    for (const id of ["sequence.add", "studio.new", "object.set_parent", "object.clear_parent"]) {
      assert(actions.some((action) => action.id === id), `Missing Studio action: ${id}`);
    }
    for (
      const id of [
        "studio.open",
        "studio.save",
        "studio.save_as",
        "studio.exit",
        "studio.ui.open-view",
        "studio.ui.reopen-closed-editor",
        "studio.ui.close-right",
        "studio.ui.close-saved",
        "studio.ui.close-all",
        "studio.toggle-primary-side-bar",
        "studio.toggle-secondary-side-bar",
        "studio.ui.panel.toggle",
        "object.rename",
        "object.set_color",
      ]
    ) {
      assert(!actions.some((action) => action.id === id), `Native-only Studio action: ${id}`);
    }

    const title = config.workbench?.titleBar;
    assert(
      title?.title === "Studio" && title.appIcon === "$(deployed_code)" &&
        title.commandCenter && title.layoutControls && config.workbench?.editorToolbar &&
        title.menus?.map((menu) => `${menu.title}:${menu.surface}`).join(",") ===
          "File:menubar.file,Edit:menubar.edit,View:menubar.view",
      "Studio did not advertise the native title bar, menus and editor toolbar",
    );
    for (const phase of ["initial", "reconnect"] as const) {
      ws = new WebSocket(`ws://127.0.0.1:${port}/`, WEBSOCKET_PROTOCOL);
      await verifySession(ws, title.title, phase);
    }
    await child.stdin.close();
    const result = await withTimeout(
      status,
      "Studio to exit cleanly after stdin closed",
      8_000,
    );
    assert(result.code === 0, `Studio exited with code ${result.code}`);
  } finally {
    try {
      if (
        ws &&
        (ws.readyState === WebSocket.OPEN ||
          ws.readyState === WebSocket.CONNECTING)
      ) {
        ws.close();
      }
    } finally {
      if (!exited) child.kill("SIGKILL");
      await status;
    }
  }
}

if (import.meta.main) {
  try {
    assert(
      Deno.args.length <= 1,
      "Usage: deno run --allow-net --allow-run --allow-read " +
        "scripts/verifyStudioBridgeE2E.ts [path-to-rmlui_visual_studio]",
    );
    const defaultBin = fileURLToPath(
      new URL(
        `../../build-dawn/Release/rmlui_visual_studio${
          Deno.build.os === "windows" ? ".exe" : ""
        }`,
        import.meta.url,
      ),
    );
    await verify(Deno.args[0] ?? defaultBin);
    console.log(
      "Studio bridge E2E passed (HTTP, replay, cube edit, two-peer timeline selection, edits, undo, sequences, clean exit).",
    );
  } catch (error) {
    console.error("Studio bridge E2E failed:", error);
    Deno.exit(1);
  }
}
