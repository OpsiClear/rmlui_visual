import { deepStrictEqual } from "node:assert/strict";
import { join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { build } from "vite";
import solid from "vite-plugin-solid";
import cases from "../../tests/parity/interaction_views.json" with { type: "json" };
import { withChromium } from "./chromium.ts";
import { findBrowserBinary } from "./findBrowserBinary.ts";
import { nativeCapture } from "./interactionCapture.ts";

const native = await nativeCapture("interaction_view_test");
const browser = await findBrowserBinary();
const dir = await Deno.makeTempDir({ prefix: "rvis-interactions-" });
try {
  await build({
    configFile: false,
    plugins: [solid()],
    logLevel: "error",
    publicDir: false,
    build: {
      outDir: dir,
      target: "esnext",
      lib: {
        entry: fileURLToPath(new URL("./interactionViews.tsx", import.meta.url)),
        name: "interactionViews",
        formats: ["iife"],
        fileName: () => "views.js",
      },
    },
  });
  const page = join(dir, "index.html");
  await Deno.writeTextFile(page, `<!doctype html><meta charset="utf-8">
    <link rel="stylesheet" href="style.css">
    <body><script src="views.js"></script></body>`);
  await withChromium(browser, join(dir, "profile"), [
    "--disable-gpu",
    "--window-size=1200,900",
    pathToFileURL(page).href,
  ], async (cdp) => {
    await cdp.waitForCondition(
      "interaction fixtures",
      'typeof interactionViews === "object" && document.readyState === "complete"',
    );
    const graph = await cdp.evalValue("interactionViews.graph()");
    deepStrictEqual(graph, native.graph);
    const collection = await cdp.evalValue("interactionViews.collection()");
    deepStrictEqual(collection, native.collection);
    for (const tree of [false, true]) {
      deepStrictEqual(await cdp.evalValue(`interactionViews.marks(${tree})`), cases.marks.expected);
    }
    // Chromium advances its own performance clock and timer queue without a wall-clock sleep.
    await cdp.send("Emulation.setVirtualTimePolicy", { policy: "advance" });
    const dialog = await cdp.evalValue("interactionViews.dialog()");
    deepStrictEqual(dialog, native.dialog);
    if (cdp.exceptions.length) throw new Error(cdp.exceptions.join("\n"));
  });
  console.log("Graph drags, collection gestures and modal retry parity passed");
} finally {
  // Chromium can hold its profile for a while, and an error here would replace the check's own.
  await Deno.remove(dir, { recursive: true }).catch(() => {});
}
