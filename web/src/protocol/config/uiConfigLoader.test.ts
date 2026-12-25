import {
  assert,
  assertEquals,
  assertMatch,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
// @deno-types="npm:solid-js@^1.9.10"
import { createRoot, createSignal } from "npm:solid-js@^1.9.10/dist/solid.js";
import { VSCODE_BUILTIN_THEMES } from "../../theme/generated/vscodeBuiltinThemes.generated.ts";
import { parseThemeJson, mergeWithDefaults } from "../../theme/VSCodeTheme.ts";
import { UI_BUILTIN_THEMES } from "../generated/contracts.ts";
import { listEditorGroups } from "../../workbench/editorGroups.ts";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import {
  applyUiConfigToRuntime,
  buildViewLayoutFromUiConfig,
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
      { schemaVersion: 1, workbench: { titleBarHeightDp: 1 } },
      { schemaVersion: 1, workbench: { statusBarHeightDp: 10000 } },
      { schemaVersion: 1, workbench: { titleBarHeightDp: Infinity } },
      { schemaVersion: 1, workbench: { statusBarHeightDp: -1 } },
      { schemaVersion: 1, workbench: { menuControls: "true" } },
      { schemaVersion: 1, workbench: { insetSidebars: 1 } },
      { schemaVersion: 1, workbench: { quickOpenCollection: false } },
      { schemaVersion: 1, workbench: { activityBarPosition: "bottom" } },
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

Deno.test("toolbar tools must be unique nonempty string identifiers", () => {
  for (const toolbarTools of [null, "a", [0], [""], ["a", "b", "a"]]) {
    const result = parseUiConfig({
      schemaVersion: 1,
      views: { editor: { kind: "viewport2d", toolbarTools } },
    });
    assertEquals(result.config, undefined);
    assertMatch(result.error!, /views\.editor\.toolbarTools/);
  }
  assertThrows(() =>
    serializeUiConfig({
      schemaVersion: 1,
      views: { editor: { kind: "viewport2d", toolbarTools: ["a", "a"] } },
    }), Error, "views.editor.toolbarTools");
});

Deno.test("serializing default chrome omits only workbench defaults", () => {
  const defaults = {
    menuControls: false,
    insetSidebars: false,
    quickOpenCollection: "",
    editorToolbar: false,
  };
  const json = serializeUiConfig({
    schemaVersion: 1,
    workbench: { ...defaults, titleBar: { visible: false } },
    views: {
      form: {
        kind: "propertyPanel",
        fields: [{
          id: "data",
          label: "Data",
          kind: "Text",
          draft: "",
          value: defaults,
        }],
      },
    },
  });
  const wire = JSON.parse(json);
  assertEquals(wire.workbench, { titleBar: { visible: false } });
  assertEquals(wire.views.form.fields[0].value, defaults);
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

Deno.test("property image JSON preserves RGB scanlines and rejects an oversized replacement", () => {
  const rgb = [0, 128, 255, 255, 255, 255];
  const { config, error } = parseUiConfig({
    schemaVersion: 1,
    views: { panel: { kind: "propertyPanel", fields: [{
      id: "sample", label: "Sample", kind: "ImagePreview", draft: "",
      image: { width: 1, height: 2, rgb, alt: "Blue above white" },
    }] } },
  });
  assert(config, error);
  const panel = config.views?.panel;
  assert(panel?.kind === "propertyPanel" && panel.fields?.[0].image);
  const image = panel.fields[0].image;
  assertEquals(image.rgb, new Uint8Array(rgb));
  assertEquals(panel.fields[0].enabled, false);
  const json = JSON.parse(serializeUiConfig(config));
  assertEquals(json.views.panel.fields[0].image.rgb, rgb);
  assertEquals(parseUiConfig(json).config, config);
  image.width = 321;
  image.rgb = new Uint8Array(image.width * image.height * 3);
  assertThrows(() => serializeUiConfig(config));
});

Deno.test("gallery JSON round-trips byte arrays and normalizes omitted search", () => {
  const pixels = [0, 127, 255, 64];
  const result = parseUiConfig({
    schemaVersion: 1,
    views: {
      assets: {
        kind: "collection",
        collection: {
          id: "assets",
          label: "Assets",
          rows: [
            { id: "camera", title: "Camera" },
            {
              id: "lens", title: "Lens", layout: "Wrapped", icon: "$(check_circle)", iconLabel: "Done",
              separated: true,
            },
          ],
          activityBadge: "1",
          rowActivation: true,
          gallery: {
            details: [["", "Camera"], ["Type", "Lens"]],
            thumbnails: [{ row: "camera", width: 1, height: 1, rgba: pixels }],
          },
        },
      },
    },
  });
  assert(result.config, result.error);
  const binding = result.config.views?.assets;
  assert(binding?.kind === "collection" && binding.collection?.gallery);
  const { gallery } = binding.collection;
  assertEquals(gallery.search, []);
  assertEquals(gallery.details, [["", "Camera"], ["Type", "Lens"]]);
  assertEquals(gallery.thumbnails[0].rgba, new Uint8Array(pixels));
  const { layout, icon, iconLabel, separated } = binding.collection.rows[1];
  assertEquals([layout, icon, iconLabel, separated], ["Wrapped", "$(check_circle)", "Done", true]);
  const json = JSON.parse(serializeUiConfig(result.config));
  assertEquals(json.views.assets.collection.gallery.thumbnails[0].rgba, pixels);
  assertEquals(parseUiConfig(json).config, result.config);
  assertEquals(json.views.assets.collection.rowActivation, true);
  json.views.assets.collection.rowActivation = "false";
  assert(!parseUiConfig(json).config);
  assertThrows(() => serializeUiConfig(json));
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

Deno.test("top Panel and bottom Activity Bar survive config and layout snapshot restores", () => {
  const result = parseUiConfig({
    ...studioConfig(),
    workbench: {
      panelPosition: "Top",
      panelAlignment: "Right",
      activityBarPosition: "Bottom",
      sideBarPosition: "Right",
    },
  });
  assert(result.config, result.error);
  const { layout } = buildViewLayoutFromUiConfig(result.config);
  layout.setExtent("Panel", { fraction: 0.375, maximized: true });
  layout.setCollapsed("SecondarySideBar", true);
  const snapshot = layout.serialize();
  assertMatch(snapshot, /^rmlui-visual-layout\/4 top right bottom right /);
  const restored = buildViewLayoutFromUiConfig({
    ...result.config,
    workbench: { layoutSnapshot: snapshot },
  });
  assertEquals(restored.diagnostics, []);
  assertEquals(restored.layout.panelPosition(), "Top");
  assertEquals(restored.layout.panelAlignment(), "Right");
  assertEquals(restored.layout.activityBarPosition(), "Bottom");
  assertEquals(restored.layout.extent("Panel"), { fraction: 0.375, maximized: true });
  assert(restored.layout.collapsed("SecondarySideBar"));
  assertEquals(restored.layout.serialize(), snapshot);
});

Deno.test("config theme layers built-ins, inline colors, and registry defaults", () => {
  const entries = Object.entries(VSCODE_BUILTIN_THEMES);
  assertEquals(
    [...UI_BUILTIN_THEMES],
    [...entries.map(([, theme]) => theme.builtin), "Obsidian", "Paper"],
  );
  for (const [key, source] of entries) {
    const { config, error } = parseUiConfig({ schemaVersion: 1, theme: { builtin: source.builtin } });
    assert(config?.theme, error);
    const theme = resolveUiConfigTheme({
      ...config.theme,
      themeJson: { colors: { "statusBar.foreground": "#000" } },
      inlineColors: { "statusBar.foreground": "#fff" },
      colorCustomizations: {
        "editor.background": "default",
        "list.activeSelectionBackground": null,
      },
    });
    assertEquals(theme.builtinKey, key);
    const json = JSON.parse(theme.themeJson!);
    assertEquals(json.type, source.type);
    assertEquals(json.name, source.label);
    assertEquals(json.preset, source.preset);
    assertEquals(json.colors["statusBar.foreground"], "#fff");
    assertEquals(json.colors, {
      ...source.colors,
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
      const store = createWorkbenchStore({ initialPrimaryViewport: false }, { createSignal });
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
      assertEquals(store.activeEditorGroup().tabs.map(({ id }) => id), ["viewer3d", "readme"]);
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
      assertEquals(store.activeEditorGroup().tabs, []);
      assertEquals(store.activeEditorGroup().activeTabId, null);
    } finally {
      dispose();
    }
  });
});

Deno.test("bar heights survive layout restore but not replacement by a different host", () => {
  const store = createWorkbenchStore();
  function apply(workbench: Record<string, number>) {
    const { config, error } = parseUiConfig({ schemaVersion: 1, workbench });
    assert(config, error);
    applyUiConfigToRuntime({
      config,
      workbenchStore: store,
      setServerDefaultVSCodeTheme() {},
      setColorCustomizations() {},
    });
  }
  const snapshot = store.serializeLayout();
  apply({ titleBarHeightDp: 28.5, statusBarHeightDp: 26 });
  assert(store.restoreLayout(snapshot));
  assertEquals([store.titleBarHeightDp(), store.statusBarHeightDp()], [28.5, 26]);
  apply({ statusBarHeightDp: 0 });
  assertEquals([store.titleBarHeightDp(), store.statusBarHeightDp()], [0, 0]);
});

Deno.test("chrome and per-view tool lists follow config replacement, not layout snapshots", () => {
  const store = createWorkbenchStore();
  const apply = (input: unknown) => {
    const { config, error } = parseUiConfig(input);
    assert(config, error);
    applyUiConfigToRuntime({
      config,
      workbenchStore: store,
      setServerDefaultVSCodeTheme() {},
      setColorCustomizations() {},
    });
  };
  const snapshot = store.serializeLayout();
  const config = serializeUiConfig({
    schemaVersion: 1,
    workbench: {
      menuControls: true,
      insetSidebars: true,
      quickOpenCollection: "constructor",
      editorToolbar: true,
    },
    views: {
      constructor: { kind: "collection" as const },
      ["__proto__"]: {
        kind: "viewport2d",
        viewport2dBinding: "shared",
        toolbarTools: ["b", "__proto__", "a"],
      },
      second: { kind: "viewport2d", viewport2dBinding: "shared", toolbarTools: [] },
      toString: { kind: "viewport2d" as const, viewport2dBinding: "shared" },
    },
  });
  apply(JSON.parse(config));
  assert(store.restoreLayout(snapshot));
  assert(store.menuControls());
  assert(store.insetSidebars());
  assertEquals(store.quickOpenCollection(), "constructor");
  assert(store.editorToolbar());
  assertEquals(store.toolbarTools()["__proto__"], ["b", "__proto__", "a"]);
  assertEquals(store.toolbarTools().second, []);
  assert(store.toolbarTools()["toString"] === undefined);
  apply({ schemaVersion: 1 });
  assert(!store.menuControls());
  assert(!store.insetSidebars());
  assertEquals(store.quickOpenCollection(), "");
  assert(!store.editorToolbar());
  assertEquals(Object.keys(store.toolbarTools()), []);
  assert(store.toolbarTools()["__proto__"] === undefined);
});

Deno.test("fixed editors resist user closes but follow config changes across groups", () => {
  const store = createWorkbenchStore();
  const apply = (fixedContainer?: boolean) => applyUiConfigToRuntime({
    config: fixedContainer === undefined ? { schemaVersion: 1 } : {
      schemaVersion: 1,
      contributions: {
        views: [{ id: "slide", defaultArea: "Editor", fixedContainer }],
      },
      views: { slide: { kind: "viewport2d" } },
    },
    workbenchStore: store,
    setServerDefaultVSCodeTheme: () => {},
    setColorCustomizations: () => {},
  });
  assertEquals(apply(true).diagnostics, []);
  const first = store.activeEditorGroupId();
  store.closeEditorTab(first, "slide");
  assertEquals(store.activeEditorGroup().activeTabId, "slide");
  assertEquals(store.invokeAction("local.editor.close"), false);
  store.openEditorTab({ id: "draft", title: "Draft", kind: "custom" });
  store.splitEditorGroup("horizontal", first, "slide");
  const second = store.activeEditorGroupId();
  store.closeEditorGroup(second);
  assertEquals(store.activeEditorGroup().activeTabId, "slide");
  apply(false);
  assertEquals(store.describeAction("local.editor.close")?.status.enabled, true);
  apply(true);
  assertEquals(store.activeEditorGroup().tabs[0].closable, false);
  assertEquals(apply().diagnostics, []);
  assertEquals(store.editorLeaves().map((group) => group.tabs.map((tab) => tab.id)), [
    ["draft"],
  ]);
  assertEquals(store.activeEditorGroup().activeTabId, "draft");
});

Deno.test("host contributions cannot shadow or dispose local commands on reload", () => {
  const calls: string[] = [];
  const store = createWorkbenchStore({ onActionInvoke: (id) => calls.push(id) });
  const id = "local.example";
  const dispose = store.registerLocalAction({ id, title: "Local", placements: [] },
    () => calls.push("handled"));
  const apply = (actions: { id: string; title: string }[]) => applyUiConfigToRuntime({
    config: { schemaVersion: 1, contributions: { actions } },
    workbenchStore: store,
    setServerDefaultVSCodeTheme: () => {},
    setColorCustomizations: () => {},
    onAction: () => calls.push("host"),
  });
  assertMatch(apply([{ id, title: "Host" }]).diagnostics[0], /local[.]example/);
  assertEquals(apply([]).diagnostics, []);
  store.setRemoteActionStatuses({ [id]: { enabled: false, visible: false } });
  assert(store.invokeAction(id));
  assertEquals(calls, ["handled"]);
  assertEquals(store.removeAction(id), false);
  dispose();
  assertEquals(store.invokeAction(id), false);
});

const defaults = {
  configUrl: "./custom-workbench.json",
  offline: { schemaVersion: 1, title: "Offline" },
} as const;

Deno.test("standalone detection supports URL, embedded JSON, and global config with explicit socket precedence", () => {
  for (const search of ["?standalone=1", "?mode=standalone"]) {
    const boot = detectStandaloneBootConfig({ defaults, search });
    assertEquals(boot.standalone, true);
    assertEquals(boot.configUrl, defaults.configUrl);
  }
  assertEquals(
    detectStandaloneBootConfig({ defaults, search: "?config=/custom.json" }).configUrl,
    "/custom.json",
  );
  const globalConfig = { schemaVersion: 1, title: "Global" };
  const embeddedJsonText = JSON.stringify({
    schemaVersion: 1,
    title: "Embedded",
  });
  assertEquals(
    detectStandaloneBootConfig({ defaults, search: "", embeddedJsonText, globalConfig })
      .inlineConfig?.title,
    "Embedded",
  );
  assertEquals(
    detectStandaloneBootConfig({ defaults, search: "", globalConfig }).inlineConfig
      ?.title,
    "Global",
  );
  assertEquals(
    detectStandaloneBootConfig({ defaults, search: "", embeddedJsonText: "invalid" })
      .diagnostics.length,
    1,
  );
  const search =
    "?websocket=ws://localhost:8080&mode=standalone&config=/custom.json";
  assertEquals(
    detectStandaloneBootConfig({ defaults, search, embeddedJsonText, globalConfig })
      .standalone,
    false,
  );
  assertEquals(
    detectStandaloneBootConfig({ defaults, search: search + "&standalone=1" }).standalone,
    true,
  );
});

Deno.test("standalone JSONC themes replace the builtin before inline and customization layers", async () => {
  const configUrl = "https://example.test/app/config/workbench.json";
  const childUrl = "https://example.test/app/themes/sub/child.jsonc";
  const parentUrl = "https://example.test/app/themes/base.json";
  const theme = {
    builtin: "Red", path: "../themes/sub/child.jsonc", type: "light",
    themeJson: { colors: { foreground: "#444", "statusBar.foreground": "#555" } },
    inlineColors: { "statusBar.foreground": "#666" },
    colorCustomizations: { foreground: "#777" },
  };
  const files: Record<string, string> = {
    [configUrl]: JSON.stringify({ schemaVersion: 1, theme }),
    [childUrl]: `{
      "include": "../base.json", // relative to the theme, not the config
      "name": "Day", "type": "vs-dark",
      "colors": { "focusBorder": "#222", "editor.background": "default", "foreground": "#333", },
    }`,
    [parentUrl]: `{
      /* parent */ "colors": { "editor.background": "#111", "focusBorder": "#111", "button.background": "#abc" }
    }`,
  };
  const boot = detectStandaloneBootConfig({ defaults, search: "?config=config/workbench.json" });
  const { signal } = new AbortController();
  const requests: string[] = [];
  const original = globalThis.fetch;
  try {
    globalThis.fetch = (input, options) => {
      assert(options?.signal === signal);
      requests.push(String(input));
      return Promise.resolve(new Response(files[String(input)]));
    };
    const baseUrl = "https://example.test/app/";
    const { config, diagnostics } = await loadStandaloneUiConfig(boot, baseUrl, signal);
    assertEquals(diagnostics, []);
    assertEquals(requests, [configUrl, childUrl, parentUrl]);
    assertEquals(JSON.parse(serializeUiConfig(config)).theme, theme);
    const resolved = resolveUiConfigTheme(config.theme!);
    assertEquals(resolved.builtinKey, undefined);
    const palette = parseThemeJson(resolved.themeJson!);
    assertEquals(palette, {
      name: "Day", type: "light",
      colors: {
        "button.background": "#abc", focusBorder: "#222",
        foreground: "#444", "statusBar.foreground": "#666",
      },
    });
    const colors = mergeWithDefaults(palette.colors, palette.type, resolved.colorCustomizations);
    assertEquals(colors.foreground, "#777777ff");
    assertEquals(colors["editor.background"], "#ffffffff");

    for (const [invalid, message] of [
      ['{"include":"./child.jsonc#again"}', /Cyclic theme include/],
      ['{"type":"neon"}', /Unsupported theme type/],
    ] as const) {
      files[childUrl] = invalid;
      const fallback = await loadStandaloneUiConfig(boot, baseUrl, signal);
      assertMatch(fallback.diagnostics[0], message);
      const result = resolveUiConfigTheme(fallback.config.theme!);
      assertEquals(result.builtinKey, "red");
      assertEquals(parseThemeJson(result.themeJson!).colors["editor.background"], "#390000");
    }
  } finally {
    globalThis.fetch = original;
  }
});

Deno.test("unavailable standalone configs fall back to the requesting host", async () => {
  const search = "?config=http://[";
  const first = detectStandaloneBootConfig({ defaults, search });
  const second = detectStandaloneBootConfig({
    defaults: { ...defaults, offline: { schemaVersion: 1, title: "Other" } },
    search,
  });
  for (const boot of [first, second]) {
    const { config, diagnostics } = await loadStandaloneUiConfig(
      boot,
      "https://example.test/",
      new AbortController().signal,
    );
    assertEquals(config, boot === first ? defaults.offline : { schemaVersion: 1, title: "Other" });
    assertMatch(diagnostics[0], /Could not load UI config/);
  }
});

Deno.test("applying UI config records viewBindings for tableBinding, jobsBinding, and viewport2dBinding", () => {
  createRoot((dispose) => {
    try {
      const store = createWorkbenchStore({}, { createSignal });
      applyUiConfigToRuntime({
        config: {
          schemaVersion: 1,
          views: {
            "v.slide": { kind: "viewport2d", viewport2dBinding: "shared.slide" },
            "v.table": { kind: "table", tableBinding: "shared.table" },
            "v.jobs": { kind: "jobs", jobsBinding: "shared.jobs" },
          },
        },
        workbenchStore: store,
        setServerDefaultVSCodeTheme: () => {},
        setColorCustomizations: () => {},
      });
      assertEquals(store.viewBindings(), {
        "v.slide": "shared.slide",
        "v.table": "shared.table",
        "v.jobs": "shared.jobs",
      });
    } finally {
      dispose();
    }
  });
});
