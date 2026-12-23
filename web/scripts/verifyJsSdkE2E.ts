import { fileURLToPath } from "node:url";
import { connect, toVec3 } from "../src/sdk/index.ts";

function assert(condition: unknown, message: string): asserts condition {
  if (!condition) throw new Error(message);
}

async function withTimeout<T>(
  operation: Promise<T>,
  description: string,
  milliseconds = 10_000,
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

  try {
    const port = await withTimeout(
      readPort(child.stdout),
      "WEB_BRIDGE_PORT",
      10_000,
    );
    const origin = `http://127.0.0.1:${port}`;
    const client = await connect(origin);

    try {
      const schema = await client.schema();
      assert(
        schema.types.length === 42,
        `Expected 42 canonical types in schema.json, got ${schema.types.length}`,
      );
      const typeIds = new Set(schema.types.map(({ id }) => id));
      for (const id of [
        "gui_range_slider",
        "gui_scatter",
        "gui_channel_list",
        "gui_file_picker",
      ] as const) {
        assert(typeIds.has(id), `Missing ${id} in schema.json`);
      }

      const cube = await client.scene.addCube({
        name: "SdkCube",
        position: [1, 2, 3],
        color: "#ff5500",
      });
      const verts = new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]);
      const faces = new Uint32Array([0, 1, 2]);
      const mesh = await client.scene.addMesh({
        name: "SdkMesh",
        vertices: { data: verts, shape: [3, 3] },
        faces: { data: faces, shape: [1, 3] },
      });
      const downloadedVerts = await mesh.getBlob("vertices");
      assert(downloadedVerts !== null, "Missing vertices blob from /blobs");
      const expectedVertBytes = new Uint8Array(
        verts.buffer,
        verts.byteOffset,
        verts.byteLength,
      );
      assert(
        downloadedVerts.byteLength === expectedVertBytes.byteLength &&
          downloadedVerts.every((b, idx) => b === expectedVertBytes[idx]),
        "Downloaded vertices blob bytes did not match upload",
      );

      const pts = new Float32Array([0, 0, 0, 2, 3, 4]);
      const cloud = await client.scene.addPointCloud({
        name: "SdkCloud",
        points: { data: pts, shape: [2, 3] },
        pointSize: 0.15,
      });

      const env = await client.scene.addEnvironment({
        name: "SdkEnv",
        hdri: "studio",
        background: true,
        environmentIntensity: 0.9,
      });
      const fog = await client.scene.addFog({
        name: "SdkFog",
        enabled: true,
        near: 2,
        far: 40,
      });
      const postFx = await client.scene.addPostFx({
        name: "SdkPostFx",
        exposure: 1.25,
        bloomIntensity: 0.3,
      });
      const cam = await client.scene.addCamera({
        name: "SdkCam",
        position: [4, 5, 6],
        target: [0, 0, 0],
        fov: 55,
        active: true,
      });
      assert(
        client.contains(cube.id) &&
          client.contains(env.id) &&
          client.contains(fog.id) &&
          client.contains(postFx.id) &&
          client.contains(cam.id),
        "Expected all 3D + environment objects to exist in document",
      );

      const folder = await client.gui.addFolder({ label: "SDK Controls" });
      const initialRange = [1, 5, 0] as const;
      const updatedRange = [2, 4, 0] as const;
      const range = await client.gui.addRangeSlider({
        label: "Window",
        range: initialRange,
        boundsMin: 0,
        boundsMax: 6,
        parent: folder,
      });
      const assertRange = (expected: readonly number[]) => {
        const value = client.effectiveProperty(range.id, "range");
        assert(
          typeof value === "object" && value !== null && "$type" in value &&
            value.$type === "vec3" && value.value.length === expected.length &&
            value.value.every((component, index) => component === expected[index]),
          `Expected range ${expected}, got ${JSON.stringify(value)}`,
        );
      };
      assert(range.type === "gui_range_slider", "Expected a range slider");
      assertRange(initialRange);
      await client.scene.setProperty(range, "range", toVec3(updatedRange));
      assertRange(updatedRange);
      assert(await client.undo(), "Expected a single undo to restore the range");
      assertRange(initialRange);

      const slider = await client.gui.addSlider({
        label: "Gain",
        min: 0,
        max: 4,
        step: 0.1,
        initialValue: 1.5,
        parent: folder,
      });
      assert(
        Number(slider.value()) === 1.5,
        `Expected slider initial value 1.5, got ${slider.value()}`,
      );
      const btn = await client.gui.addButton({ label: "Step", parent: folder });
      assert(btn.clicks() === 0, "Expected initial button clicks 0");

      const plotX = new Float32Array([0, 1, 2]);
      const plotY = new Float32Array([0.1, 0.4, 0.9]);
      const plot = await client.gui.addPlot({
        label: "Loss",
        x: { data: plotX, shape: [3] },
        y: { data: plotY, shape: [3] },
        seriesLabels: ["loss"],
        parent: folder,
      });
      const imgBytes = new Uint8Array([255, 0, 0, 255, 0, 255, 0, 255]);
      const guiImg = await client.gui.addImage({
        label: "Preview",
        data: { data: imgBytes, dtype: "uint8", shape: [1, 2, 4] },
        parent: folder,
      });
      assert(
        client.contains(plot.id) && client.contains(guiImg.id),
        "Expected plot and gui_image handles to exist",
      );

      assert(await btn.click() === 1, "Expected click() to return 1");
      assert(btn.clicks() === 1, "Expected button clicks to equal 1");

      const revBeforeStream = client.documentRevision();
      const livePts = new Float32Array([9, 8, 7, 6, 5, 4]);
      await cloud.stream("points", { data: livePts, shape: [2, 3] });
      const liveBlob = await cloud.getBlob("points");
      assert(liveBlob !== null, "Expected streamed points blob");
      assert(
        client.documentRevision() === revBeforeStream,
        "Streaming must not advance documentRevision",
      );
      await cloud.clearStream("points");

      // Undo reverses button click (clicks -> 0); redo restores clicks -> 1.
      assert(await client.undo(), "Expected undo() to succeed");
      assert(
        btn.clicks() === 0,
        `Expected clicks 0 after undo, got ${btn.clicks()}`,
      );
      assert(await client.redo(), "Expected redo() to succeed");
      assert(
        btn.clicks() === 1,
        `Expected clicks 1 after redo, got ${btn.clicks()}`,
      );

      // Verify immediate WorkbenchOperatorResultMessage acks for refusals and empty redo stack.
      const ackStart = performance.now();
      const refused = await client.runOperator("object.delete", {
        object: "does-not-exist",
      });
      assert(
        !refused.done &&
          (refused.reason.length > 0 || refused.error.length > 0) &&
          performance.now() - ackStart < 1_000,
        `Expected immediate refusal ack, got ${JSON.stringify(refused)}`,
      );
      const redoEmpty = await client.redo();
      assert(
        !redoEmpty && performance.now() - ackStart < 1_000,
        "Expected empty redo() to return false immediately via ack",
      );
    } finally {
      client.close();
    }

    await child.stdin.close();
    const result = await withTimeout(
      status,
      "the C++ bridge to exit after stdin closed",
    );
    assert(result.code === 0, `C++ bridge exited with code ${result.code}`);
  } finally {
    if (!exited) child.kill("SIGKILL");
    await status;
  }
}

if (import.meta.main) {
  try {
    assert(
      Deno.args.length === 1,
      "Usage: deno run --allow-net --allow-run --allow-read " +
        "scripts/verifyJsSdkE2E.ts <path-to-rmlui_visual_web_bridge_headless>",
    );
    await verify(Deno.args[0]);
    console.log("JS SDK E2E passed (42-type schema, range edit, blobs, streams, undo/redo).");
  } catch (error) {
    console.error("JS SDK E2E failed:", error);
    Deno.exit(1);
  }
}
