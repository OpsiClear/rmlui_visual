import { decode } from "@msgpack/msgpack";
import { fileURLToPath } from "node:url";
import {
  batch,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import { parseUiConfig } from "../src/protocol/config/index.ts";
import { encodeMessagePack } from "../src/protocol/messagePack.ts";
import { WEBSOCKET_PROTOCOL } from "../src/protocol/version.ts";
import { createWorkbenchStore } from "../src/workbench/index.ts";
import {
  createDocumentStore,
  createLayer1BridgeState,
  handleLayer1Message,
  isLayer1InboundMessage,
  type Layer1HandlerDeps,
  type Layer1InboundMessage,
} from "../src/protocol/index.ts";

function assert(condition: unknown, message: string): asserts condition {
  if (!condition) throw new Error(message);
}

async function withTimeout<T>(
  operation: Promise<T>,
  description: string,
  milliseconds = 5_000,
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
          `Invalid port in child stdout: ${line}`,
        );
        return port;
      }
      assert(!done, "Child stdout ended before WEB_BRIDGE_PORT was printed");
    }
  } finally {
    await reader.cancel();
  }
}

function decodeBatch(data: unknown) {
  assert(data instanceof ArrayBuffer, "Expected a binary WebSocket frame");
  const batch = decode(data);
  assert(
    typeof batch === "object" && batch !== null && "messages" in batch &&
      Array.isArray(batch.messages),
    "Expected a MessagePack batch with a messages array",
  );
  const messages = batch.messages.map((message: unknown, index: number) => {
    assert(
      isLayer1InboundMessage(message),
      `Invalid Layer 1 message at batch index ${index}`,
    );
    return message;
  });
  return {
    messages,
    replay: "replayBroadcast" in batch && batch.replayBroadcast,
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
    "the WebSocket handshake",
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

  await createRoot(async (dispose: () => void) => {
    try {
      const workbenchStore = createWorkbenchStore({}, { createSignal });
      const documentStore = createDocumentStore({ batch, createSignal });
      const state = createLayer1BridgeState();
      const [theme, setTheme] = createSignal<string | null>(null);
      const diagnostics: string[] = [];
      const deps: Layer1HandlerDeps = {
        state,
        workbenchStore,
        documentStore,
        setServerDefaultVSCodeTheme: setTheme,
        setColorCustomizations: () => {},
        onDiagnostic: (message) => diagnostics.push(message),
      };
      const apply = (message: Layer1InboundMessage) =>
        handleLayer1Message(message, deps);
      const replay = await withTimeout(readBatch(), "the initial replay");
      assert(replay.replay === true, "First batch is missing replayBroadcast");
      let replayLayoutApplied = false;
      for (const message of replay.messages) {
        const layoutVersion = workbenchStore.layoutVersion();
        apply(message);
        if (message.type === "LayoutSnapshotMessage") {
          replayLayoutApplied = workbenchStore.layoutVersion() > layoutVersion;
        }
      }
      assert(diagnostics.length === 0, diagnostics.join("\n"));
      assert(
        replay.messages.some(({ type }) => type === "WorkbenchConfigMessage") &&
          state.hasConfig && workbenchStore.titleBar().title === expectedTitle,
        "Replay did not apply WorkbenchConfigMessage",
      );
      const themeMessage = replay.messages.find((message) =>
        message.type === "ThemeTokensMessage"
      );
      assert(
        themeMessage && state.hasTheme &&
          theme() === JSON.stringify(themeMessage.theme),
        "Replay did not apply ThemeTokensMessage",
      );
      assert(
        replayLayoutApplied,
        "Replay did not apply LayoutSnapshotMessage",
      );
      assert(
        replay.messages.some(({ type }) =>
          type === "DocumentSnapshotMessage"
        ) &&
          state.hasDocument,
        "Replay did not apply DocumentSnapshotMessage",
      );
      const tree = workbenchStore.collections()["scene.tree"];
      assert(tree, "Replay did not populate the scene.tree collection");
      const preorder = documentStore.preorder();
      for (const id of ["world", "camera", "mesh-0"]) {
        assert(preorder.includes(id), `Document snapshot is missing ${id}`);
        assert(
          tree.rows.some((row) => row.id === id),
          `scene.tree is missing ${id}`,
        );
      }

      const waitForMessage = async (expected: Layer1InboundMessage["type"]) => {
        while (true) {
          const { messages } = await readBatch();
          messages.forEach(apply);
          const message = messages.find(({ type }) => type === expected);
          if (message) return message;
        }
      };
      ws.send(encodeMessagePack({
        type: "WorkbenchOperatorInvokeMessage",
        id: "doc.createObject",
        params: { id: "e2e-cube", type: "mesh", parent: "world" },
      }));
      await withTimeout(
        waitForMessage("DocumentPatchMessage"),
        "DocumentPatchMessage",
      );
      const cube = documentStore.objects()["e2e-cube"];
      assert(
        cube?.parent === "world" && cube.type === "mesh",
        "Document patch did not create e2e-cube as a mesh under world",
      );

      const layout = workbenchStore.viewLayout();
      const position = layout.panelPosition() === "Right" ? "Bottom" : "Right";
      layout.setPanelPosition(position);
      const snapshot = layout.serialize();
      ws.send(
        encodeMessagePack({ type: "WorkbenchLayoutUpdateMessage", snapshot }),
      );
      const echo = await withTimeout(
        waitForMessage("LayoutSnapshotMessage"),
        "the layout update echo",
      );
      assert(
        echo.type === "LayoutSnapshotMessage",
        "Expected a LayoutSnapshotMessage echo",
      );
      // Normalize both snapshots through the browser layout serializer.
      const echoedLayout = layout.clone();
      assert(
        echoedLayout.restore(echo.snapshot) &&
          echoedLayout.serialize() === snapshot,
        "C++ echoed a different layout",
      );
      assert(
        workbenchStore.panelPosition() === position &&
          workbenchStore.serializeLayout() === snapshot,
        "The workbench store did not apply the echoed layout",
      );
      assert(diagnostics.length === 0, diagnostics.join("\n"));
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
  const configPath = fileURLToPath(
    new URL("../../examples/ui_config/studio_workbench.json", import.meta.url),
  );
  const child = new Deno.Command(executable, {
    args: [
      "--port",
      "0",
      "--print-port",
      "--static-dir",
      staticDir,
      "--config",
      configPath,
      "--max-seconds",
      "20",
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
      "WEB_BRIDGE_PORT",
      10_000,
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

    ws = new WebSocket(`ws://127.0.0.1:${port}/`, WEBSOCKET_PROTOCOL);
    await verifySession(
      ws,
      config.workbench?.titleBar?.title ?? config.title ?? "",
    );
    await child.stdin.close();
    const result = await withTimeout(
      status,
      "the C++ bridge to exit after stdin closed",
    );
    assert(result.code === 0, `C++ bridge exited with code ${result.code}`);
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
      Deno.args.length === 1,
      "Usage: deno run --allow-net --allow-run --allow-read " +
        "scripts/verifyWebBridgeE2E.ts <path-to-rmlui_visual_web_bridge_headless>",
    );
    await verify(Deno.args[0]);
    console.log(
      "Web bridge E2E passed (HTTP, replay, document patch, layout echo).",
    );
  } catch (error) {
    console.error("Web bridge E2E failed:", error);
    Deno.exit(1);
  }
}
