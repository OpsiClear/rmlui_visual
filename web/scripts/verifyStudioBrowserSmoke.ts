import { join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";
import { findBrowserBinary } from "./findBrowserBinary.ts";
import { CdpClient, withTimeout } from "./chromium.ts";
import {
  captureStudioFrames,
  type CubeStage,
  type StudioObserver,
  type StudioStage,
  type TimelineCheck,
  waitForStudioSurface,
  watchStudioCube,
} from "./studioLiveComparison.ts";

function assert(condition: unknown, message: string): asserts condition {
  if (!condition) throw new Error(message);
}

async function readReply(
  stdout: ReadableStream<Uint8Array<ArrayBuffer>>,
  prefix: string,
): Promise<string> {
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
        if (line.startsWith(prefix)) return line.slice(prefix.length).trimEnd();
      }
      assert(!done, `Studio stdout ended before ${prefix} was printed`);
    }
  } finally {
    reader.releaseLock();
  }
}

async function press(cdp: CdpClient, key: string, windowsVirtualKeyCode: number, code = key, modifiers = 0) {
  const event = { key, code, windowsVirtualKeyCode, modifiers };
  await cdp.send("Input.dispatchKeyEvent", { ...event, type: "rawKeyDown" });
  await cdp.send("Input.dispatchKeyEvent", { ...event, type: "keyUp" });
}

async function pointerClick(cdp: CdpClient, label: string, element: string, across = 0.5) {
  const locate = `(() => {
    const target = ${element};
    if (!target?.checkVisibility({ opacityProperty: true, visibilityProperty: true }) || target.disabled) {
      throw new Error("Missing, hidden or disabled: " + ${JSON.stringify(label)});
    }
    const { left, top, width, height } = target.getBoundingClientRect();
    const x = Math.floor(left + width * ${across}), y = Math.floor(top + height / 2);
    if (!target.contains(document.elementFromPoint(x, y))) throw new Error("Covered: " + ${JSON.stringify(label)});
    return { x, y };
  })()`;
  const point = await cdp.evalValue<{ x: number; y: number }>(locate);
  await cdp.send("Input.dispatchMouseEvent", { type: "mouseMoved", ...point });
  await cdp.evalValue(`(async () => {
    const { promise, resolve } = Promise.withResolvers();
    requestAnimationFrame(resolve);
    await promise;
    const hit = ${locate};
    if (hit.x !== ${point.x} || hit.y !== ${point.y}) {
      throw new Error(${JSON.stringify(label)} + " moved before press from (${point.x}, ${point.y}) to (" + hit.x + ", " + hit.y + ")");
    }
  })()`);
  const click = { ...point, button: "left", clickCount: 1 };
  await cdp.send("Input.dispatchMouseEvent", { type: "mousePressed", buttons: 1, ...click });
  await cdp.send("Input.dispatchMouseEvent", { type: "mouseReleased", buttons: 0, ...click });
}

async function clickHeaderButton(cdp: CdpClient, label: string, button: string) {
  const point = await cdp.evalValue<{ x: number; y: number }>(`(() => {
    const header = ${button}?.closest(".workbench-sidebar-header, .workbench-panel-header");
    if (!header) throw new Error("Missing header for ${label}");
    const { x, y, width, height } = header.getBoundingClientRect();
    return { x: x + width / 2, y: y + height / 2 };
  })()`);
  await cdp.send("Input.dispatchMouseEvent", { type: "mouseMoved", ...point });
  await cdp.waitForCondition(
    `${label} visible on header hover`,
    `${button}?.checkVisibility({ opacityProperty: true, visibilityProperty: true })`,
  );
  await pointerClick(cdp, label, button);
}

const status = `document.querySelector("footer")?.textContent`;
const keyX = `document.querySelector('button[aria-label="Key Location X"]:enabled')`;
const locationX = `document.querySelector('aside[aria-label="Properties"] input[aria-label="Location X"]')`;
const undo = `document.querySelector('[aria-label="Toolbar"] button[aria-label="Undo"]')`;
const redo = `document.querySelector('[aria-label="Toolbar"] button[aria-label="Redo"]')`;
const panel = `document.querySelector('[aria-label="Panel"]')`;
const cubeRow = `document.querySelector('[aria-label="Outliner"] [role="treeitem"]')`;

const timelineControl = (label: string, tag = "button") => `(() => {
  const controls = [...document.querySelectorAll('[aria-label="Panel"] ${tag}')].filter(control =>
    (control.getAttribute("aria-label") ?? control.textContent.trim()) === ${JSON.stringify(label)});
  if (controls.length > 1) throw new Error("Duplicate Timeline control: ${label}");
  return controls[0];
})()`;
const playhead = timelineControl("Timeline playhead", 'input[type="range"]');
const editKey = timelineControl("Edit key at playhead");
const deleteKey = timelineControl("Delete key at playhead");
const play = timelineControl("Play");
const graphSize = (tracks: number, clips: number) =>
  `${panel}?.querySelectorAll('button[aria-label="Mute Track"]').length === ${tracks} &&
   ${panel}?.querySelectorAll('button[aria-roledescription="clip"]').length === ${clips}`;

// Count playheads globally so a second timeline over the viewport also fails.
const dockedTimeline = `document.querySelectorAll('[aria-label="Timeline playhead"]').length === 1 &&
  !${playhead}?.closest(".workbench-editor-area") &&
  [${playhead}, ${play}].every(control => control?.matches(":enabled") && control.checkVisibility())`;
const keyedPanel = `${dockedTimeline} && ${graphSize(1, 1)} &&
  [${editKey}, ${deleteKey}].every(control => control?.matches(":enabled") && control.checkVisibility())`;
const keyedTimeline = `${keyedPanel} && ${keyX}?.ariaPressed === "true" &&
  ${status}?.includes("Key Property") && ${undo}?.disabled === false && ${redo}?.disabled`;

type Capture = (stage: StudioStage, desktopReady: string, panelReady?: string) => Promise<void>;

async function exerciseTimeline(cdp: CdpClient, studio: StudioObserver, capture: Capture) {
  const click = (label: string) => pointerClick(cdp, label, timelineControl(label));
  const expect = async (
    description: string,
    host: TimelineCheck,
    rendered: string,
    frame?: { stage: "key-edit" | "second-clip"; panelReady: string },
  ) => {
    const state = await studio.waitForTimeline(description, host);
    const ready = `${cubeRow}?.ariaSelected === "true" && ${locationX}?.checkVisibility() && ${rendered}`;
    await cdp.waitForCondition(description, ready);
    if (frame) await capture(frame.stage, ready, frame.panelReady);
    return state;
  };

  const field = timelineControl("Key value", "input");
  const editing = `${dockedTimeline} && ${graphSize(1, 1)} && ${playhead}.valueAsNumber === 0 &&
    ${panel}.querySelectorAll('button[aria-label^="Key at frame "][aria-pressed="true"]').length === 1 &&
    ${field}?.closest('[role="group"][aria-label$="Location X"]') && ${field}.checkVisibility() &&
    ${field}.value !== "" && Number(${field}.value) === 0 && !${editKey} && !${deleteKey} &&
    ${timelineControl("Key time", "input")}?.checkVisibility() &&
    ${timelineControl("Set keyframe interpolation", "select")}?.checkVisibility()`;
  await click("Edit key at playhead");
  const initial = await expect(
    "Edit key at playhead selects only the Location X key and opens its time, value and interpolation",
    (state, objects) => {
      const { selection } = state;
      const key = objects[selection?.primary ?? ""];
      return !state.playing && state.keyTimesFlicks.length === 1 && state.keyTimesFlicks[0] === state.timeFlicks &&
        selection?.objects.length === 1 && selection.objects[0] === key?.id &&
        key.type === "key" && key.properties.value === 0 &&
        objects[key.parent]?.properties.component === "translation.x";
    },
    `${editing} && ${locationX}.valueAsNumber === 0 && ${keyX}?.ariaPressed === "true"`,
    { stage: "key-edit", panelReady: editing },
  );
  const keyId = initial.selection!.primary;
  await pointerClick(cdp, "Key value", field);
  await press(cdp, "a", 65, "KeyA", 2);
  await cdp.send("Input.insertText", { text: "1.25" });
  await cdp.waitForCondition("typing 1.25 in the focused Key value field",
    `document.activeElement === ${field} && ${field}.value === "1.25"`);
  await press(cdp, "Enter", 13);
  await expect(
    "Enter commits Set Key Value to 1.25 and updates the cube's evaluated Location X",
    (_, objects) => objects[keyId]?.properties.value === 1.25,
    `${status}?.includes("Set Key Value") && ${locationX}.valueAsNumber === 1.25 && ${keyX}?.ariaPressed === "true"`,
  );
  await press(cdp, "Escape", 27);
  await expect(
    "Escape clears timeline selection and restores playhead actions without deselecting the cube",
    ({ selection }) => selection?.objects.length === 0 && selection.primary === "",
    `!${field} && ${keyedPanel}`,
  );
  const undoKey = async (action: string) => {
    await pointerClick(cdp, `Undo ${action}`, undo);
    await expect(
      `Undo ${action} restores the zero-valued Location X key at the playhead`,
      (state, objects) => state.keyTimesFlicks.length === 1 && state.keyTimesFlicks[0] === state.timeFlicks &&
        objects[keyId]?.properties.value === 0,
      `${keyedPanel} && ${keyX}?.ariaPressed === "true" && ${locationX}.valueAsNumber === 0 &&
       ${status}?.includes("Key Property") && ${redo}?.disabled === false`,
    );
  };
  await undoKey("Set Key Value");
  await click("Delete key at playhead");
  await expect(
    "Delete key at playhead removes the key, not its sequence or clip",
    (state, objects) => state.sequenceId === initial.sequenceId && !state.keyTimesFlicks.length && !objects[keyId],
    `${graphSize(1, 1)} && ${keyX}?.ariaPressed === "false" &&
     !${editKey}?.matches(":enabled") && !${deleteKey}?.matches(":enabled")`,
  );
  await undoKey("Delete key at playhead");

  for (const loop of [!initial.loop, initial.loop]) {
    await click("Loop playback");
    await expect(`Loop playback changes to ${loop}`, (state) => state.loop === loop,
      `${timelineControl("Loop playback")}?.ariaPressed === "${loop}"`);
  }
  await pointerClick(cdp, "Timeline playhead", playhead);
  const sought = await expect(
    "clicking the ruler midpoint seeks halfway through the sequence, away from the key",
    (state) => !state.playing && Math.abs((state.timeFlicks - state.startFlicks) / state.durationFlicks - 0.5) < 0.01,
    `${playhead}?.valueAsNumber > 0 && ${keyX}?.ariaPressed === "false" && !${deleteKey}?.matches(":enabled")`,
  );

  // The ruler and item drags both send pointer focus to the tracks. Re-pressing
  // after a keyboard gesture must clear the ring without blurring the surface.
  const rows = timelineControl("Timeline tracks", '[role="group"]');
  await press(cdp, "Escape", 27);
  const trackFocus = `document.activeElement === ${rows}`;
  const outline = "getComputedStyle(document.activeElement)";
  await cdp.waitForCondition("the keyboard shows focus on the Timeline tracks",
    `${trackFocus} && ${outline}.outlineStyle === "solid" && parseFloat(${outline}.outlineWidth) > 0`);
  await pointerClick(cdp, "Timeline playhead", playhead);
  // Chromium retains the default outline width even when the style suppresses painting.
  await cdp.waitForCondition("a pointer re-press retains track focus without the keyboard outline",
    `${trackFocus} && ${outline}.outlineStyle === "none"`);

  // Both tracks can have a "Clip 1". The new, shorter clip is on the top track at the playhead.
  const secondClip = `${dockedTimeline} && ${graphSize(2, 2)} && ${status}?.includes("Add Clip") &&
    ${playhead}.valueAsNumber > 0 && !${field} && (() => {
      const [added, original] = ${panel}.querySelectorAll('button[aria-roledescription="clip"]');
      const a = added.getBoundingClientRect(), b = original.getBoundingClientRect();
      const caption = ${timelineControl("Select animation target")};
      return caption?.checkVisibility() && caption.textContent.trim() === "Track 2 · Clip 1" &&
        caption.closest('[role="group"]')?.ariaLabel === "Clip: Track 2 · Clip 1" &&
        added.ariaPressed === "true" && original.ariaPressed === "false" &&
        added.checkVisibility() && original.checkVisibility() && a.top < b.top && a.left > b.left && a.width < b.width;
    })()`;
  const changeTracks = async (action: string, tracks: number, clips: number) => {
    if (action.startsWith("Undo ")) await pointerClick(cdp, action, undo);
    else await click(action);
    await expect(
      `${action}: ${tracks} track(s), ${clips} clip(s), original key intact${
        clips === 2 ? " and new clip selected from playhead to sequence end" : ""
      }`,
      (state, objects) => {
        const ids = objects[state.sequenceId]?.children;
        if (state.sequenceId !== initial.sequenceId || state.playing || state.timeFlicks !== sought.timeFlicks ||
          ids?.length !== tracks || objects[keyId]?.properties.value !== 0 ||
          objects[ids[0]]?.children.length !== 1) return false;
        if (tracks === 1) return true;
        const added = objects[ids[1]];
        if (added?.type !== "track" || added.children.length !== clips - 1) return false;
        if (clips === 1) return true;
        const clip = objects[added.children[0]];
        if (clip?.type !== "clip" || state.selection?.primary !== clip.id ||
          state.selection.objects.length !== 1 || state.selection.objects[0] !== clip.id) return false;
        const { start, duration } = clip.properties;
        return typeof start === "object" && "$type" in start && start.$type === "time" &&
          start.flicks === sought.timeFlicks && typeof duration === "object" && "$type" in duration &&
          duration.$type === "time" && duration.flicks === sought.startFlicks + sought.durationFlicks - sought.timeFlicks;
      },
      clips === 2 ? `${secondClip} && ${keyX}?.ariaPressed === "false"` : graphSize(tracks, clips),
      clips === 2 ? { stage: "second-clip", panelReady: secondClip } : undefined,
    );
  };
  await changeTracks("Add Track", 2, 1);
  await changeTracks("Add Clip", 2, 2);
  await changeTracks("Undo Add Clip", 2, 1);
  await changeTracks("Undo Add Track", 1, 1);

  await click("Play");
  await expect("Play advances Studio's clock and exposes Pause",
    (state) => state.playing && state.timeFlicks !== sought.timeFlicks,
    `${timelineControl("Pause")}?.checkVisibility() && !${play}`);
  await click("Pause");
  await expect("Pause stops Studio's clock and restores Play", (state) => !state.playing,
    `${play}?.checkVisibility() && !${timelineControl("Pause")}`);
  await click("First Frame");
  await expect("First Frame returns to the original editable key without changing history",
    (state) => !state.playing && state.timeFlicks === initial.timeFlicks && state.loop === initial.loop,
    `${playhead}?.valueAsNumber === 0 && ${keyedPanel} && ${keyX}?.ariaPressed === "true" &&
     ${status}?.includes("Key Property") && ${locationX}.valueAsNumber === 0`);
}

interface ViewportSize {
  width: number;
  height: number;
}

interface LiveComparison {
  output: string;
  width: number;
  height: number;
  exact: boolean;
}

function parseViewportSize(spec: string, flagName: string): ViewportSize {
  const trimmed = spec.trim();
  assert(/^[1-9]\d*x[1-9]\d*$/.test(trimmed), `Expected ${flagName} WIDTHxHEIGHT, got ${JSON.stringify(spec)}`);
  const [width, height] = trimmed.split("x").map(Number);
  return { width, height };
}

function parsePositiveInt(spec: string, flagName: string): number {
  const trimmed = spec.trim();
  assert(/^[1-9]\d*$/.test(trimmed), `Expected ${flagName} to be a positive integer, got ${JSON.stringify(spec)}`);
  return Number(trimmed);
}

function parseViewportSizes(options: {
  sizes?: string;
  size?: string;
  width?: string;
  height?: string;
}): ViewportSize[] {
  const { sizes, size, width, height } = options;
  if (sizes !== undefined) {
    assert(
      size === undefined && width === undefined && height === undefined,
      "Cannot combine --sizes with --size, --width, or --height",
    );
    const parts = sizes.split(",").map((part) => part.trim()).filter(Boolean);
    assert(
      parts.length > 0,
      `Expected non-empty comma-separated WIDTHxHEIGHT list for --sizes, got ${JSON.stringify(sizes)}`,
    );
    return parts.map((part) => parseViewportSize(part, "--sizes"));
  }
  if (size !== undefined) {
    assert(
      width === undefined && height === undefined,
      "Cannot combine --size with --width or --height",
    );
    return [parseViewportSize(size, "--size")];
  }
  return [{
    width: width !== undefined ? parsePositiveInt(width, "--width") : 1280,
    height: height !== undefined ? parsePositiveInt(height, "--height") : 800,
  }];
}

async function runSmoke(
  studioExecutable: string,
  staticDir: string,
  sizes: ViewportSize[],
  comparison?: LiveComparison,
) {
  assert(sizes.length > 0, "At least one viewport size is required");
  const desktopSize: ViewportSize = comparison
    ? { width: 1280, height: 800 }
    : sizes.reduce((best, candidate) =>
      candidate.width > best.width || (candidate.width === best.width && candidate.height > best.height)
        ? candidate
        : best
    );
  const maxSeconds = Math.max(45, sizes.length * 30);
  const fontPath = fileURLToPath(
    new URL(
      "../../examples/notes/resources/IBMPlexSans-Regular.ttf",
      import.meta.url,
    ),
  );
  const browserBin = await findBrowserBinary();
  const userDataDir = await Deno.makeTempDir({ prefix: "rmlui_studio_smoke_" });
  const captureDir = join(userDataDir, "native");

  const studioChild = new Deno.Command(studioExecutable, {
    args: [
      fontPath,
      "--offscreen",
      ...(comparison
        ? ["--system-frame", "--capture-dir", captureDir, "--size", `${comparison.width}x${comparison.height}`]
        : []),
      "--web-bridge",
      "0",
      "--print-port",
      "--web-static",
      staticDir,
      "--max-seconds",
      String(maxSeconds),
    ],
    stdout: "piped",
    stderr: "inherit",
    stdin: "piped",
  }).spawn();

  let studioExited = false;
  const studioStatus = studioChild.status.then((s) => {
    studioExited = true;
    return s;
  });

  let browserChild: Deno.ChildProcess | undefined;
  let browserExited = false;
  let browserStatus: Promise<Deno.CommandStatus> | undefined;
  let cdp: CdpClient | undefined;

  try {
    const port = await withTimeout(
      readReply(studioChild.stdout, "WEB_BRIDGE_PORT="),
      "Studio WEB_BRIDGE_PORT",
    );
    assert(/^\d+$/.test(port) && +port > 0 && +port <= 65_535, `Invalid Studio port: ${port}`);
    const url = `http://127.0.0.1:${port}/`;

    browserChild = new Deno.Command(browserBin, {
      args: [
        "--headless=new",
        "--remote-debugging-port=0",
        `--user-data-dir=${userDataDir}`,
        "--no-first-run",
        "--no-default-browser-check",
        "--disable-background-networking",
        "--force-color-profile=srgb",
        "--enable-webgl",
        "--ignore-gpu-blocklist",
        "--use-angle=swiftshader",
        "--enable-unsafe-swiftshader",
        `--window-size=${desktopSize.width},${desktopSize.height}`,
        url,
      ],
      stdout: "null",
      stderr: "null",
    }).spawn();
    browserStatus = browserChild.status.then((s) => {
      browserExited = true;
      return s;
    });

    cdp = await CdpClient.connect(userDataDir);
    const resize = (width: number, height: number) => cdp!.send("Emulation.setDeviceMetricsOverride", {
      width, height, deviceScaleFactor: 1, mobile: false,
    });
    await resize(desktopSize.width, desktopSize.height);
    const input = studioChild.stdin.getWriter();
    let frame = 0;
    const results: { name: string; changed: number; mae: number }[] = [];
    const capture: Capture = async (
      stage, desktopReady, panelReady = `!document.querySelector('[aria-label="Timeline playhead"]')`,
    ) => {
      if (!comparison) return;
      const { width, height, output } = comparison;
      // Clear focus on blank chrome, like the offscreen host, before resizing into a possible drawer layout.
      await pointerClick(cdp!, "Panel header", `${panel}?.querySelector(".workbench-panel-header")`);
      const resized = width !== desktopSize.width || height !== desktopSize.height;
      // CDP updates innerWidth before the resize event moves the sidebar, toolbar and timeline ruler.
      const desktop = resized ? await cdp!.evalValue<string>(surfaceBounds) : undefined;
      if (resized) await resize(width, height);
      const contentReady = `${viewportReady} && ${stage === "empty" ? "true" : cubeImage} && ${panelReady}`;
      results.push(...await captureStudioFrames(cdp!, stage, output, comparison, contentReady, async (theme) => {
        await input.write(new Uint8Array([theme.charCodeAt(0)]));
        const id = await withTimeout(readReply(studioChild.stdout, "STUDIO_FRAME="), `${theme}-${stage} desktop frame`);
        assert(id === String(++frame), `Unexpected Studio frame: ${id}, expected ${frame}`);
        return await Deno.readFile(join(captureDir, `frame-${frame}.png`));
      }));
      if (resized) {
        await resize(desktopSize.width, desktopSize.height);
        await waitForStudioSurface(
          cdp!,
          `desktop toolbar, viewport and Timeline bounds restored after ${stage} capture`,
          desktopSize,
          `${surfaceBounds} === ${JSON.stringify(desktop)} && ${viewportReady} && ${desktopReady}`,
        );
      }
    };

    const addCube = `Array.from(document.querySelectorAll('aside[aria-label="Outliner"] button:enabled'))
      .find((button) => button.textContent.trim() === "Add Cube")`;
    const viewportCanvas = `document.querySelector(".workbench-editor-group .workbench-editor-viewport canvas")`;
    const surfaceBounds = `JSON.stringify([
      ${undo}, ${viewportCanvas}, ${panel}, ${playhead}, ${panel}?.querySelector('button[aria-roledescription="clip"]')
    ].map(element => element?.getBoundingClientRect()))`;
    const viewportReady = `(() => {
      const canvas = ${viewportCanvas};
      if (!canvas?.checkVisibility()) return false;
      const gl = canvas.getContext("webgl2");
      const rect = canvas.getBoundingClientRect();
      return gl && !gl.isContextLost() && gl.drawingBufferWidth && gl.drawingBufferHeight &&
        Math.abs(gl.drawingBufferWidth - rect.width) < 1 && Math.abs(gl.drawingBufferHeight - rect.height) < 1;
    })()`;
    const cubeImage = `(() => {
      const canvas = ${viewportCanvas};
      const gl = canvas?.getContext("webgl2");
      if (!gl || gl.isContextLost() || !gl.drawingBufferWidth || !gl.drawingBufferHeight) return false;
      const row = new Uint32Array(gl.drawingBufferWidth);
      gl.readPixels(0, gl.drawingBufferHeight >> 1, row.length, 1, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(row.buffer));
      const foreground = (pixel) => pixel !== row[0];
      const left = row.findIndex(foreground);
      return left >= 0 && { left, right: row.findLastIndex(foreground), center: row[row.length >> 1] };
    })()`;
    const singleViewport = (modified: boolean) => `(() => {
      const tabs = document.querySelectorAll(".workbench-editor-tab-label");
      const caption = document.querySelector(".workbench-command-center-label")?.textContent.trim();
      return tabs.length === 1 && tabs[0].ariaSelected === "true" &&
        tabs[0].checkVisibility() && tabs[0].ariaLabel === "Viewport" &&
        /\\bmodified\\b/i.test(tabs[0].ariaDescription || "") === ${modified} &&
        Boolean(tabs[0].querySelector(".workbench-editor-modified")?.checkVisibility()) === ${modified} &&
        caption === "${modified ? "• Untitled" : "Untitled"}" &&
        document.querySelectorAll(".workbench-editor-group").length === 1 &&
        document.querySelectorAll(".workbench-editor-viewport canvas").length === 1 &&
        ${viewportCanvas}?.checkVisibility();
    })()`;
    const propertyInputs = `document.querySelectorAll('aside[aria-label="Properties"] input[type="number"]')`;

    await cdp.waitForCondition(
      "Studio workbench shell, WebGL canvas, and status bar",
      `(() => {
        if (!document.body) return false;
        const text = document.body.innerText;
        const canvas = ${viewportCanvas};
        return (document.title.includes("Studio") || text.includes("Studio")) &&
          canvas?.checkVisibility() &&
          canvas.width > 0 &&
          canvas.height > 0 &&
          canvas.getContext("webgl2")?.isContextLost() === false &&
          ${status}?.includes("No changes") &&
          !text.includes("Connect a Python script") &&
          ${addCube}?.checkVisibility() &&
          ${undo}?.disabled && ${redo}?.disabled;
      })()`,
    ).catch(async (err) => {
      const state = await cdp!.evalValue(`JSON.stringify({
        title: document.title,
        canvas: (() => { const c = ${viewportCanvas}; return c ? [c.width, c.height] : null; })(),
        status: ${status} || null,
        addCube: Boolean(${addCube}),
        undoDisabled: ${undo}?.disabled,
        redoDisabled: ${redo}?.disabled,
        textHead: (document.body?.innerText || "").slice(0, 300),
      })`).catch(() => "unavailable");
      throw new Error(`${err instanceof Error ? err.message : String(err)} [DOM: ${state}]`);
    });

    await cdp.waitForCondition("one clean Viewport tab and one mounted canvas", singleViewport(false));
    const outliner = await cdp.evalValue<string>(
      `document.querySelector('aside[aria-label="Outliner"]').innerText`,
    );
    assert(
      outliner.match(/\boutliner\b/gi)?.length === 1 &&
        outliner.search(/\boutliner\b/i) < outliner.indexOf("No objects yet."),
      `Expected one Outliner heading above "No objects yet.", got: ${JSON.stringify(outliner)}`,
    );
    await capture("empty", `${addCube}?.checkVisibility()`);
    await pointerClick(cdp, "Add Cube", addCube);
    await cdp.waitForCondition(
      "Outliner row and updated status bar after Add Cube",
      `${cubeRow} && ${status}?.includes("Add Cube")`,
    );

    await pointerClick(cdp, "Outliner cube", cubeRow);
    const selectedProperties = `${propertyInputs}.length >= 3 && ${keyX}?.ariaPressed === "false"`;
    await cdp.waitForCondition(
      "Properties inputs and Key Location X for selected cube",
      `${selectedProperties} && ${cubeRow}?.ariaSelected === "true" && ${singleViewport(true)}`,
    );
    await cdp.waitForCondition("the selected cube is rendered in WebGL", cubeImage);
    using studio = watchStudioCube(port);
    const tab = (title: string) =>
      `document.querySelector('[aria-label="Secondary Side Bar"] [role="tab"][aria-label="${title}"]')`;
    const emptyStatus = (region: string, text: string) => `(() => {
      const status = document.querySelector('${region} [role="status"]');
      return status?.checkVisibility() && status.textContent.trim() === ${JSON.stringify(text)};
    })()`;
    const timelineEmpty = emptyStatus('[aria-label="Panel"] .workbench-timeline-panel', "No sequence yet.");
    const content = {
      selected: `${selectedProperties} && ${keyX}?.checkVisibility()`,
      controls: emptyStatus('aside[aria-label="Controls"]', "No controls in this document."),
      unselected: `${propertyInputs}.length === 0 && !${keyX} && ${
        emptyStatus('aside[aria-label="Properties"]', "Select an object to edit its properties.")
      }`,
      keyed: `${propertyInputs}.length >= 3 && ${keyX}?.checkVisibility()`,
    };
    // The Outliner can show the selection one paint before WebGL updates its tint.
    const image = await cdp.evalValue<{ left: number; right: number; center: number }>(`(async () => {
      const { promise, resolve } = Promise.withResolvers();
      requestAnimationFrame(() => requestAnimationFrame(resolve));
      await promise;
      return ${cubeImage};
    })()`);
    const waitForStage = async (stage: CubeStage) => {
      await studio.waitFor(stage);
      const active = tab(stage === "controls" ? "Controls" : "Properties");
      const selected = stage !== "unselected";
      const timeline = stage === "keyed" ? keyedTimeline :
        `${timelineEmpty} && !document.querySelector('[aria-label="Timeline playhead"]') && ${status}?.includes("Add Cube")`;
      // A stationary click changes the cube's tint, not its silhouette or the camera.
      const ready = `${active}?.ariaSelected === "true" && ${active}.checkVisibility() &&
        ${cubeRow}?.ariaSelected === "${selected}" && ${content[stage]} && ${timeline} && ${singleViewport(true)} &&
        (() => {
          const scene = ${cubeImage};
          return scene && scene.left === ${image.left} && scene.right === ${image.right} &&
            (scene.center === ${image.center}) === ${selected};
        })()`;
      await cdp!.waitForCondition(`${stage} cube, active sidebar and ${
        stage === "keyed" ? "one editable Timeline with Play, Edit and Delete at playhead" : "empty Timeline"
      }`, ready);
      return ready;
    };
    await capture("selected", await waitForStage("selected"));
    if (comparison) {
      await pointerClick(cdp, "Controls tab", tab("Controls"));
      await capture("controls", await waitForStage("controls"));
      await pointerClick(cdp, "Properties tab", tab("Properties"));
      await waitForStage("selected");
      await pointerClick(cdp, "empty viewport space", viewportCanvas, 0.1);
      await capture("unselected", await waitForStage("unselected"));
      await pointerClick(cdp, "Outliner cube", cubeRow);
      await waitForStage("selected");
    }

    const keys = await cdp.evalValue<{ top: number; bottom: number; left: number; right: number }[]>(`["X", "Y", "Z"].map(axis => {
      const button = document.querySelector('aside[aria-label="Properties"] button[aria-label="Key Location ' + axis + '"]:enabled');
      if (!button?.checkVisibility({ opacityProperty: true, visibilityProperty: true })) {
        throw new Error("Missing or hidden Key Location " + axis);
      }
      const { top, bottom, left, right } = button.getBoundingClientRect();
      if (left < 0 || top < 0 || right > innerWidth || bottom > innerHeight ||
          !button.contains(document.elementFromPoint((left + right) / 2, (top + bottom) / 2))) {
        throw new Error("Key Location " + axis + " is off-screen or covered");
      }
      return { top, bottom, left, right };
    })`);
    const oneRow = keys.every(({ top }) => Math.abs(top - keys[0].top) < 1) &&
      keys[0].right <= keys[1].left && keys[1].right <= keys[2].left;
    const oneColumn = keys.every(({ left }) => Math.abs(left - keys[0].left) < 1) &&
      keys[0].bottom <= keys[1].top && keys[1].bottom <= keys[2].top;
    assert(
      oneRow || oneColumn,
      `Expected Key Location X/Y/Z in one non-overlapping row or column: ${JSON.stringify(keys)}`,
    );

    await pointerClick(cdp, "Key Location X", keyX);
    await capture("keyed", await waitForStage("keyed"), keyedPanel);
    const bottomHeight = await cdp.evalValue<number>(`${panel}.getBoundingClientRect().height`);

    await clickHeaderButton(
      cdp,
      "Close Panel",
      `document.querySelector('[aria-label="Panel"] button[aria-label="Close Panel"]')`,
    );
    const closedPanel = `!document.querySelector('[aria-label="Panel"], [aria-label="Timeline playhead"]') &&
      ${keyX}?.ariaPressed === "true"`;
    await cdp.waitForCondition(
      "closing Panel removes the timeline without losing the keyed selection",
      closedPanel,
    );
    await pointerClick(cdp, "Toggle Panel", `document.querySelector('button[aria-label="Toggle Panel"]')`);
    await cdp.waitForCondition(
      "Toggle Panel restores the timeline and its key editing controls",
      keyedTimeline,
    );

    await press(cdp, "j", 74, "KeyJ", 2);
    await cdp.waitForCondition("Ctrl+J closes Panel and retains keyed Location X", closedPanel);
    await press(cdp, "F1", 112);
    await cdp.waitForCondition(
      "F1 focuses the unfiltered Command Palette below the visible title bar",
      `(() => {
        const title = document.querySelector(".workbench-titlebar");
        const picker = document.querySelector(".workbench-quick-pick");
        return title?.checkVisibility() && picker?.checkVisibility() &&
          picker.getBoundingClientRect().top >= title.getBoundingClientRect().bottom &&
          document.activeElement.matches('input[role="combobox"][aria-label="Type a command"]') &&
          document.activeElement.value === ">" &&
          document.activeElement.selectionStart === 1 && document.activeElement.selectionEnd === 1;
      })()`,
    );
    for (const text of ["Open View...", "Timeline"]) {
      await cdp.send("Input.insertText", { text });
      await cdp.waitForCondition(
        `keyboard selection of ${text}`,
        `document.querySelector('.workbench-quick-pick-row[aria-selected="true"] .workbench-quick-pick-label')
          ?.textContent.trim().endsWith(${JSON.stringify(text)})`,
      );
      await press(cdp, "Enter", 13);
      if (text === "Open View...") {
        await cdp.waitForCondition(
          "Open View focuses the view search",
          `document.activeElement.matches('input[role="combobox"][aria-label="Search views"]')`,
        );
      }
    }
    await cdp.waitForCondition("Open View restores the keyed Timeline in Panel", keyedTimeline);
    assert(await cdp.evalValue(singleViewport(true)), "Open View changed or duplicated the modified Viewport editor");
    assert(
      await cdp.evalValue(`!document.querySelector('[role="dialog"], [role="menu"], [role="alertdialog"]')`),
      "Open View left a popup over the Timeline",
    );
    const { targetInfos } = await cdp.send<{ targetInfos: { type: string }[] }>("Target.getTargets");
    assert(targetInfos.filter((t) => t.type === "page").length === 1, "Open View spawned a browser popup");

    // The first key creates the sequence in the same native undo step.
    await pointerClick(cdp, "Undo", undo);
    await studio.waitFor("selected");
    await cdp.waitForCondition(
      "toolbar Undo removes the sequence but keeps the cube selected",
      `${status}?.includes("Add Cube") && ${keyX}?.ariaPressed === "false" &&
       !document.querySelector('[aria-label="Timeline playhead"]') &&
       ${redo}?.disabled === false`,
    );
    await pointerClick(cdp, "Redo", redo);
    await studio.waitFor("keyed");
    await cdp.waitForCondition(
      "toolbar Redo restores the keyed cube and docked timeline",
      keyedTimeline,
    );

    // Switch SecondarySideBar tab to Controls, verify inspector.controls renders, then switch back to Properties.
    await pointerClick(cdp, "Controls tab", tab("Controls"));
    await cdp.waitForCondition(
      "SecondarySideBar Controls tab active and inspector.controls mounted",
      `document.querySelector("[aria-label='Secondary Side Bar'] [role='tab'][aria-selected='true']")?.textContent?.trim() === "Controls" &&
       Boolean(document.querySelector("[data-testid='document-gui-empty'], [data-testid='document-gui-panel']"))`,
    );
    await pointerClick(cdp, "Properties tab", tab("Properties"));
    await cdp.waitForCondition(
      "SecondarySideBar Properties tab restored",
      `${propertyInputs}.length >= 3 && ${keyX}?.ariaPressed === "true"`,
    );

    const secondaryToggle = `document.querySelector(
      '[aria-label="Layout"] button[aria-label="Toggle Secondary Side Bar"]:enabled'
    )`;
    await clickHeaderButton(
      cdp,
      "Close Secondary Side Bar",
      `document.querySelector('aside[aria-label="Properties"] button[aria-label="Close Secondary Side Bar"]')`,
    );
    await cdp.waitForCondition(
      "Properties collapsed and title bar toggle released",
      `${propertyInputs}.length === 0 && ${secondaryToggle}?.checkVisibility() &&
       ${secondaryToggle}.ariaPressed === "false"`,
    );
    await pointerClick(cdp, "Toggle Secondary Side Bar", secondaryToggle);
    await cdp.waitForCondition(
      "title bar toggle pressed and keyed Properties restored",
      `${secondaryToggle}?.checkVisibility() && ${secondaryToggle}.ariaPressed === "true" &&
       ${propertyInputs}.length >= 3 && ${keyX}?.checkVisibility() &&
       ${keyX}.ariaPressed === "true"`,
    );

    const maximize = `${panel}?.querySelector('button[aria-label="Maximize Panel"]')`;
    const restore = `${panel}?.querySelector('button[aria-label="Restore Panel"]')`;
    for (const position of ["Right", "Bottom"]) {
      await pointerClick(
        cdp, "View",
        `Array.from(document.querySelectorAll("header button[aria-expanded]"))
          .find((button) => button.textContent.trim() === "View")`,
      );
      await pointerClick(
        cdp, `Move Panel ${position}`,
        `Array.from(document.querySelectorAll('[aria-label="View"] button'))
          .find((button) => button.textContent.trim() === "Move Panel ${position}")`,
      );
      const side = position === "Right";
      const size = `${panel}.getBoundingClientRect().${side ? "width" : "height"}`;
      await cdp.waitForCondition(
        `Panel docked at ${position} beside the viewport`,
        `${panel}?.getBoundingClientRect().${side ? "left" : "top"} >=
         ${viewportCanvas}?.getBoundingClientRect().${side ? "right" : "bottom"}`,
      );
      const originalSize = await cdp.evalValue<number>(size);
      await clickHeaderButton(cdp, `Maximize ${position} Panel`, maximize);
      await cdp.waitForCondition(
        `${position} Panel enlarged`,
        `${restore}?.checkVisibility() && ${size} > ${originalSize}`,
      );
      await clickHeaderButton(cdp, `Restore ${position} Panel`, restore);
      await cdp.waitForCondition(
        `${position} Panel restored with editable timeline`,
        `${maximize}?.checkVisibility() && ${size} === ${originalSize} && ${keyedTimeline}`,
      );
    }

    await cdp.waitForCondition(
      "original bottom Timeline height, selected cube, Properties and modified Viewport after docking",
      `${panel}?.getBoundingClientRect().height === ${bottomHeight} && ${tab("Properties")}?.ariaSelected === "true" &&
       ${cubeRow}?.ariaSelected === "true" && ${singleViewport(true)} && ${keyedTimeline}`,
    );
    await exerciseTimeline(cdp, studio, capture);
    if (comparison) {
      const { width, height, output } = comparison;
      await Deno.writeTextFile(join(output, "report.json"), JSON.stringify({ width, height, results }, null, 2) + "\n");
    } else {
      // Reuse the single Studio server and Chromium CDP session across every requested viewport size.
      const loopButton = timelineControl("Loop playback");
      for (const size of sizes) {
        const label = `${size.width}x${size.height}`;
        const isCurrentSize = await cdp.evalValue<boolean>(
          `innerWidth === ${size.width} && innerHeight === ${size.height}`,
        );
        if (!isCurrentSize) {
          // Clear focus before resizing into a possible responsive drawer layout.
          await cdp.evalValue(`if (document.activeElement instanceof HTMLElement) document.activeElement.blur()`);
          await resize(size.width, size.height);
        }
        const structuralReady = `(() => {
          const title = document.querySelector(".workbench-titlebar");
          const footer = document.querySelector("footer");
          const titleRect = title?.getBoundingClientRect();
          const footerRect = footer?.getBoundingClientRect();
          return Boolean(
            ${viewportReady} &&
            ${cubeImage} &&
            ${singleViewport(true)} &&
            ${keyedPanel} &&
            ${status}?.includes("Key Property") &&
            title?.checkVisibility() && titleRect && titleRect.left >= -1 && titleRect.right <= innerWidth + 1 &&
            footer?.checkVisibility() && footerRect && footerRect.bottom <= innerHeight + 1 &&
            document.documentElement.scrollWidth <= innerWidth + 1 &&
            !document.querySelector('[role="dialog"], [role="menu"], [role="alertdialog"]')
          );
        })()`;
        await waitForStudioSurface(
          cdp,
          `structural, DOM, ARIA, and WebGL invariants at ${label}`,
          size,
          structuralReady,
        );
        const { targetInfos: pageTargets } = await cdp.send<{ targetInfos: { type: string }[] }>("Target.getTargets");
        assert(
          pageTargets.filter((t) => t.type === "page").length === 1,
          `Expected a single browser page target at ${label}`,
        );
        // Verify live browser <-> Studio protocol round-trip at this viewport without altering undo history.
        const wasLoop = await cdp.evalValue<boolean>(`${loopButton}?.ariaPressed === "true"`);
        for (const nextLoop of [!wasLoop, wasLoop]) {
          await pointerClick(cdp, `Loop playback (${label})`, loopButton);
          await studio.waitForTimeline(
            `Loop playback changes to ${nextLoop} at ${label}`,
            (state) => state.loop === nextLoop,
          );
          await cdp.waitForCondition(
            `Loop playback aria-pressed="${nextLoop}" at ${label}`,
            `${loopButton}?.ariaPressed === "${nextLoop}"`,
          );
        }
        console.log(`Verified ${label} (DOM, ARIA, WebGL, protocol).`);
      }
    }

    assert(
      cdp.exceptions.length === 0,
      `Uncaught browser exceptions: ${cdp.exceptions.join(" | ")}`,
    );

    cdp.close();
    await input.close();
    const result = await withTimeout(studioStatus, "Studio clean exit");
    assert(result.code === 0, `Studio exited with code ${result.code}`);
    if (comparison?.exact) {
      const mismatches = results.filter(({ changed }) => changed !== 0);
      assert(!mismatches.length, `Non-identical RGB frames: ${mismatches.map(({ name }) => name).join(", ")}`);
    }
  } finally {
    cdp?.close();
    if (browserChild && !browserExited) {
      try {
        browserChild.kill("SIGTERM");
      } catch {
        // Ignore if already exited.
      }
      await browserStatus?.catch(() => {});
    }
    if (!studioExited) {
      try {
        studioChild.kill("SIGKILL");
      } catch {
        // Ignore if already exited.
      }
      await studioStatus.catch(() => {});
    }
    await Deno.remove(userDataDir, { recursive: true }).catch(() => {});
  }
}

if (import.meta.main) {
  try {
    const defaultBin = fileURLToPath(
      new URL(
        `../../build-dawn/Release/rmlui_visual_studio${
          Deno.build.os === "windows" ? ".exe" : ""
        }`,
        import.meta.url,
      ),
    );
    const { values, positionals } = parseArgs({
      args: Deno.args,
      allowPositionals: true,
      options: {
        compare: { type: "boolean" },
        exact: { type: "boolean" },
        static: { type: "string" },
        output: { type: "string" },
        size: { type: "string" },
        sizes: { type: "string" },
        width: { type: "string" },
        height: { type: "string" },
        help: { type: "boolean" },
      },
    });
    const usage = "verifyStudioBrowserSmoke.ts [studio-exe] [--static dir] " +
      "[--sizes WIDTHxHEIGHT,... | --size WIDTHxHEIGHT | --width N --height N] " +
      "[--compare [--output dir] [--exact]]";
    if (values.help) {
      console.log(usage);
      console.log("Default mode runs single-session structural, DOM, ARIA, WebGL, and protocol checks across all");
      console.log("requested viewport sizes (reusing one Studio server and one Chromium CDP session).");
      console.log("Pass --compare to opt into live native-vs-web RGB pixel comparison for a single viewport size.");
      console.log("Compare seven states in dark and light at 1280x800 or --size: empty, selected (Properties),");
      console.log("controls (selected cube in Controls), unselected (empty Properties), keyed (Key Location X),");
      console.log("key-edit (Location X key selected for editing), and second-clip (new clip selected on a second track).");
      console.log("--compare writes full PNGs, RGB heatmaps and report.json. --exact fails on any differing pixel.");
      Deno.exit(0);
    }
    assert(positionals.length <= 1, usage);
    const staticDir = values.static ? resolve(values.static) : fileURLToPath(new URL("../build", import.meta.url));
    const sizes = parseViewportSizes({
      sizes: values.sizes,
      size: values.size,
      width: values.width,
      height: values.height,
    });
    let comparison: LiveComparison | undefined;
    if (values.compare) {
      assert(
        sizes.length === 1,
        "--compare requires a single viewport size (use --size, --width/--height, or one entry in --sizes)",
      );
      const { width, height } = sizes[0];
      const output = values.output ? resolve(values.output) :
        fileURLToPath(new URL("../../build-dawn/render-gallery/studio-live", import.meta.url));
      await Deno.mkdir(output, { recursive: true });
      comparison = { output, width, height, exact: !!values.exact };
      console.log(`Live Studio ${width}x${height} RGB comparisons (native, web, diff): ${output}`);
      if (!comparison.exact) console.log("Reporting all differences; use --exact to require identical RGB.");
    } else {
      assert(!values.exact && !values.output, "--exact and --output require --compare");
    }
    await runSmoke(positionals[0] ?? defaultBin, staticDir, sizes, comparison);
    const sizeLabel = sizes.map(({ width, height }) => `${width}x${height}`).join(", ");
    console.log(
      `Real browser Studio smoke test passed across [${sizeLabel}] (Viewport, WebGL, Outliner, Properties, Status Bar, docked Timeline, key edits, tracks, clips, playback, Open View, Undo/Redo, ARIA, protocol).`,
    );
  } catch (error) {
    console.error("Studio browser smoke test failed:", error);
    Deno.exit(1);
  }
}
