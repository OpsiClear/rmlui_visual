import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const sdkDir = process.env.RMLUI_VISUAL_SDK
  ? resolve(process.env.RMLUI_VISUAL_SDK)
  : resolve(here, "../..");

const sdkCandidates = [
  join(sdkDir, "web/sdk.mjs"),
  join(sdkDir, "share/rmlui_visual/web/sdk.mjs"),
];
let builderPath = sdkCandidates[0];
const { existsSync } = await import("node:fs");
for (const candidate of sdkCandidates) {
  if (existsSync(candidate)) {
    builderPath = candidate;
    break;
  }
}

if (!existsSync(join(dirname(builderPath), "src/visual/visual.ts"))) {
  console.error(
    `buildWorkbench() requires an rmlui_visual source checkout with web/src/visual/visual.ts and web/node_modules (checked ${builderPath}).`,
  );
  process.exit(1);
}

const args = process.argv.slice(2);
const check = args.includes("--check");
const outIndex = args.indexOf("--out");
const outDir = outIndex >= 0 && args[outIndex + 1] ? resolve(args[outIndex + 1]) : join(here, "dist");

const { buildWorkbench } = await import(pathToFileURL(builderPath));
await buildWorkbench({
  entry: join(here, "workbench.tsx"),
  outDir,
  name: "WebStarterWorkbench",
  check,
});
