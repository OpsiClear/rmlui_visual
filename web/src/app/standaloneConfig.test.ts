import { assert, assertEquals, assertMatch } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  applyUiConfigToRuntime,
  buildViewLayoutFromUiConfig,
  detectStandaloneBootConfig,
  loadStandaloneUiConfig,
} from "../protocol/config/index.ts";
import { createWorkbenchStore } from "../workbench/workbenchStore.ts";
import { studioStandaloneDefaults } from "./standaloneConfig.ts";

Deno.test("Studio standalone resolves its bundled config under the deployment path and opens offline on failure", async () => {
  const defaults = studioStandaloneDefaults;
  const base = "https://example.test/tools/";
  const boot = detectStandaloneBootConfig({ defaults, search: "?standalone=1" });
  assert(boot.configUrl);
  assertEquals(new URL(boot.configUrl, base).pathname, "/tools/configs/studio_workbench.json");

  const { config, diagnostics } = await loadStandaloneUiConfig(
    detectStandaloneBootConfig({ defaults, search: "?config=http://[" }),
    base,
    new AbortController().signal,
  );
  assertMatch(diagnostics[0], /Could not load UI config/);
  const { layout } = buildViewLayoutFromUiConfig(config);
  assertEquals(layout.viewTitle("scene.tree"), "Scene");
  assertEquals(layout.viewTitle("inspector.properties"), "Properties");
  const output = config.views?.["output.log"];
  assert(output?.kind === "log" && output.lines);
  assertMatch(output.lines[0], /offline/);
  const workbenchStore = createWorkbenchStore({ initialPrimaryViewport: false });
  applyUiConfigToRuntime({
    config, workbenchStore, setServerDefaultVSCodeTheme() {}, setColorCustomizations() {},
  });
  assertEquals(workbenchStore.activeEditorGroup().activeTabId, "viewer3d");
});
