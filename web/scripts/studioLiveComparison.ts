import { Buffer } from "node:buffer";
import { join } from "node:path";
import { decode } from "@msgpack/msgpack";
import { buildViewLayoutFromUiConfig, parseUiConfig } from "../src/protocol/config/index.ts";
import { createDocumentStore } from "../src/protocol/documentStore.ts";
import type {
  DocumentSnapshotMessage,
  Layer1InboundMessage,
  SelectionSnapshotMessage,
  TimelineStateMessage,
} from "../src/protocol/layer1Messages.ts";
import { WEBSOCKET_PROTOCOL } from "../src/protocol/version.ts";
import type { ViewLayout } from "../src/workbench/viewLayout.ts";
import { type CdpClient, withTimeout } from "./chromium.ts";

export type CubeStage = "selected" | "controls" | "unselected" | "keyed";
export type StudioStage = "empty" | CubeStage | "key-edit" | "second-clip";
export type TimelineCheck = (timeline: TimelineStateMessage, objects: DocumentSnapshotMessage["objects"]) => boolean;

export interface StudioObserver extends Disposable {
  waitFor(stage: CubeStage): Promise<TimelineStateMessage>;
  waitForTimeline(description: string, check: TimelineCheck): Promise<TimelineStateMessage>;
}

// The browser updates optimistically, and a capture request on stdin can overtake its WebSocket
// message. Follow the host's replay and broadcasts on a read-only connection before requesting a frame.
export function watchStudioCube(port: string): StudioObserver {
  const socket = new WebSocket(`ws://127.0.0.1:${port}/`, WEBSOCKET_PROTOCOL);
  socket.binaryType = "arraybuffer";
  const frames = new ReadableStream<ArrayBuffer>({
    start(controller) {
      socket.onmessage = ({ data }) => controller.enqueue(data);
      socket.onclose = () => controller.close();
    },
  }).getReader();

  let layout: ViewLayout | undefined;
  let cube: string | undefined;
  let selection: SelectionSnapshotMessage | undefined;
  const model = createDocumentStore();
  let timeline: TimelineStateMessage | undefined;

  async function observe(description: string, check: TimelineCheck, selected: boolean) {
    while (true) {
      const { value, done } = await frames.read();
      if (done) throw new Error(`Studio disconnected while waiting for ${description}`);
      const { messages } = decode(value) as { messages: Layer1InboundMessage[] };
      for (const msg of messages) {
        if (msg.type === "WorkbenchConfigMessage") {
          const { config, error } = parseUiConfig(msg.config);
          if (!config) throw new Error(`Invalid Studio config: ${error}`);
          layout = buildViewLayoutFromUiConfig(config).layout;
        } else if (msg.type === "LayoutSnapshotMessage" && msg.snapshot) {
          if (!layout?.restore(msg.snapshot)) throw new Error("Invalid Studio layout");
        } else if (msg.type === "DocumentSnapshotMessage") {
          model.applySnapshot(msg);
          cube = Object.values(msg.objects).find((object) => object.type === "cube")?.id;
        } else if (msg.type === "DocumentPatchMessage") {
          model.applyPatch(msg);
        } else if (msg.type === "SelectionSnapshotMessage") {
          selection = msg;
        } else if (msg.type === "TimelineStateMessage") {
          timeline = msg;
        }
      }
      if (timeline && cube && selection?.primary === (selected ? cube : "") &&
        selection.objects.length === (selected ? 1 : 0) && (!selected || selection.objects[0] === cube) &&
        layout?.selectedContainer("Panel") === "timeline" && layout.panelPosition() === "Bottom" &&
        !layout.extent("Panel").maximized && check(timeline, model.objects())) return timeline;
    }
  }

  function waitForHost(description: string, check: TimelineCheck, selected = true) {
    return withTimeout(observe(description, check, selected), `Studio: ${description}`).catch((error) => {
      throw new Error(`${error.message} [host: ${JSON.stringify({ timeline, selection, revision: model.revision() })}]`);
    });
  }

  return {
    waitFor(stage: CubeStage) {
      const sidebar = stage === "controls" ? "inspector.controls" : "inspector.properties";
      const keyed = stage === "keyed";
      return waitForHost(`${stage} layout, cube selection and ${keyed ? "key at playhead" : "empty Timeline"}`,
        (state, objects) =>
          layout?.selectedContainer("SecondarySideBar") === sidebar &&
          (keyed
            ? objects[state.sequenceId]?.type === "sequence" && !state.playing && state.durationFlicks > 0 &&
              state.keyTimesFlicks.length === 1 && state.keyTimesFlicks[0] === state.timeFlicks &&
              state.selection?.primary === "" && state.selection.objects.length === 0
            : state.sequenceId === ""),
        stage !== "unselected",
      );
    },
    waitForTimeline(description: string, check: TimelineCheck) {
      return waitForHost(description, (state, objects) =>
        layout?.selectedContainer("SecondarySideBar") === "inspector.properties" &&
        !!state.sequenceId && check(state, objects));
    },
    [Symbol.dispose]() {
      socket.close();
    },
  };
}

interface ImageComparison {
  changed: number;
  mae: number;
  heatmap: string;
}

// Run in Chromium for its PNG codec; neither image is drawn into the page.
async function compareImages(native: string, web: string, width: number, height: number): Promise<ImageComparison> {
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  const ctx = canvas.getContext("2d", { willReadFrequently: true })!;
  ctx.globalCompositeOperation = "copy";
  async function decode(name: string, png: string) {
    const image = new Image();
    image.src = `data:image/png;base64,${png}`;
    await image.decode();
    if (image.naturalWidth !== width || image.naturalHeight !== height) {
      throw new Error(`${name}: expected ${width}x${height}, got ${image.naturalWidth}x${image.naturalHeight}`);
    }
    ctx.drawImage(image, 0, 0);
    return ctx.getImageData(0, 0, width, height);
  }

  const a = (await decode("Studio", native)).data;
  const diff = await decode("Chromium", web);
  const b = diff.data;
  let changed = 0, error = 0;
  for (let i = 0; i < a.length; i += 4) {
    // Both are full opaque composited surfaces, not transparent layer captures.
    if (a[i + 3] !== 255 || b[i + 3] !== 255) throw new Error(`Non-opaque frame pixel at index ${i / 4}`);
    const delta = Math.abs(a[i] - b[i]) + Math.abs(a[i + 1] - b[i + 1]) + Math.abs(a[i + 2] - b[i + 2]);
    if (delta) {
      changed++;
      error += delta;
      b[i] = 48 + delta;
      b[i + 1] = Math.max(0, delta - 207);
      b[i + 2] = 0;
    } else {
      b[i] /= 3;
      b[i + 1] /= 3;
      b[i + 2] /= 3;
    }
  }
  ctx.putImageData(diff, 0, 0);
  return { changed, mae: error / (3 * width * height), heatmap: canvas.toDataURL().split(",")[1] };
}

export async function waitForStudioSurface(
  cdp: CdpClient,
  description: string,
  { width, height }: { width: number; height: number },
  ready: string,
) {
  await cdp.waitForCondition(
    description,
    `innerWidth === ${width} && innerHeight === ${height} && devicePixelRatio === 1 &&
     !document.getAnimations().some(a => a instanceof CSSTransition && a.playState === "running") &&
     ${ready}`,
  );
  await cdp.evalValue(`(async () => {
    await document.fonts.ready;
    for (const face of document.fonts) {
      if (face.status === "error") throw new Error("Failed to load font: " + face.family);
    }
    const { promise, resolve } = Promise.withResolvers();
    requestAnimationFrame(() => requestAnimationFrame(resolve));
    await promise;
  })()`);
}

export async function captureStudioFrames(
  cdp: CdpClient,
  stage: StudioStage,
  output: string,
  size: { width: number; height: number },
  contentReady: string,
  captureNative: (theme: string) => Promise<Uint8Array>,
) {
  const { width, height } = size;
  const results = [];
  await cdp.send("Input.dispatchMouseEvent", { type: "mouseMoved", x: -1, y: -1 });
  for (const theme of stage === "empty" ? ["dark", "light"] : ["light", "dark"]) {
    const name = `${theme}-${stage}`;
    const prefix = join(output, name);
    const native = await captureNative(theme);
    await Deno.writeFile(`${prefix}.native.png`, native);
    await waitForStudioSurface(
      cdp,
      `${name} live theme, settled layout, WebGL viewport and Timeline content`,
      size,
      `document.documentElement.dataset.vscodeThemeKind === "vscode-${theme}" && ${contentReady}`,
    );
    const { data } = await cdp.send<{ data: string }>("Page.captureScreenshot", {
      format: "png",
      captureBeyondViewport: false,
    });
    await Deno.writeFile(`${prefix}.web.png`, Buffer.from(data, "base64"));
    const png = Buffer.from(native.buffer, native.byteOffset, native.byteLength).toString("base64");
    const { changed, mae, heatmap } = await cdp.evalValue<ImageComparison>(
      `(${compareImages})(${JSON.stringify(png)}, ${JSON.stringify(data)}, ${width}, ${height})`,
    );
    await Deno.writeFile(`${prefix}.diff.png`, Buffer.from(heatmap, "base64"));
    console.log(`${name}: ${changed}/${width * height} different pixels, RGB MAE ${mae.toFixed(8)}`);
    results.push({ name, changed, mae });
  }
  return results;
}
