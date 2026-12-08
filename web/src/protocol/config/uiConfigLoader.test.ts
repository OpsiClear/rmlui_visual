import {
  assert,
  assertEquals,
  assertMatch,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
// @deno-types="npm:solid-js@^1.9.10"
import { createRoot, createSignal } from "npm:solid-js@^1.9.10/dist/solid.js";
import { VSCODE_BUILTIN_THEMES } from "../../theme/generated/vscodeBuiltinThemes.generated.ts";
import { listEditorGroups } from "../../workbench/editorGroups.ts";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import {
  applyUiConfigToRuntime,
  buildViewLayoutFromUiConfig,
  DEFAULT_STANDALONE_CONFIG,
  DEFAULT_STANDALONE_CONFIG_URL,
  detectStandaloneBootConfig,
  loadStandaloneUiConfig,
  parseUiConfig,
  parseUiStatusBarItems,
  resolveUiConfigTheme,
  serializeUiConfig,
} from "./index.ts";

const canonical = new URL(
  "../../../../examples/ui_config/studio_workbench.json",
  import.meta.url,
);
const publicCopy = new URL(
  "../../../public/configs/studio_workbench.json",
  import.meta.url,
);

function studioConfig() {
  const input: unknown = JSON.parse(Deno.readTextFileSync(canonical));
  const result = parseUiConfig(input);
  assert(result.config, result.error);
  assertEquals(result.diagnostics, []);
  return result.config;
}

Deno.test("the served studio config is byte-identical to the native fixture and round-trips", () => {
  assertEquals(Deno.readFileSync(publicCopy), Deno.readFileSync(canonical));
  const config = studioConfig();
  assertEquals(config.schemaVersion, 1);
  assertEquals(config.mode, "hybrid");
  assertEquals(
    parseUiConfig(JSON.parse(serializeUiConfig(config))).config,
    config,
  );
});

Deno.test("standalone status bar parsing matches full config normalization", () => {
  const items = [
    { id: "mode", text: "", tooltip: undefined },
    {
      id: "ready",
      text: "$(check) Ready",
      tooltip: "Studio status",
      command: "studio.status",
      priority: -7,
      alignment: "right",
      warning: false,
    },
  ];
  const full = parseUiConfig({
    schemaVersion: 1,
    contributions: { statusBar: items },
  });
  assert(full.config, full.error);
  assertEquals(parseUiStatusBarItems(items), {
    items: [{ id: "mode", text: "" }, { ...items[1], alignment: "right" }],
    diagnostics: [],
  });
  assertEquals(
    parseUiStatusBarItems(items).items,
    full.config.contributions?.statusBar,
  );
  assertEquals(parseUiStatusBarItems([]), { items: [], diagnostics: [] });
});

Deno.test("standalone status bar parsing rejects invalid lists and fields", () => {
  assertEquals(parseUiStatusBarItems(null), {
    error: "statusBar must be an array",
    diagnostics: [],
  });
  const item = { id: "mode", text: "Studio" };
  for (
    const [input, error] of [
      [{ ...item, extra: true }, ".extra is an unknown field"],
      [{ ...item, id: "" }, ".id must be a nonempty string"],
      [{ id: "mode" }, ".text must be a string"],
      [{ ...item, tooltip: null }, ".tooltip must be a string"],
      [{ ...item, command: 42 }, ".command must be a string"],
      [{ ...item, priority: 0.5 }, ".priority must be an integer"],
      [{ ...item, alignment: "Right" }, ".alignment must be left or right"],
      [{ ...item, warning: "false" }, ".warning must be a boolean"],
      [null, " must be an object"],
    ] as const
  ) {
    assertEquals(parseUiStatusBarItems([item, input], "payload.items"), {
      error: "payload.items[1]" + error,
      diagnostics: [],
    });
  }
  const full = parseUiConfig({
    schemaVersion: 1,
    contributions: { statusBar: [{ ...item, extra: true }] },
  });
  assert(full.config, full.error);
  assertEquals(full.config.contributions?.statusBar, [item]);
});

Deno.test("malformed config inputs return an error without throwing", () => {
  for (
    const input of [
      null,
      [],
      {},
      { schemaVersion: 2 },
      { schemaVersion: "1" },
      { schemaVersion: 1, mode: "standalone" },
      { schemaVersion: 1, workbench: { panelPosition: "bottom" } },
      { schemaVersion: 1, contributions: { actions: {} } },
      {
        schemaVersion: 1,
        contributions: { containers: [{ id: "c", defaultArea: "SideBar" }] },
      },
      {
        schemaVersion: 1,
        contributions: {
          views: [{ id: "a", defaultArea: "Panel", container: "unknown" }],
        },
      },
      {
        schemaVersion: 1,
        contributions: {
          statusBar: [{ id: "s", text: "S", alignment: "top" }],
        },
      },
      { schemaVersion: 1, views: { output: { kind: "log", lines: [42] } } },
      { schemaVersion: 1, views: { unknown: { kind: "invalid" } } },
      {
        schemaVersion: 1,
        views: {
          coll: {
            kind: "collection",
            collection: { id: "c", label: "C", state: "ready" },
          },
        },
      },
    ]
  ) {
    const result = parseUiConfig(input);
    assertEquals(result.config, undefined);
    assert(result.error);
  }
});

Deno.test("collection colors normalize to lowercase RGB and invalid colors produce diagnostics", () => {
  const result = parseUiConfig({
    schemaVersion: 1,
    views: {
      tree: {
        kind: "collection",
        collection: {
          id: "tree",
          label: "Tree",
          rows: [
            { id: "1", title: "First", color: "#7AF0" },
            { id: "2", title: "Second", color: "#ABCDEF88" },
            { id: "3", title: "Third", color: "blue" },
          ],
        },
      },
    },
  });
  const binding = result.config?.views?.tree;
  assert(binding?.kind === "collection" && binding.collection);
  assertEquals(binding.collection.rows.map(({ color }) => color), [
    "#77aaff",
    "#abcdef",
    undefined,
  ]);
  assertEquals(binding.collection.rows[0].depth, 0);
  assertEquals(binding.collection.state, "Empty");
  assertEquals(result.diagnostics.length, 1);
});

Deno.test("config layout preserves member order, policy, stacking, and positions", () => {
  const config = studioConfig();
  const contributions = config.contributions!;
  contributions.views!.push({
    id: "scene.extra",
    defaultArea: "PrimarySideBar",
    container: "explorer",
  });
  contributions.containers![0].policy = { fixedArea: true };
  const { layout, diagnostics } = buildViewLayoutFromUiConfig({
    ...config,
    workbench: {
      ...config.workbench,
      activityBarPosition: "Top",
      sideBarPosition: "Right",
      panelPosition: "Left",
      panelAlignment: "EditorWidth",
    },
  });
  assertEquals(diagnostics, []);
  assertEquals(layout.containers("PrimarySideBar"), ["explorer"]);
  assertEquals(layout.containers("SecondarySideBar"), ["inspector"]);
  assertEquals(layout.containers("Editor"), ["viewport.main"]);
  assertEquals(layout.views("explorer"), ["scene.tree", "scene.extra"]);
  assertEquals(layout.stacked("explorer"), true);
  assertEquals(layout.stacked("output"), false);
  assertEquals(layout.moveContainer("explorer", "Panel"), false);
  assertEquals(layout.activityBarPosition(), "Top");
  assertEquals(layout.sideBarPosition(), "Right");
  assertEquals(layout.panelPosition(), "Left");
  assertEquals(layout.panelAlignment(), "EditorWidth");
  const snapshot = layout.serialize();
  assertMatch(snapshot, /^rmlui-visual-layout\//);
  assertEquals(
    buildViewLayoutFromUiConfig({
      ...config,
      workbench: { layoutSnapshot: snapshot },
    }).layout.serialize(),
    snapshot,
  );
  const invalid = buildViewLayoutFromUiConfig({
    ...config,
    workbench: { panelPosition: "Left", layoutSnapshot: "invalid" },
  });
  assertEquals(invalid.diagnostics.length, 1);
  assertEquals(invalid.layout.panelPosition(), "Left");
});

Deno.test("config theme layers built-ins, inline colors, and registry defaults", () => {
  for (
    const [builtin, key, type] of [
      ["Dark2026", "dark2026", "dark"],
      ["Light2026", "light2026", "light"],
      ["HighContrastDark", "highContrastDark", "hc"],
      ["HighContrastLight", "highContrastLight", "hcLight"],
    ] as const
  ) {
    const theme = resolveUiConfigTheme({
      builtin,
      themeJson: { colors: { "statusBar.foreground": "#000" } },
      inlineColors: { "statusBar.foreground": "#fff" },
      colorCustomizations: {
        "editor.background": "default",
        "list.activeSelectionBackground": null,
      },
    });
    assertEquals(theme.builtinKey, key);
    const json = JSON.parse(theme.themeJson!);
    assertEquals(json.type, type);
    assertEquals(json.colors["statusBar.foreground"], "#fff");
    assertEquals(json.colors, {
      ...VSCODE_BUILTIN_THEMES[key].colors,
      "statusBar.foreground": "#fff",
    });
    assertEquals(theme.colorCustomizations, {
      "editor.background": null,
      "list.activeSelectionBackground": null,
    });
  }
});

Deno.test("applying and replacing a config populates the workbench and removes previous contributions", () => {
  createRoot((dispose: () => void) => {
    try {
      const config = studioConfig();
      config.contributions!.views!.push({
        id: "readme",
        defaultArea: "Editor",
        title: "Readme",
      });
      config.views!.readme = { kind: "log", lines: ["Read me"] };
      const store = createWorkbenchStore({}, { createSignal });
      const calls: string[] = [];
      const apply = (next: typeof config) =>
        applyUiConfigToRuntime({
          config: next,
          workbenchStore: store,
          setServerDefaultVSCodeTheme: (json) =>
            calls.push(JSON.parse(json!).type),
          setColorCustomizations: (colors) =>
            calls.push(JSON.stringify(colors)),
          onAction: (id, context) => calls.push(id + ":" + context.view),
        });
      assertEquals(apply(config).diagnostics, []);
      assertEquals(store.titleBar().title, "Studio Workbench");
      assertEquals(store.collections()["scene.tree"].rows.length, 3);
      assertEquals(
        store.propertyPanels()["inspector.properties"][0].value,
        "Cube",
      );
      assertEquals(store.logs()["output.log"][0], "Studio initialized.");
      assertEquals(store.actionsAt("palette").length, 2);
      assertEquals(store.statusBarItems().length, 2);
      assertEquals(store.activityDestinations().map(({ id }) => id), [
        "explorer",
        "inspector",
        "output",
      ]);
      assertEquals(
        listEditorGroups(store.editorGroups())[0].activeTabId,
        "readme",
      );
      assertEquals(apply(config).diagnostics, []);
      assert(store.invokeAction("studio.newScene", { view: "scene.tree" }));
      assertEquals(calls, [
        "dark",
        "{}",
        "dark",
        "{}",
        "studio.newScene:scene.tree",
      ]);

      assertEquals(apply({ schemaVersion: 1 }).diagnostics, []);
      assertEquals(store.collections(), {});
      assertEquals(store.propertyPanels(), {});
      assertEquals(store.logs(), {});
      assertEquals(store.statusBarItems(), []);
      assertEquals(store.activityDestinations(), []);
      assertEquals(store.actionsAt("palette"), []);
      assert(store.describeAction("workbench.action.togglePanel"));
      assertEquals(store.containersInArea("PrimarySideBar"), []);
      assertEquals(
        listEditorGroups(store.editorGroups())[0].tabs.map(({ id }) => id),
        ["viewer3d"],
      );
    } finally {
      dispose();
    }
  });
});

Deno.test("standalone detection supports URL, embedded JSON, and global config with explicit socket precedence", () => {
  for (const search of ["?standalone=1", "?mode=standalone"]) {
    const boot = detectStandaloneBootConfig({ search });
    assertEquals(boot.standalone, true);
    assertEquals(boot.configUrl, DEFAULT_STANDALONE_CONFIG_URL);
  }
  assertEquals(
    detectStandaloneBootConfig({ search: "?config=/custom.json" }).configUrl,
    "/custom.json",
  );
  const globalConfig = { schemaVersion: 1, title: "Global" };
  const embeddedJsonText = JSON.stringify({
    schemaVersion: 1,
    title: "Embedded",
  });
  assertEquals(
    detectStandaloneBootConfig({ search: "", embeddedJsonText, globalConfig })
      .inlineConfig?.title,
    "Embedded",
  );
  assertEquals(
    detectStandaloneBootConfig({ search: "", globalConfig }).inlineConfig
      ?.title,
    "Global",
  );
  assertEquals(
    detectStandaloneBootConfig({ search: "", embeddedJsonText: "invalid" })
      .diagnostics.length,
    1,
  );
  const search =
    "?websocket=ws://localhost:8080&mode=standalone&config=/custom.json";
  assertEquals(
    detectStandaloneBootConfig({ search, embeddedJsonText, globalConfig })
      .standalone,
    false,
  );
  assertEquals(
    detectStandaloneBootConfig({ search: search + "&standalone=1" }).standalone,
    true,
  );
});

Deno.test("unavailable standalone config falls back to built-in studio defaults", async () => {
  const boot = detectStandaloneBootConfig({ search: "?config=http://[" });
  const { config, diagnostics } = await loadStandaloneUiConfig(
    boot,
    "https://example.test/",
    new AbortController().signal,
  );
  assertEquals(config, DEFAULT_STANDALONE_CONFIG);
  assertEquals(diagnostics.length, 1);
});
