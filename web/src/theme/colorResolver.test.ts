import {
  assertEquals,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  type ColorCustomizations,
  formatCssColor,
  parseThemeColor,
  type ResolvableColorTheme,
  resolveColorRegistry,
  resolveThemeVariables,
  resolveThemeVariablesFromResolved,
  WEB_COMPAT_COLOR_FALLBACKS,
} from "./colorResolver.ts";
import {
  type ColorRegistryEntry,
  type ColorValueExpr,
  VSCODE_COLOR_IDS,
  VSCODE_COLOR_REGISTRY,
} from "./generated/vscodeColorRegistry.generated.ts";
import { VSCODE_BUILTIN_THEMES } from "./generated/vscodeBuiltinThemes.generated.ts";
import { appearanceForPreset, presetFor } from "./appearancePreferences.ts";
import { appearanceSettings } from "./generated/appearanceContract.ts";
import { WORKBENCH_CONTRAST_TOKENS } from "./generated/designTokens.generated.ts";
import {
  applyTheme,
  clearThemeColors,
  getVSCodeDefaultColors,
  mergeWithDefaults,
} from "./VSCodeTheme.ts";
import {
  dark2026,
  findBuiltinColorTheme,
  getDefaultVSCodeTheme,
  highContrastLight,
  vscodeDark,
  vscodeLight,
  vscodeThemePresets,
} from "./themes/vscode/index.ts";
import { vscodeThemeCatalog } from "./VSCodeThemeCatalog.ts";

Deno.test("single-pass CSS variables retain customized high-contrast colors", () => {
  for (const type of ["hc", "hcLight"] as const) {
    const theme: ResolvableColorTheme = {
      type,
      colors: { "editor.background": "#111111", contrastBorder: "#222222" },
    };
    const customizations: ColorCustomizations = {
      "editor.background": "#abcdef",
      contrastBorder: "#fedcba",
      "widget.shadow": "invalid",
    };
    const colors = resolveColorRegistry(
      VSCODE_COLOR_REGISTRY,
      theme,
      customizations,
    );
    const variables = resolveThemeVariablesFromResolved(
      theme,
      colors,
      customizations,
    );

    assertEquals(variables, resolveThemeVariables(theme, customizations));
    assertEquals(variables["--vscode-editor-background"], "#abcdefff");
    assertEquals(variables["--vscode-contrastBorder"], "#fedcbaff");
    assertEquals(variables["--workbench-contrast-window"], "#abcdefff");
  }
});

Deno.test("high-contrast menus retain readable selection text and respect overrides", () => {
  for (const type of ["hc", "hcLight"] as const) {
    const menu = { type, colors: { "menu.foreground": "#456789" } };
    const selected = "--vscode-menu-selectionForeground";
    assertEquals(resolveThemeVariables(menu)[selected], "#456789ff");
    assertEquals(
      resolveThemeVariables(menu, { "menu.selectionForeground": "#abcdef" })[selected],
      "#abcdefff",
    );
  }
});

Deno.test("inactive rail labels use text contrast on the rail, not the editor", () => {
  const theme = { type: "light" as const, colors: {
    "editor.background": "#fff", "activityBar.background": "#111",
    "activityBar.inactiveForeground": "#666", "activityBar.foreground": "#eee",
  } };
  const label = "--workbench-contrast-activity-label";
  assertEquals(resolveThemeVariables(theme)[label], "var(--vscode-activityBar-foreground)");
  const readable = resolveThemeVariables(theme, { "activityBar.inactiveForeground": "#bbb" });
  assertEquals(readable[label], "var(--vscode-activityBar-inactiveForeground)");
});

Deno.test("a color that is hard to read keeps its hue where no other theme color can replace it", () => {
  const contrast = "--workbench-contrast-";
  for (const [type, paper, error, link, corrected] of [
    ["dark", "#202020", "#f48771", "#2060a0", "#6390bdff"],
    ["light", "#f0f0f0", "#a1260d", "#40a0ff", "#2d70b3ff"],
  ] as const) {
    const variables = resolveThemeVariables({ type, colors: {
      "editorWidget.background": paper, errorForeground: error, "textLink.foreground": link,
    } });
    assertEquals(variables[contrast + "dialog-error"], "var(--vscode-errorForeground)");
    assertEquals(variables[contrast + "dialog-link"], corrected);
  }
  const pale = resolveThemeVariables({ type: "light", colors: {
    "input.background": "#fff", "input.placeholderForeground": "#a0a0a0", descriptionForeground: "#aaa",
    foreground: "#999",
  } });
  // Multi-surface roleOn selects highest-contrast extreme when no candidate clears 4.5:1 on every field paper.
  assertEquals(pale[contrast + "placeholder"], "#000000ff");
});

Deno.test("checkbox marks stay legible when the accent changes polarity on hover", () => {
  const variables = resolveThemeVariables({ type: "dark", colors: {
    "button.background": "#eeeeee", "button.hoverBackground": "#111111", "button.foreground": "#eeeeee",
  } });
  assertEquals(variables["--workbench-contrast-checkbox-mark"], "#000000ff");
  assertEquals(variables["--workbench-contrast-checkbox-hover-mark"], "var(--vscode-button-foreground)");
  assertEquals(variables["--vscode-button-foreground"], "#eeeeeeff");
});

Deno.test("timeline labels follow the active clip fill on the panel, not the editor surface", () => {
  const theme = { type: "dark" as const, colors: {
    "editor.foreground": "#eee", "editor.background": "#fff", "panel.background": "#111",
    "charts.blue": "#ddd", disabledForeground: "#222", "list.activeSelectionBackground": "#fff2",
  } };
  const variables = resolveThemeVariables(theme);
  assertEquals(variables["--workbench-contrast-timeline-clip"], "#000000ff");
  assertEquals(variables["--workbench-contrast-timeline-clip-muted"], "var(--vscode-editor-foreground)");
  assertEquals(variables["--workbench-contrast-timeline-clip-selected"], "var(--vscode-editor-foreground)");
  const darkInk = resolveThemeVariables(theme, { "editor.foreground": "#111" });
  assertEquals(darkInk["--workbench-contrast-timeline-clip"], "var(--vscode-editor-foreground)");
  assertEquals(darkInk["--workbench-contrast-timeline-clip-selected"], "#ffffffff");
});

Deno.test("panel selections blend customized ink once without recoloring menus or standalone tables", () => {
  const theme = { type: "dark" as const, colors: { "editor.background": "#000000" } };
  const colors = {
    "button.background": "#f1b17180", "menu.selectionBackground": "#cc5500", "panel.background": "#101010",
    "list.inactiveSelectionBackground": "#80b1e180",
  };
  const variables = resolveThemeVariables(theme, colors);
  assertEquals(variables["--workbench-contrast-toolbar-selection"], "#816141ff");
  assertEquals(variables["--workbench-contrast-table-inactive-selection"], "#486179ff");
  assertEquals(variables["--vscode-list-inactiveSelectionBackground"], "#80b1e180");
  assertEquals(variables["--vscode-menu-selectionBackground"], "#cc5500ff");

  // A nonopaque panel needs its real backdrop at paint time.
  colors["panel.background"] = "#10101080";
  const translucent = resolveThemeVariables(theme, colors);
  assertEquals(translucent["--workbench-contrast-toolbar-selection"], "var(--vscode-button-background)");
  assertEquals(translucent["--workbench-contrast-table-inactive-selection"], "var(--vscode-list-inactiveSelectionBackground)");
});

const none: ColorValueExpr = { kind: "none" };
const hex = (text: string): ColorValueExpr => ({
  kind: "literal",
  color: parseThemeColor(text)!,
});
const ref = (id: string): ColorValueExpr => ({ kind: "reference", id });
const same = (id: string, value: ColorValueExpr): ColorRegistryEntry => ({
  id,
  defaults: { dark: value, light: value, hc: value, hcLight: value },
});
const theme = (
  type: ResolvableColorTheme["type"] = "dark",
): ResolvableColorTheme => ({ type, colors: {} });
const css = (
  registry: readonly ColorRegistryEntry[],
  value = theme(),
  customizations: ColorCustomizations = {},
) =>
  Object.fromEntries(
    Object.entries(resolveColorRegistry(registry, value, customizations)).map((
      [id, color],
    ) => [id, formatCssColor(color)]),
  );

Deno.test("hex forms, validation, alpha quantization and CSS channel rounding", () => {
  assertEquals(parseThemeColor("#abc"), { r: 170, g: 187, b: 204, a: 1 });
  assertEquals(formatCssColor(parseThemeColor("#AABBCCDD")!), "#aabbccdd");
  assertEquals(formatCssColor(parseThemeColor("#f008")!), "#ff000088");
  assertEquals(parseThemeColor("#00000080")!.a, 0.502);
  for (
    const invalid of [
      "abc",
      "#ab",
      "#gggggg",
      "",
      "#12345",
      "#1234567",
      "#123456789",
      "#ffff\n",
    ]
  ) assertEquals(parseThemeColor(invalid), null);
  assertEquals(
    formatCssColor({ r: -2, g: 255.8, b: 63.5, a: 0.5 }),
    "#00ff4080",
  );
});

Deno.test("all C++ color transforms and conditional branches", () => {
  const registry = [
    same("a", hex("#808080")),
    same("white", hex("#ffffff")),
    same("t", { kind: "transparent", value: ref("white"), factor: 0.5 }),
    same("d", { kind: "darken", value: ref("a"), factor: 0.5 }),
    same("l", { kind: "lighten", value: hex("#404040"), factor: 0.5 }),
    same("o", {
      kind: "opaque",
      value: hex("#ffffff40"),
      background: hex("#000000"),
    }),
    same("one", { kind: "one_of", values: [none, ref("a")] }),
    same("op", { kind: "opacity", value: hex("#ff000080"), factor: 1 }),
    same("cond", {
      kind: "if_defined_then_else",
      id: "x",
      then: hex("#111111"),
      otherwise: hex("#222222"),
    }),
    same("mix", {
      kind: "mix",
      value: hex("#000000"),
      background: hex("#ffffff"),
      factor: 0.25,
    }),
    same("lp", {
      kind: "less_prominent",
      value: ref("a"),
      background: hex("#000000"),
      factor: 0.5,
      transparency: 0.5,
    }),
    same("lp_none", {
      kind: "less_prominent",
      value: ref("a"),
      background: none,
      factor: 0.5,
      transparency: 0.5,
    }),
    same("lp_black", {
      kind: "less_prominent",
      value: hex("#000000"),
      background: hex("#000000"),
      factor: 0.3,
      transparency: 0.6,
    }),
  ];
  const colors = css(registry);
  for (
    const [id, expected] of Object.entries({
      t: "#ffffff80",
      d: "#404040ff",
      l: "#606060ff",
      o: "#404040ff",
      one: "#808080ff",
      op: "#ff0000ff",
      cond: "#222222ff",
      mix: "#3f3f3fff",
      lp: "#40404080",
      lp_none: "#80808040",
      lp_black: "#00000099",
    })
  ) assertEquals(colors[id], expected, id);
  assertEquals(
    css(registry, { type: "dark", colors: { x: "#ffffff" } }).cond,
    "#111111ff",
  );
});

Deno.test("missing transform operands, mix clamping, lighter less-prominent and retained HSLA", () => {
  const registry = [
    same("missing", { kind: "darken", value: none, factor: 1 }),
    same("emptyOne", { kind: "one_of", values: [] }),
    same("missingOpaque", {
      kind: "opaque",
      value: none,
      background: hex("#fff"),
    }),
    same("noBackground", {
      kind: "opaque",
      value: hex("#1234"),
      background: none,
    }),
    same("translucentBackground", {
      kind: "opaque",
      value: hex("#1234"),
      background: hex("#fffffff0"),
    }),
    same("missingMix", {
      kind: "mix",
      value: none,
      background: hex("#fff"),
      factor: 0.5,
    }),
    same("allMissingMix", {
      kind: "mix",
      value: none,
      background: none,
      factor: 0.5,
    }),
    same("clampMix", {
      kind: "mix",
      value: hex("#000"),
      background: hex("#fff"),
      factor: 2,
    }),
    same("lighter", {
      kind: "less_prominent",
      value: hex("#404040"),
      background: hex("#fff"),
      factor: 0.5,
      transparency: 1,
    }),
    same("chain", {
      kind: "darken",
      value: { kind: "lighten", value: hex("#123456"), factor: 0.1 },
      factor: 0.1,
    }),
  ];
  const colors = css(registry);
  assertEquals(colors.missing, undefined);
  assertEquals(colors.emptyOne, undefined);
  assertEquals(colors.missingOpaque, undefined);
  assertEquals(colors.noBackground, "#11223344");
  assertEquals(colors.translucentBackground, "#11223344");
  assertEquals(colors.missingMix, "#7f7f7f80");
  assertEquals(colors.allMissingMix, "#00000000");
  assertEquals(colors.clampMix, "#ffffffff");
  assertEquals(colors.lighter, "#5e5e5eff");
  assertEquals(colors.chain, "#123455ff");
});

Deno.test("lookup order, all four types, default customizations and cycles", () => {
  const registry = [
    {
      id: "c",
      defaults: {
        dark: hex("#111"),
        light: hex("#eee"),
        hc: hex("#222"),
        hcLight: hex("#ddd"),
      },
    },
    same("unset", none),
    same("cond", {
      kind: "if_defined_then_else",
      id: "c",
      then: hex("#aaa"),
      otherwise: hex("#bbb"),
    }),
    same("a", ref("b")),
    same("b", ref("a")),
    same("ok", hex("#010203")),
  ];
  for (
    const [type, expected] of Object.entries({
      dark: "#111111ff",
      light: "#eeeeeeff",
      hc: "#222222ff",
      hcLight: "#ddddddff",
    })
  ) {
    const value = theme(type as ResolvableColorTheme["type"]);
    assertEquals(css(registry, value).c, expected);
    value.colors.c = "#123456";
    assertEquals(css(registry, value).c, "#123456ff");
    assertEquals(css(registry, value, { c: "#654321" }).c, "#654321ff");
    assertEquals(css(registry, value).cond, "#aaaaaaff");
    for (const hidden of [null, "default"]) {
      assertEquals(css(registry, value, { c: hidden }).c, expected);
      assertEquals(css(registry, value, { c: hidden }).cond, "#bbbbbbff");
    }
  }
  const colors = css(registry);
  assertEquals(colors.unset, undefined);
  assertEquals(colors.a, undefined);
  assertEquals(colors.b, undefined);
  assertEquals(colors.ok, "#010203ff");
  assertEquals(colors.cond, "#bbbbbbff"); // registry defaults do not define a theme color
  assertEquals(
    css(registry, theme(), { c: "#fff", extra: "#123" }).cond,
    "#aaaaaaff",
  );
  assertEquals(css(registry, theme(), { extra: "#123" }).extra, "#112233ff");
  assertThrows(
    () => resolveColorRegistry([same("a", none), same("a", none)], theme()),
    Error,
    "duplicate",
  );
});

Deno.test("transforms cannot resolve a reference cycle", () => {
  const white = hex("#ffffff");
  const registry = [
    same("a", { kind: "mix", value: ref("a"), background: white, factor: 0.5 }),
    same("b", { kind: "mix", value: ref("c"), background: white, factor: 0.5 }),
    same("c", ref("b")),
    same("choice", { kind: "one_of", values: [ref("choice"), white] }),
    same("caller", { kind: "one_of", values: [ref("b"), white] }),
    same("independent", {
      kind: "mix",
      value: ref("missing"),
      background: white,
      factor: 0.5,
    }),
  ];
  const colors = css(registry);
  assertEquals(colors.a, undefined);
  assertEquals(colors.b, undefined);
  assertEquals(colors.c, undefined);
  assertEquals(colors.choice, undefined);
  assertEquals(colors.caller, "#ffffffff");
  assertEquals(colors.independent, "#7f7f7f80");
  assertEquals(
    css(registry, { type: "dark", colors: { a: "#ffffff" } }).a,
    "#ffffffff",
  );
});

Deno.test("pinned built-in colors match every C++ assertion and registered IDs", async () => {
  const dark = css(VSCODE_COLOR_REGISTRY, VSCODE_BUILTIN_THEMES.dark2026);
  for (
    const [id, expected] of Object.entries({
      "editor.background": "#121314ff",
      "sideBar.background": "#191a1bff",
      "titleBar.activeBackground": "#191a1bff",
      "statusBar.background": "#191a1bff",
      "list.activeSelectionBackground": "#ffffff22",
      "list.hoverBackground": "#ffffff14",
      "focusBorder": "#3994bcb3",
      "tab.activeBorderTop": "#3994bcff",
      "button.background": "#297aa0ff",
      "foreground": "#bfbfbfff",
      "charts.green": "#86cf86ff",
    })
  ) assertEquals(dark[id], expected, id);
  const light = css(VSCODE_COLOR_REGISTRY, VSCODE_BUILTIN_THEMES.light2026);
  assertEquals(light["sideBar.background"], "#fafafdff");
  assertEquals(light["button.background"], "#0069ccff");
  assertEquals(light["charts.green"], "#388a34ff");
  assertEquals(dark.contrastBorder, undefined);
  for (const key of ["highContrastDark", "highContrastLight"] as const) {
    assertEquals(
      VSCODE_BUILTIN_THEMES[key].type,
      key === "highContrastDark" ? "hc" : "hcLight",
    );
    assertEquals(
      typeof css(VSCODE_COLOR_REGISTRY, VSCODE_BUILTIN_THEMES[key])
        .contrastBorder,
      "string",
    );
  }
  const listed = (await Deno.readTextFile(
    new URL(
      "../../../tools/vscode_themes/color_ids.txt",
      import.meta.url,
    ),
  ))
    .split(/\r?\n/).map((line) => line.trim()).filter((line) =>
      line && !line.startsWith("#")
    );
  assertEquals(listed.length > 0, true);
  for (const id of listed) {
    assertEquals(VSCODE_COLOR_IDS.includes(id), true, id);
  }
  assertEquals(
    VSCODE_COLOR_REGISTRY.map((entry) => entry.id),
    VSCODE_COLOR_IDS,
  );
});

Deno.test("unset colors follow recursive candidates and HC precedence; chrome hover and contrast variables", () => {
  const value = theme();
  value.colors.foreground = "#123456";
  const vars = resolveThemeVariables(value);
  assertEquals(vars["--vscode-sideBar-foreground"], "#123456ff");
  assertEquals(vars["--vscode-sideBarTitle-foreground"], "#123456ff");
  assertEquals(vars["--vscode-contrastBorder"], "#00000000");
  assertEquals(vars["--window-control-hover"], "#ffffff1a");
  assertEquals(vars["--window-close-hover"], "#e81123e6");
  assertEquals(vars["--workbench-contrast-window"], undefined);
  for (const type of ["dark", "light", "hc", "hcLight"] as const) {
    const overrides = { "activityBar.activeFocusBorder": null };
    const result = resolveThemeVariables(theme(type), overrides);
    assertEquals(
      result["--window-control-hover"],
      type === "light" || type === "hcLight" ? "#0000001a" : "#ffffff1a",
    );
    const highContrast = type === "hc" || type === "hcLight";
    for (const token of WORKBENCH_CONTRAST_TOKENS) {
      assertEquals(
        result[token.name],
        highContrast
          ? result[`--vscode-${token.colorId.replaceAll(".", "-")}`]
          : undefined,
      );
    }
    assertEquals(
      result["--vscode-activityBar-activeFocusBorder"],
      type === "hcLight"
        ? "#b5200dff"
        : highContrast
        ? result["--vscode-contrastActiveBorder"]
        : result["--vscode-focusBorder"],
    );
  }
  const missingCandidates = resolveThemeVariables(theme(), {
    foreground: null,
    "sideBar.foreground": "#abcdef",
  });
  assertEquals(
    missingCandidates["--vscode-sideBarTitle-foreground"],
    "#abcdefff",
  );
});

Deno.test("compatibility IDs never override registry, theme or customization values", () => {
  const registered = new Set(VSCODE_COLOR_IDS);
  for (const type of ["dark", "light", "hc", "hcLight"] as const) {
    const value = theme(type), vars = resolveThemeVariables(value);
    for (const [id, candidates] of Object.entries(WEB_COMPAT_COLOR_FALLBACKS)) {
      const key = `--vscode-${id.replaceAll(".", "-")}`;
      if (registered.has(id)) continue;
      assertEquals(typeof vars[key], "string", id);
      if (candidates.length) {
        assertEquals(
          vars[key],
          vars[`--vscode-${candidates[0].replaceAll(".", "-")}`],
          id,
        );
      }
      assertEquals(
        resolveThemeVariables({ ...value, colors: { [id]: "#112233" } })[key],
        "#112233ff",
        id,
      );
      assertEquals(
        resolveThemeVariables(value, { [id]: "#445566" })[key],
        "#445566ff",
        id,
      );
      assertEquals(
        resolveThemeVariables(value, { [id]: null })[key],
        "#00000000",
        id,
      );
      assertEquals(
        resolveThemeVariables({ ...value, colors: { [id]: "#fff" } }, {
          [id]: "default",
        })[key],
        "#00000000",
        id,
      );
    }
  }
  assertEquals(
    resolveThemeVariables(theme())["--vscode-widget-shadow"],
    "#00000024",
  );
  assertEquals(
    resolveThemeVariables(theme("hc"))["--vscode-widget-shadow"],
    "transparent",
  );
});

Deno.test("sparse themes derive action, link, checkbox and validation variables", () => {
  const dark = resolveThemeVariables(VSCODE_BUILTIN_THEMES.abyss);
  const light = resolveThemeVariables(VSCODE_BUILTIN_THEMES.quietLight);
  assertEquals(dark["--vscode-actionBar-toggledBackground"], "#596f9966");
  assertEquals(light["--vscode-actionBar-toggledBackground"], "#9769dc33");
  assertEquals(dark["--vscode-checkbox-background"], "#181f2fff");
  assertEquals(light["--vscode-checkbox-border"], "#cececeff");
  assertEquals(dark["--vscode-textLink-foreground"], "#3794ffff");
  assertEquals(light["--vscode-textLink-activeForeground"], "#006ab1ff");
  assertEquals(
    resolveThemeVariables(theme())["--vscode-inputValidation-errorBackground"],
    "#5a1d1dff",
  );
  assertEquals(
    resolveThemeVariables(theme("light"))["--vscode-inputValidation-errorBackground"],
    "#f2dedeff",
  );
  const custom = resolveThemeVariables(theme(), { "focusBorder": "#123456" });
  assertEquals(custom["--vscode-actionBar-toggledBackground"], "#12345666");
});

Deno.test("public defaults, presets and official catalog use the generated resolver", () => {
  assertEquals(vscodeDark.name, "Obsidian");
  assertEquals(vscodeLight.name, "Paper");
  assertEquals(getDefaultVSCodeTheme("dark").name, "Obsidian");
  assertEquals(getDefaultVSCodeTheme("light").name, "Paper");
  assertEquals(vscodeThemePresets["high-contrast-light"], highContrastLight);
  assertEquals(
    getVSCodeDefaultColors("dark")["editor.background"],
    "#1e1e1eff",
  );
  assertEquals(
    mergeWithDefaults(
      { foreground: "#123456" },
      "dark",
    )["breadcrumb.foreground"],
    "#123456cc",
  );
  assertEquals(
    mergeWithDefaults({ foreground: "#123456" }, "dark", {
      foreground: "default",
    }).foreground,
    "#ccccccff",
  );
  assertEquals(vscodeThemeCatalog.slice(0, 6).map((entry) => entry.id), [
    "obsidian",
    "paper",
    "dark-2026",
    "light-2026",
    "hc-black",
    "hc-light",
  ]);
  assertEquals(vscodeThemeCatalog[5].source, highContrastLight);
  assertEquals(vscodeThemeCatalog[0].preview.background, "#111216");
  assertEquals(vscodeThemeCatalog[2].preview.background, "#121314");
  assertEquals(
    dark2026.colors === VSCODE_BUILTIN_THEMES.dark2026.colors,
    false,
  );
});

Deno.test("every official preset is local, selectable and exported with its own identity", () => {
  const builtins = Object.values(VSCODE_BUILTIN_THEMES);
  const official = vscodeThemeCatalog.filter((entry) => entry.tags.includes("official"));
  assertEquals(official.map((entry) => entry.preset), builtins.map((data) => data.preset));
  assertEquals(
    appearanceSettings.theme.presets.slice(0, 2 + builtins.length),
    ["obsidian", "paper", ...builtins.map((data) => data.preset)],
  );
  assertEquals(new Set(vscodeThemeCatalog.map((entry) => entry.id)).size, vscodeThemeCatalog.length);
  for (const [index, data] of builtins.entries()) {
    const item = official[index];
    assertEquals(item.name, data.label);
    assertEquals(item.author, "Microsoft");
    assertEquals(item.type, data.type);
    if (typeof item.source === "string") throw new Error(`Remote built-in: ${item.name}`);
    assertEquals(item.source.colors, data.colors);
    assertEquals(presetFor(appearanceForPreset(data.preset)), data.preset);
    assertEquals(findBuiltinColorTheme(data.id), data);
    assertEquals(findBuiltinColorTheme(data.builtin), data);
    assertEquals(findBuiltinColorTheme(data.preset), data);
    const colors = mergeWithDefaults(data.colors, data.type);
    const variables = resolveThemeVariables(item.source);
    for (const key of ["editor.background", "editor.foreground", "focusBorder", "sideBar.background"]) {
      assertEquals(variables[`--vscode-${key.replaceAll(".", "-")}`], colors[key], `${item.name} ${key}`);
    }
  }
  assertEquals(findBuiltinColorTheme("dark")?.id, "obsidian");
  assertEquals(findBuiltinColorTheme("light")?.id, "paper");
  assertEquals(findBuiltinColorTheme("dark-2026"), VSCODE_BUILTIN_THEMES.dark2026);
  assertEquals(findBuiltinColorTheme("light-2026"), VSCODE_BUILTIN_THEMES.light2026);
  assertEquals(findBuiltinColorTheme("monokai-classic")?.preset, "monokai");
  assertEquals(findBuiltinColorTheme("solarized-light-classic")?.preset, "solarized-light");
  assertEquals(findBuiltinColorTheme("solarized-dark-classic")?.preset, "solarized-dark");
  assertEquals(findBuiltinColorTheme("dracula"), undefined);
  assertEquals(findBuiltinColorTheme("constructor"), undefined);
  assertEquals(resolveThemeVariables(vscodeThemePresets.abyss)["--vscode-editor-background"], "#000c18ff");
  assertEquals(resolveThemeVariables(vscodeThemePresets["quiet-light"])["--vscode-editor-background"], "#f5f5f5ff");
});

Deno.test("matching imported workbench colors preserves Visual Studio identity without losing custom edits", () => {
  const { name, type, colors } = vscodeThemePresets["visual-studio-dark"];
  const legacy = { name, type, colors: Object.fromEntries(Object.entries(colors).reverse()) };
  assertEquals(presetFor({ mode: null, vscodeThemeJson: JSON.stringify(legacy) }), "visual-studio-dark");
  const edited = { ...legacy, preset: "visual-studio-dark", colors: { ...colors, foreground: "#321" } };
  assertEquals(presetFor({ mode: null, vscodeThemeJson: JSON.stringify(edited) }), "custom");
});

Deno.test("theme application clears obsolete VS Code, window and HC variables", () => {
  const values = new Map<string, string>();
  const style = {
    get length() {
      return values.size;
    },
    setProperty: (key: string, value: string) => {
      values.set(key, value);
    },
    removeProperty: (key: string) => values.delete(key),
    item: (index: number) => [...values.keys()][index] ?? "",
  };
  const target = { style } as unknown as HTMLElement;
  values.set("--unrelated", "keep");
  applyTheme(highContrastLight, target);
  assertEquals(values.has("--workbench-contrast-window"), true);
  applyTheme(dark2026, target);
  assertEquals(values.has("--workbench-contrast-window"), false);
  assertEquals(values.get("--window-control-hover"), "#ffffff1a");
  clearThemeColors(target);
  assertEquals([...values], [["--unrelated", "keep"]]);
});
