import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, isAbsolute, join, relative, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { build, createLogger, normalizePath } from "vite";
import solid from "vite-plugin-solid";

const builder = fileURLToPath(import.meta.url);
const web = dirname(builder);
const visual = normalizePath(join(web, "src/visual/visual.ts"));

function text(file) {
  return readFileSync(file, "utf8").replaceAll("\r\n", "\n");
}

function sha256(source) {
  return createHash("sha256").update(source).digest("hex");
}

function notices() {
  const licenses = [
    ["rmlui_visual workbench, including the modified OpsiClear/viser web client (AGPL-3.0-only)", "../LICENSE"],
    ["SolidJS", "node_modules/solid-js/LICENSE"],
    ["Microsoft VS Code color registry and built-in color themes (MIT)", "../third_party/vscode/LICENSE.txt"],
    ["Material Symbols Outlined (subset of google/material-design-icons) and upstream Viser (https://github.com/nerfstudio-project/viser), both Apache-2.0", "../third_party/material-symbols/LICENSE"],
    ["IBM Plex Sans and its Workbench Screen derivatives", "../examples/notes/resources/IBMPlexSans-OFL.txt"],
    ["HarfBuzz", "public/licenses/harfbuzz/COPYING.txt"],
    ["SheenBidi", "public/licenses/sheenbidi/LICENSE.txt"],
    ["FreeType", "public/licenses/freetype/NOTICE.txt"],
    ["FreeType License", "public/licenses/freetype/FTL.TXT"],
    ["FreeType alternative license", "public/licenses/freetype/GPLv2.TXT"],
    ["utf8proc", "public/licenses/utf8proc/LICENSE.txt"],
    ["Zig and WASI runtime", "public/licenses/zig/LICENSES.txt"],
  ];
  // Some upstream notices contain literal block-comment delimiters.
  return licenses.map(([title, path]) =>
    `// ${title}\n${text(join(web, path)).trim().replace(/^/gm, "// ")}\n`
  ).join("//\n");
}

// Resolve only the public package and declarative inputs from the consumer.
// Capture the exact sources Vite reads, without running a host build script.
function adapter(entry, inputs) {
  return {
    name: "@rmlui/visual",
    enforce: "pre",
    resolveId(id, importer) {
      if (!importer && id === entry) return entry;
      if (importer !== entry) return;
      if (id === "@rmlui/visual") return visual;
      if (!/^\.\.?\/[^?#:\\]+\.json$/.test(id)) {
        this.error(`Import @rmlui/visual or relative JSON, not ${id}`);
      }
      const file = normalizePath(resolve(dirname(entry), id));
      inputs.set(file, text(file));
      return file;
    },
    load(id) {
      return inputs.get(id);
    },
  };
}

/**
 * Bundle a browser adapter into workbench.js (IIFE global `name`) and
 * workbench.css. Pass `check: true` to compare without modifying either file.
 * @param {{entry: string, outDir: string, name: string, check?: boolean}} options
 */
export async function buildWorkbench({ entry, outDir, name, check = false }) {
  if (typeof name !== "string" || !/^[A-Za-z_$][A-Za-z0-9_$]*$/.test(name)) {
    throw new Error("Expected a workbench global identifier");
  }
  entry = normalizePath(resolve(entry));
  const inputs = new Map([[entry, text(entry)]]);
  const logger = createLogger("warn");
  const result = await build({
    root: web,
    configFile: false,
    envFile: false,
    publicDir: false,
    customLogger: logger,
    plugins: [adapter(entry, inputs), solid()],
    esbuild: { tsconfigRaw: text(join(web, "tsconfig.json")) },
    css: { postcss: { plugins: [] } },
    resolve: {
      dedupe: ["solid-js"],
      // Treat the icon font as an import so library mode embeds it too.
      alias: { "/fonts": normalizePath(join(web, "public/fonts")) },
    },
    build: {
      write: false,
      lib: { entry, name, formats: ["iife"] },
      rollupOptions: { output: { inlineDynamicImports: true } },
    },
  });

  const { output } = Array.isArray(result) ? result[0] : result;
  const script = output.find((item) => item.type === "chunk" && item.isEntry);
  const sheet = output.find((item) =>
    item.type === "asset" && item.fileName.endsWith(".css")
  );
  // Vite warns but leaves unresolved new URL(..., import.meta.url) assets in
  // place. Such a build would work from the source tree but not offline.
  if (
    logger.hasWarned || output.length !== 2 || !script || !sheet ||
    script.imports.length || script.dynamicImports.length ||
    script.referencedFiles.length ||
    /@import\b|\burl\((?!\s*['"]?(?:data:|#))/i.test(sheet.source)
  ) {
    throw new Error("The workbench must bundle into one offline script and stylesheet");
  }

  const js = notices() + script.code.replaceAll("\r\n", "\n");
  const css = sheet.source.replaceAll("\r\n", "\n");
  function label(file) {
    const path = relative(outDir, file);
    if (isAbsolute(path)) {
      throw new Error("Workbench inputs and outputs must share a filesystem root");
    }
    return normalizePath(path);
  }
  // Keep both outputs self-identifying and relocatable. The hashes cover
  // everything after the first line; check mode also compares the header.
  const provenance = {
    version: JSON.parse(text(join(web, "package.json"))).version,
    name,
    builder: sha256(text(builder)),
    entry: label(entry),
    inputs: Object.fromEntries(
      [...inputs.keys()].sort().map((file) => [label(file), sha256(inputs.get(file))]),
    ),
    js: sha256(js),
    css: sha256(css),
  };
  const header = `/*! @rmlui/visual ${JSON.stringify(provenance).replaceAll("*/", "*\\/")} */\n`;
  if (!check) mkdirSync(outDir, { recursive: true });
  for (const [file, body] of [["workbench.js", js], ["workbench.css", css]]) {
    const path = join(outDir, file);
    if (!check) writeFileSync(path, header + body);
    else if (text(path) !== header + body) {
      throw new Error(`Stale workbench asset: ${path}`);
    }
  }
}
