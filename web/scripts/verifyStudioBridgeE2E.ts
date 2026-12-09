import { decode, encode } from "@msgpack/msgpack";
import { fileURLToPath } from "node:url";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import * as THREE from "three";
import { parseUiConfig } from "../src/protocol/config/index.ts";
import { VISER_VERSION } from "../src/protocol/version.ts";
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
  let timer: number | undefined;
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

async function verifySession(ws: WebSocket, expectedTitle: string) {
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
  const protocol = "viser-v" + VISER_VERSION;
  assert(
    ws.protocol === protocol,
    `Expected ${protocol}, got "${ws.protocol}"`,
  );

  const readBatch = async () => {
    const { done, value } = await frames.read();
    assert(!done, "WebSocket closed before the expected batch arrived");
    return decodeBatch(value);
  };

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
      const sender = createLayer1Sender((message) => {
        ws.send(encode(message));
      });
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
        for (const message of messages) handleLayer1Message(message, deps);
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

      const replay = await withTimeout(readBatch(), "the initial Studio replay");
      assert(replay.replay === true, "First batch is missing replayBroadcast");
      applyBatch(replay.messages);
      assert(diagnostics.length === 0, diagnostics.join("\n"));

      for (
        const requiredType of [
          "WorkbenchConfigMessage",
          "ThemeTokensMessage",
          "LayoutSnapshotMessage",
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
        workbenchStore.statusBarItems().some((item) =>
          item.id === "studio.last_operator" && item.text === "No changes"
        ),
        "Initial status bar did not report No changes",
      );
      assert(
        state.hasConfig && workbenchStore.titleBar().title === expectedTitle,
        "Studio replay did not apply WorkbenchConfigMessage",
      );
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
      sender.invokeAction("object.add");
      await waitUntil(
        "cube creation and status bar update in Studio",
        () =>
          documentStore.revision() > prevRev &&
          Object.values(documentStore.objects()).some((obj) =>
            obj.type === "cube"
          ) &&
          workbenchStore.statusBarItems().some((item) =>
            item.id === "studio.last_operator" &&
            item.text.includes("Add Cube") &&
            item.command === "edit.undo"
          ),
      );
      const cubeId = Object.values(documentStore.objects()).find((obj) =>
        obj.type === "cube"
      )!.id;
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

      setConnected(false);
    } finally {
      dispose();
    }
  });

  ws.close(1000);
  const close = await withTimeout(closed, "the WebSocket close handshake");
  assert(
    close.wasClean && close.code === 1000,
    `WebSocket did not close cleanly (code ${close.code})`,
  );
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
        Object.hasOwn(config.views ?? {}, "viewport"),
      "Studio UiConfig is missing expected views",
    );

    ws = new WebSocket(`ws://127.0.0.1:${port}/`, ["viser-v" + VISER_VERSION]);
    await verifySession(
      ws,
      config.workbench?.titleBar?.title ?? config.title ?? "Studio",
    );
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
      "Studio bridge E2E passed (HTTP, replay, cube add, property edit, keyframes/interpolation, selection, clean exit).",
    );
  } catch (error) {
    console.error("Studio bridge E2E failed:", error);
    Deno.exit(1);
  }
}
