import { BrowserErrorCaptureEnum, Window } from "npm:happy-dom@20.8.9";
import { build } from "vite";
import solid from "vite-plugin-solid";
import { pathToFileURL } from "node:url";

// Build the view tests with the same JSX transform as the app, targeting the DOM.
const result = await build({
  configFile: false,
  plugins: [solid()],
  logLevel: "error",
  build: {
    write: false,
    minify: false,
    target: "esnext",
    rollupOptions: {
      external: ["node:assert"],
      output: { inlineDynamicImports: true },
    },
    lib: {
      entry: "scripts/workbenchViewChecks.ts",
      formats: ["es"],
    },
  },
});
const bundleOutput = Array.isArray(result) ? result[0] : result;
if (!bundleOutput || !("output" in bundleOutput)) {
  throw new Error("Missing view test bundle");
}
const chunk = bundleOutput.output.find((asset) =>
  asset.type === "chunk" && asset.isEntry
);
if (!chunk || chunk.type !== "chunk") {
  throw new Error("Missing view test entry");
}

// Let event-handler exceptions fail the test instead of disappearing into a window error event.
const browser = new Window({
  url: "https://workbench.test/",
  settings: { errorCapture: BrowserErrorCaptureEnum.disabled },
});
const globals = {
  window: browser,
  location: browser.location,
  localStorage: browser.localStorage,
  document: browser.document,
  navigator: browser.navigator,
  getComputedStyle: browser.getComputedStyle.bind(browser),
  requestAnimationFrame: browser.requestAnimationFrame.bind(browser),
  cancelAnimationFrame: browser.cancelAnimationFrame.bind(browser),
  HTMLElement: browser.HTMLElement,
  HTMLHeadElement: browser.HTMLHeadElement,
  HTMLButtonElement: browser.HTMLButtonElement,
  HTMLInputElement: browser.HTMLInputElement,
  HTMLTextAreaElement: browser.HTMLTextAreaElement,
  HTMLSelectElement: browser.HTMLSelectElement,
  HTMLIFrameElement: browser.HTMLIFrameElement,
  SVGElement: browser.SVGElement,
  Element: browser.Element,
  Node: browser.Node,
  NodeFilter: browser.NodeFilter,
  DOMRect: browser.DOMRect,
  Document: browser.Document,
  ShadowRoot: browser.ShadowRoot,
  Event: browser.Event,
  MouseEvent: browser.MouseEvent,
  FocusEvent: browser.FocusEvent,
  PointerEvent: browser.PointerEvent,
  KeyboardEvent: browser.KeyboardEvent,
  CustomEvent: browser.CustomEvent,
  MutationObserver: browser.MutationObserver,
  ResizeObserver: browser.ResizeObserver,
};
for (const [key, value] of Object.entries(globals)) {
  Object.defineProperty(globalThis, key, { configurable: true, value });
}

const bundle = await Deno.makeTempFile({
  prefix: "rvis-view-tests-",
  suffix: ".mjs",
});
try {
  await Deno.writeTextFile(bundle, chunk.code);
  await import(pathToFileURL(bundle).href);
} finally {
  await Deno.remove(bundle);
}
