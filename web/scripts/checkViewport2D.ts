import { fileURLToPath } from "node:url";
import { build } from "vite";
import { withChromium } from "./chromium.ts";
import { findBrowserBinary } from "./findBrowserBinary.ts";

const browser = await findBrowserBinary();
const result = await build({
  configFile: false,
  publicDir: false,
  logLevel: "error",
  build: {
    write: false,
    target: "esnext",
    lib: {
      entry: fileURLToPath(new URL("./viewport2dCoverage.ts", import.meta.url)),
      name: "Viewport2DCoverage",
      formats: ["iife"],
    },
  },
});
const bundle = Array.isArray(result) ? result[0] : result;
if (!bundle || !("output" in bundle)) throw new Error("Missing viewport bundle");
const script = bundle.output.find((file) => file.type === "chunk" && file.isEntry);
if (script?.type !== "chunk") throw new Error("Missing viewport entry script");

const profile = await Deno.makeTempDir({ prefix: "rvis-viewport-" });
try {
  await withChromium(browser, profile, [
    "--enable-webgl",
    "--ignore-gpu-blocklist",
    "--use-angle=swiftshader",
    "--enable-unsafe-swiftshader",
    "about:blank",
  ], async (cdp) => {
    const frames = await cdp.evalValue<number>(
      `${script.code}\nViewport2DCoverage.runCoverage()`,
    );
    if (cdp.exceptions.length) throw new Error(cdp.exceptions.join("\n"));
    console.log(`WebGL2 progressive coverage passed (${frames} frames)`);
  });
} finally {
  await Deno.remove(profile, { recursive: true });
}
