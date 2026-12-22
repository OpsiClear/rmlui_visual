import { Buffer } from "node:buffer";
import { join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { build } from "vite";
import solid from "vite-plugin-solid";
import { findBrowserBinary } from "./findBrowserBinary.ts";
import { type CdpClient, withChromium } from "./chromium.ts";

const baselines = new URL("../../tests/parity/screenshots/", import.meta.url);
const diffs = new URL("../build/workbench-diffs/", import.meta.url);
const nativeCapture = Deno.env.get("RMLUI_VISUAL_NATIVE_PNG");
const exportImages = Deno.env.get("RMLUI_VISUAL_SCREENSHOTS") === "1";
const graphOnly = Deno.args.includes("--node-graph");

async function command(
  cdp: CdpClient,
  method: string,
  params: Record<string, unknown>,
) {
  switch (method) {
    case "Input.dispatchMouseEvent":
    case "Input.dispatchKeyEvent":
    case "Emulation.setDeviceMetricsOverride":
    case "Emulation.setEmulatedMedia":
    case "Accessibility.getFullAXTree":
    case "Page.captureScreenshot":
      return await cdp.send(method, params);
    case "baseline": {
      const path = params.renderer === "native"
        ? nativeCapture ?? fileURLToPath(new URL("native.png", baselines))
        : fileURLToPath(new URL("web.png", baselines));
      let png: string | null = null;
      try {
        png = Buffer.from(await Deno.readFile(path)).toString("base64");
      } catch (error) {
        if (!(error instanceof Deno.errors.NotFound)) throw error;
      }
      return { path, png, exportImages };
    }
    case "saveDiff": {
      if (params.report) console.log(params.report);
      if (params["web.actual"]) {
        await Deno.mkdir(diffs, { recursive: true });
        for (const name of ["web.actual", "web.diff", "web-vs-native.diff"]) {
          const png = params[name];
          if (typeof png === "string") {
            await Deno.writeFile(new URL(`${name}.png`, diffs), Buffer.from(png, "base64"));
          }
        }
      }
      return fileURLToPath(diffs);
    }
    default:
      throw new Error(`Unexpected workbench driver command: ${method}`);
  }
}

// A CDP binding accepts strings but cannot return a value. Reply in the
// originating context so a check can await real input and the resulting DOM.
async function answer(cdp: CdpClient, payload: string, contextId: number) {
  const { id, method, params } = JSON.parse(payload);
  let response;
  try {
    response = { result: await command(cdp, method, params) };
  } catch (error) {
    response = { error: String(error) };
  }
  const event = JSON.stringify(`workbench-response-${id}`);
  await cdp.send("Runtime.evaluate", {
    contextId,
    expression: `dispatchEvent(new CustomEvent(${event}, ${
      JSON.stringify({ detail: response })
    }))`,
  });
}

async function run(cdp: CdpClient) {
  cdp.onBinding = (payload, contextId) => {
    answer(cdp, payload, contextId).catch((error) => {
      cdp.exceptions.push(String(error));
    });
  };
  await cdp.waitForCondition(
    "workbench UI bundle",
    `typeof runContract === "function" && document.readyState === "complete"`,
  );
  await cdp.send("Emulation.setDeviceMetricsOverride", {
    width: 1280,
    height: 800,
    deviceScaleFactor: 1,
    mobile: false,
  });
  await cdp.send("Accessibility.enable");
  await cdp.send("Runtime.addBinding", { name: "workbenchDriver" });
  await cdp.evalValue(
    `Promise.all(Array.from(document.fonts, face => face.load())).then(runContract)`,
  );
  const result = "document.documentElement.dataset.uiResult";
  try {
    await cdp.waitForCondition("workbench UI result", result, 180_000);
  } catch (error) {
    const failure = await cdp.evalValue<string>(result);
    if (!failure || failure === "ok") throw error;
    throw new Error(decodeURIComponent(failure), { cause: error });
  }
  const status = await cdp.evalValue<string>(result);
  if (status !== "ok") throw new Error(decodeURIComponent(status));
}

const browser = await findBrowserBinary();
const result = await build({
  configFile: false,
  plugins: [solid()],
  logLevel: "error",
  // Treat absolute font URLs as library assets so Vite inlines them offline.
  root: fileURLToPath(new URL("../public/", import.meta.url)),
  publicDir: false,
  build: {
    write: false,
    target: "esnext",
    lib: {
      entry: fileURLToPath(
        new URL("./workbenchUiContract.tsx", import.meta.url),
      ),
      name: "WorkbenchUiContract",
      formats: ["iife"],
    },
  },
});
const bundle = Array.isArray(result) ? result[0] : result;
if (!bundle || !("output" in bundle)) {
  throw new Error("Missing workbench UI bundle");
}
const script = bundle.output.find((file) =>
  file.type === "chunk" && file.isEntry
);
const css = bundle.output.find((file) => file.fileName.endsWith(".css"));
if (script?.type !== "chunk" || css?.type !== "asset") {
  throw new Error("Expected workbench UI entry script and stylesheet");
}

const dir = await Deno.makeTempDir({ prefix: "rvis-ui-" });
try {
  const html = join(dir, "index.html");
  const stylesheet = join(dir, "contract.css");
  await Promise.all([
    Deno.writeTextFile(
      html,
      `<!doctype html><html lang="en"><meta charset="utf-8">
      <link rel="stylesheet" href="contract.css">
      <body><div id="root"></div><script>function runContract() {
        ${script.code.replaceAll(/<\/script/gi, "<\\/script")}
      }</script></body></html>`,
    ),
    typeof css.source === "string"
      ? Deno.writeTextFile(stylesheet, css.source)
      : Deno.writeFile(stylesheet, css.source),
  ]);
  await withChromium(browser, join(dir, "profile"), [
    "--font-render-hinting=none",
    "--disable-lcd-text",
    "--disable-gpu",
    pathToFileURL(html).href + (graphOnly ? "#node-graph" : ""),
  ], run);
  console.log(graphOnly ? "Chromium node graph interactions passed" : "Chromium workbench UI parity passed");
} finally {
  // Chromium can hold its profile for a moment. That must not replace the check's own error.
  await Deno.remove(dir, { recursive: true }).catch(() => {});
}
