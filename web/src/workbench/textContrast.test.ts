import { assert, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { parseThemeColor, resolveThemeVariables, type ThemeRgba } from "../theme/colorResolver.ts";
import { vscodeThemePresets } from "../theme/themes/vscode/index.ts";

type Declarations = Record<string, string>;

/** The commas inside :is(), :not() and [] do not separate selectors. */
function splitSelectors(list: string) {
  const selectors = [""];
  let depth = 0;
  for (const char of list.replace(/\s+/g, " ").replace(/\( /g, "(").replace(/ \)/g, ")")) {
    if (char === "," && !depth) selectors.push("");
    else selectors[selectors.length - 1] += char;
    if ("([".includes(char)) ++depth;
    else if (")]".includes(char)) --depth;
  }
  return selectors.map((selector) => selector.trim());
}

/** The plain rules of a sheet, by selector. Nested @layer blocks are unwrapped; other at-rules are left out. */
function readRules(css: string) {
  const rules = new Map<string, Declarations>();
  const text = css.replace(/\/\*[\s\S]*?\*\//g, "");
  for (let at = 0; at < text.length;) {
    const open = text.indexOf("{", at);
    if (open < 0) break;
    let end = open + 1;
    for (let depth = 1; depth; ++end) depth += text[end] === "{" ? 1 : text[end] === "}" ? -1 : 0;
    const selectors = text.slice(at, open).trim(), body = text.slice(open + 1, end - 1);
    at = end;
    if (selectors.startsWith("@layer")) {
      for (const [selector, declarations] of readRules(body)) {
        rules.set(selector, { ...rules.get(selector), ...declarations });
      }
      continue;
    }
    if (selectors.startsWith("@") || body.includes("{")) continue;
    const declarations = Object.fromEntries(body.split(";").map((line) => {
      const [name, ...value] = line.split(":");
      return [name.trim(), value.join(":").trim()];
    }));
    for (const selector of splitSelectors(selectors)) {
      rules.set(selector, { ...rules.get(selector), ...declarations });
    }
  }
  return rules;
}

function readSheet(url: URL): string {
  const css = Deno.readTextFileSync(url);
  return css.replace(/@import\s+["']([^"']+)["']\s*;/g, (_, rel) => readSheet(new URL(rel, url)));
}

const rules = readRules(
  ["../component-styles.css", "./views/viewControls.css", "./workbenchChrome.css", "./workbenchSettings.css"]
    .map((path) => readSheet(new URL(path, import.meta.url))).join("\n"),
);

const clear: ThemeRgba = { r: 0, g: 0, b: 0, a: 0 };
function over(ink: ThemeRgba, paper: ThemeRgba): ThemeRgba {
  const mix = (top: number, bottom: number) => bottom + ink.a * (top - bottom);
  return { r: mix(ink.r, paper.r), g: mix(ink.g, paper.g), b: mix(ink.b, paper.b), a: 1 };
}
function luminance({ r, g, b }: ThemeRgba) {
  const [x, y, z] = [r, g, b].map((v) => v / 255 <= 0.04045 ? v / 255 / 12.92 : ((v / 255 + 0.055) / 1.055) ** 2.4);
  return 0.2126 * x + 0.7152 * y + 0.0722 * z;
}
function contrast(ink: ThemeRgba, paper: ThemeRgba) {
  const [dark, light] = [luminance(over(ink, paper)), luminance(paper)].sort((a, b) => a - b);
  return (light + 0.05) / (dark + 0.05);
}

/**
 * The text color and the background at the end of a chain of elements, each given by the selectors that style it, the
 * strongest last. Custom properties apply to the element that sets them and below, as in a browser.
 */
function paint(variables: Declarations, chain: readonly string[][], ink = "color") {
  let scope = variables;
  const resolve = (value: string): string =>
    value.replace(/var\((--[\w-]+)\)/g, (_, name) => resolve(scope[name] ?? "missing " + name));
  function color(value: string) {
    if (value === "transparent") return clear;
    const parsed = parseThemeColor(resolve(value));
    assert(parsed, `${chain.join(" > ")}: ${value} is ${resolve(value)}`);
    return parsed;
  }
  let text = color("var(--vscode-foreground)"), paper = color("var(--vscode-editor-background)");
  let own: string | undefined;
  for (const selectors of chain) {
    const style: Declarations = {};
    for (const selector of selectors) {
      const rule = rules.get(selector);
      assert(rule, `No rule for ${selector}`);
      const { background, ...rest } = rule;
      Object.assign(style, background && { "background-color": background }, rest);
    }
    const inherited = scope;
    const custom = Object.entries(style).filter(([name]) => name.startsWith("--"));
    scope = { ...inherited, ...Object.fromEntries(custom.map(([name, value]) => {
      return [name, value.replace(/var\((--[\w-]+)\)/g, (_, source) => inherited[source])];
    })) };
    if (style.color && style.color !== "inherit") text = color(style.color);
    const fill = style["background-color"];
    if (fill && fill !== "none") paper = over(color(fill), paper);
    own = style[ink];
  }
  if (ink === "color") return { ink: text, paper };
  const [, value] = /(var\(--[\w-]+\)|transparent)$/.exec(own ?? "") ?? [];
  assert(value, `No ${ink} on ${chain.join(" > ")}`);
  return { ink: color(value), paper };
}

/** The page's properties as computed there. They do not change where an element replaces what they refer to. */
function pageVariables(preset: keyof typeof vscodeThemePresets) {
  const variables = resolveThemeVariables(vscodeThemePresets[preset]);
  const value = (name: string): string => /^var\((.+)\)$/.exec(variables[name])?.[1] ?? "";
  return Object.fromEntries(Object.keys(variables).map((name) => [name, variables[value(name)] ?? variables[name]]));
}

function check(cases: Record<string, readonly string[][]>, minimum: number, ink?: string) {
  const failures: string[] = [];
  for (const preset of Object.keys(vscodeThemePresets) as (keyof typeof vscodeThemePresets)[]) {
    const variables = pageVariables(preset);
    for (const [name, chain] of Object.entries(cases)) {
      const painted = paint(variables, chain, ink);
      const ratio = contrast(painted.ink, painted.paper);
      if (ratio < minimum) failures.push(`${preset}: ${name} ${ratio.toFixed(2)}`);
    }
  }
  assertEquals(failures, []);
}

const panel = [[".rvis-dialog-content"], [".wb-preferences"]];
const button = ".rvis-button-base", secondary = ".rvis-button-secondary";
const pressed = ".rvis-dialog-content .rvis-button-base:hover:not(:disabled)";
const field = [...panel, [".rvis-input-base"]];

Deno.test("every text in the Settings dialog has 4.5:1 in every theme", () => {
  check({
    "title, name and value": panel,
    "section heading": [...panel, [".wb-setting-category"]],
    "description, note, count and Modified": [...panel, [".rvis-setting-hint"]],
    "application heading": [...panel, [".wb-settings-application"]],
    "footer": [...panel, [".wb-settings-status"]],
    "Reset, Reset All and Undo": [...panel, [".wb-setting-reset"]],
    "hovered link": [...panel, [".wb-setting-reset", ".wb-setting-reset:hover"]],
    "problem": [...panel, ['.wb-preferences [role="alert"]']],
    "section": [...panel, [".wb-settings-entry"]],
    "hovered section": [...panel, [".wb-settings-entry", ".wb-settings-entry:hover"]],
    "current section": [...panel, [".wb-settings-entry", '.wb-settings-entry[aria-current="true"]']],
    "field and list": field,
    "placeholder": [...field,
      [':where(input, textarea):where(:not([class*="workbench-"], [class*="wb-"]))::placeholder']],
    "chosen scope": [...panel, [".rvis-theme-choices span", ".rvis-theme-choices input:checked + span"]],
    "hovered scope": [...panel, [".rvis-theme-choices span", ".rvis-theme-choices label:hover span"]],
    "button": [...panel, [button]],
    "hovered button": [...panel, [button, `${button}:hover:not(:disabled)`, pressed]],
    "secondary button": [...panel, [button, secondary]],
    "hovered secondary button": [...panel, [button, secondary, `${secondary}:hover:not(:disabled)`, pressed]],
    "shortcut": [...panel, [".workbench-keybinding-chip"]],
  }, 4.5);
});

Deno.test("focus, changed settings and the filter's state have 3:1 in the Settings dialog in every theme", () => {
  check({
    "focused control": [...panel, [
      '.wb-preferences :is(button, input, select, summary):where(:not([type="checkbox"], [type="radio"], .wb-settings-entry)):focus-visible',
    ]],
    "focused checkbox": [...panel, [
      'input[type="checkbox"]:where(:focus-visible, [data-workbench-focus="keyboard"]):not([data-workbench-focus="pointer"])',
    ]],
    "focused scope": [...panel, [".rvis-theme-choices input:focus-visible + span"]],
    "focused section": [...panel, [
      ".wb-settings-entry", '.wb-settings-entry[aria-current="true"]', ".wb-settings-entry:hover", ":focus-visible",
      ".wb-settings-entry:focus-visible",
    ]],
  }, 3, "outline");
  // The dialog is what lies around the edge of a field, and beside a bar.
  check({ "focused field": [...panel, [".rvis-input-base:focus"]] }, 3, "border-color");
  check({
    "changed setting": [...panel, [".wb-setting-modified"]],
    "current section": [...panel, ['.wb-settings-entry[aria-current="true"]']],
  }, 3, "border-inline-start-color");
  check({
    "filter": [...panel, [".workbench-icon-button", ".wb-settings-filter"]],
    "pressed filter": [...panel, [
      ".workbench-icon-button", ".wb-settings-filter", '.wb-settings-filter[aria-pressed="true"]',
    ]],
  }, 3);
});

Deno.test("quick pick has 4.5:1 for its prompt and every muted text, also on a hovered or selected row", () => {
  const list = '.workbench-quick-pick-results[role="listbox"]', row = ".workbench-quick-pick-row";
  const states = `.workbench-quick-pick-results ${row}:is(.selected, :hover)[aria-disabled="false"]`;
  const parts = ":is(.workbench-quick-pick-category, .workbench-quick-pick-detail, .workbench-shortcut)";
  const muted = {
    category: ".workbench-quick-pick-category",
    detail: ".workbench-quick-pick-detail",
    shortcut: `${list} ${row}[aria-disabled="false"] .workbench-shortcut`,
  };
  const picker = [[".workbench-quick-pick"]];
  const hovered = [...picker, [`${list} ${row}:not(.selected, [aria-disabled="true"]):hover`]];
  const selected = [...picker, [`${row}.selected`]];
  check({
    "prompt": [...picker, [".workbench-quick-pick-input"], [".workbench-quick-pick-input::placeholder"]],
    "prompt after a prefix": [...picker, [".workbench-quick-pick-input"], [".workbench-quick-pick-hint"]],
    "row": picker, "hovered row": hovered, "selected row": selected,
    "heading": [...picker, [".workbench-quick-pick-separator"]],
    "empty list": [...picker, [".workbench-quick-pick-empty"]],
    "footer": [...picker, [".workbench-quick-pick-footer"]],
    ...Object.fromEntries(Object.entries(muted).flatMap(([name, selector]) => [
      [name, [...picker, [selector]]],
      [`hovered ${name}`, [...hovered, [selector, `${states} ${parts}`]]],
      [`selected ${name}`, [...selected, [selector, `${states} ${parts}`]]],
    ])),
  }, 4.5);
});
