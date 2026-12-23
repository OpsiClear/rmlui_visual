// Port of core/model/src/color_theme.cpp; VS Code 1.148.0 color arithmetic.
import {
  type ColorRegistryEntry,
  type ColorValueExpr,
  VSCODE_COLOR_REGISTRY,
} from "./generated/vscodeColorRegistry.generated.ts";
import {
  UNSET_COLOR_FALLBACKS,
  WORKBENCH_CONTRAST_TOKENS,
} from "./generated/designTokens.generated.ts";

export type ThemeRgba = { r: number; g: number; b: number; a: number };
export type ColorCustomizations = Record<string, string | ThemeRgba | null>;
export interface ResolvableColorTheme {
  type: "dark" | "light" | "hc" | "hcLight";
  colors: Record<string, string | ThemeRgba | undefined>;
}

const clamp = (v: number, lo: number, hi: number) =>
  Math.max(lo, Math.min(hi, v));
const toInt = (v: number) => Number.isNaN(v) ? 0 : Math.trunc(v);
const roundFloat = (v: number, digits = 3) => {
  const scale = 10 ** digits;
  return Math.round(v * scale) / scale;
};
function rgba(r: number, g: number, b: number, a = 1): ThemeRgba {
  return {
    r: toInt(clamp(r, 0, 255)),
    g: toInt(clamp(g, 0, 255)),
    b: toInt(clamp(b, 0, 255)),
    a: roundFloat(clamp(a, 0, 1)),
  };
}

export function parseThemeColor(text: string): ThemeRgba | null {
  if (!/^#(?:[\da-f]{3}|[\da-f]{4}|[\da-f]{6}|[\da-f]{8})$/i.test(text)) {
    return null;
  }
  const digits = text.slice(1);
  const expanded = digits.length <= 4
    ? [...digits].map((digit) => digit + digit).join("")
    : digits;
  const bytes = expanded.match(/../g)!.map((byte) => parseInt(byte, 16));
  return rgba(bytes[0], bytes[1], bytes[2], (bytes[3] ?? 255) / 255);
}

export function formatCssColor(color: ThemeRgba): string {
  return "#" + [color.r, color.g, color.b, color.a * 255]
    .map((v) => clamp(Math.round(v), 0, 255).toString(16).padStart(2, "0"))
    .join("");
}

type Hsla = { h: number; s: number; l: number; a: number };
function hsla(h: number, s: number, l: number, a: number): Hsla {
  return {
    h: toInt(clamp(h, 0, 360)),
    s: roundFloat(clamp(s, 0, 1)),
    l: roundFloat(clamp(l, 0, 1)),
    a: roundFloat(clamp(a, 0, 1)),
  };
}
function hslaFromRgba(value: ThemeRgba): Hsla {
  const r = value.r / 255, g = value.g / 255, b = value.b / 255;
  const max = Math.max(r, g, b), min = Math.min(r, g, b);
  const l = (min + max) / 2, chroma = max - min;
  let h = 0, s = 0;
  if (chroma > 0) {
    s = Math.min(l <= 0.5 ? chroma / (2 * l) : chroma / (2 - 2 * l), 1);
    if (max === r) h = (g - b) / chroma + (g < b ? 6 : 0);
    else if (max === g) h = (b - r) / chroma + 2;
    else h = (r - g) / chroma + 4;
    h = Math.round(h * 60);
  }
  return hsla(h, s, l, value.a);
}
function hueToChannel(p: number, q: number, t: number): number {
  if (t < 0) t += 1;
  if (t > 1) t -= 1;
  if (t < 1 / 6) return p + (q - p) * 6 * t;
  if (t < 1 / 2) return q;
  if (t < 2 / 3) return p + (q - p) * (2 / 3 - t) * 6;
  return p;
}
function rgbaFromHsla(value: Hsla): ThemeRgba {
  const h = value.h / 360, s = value.s, l = value.l;
  if (s === 0) {
    const channel = Math.round(l * 255);
    return rgba(channel, channel, channel, value.a);
  }
  const q = l < 0.5 ? l * (1 + s) : l + s - l * s;
  const p = 2 * l - q;
  return rgba(
    Math.round(hueToChannel(p, q, h + 1 / 3) * 255),
    Math.round(hueToChannel(p, q, h) * 255),
    Math.round(hueToChannel(p, q, h - 1 / 3) * 255),
    value.a,
  );
}

function relativeLuminance({ r, g, b }: ThemeRgba): number {
  const component = (v: number) => {
    const c = v / 255;
    return c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4;
  };
  return 0.2126 * component(r) + 0.7152 * component(g) + 0.0722 * component(b);
}
function contrastRatio(a: ThemeRgba, b: ThemeRgba): number {
  const x = relativeLuminance(a) + 0.05, y = relativeLuminance(b) + 0.05;
  return Math.max(x, y) / Math.min(x, y);
}
/** Exact, unlike the registry's arithmetic: truncated channels misjudge a color at the limit. */
function blend(from: ThemeRgba, to: ThemeRgba, share: number): ThemeRgba {
  const at = (channel: "r" | "g" | "b") => from[channel] + share * (to[channel] - from[channel]);
  return { r: at("r"), g: at("g"), b: at("b"), a: 1 };
}
const paintOver = (ink: ThemeRgba, paper: ThemeRgba) => blend(paper, ink, ink.a);

class Color {
  constructor(readonly rgba: ThemeRgba, readonly storedHsla?: Hsla) {}
  hsla(): Hsla {
    return this.storedHsla ?? hslaFromRgba(this.rgba);
  }
  luminance(): number {
    return roundFloat(relativeLuminance(this.rgba), 4);
  }
  lighten(factor: number): Color {
    const v = this.hsla();
    const next = hsla(v.h, v.s, v.l + v.l * factor, v.a);
    return new Color(rgbaFromHsla(next), next);
  }
  darken(factor: number): Color {
    return this.lighten(-factor);
  }
  transparent(factor: number): Color {
    const { r, g, b, a } = this.rgba;
    return new Color(rgba(r, g, b, a * factor));
  }
  opacity(factor: number): Color {
    const { r, g, b } = this.rgba;
    return new Color(rgba(r, g, b, factor));
  }
  mix(other: Color, factor: number): Color {
    const t = clamp(factor, 0, 1), a = this.rgba, b = other.rgba;
    return new Color(
      rgba(
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t,
      ),
    );
  }
  opaque(background: Color): Color {
    const a = this.rgba, b = background.rgba;
    if (a.a === 1 || b.a !== 1) return this;
    return new Color(
      rgba(
        b.r - a.a * (b.r - a.r),
        b.g - a.a * (b.g - a.g),
        b.b - a.a * (b.b - a.b),
        1,
      ),
    );
  }
}
function lighterColor(of: Color, relative: Color, factor: number): Color {
  const lum1 = of.luminance(), lum2 = relative.luminance();
  if (lum1 > lum2) return of;
  return of.lighten((factor === 0 ? 0.5 : factor) * (lum2 - lum1) / lum2);
}
function darkerColor(of: Color, relative: Color, factor: number): Color {
  const lum1 = of.luminance(), lum2 = relative.luminance();
  if (lum1 < lum2) return of;
  return of.darken((factor === 0 ? 0.5 : factor) * (lum1 - lum2) / lum1);
}
function toColor(value: string | ThemeRgba | null | undefined): Color | null {
  const parsed = typeof value === "string" ? parseThemeColor(value) : value;
  return parsed
    ? new Color(rgba(parsed.r, parsed.g, parsed.b, parsed.a))
    : null;
}

export function resolveColorRegistry(
  registry: readonly ColorRegistryEntry[],
  theme: ResolvableColorTheme,
  customizations: ColorCustomizations = {},
): Record<string, ThemeRgba> {
  const entries = new Map<string, ColorRegistryEntry>();
  for (const entry of registry) {
    if (!entry.id || entries.has(entry.id)) {
      throw new Error(`Invalid or duplicate color ID: ${entry.id}`);
    }
    entries.set(entry.id, entry);
  }
  const memo = new Map<string, Color | null>();
  const active = new Set<string>();
  const hasCustom = (id: string) => Object.hasOwn(customizations, id);
  const defines = (id: string) =>
    hasCustom(id)
      ? toColor(customizations[id]) !== null
      : toColor(theme.colors[id]) !== null;
  function evaluate(expr: ColorValueExpr): Color | null {
    switch (expr.kind) {
      case "none":
        return null;
      case "literal":
        return toColor(expr.color);
      case "reference":
        return color(expr.id);
      case "darken":
        return evaluate(expr.value)?.darken(expr.factor) ?? null;
      case "lighten":
        return evaluate(expr.value)?.lighten(expr.factor) ?? null;
      case "transparent":
        return evaluate(expr.value)?.transparent(expr.factor) ?? null;
      case "opacity":
        return evaluate(expr.value)?.opacity(expr.factor) ?? null;
      case "mix":
        return (evaluate(expr.value) ?? new Color(rgba(0, 0, 0, 0))).mix(
          evaluate(expr.background) ?? new Color(rgba(0, 0, 0, 0)),
          expr.factor,
        );
      case "opaque": {
        const from = evaluate(expr.value),
          background = evaluate(expr.background);
        return from && background ? from.opaque(background) : from;
      }
      case "one_of":
        for (const candidate of expr.values) {
          const found = evaluate(candidate);
          if (found) return found;
        }
        return null;
      case "if_defined_then_else":
        return evaluate(defines(expr.id) ? expr.then : expr.otherwise);
      case "less_prominent": {
        const from = evaluate(expr.value);
        if (!from) return null;
        const background = evaluate(expr.background);
        if (!background) {
          return from.transparent(expr.factor * expr.transparency);
        }
        return (from.luminance() < background.luminance()
          ? lighterColor(from, background, expr.factor)
          : darkerColor(from, background, expr.factor)).transparent(
            expr.transparency,
          );
      }
    }
  }
  function color(id: string): Color | null {
    if (hasCustom(id)) {
      const custom = toColor(customizations[id]);
      if (custom) return custom;
    } else {
      const own = toColor(theme.colors[id]);
      if (own) return own;
    }
    if (memo.has(id)) return memo.get(id)!;
    const entry = entries.get(id);
    if (!entry || active.has(id)) return null;
    active.add(id);
    const result = evaluate(entry.defaults[theme.type] ?? entry.defaults.dark);
    active.delete(id);
    memo.set(id, result);
    return result;
  }
  const ids = new Set([
    ...entries.keys(),
    ...Object.keys(theme.colors),
    ...Object.keys(customizations),
  ]);
  const result: Record<string, ThemeRgba> = {};
  for (const id of [...ids].sort()) {
    const found = color(id);
    if (found) result[id] = found.rgba;
  }
  return result;
}

/** Compatibility candidates for legacy web-only IDs. Registered defaults win. */
export const WEB_COMPAT_COLOR_FALLBACKS: Readonly<
  Record<string, readonly string[]>
> = {
  "dropdown.listBackground": ["dropdown.background"],
  "statusBar.hoverBackground": ["statusBarItem.hoverBackground"],
  "keybindingTable.rowsBackground": ["list.hoverBackground"],
  "testing.iconPassed": ["charts.green"],
  "activityBar.hoverBackground": ["toolbar.hoverBackground"],
  "activityBar.hoverForeground": ["activityBar.foreground"],
  "widget.shadow": [],
  "textCodeBlock.background": ["editorWidget.background"],
  "textPreformat.foreground": ["foreground"],
  "symbolIcon.fileForeground": ["foreground"],
  "symbolIcon.folderForeground": ["foreground"],
  "terminal.background": ["editor.background"],
  "terminal.foreground": ["editor.foreground"],
};

export function resolveThemeVariables(
  theme: ResolvableColorTheme,
  customizations: ColorCustomizations = {},
): Record<string, string> {
  const colors = resolveColorRegistry(
    VSCODE_COLOR_REGISTRY,
    theme,
    customizations,
  );
  return resolveThemeVariablesFromResolved(theme, colors, customizations);
}

export function resolveThemeVariablesFromResolved(
  theme: ResolvableColorTheme,
  colors: Readonly<Record<string, ThemeRgba>>,
  customizations: ColorCustomizations = {},
): Record<string, string> {
  const hc = theme.type === "hc" || theme.type === "hcLight";
  const light = theme.type === "light" || theme.type === "hcLight";
  const fallbacks = new Map(
    UNSET_COLOR_FALLBACKS.map((entry) => [entry.id, entry]),
  );
  const compatColors = new Map<string, ThemeRgba>();
  function shown(id: string, active = new Set<string>()): ThemeRgba | null {
    if (colors[id]) return colors[id];
    const compat = compatColors.get(id);
    if (compat) return compat;
    if (active.has(id)) return null;
    const entry = fallbacks.get(id);
    if (!entry) return null;
    active.add(id);
    for (
      const candidate of [...(hc ? entry.highContrast : []), ...entry.shows]
    ) {
      const found = shown(candidate, active);
      if (found) {
        active.delete(id);
        return found;
      }
    }
    active.delete(id);
    return null;
  }
  const result: Record<string, string> = {};
  const cssVar = (id: string) => `--vscode-${id.replaceAll(".", "-")}`;
  const registered = new Set(VSCODE_COLOR_REGISTRY.map((entry) => entry.id));
  for (
    const id of new Set([
      ...registered,
      ...Object.keys(theme.colors),
      ...Object.keys(customizations),
    ])
  ) {
    result[cssVar(id)] = formatCssColor(shown(id) ?? rgba(0, 0, 0, 0));
  }
  for (const [id, candidates] of Object.entries(WEB_COMPAT_COLOR_FALLBACKS)) {
    if (
      registered.has(id) || Object.hasOwn(theme.colors, id) ||
      Object.hasOwn(customizations, id)
    ) continue;
    let fallback = "#00000000";
    if (id === "widget.shadow") {
      fallback = hc ? "transparent" : light ? "#00000029" : "#00000024";
    }
    for (const candidate of candidates) {
      const found = shown(candidate);
      if (found) {
        compatColors.set(id, found);
        fallback = formatCssColor(found);
        break;
      }
    }
    result[cssVar(id)] = fallback;
  }
  // Resolve only the view alias, not the host's color ID. A translucent
  // selection can make an otherwise legible focus border disappear.
  const color = (id: string) => shown(id) ?? rgba(0, 0, 0, 0);
  const editor = color("editor.background");
  // Resolve surface tints before painting glyphs and masks. A translucent
  // layer can round the two contributions separately instead of their sum.
  function selectionFill(id: string, base: ThemeRgba) {
    if (base.a !== 1) return `var(${cssVar(id)})`;
    const selection = color(id);
    return formatCssColor(blend(base, selection, Math.round(255 * selection.a) / 255));
  }
  const panelColor = color("panel.background");
  result["--workbench-contrast-table-selection"] = selectionFill("list.activeSelectionBackground", editor);
  result["--workbench-contrast-table-inactive-selection"] =
    selectionFill("list.inactiveSelectionBackground", panelColor);
  result["--workbench-contrast-toolbar-selection"] = selectionFill("button.background", panelColor);
  const white = rgba(255, 255, 255), black = rgba(0, 0, 0);
  const extreme = (paper: ThemeRgba) => contrastRatio(white, paper) > contrastRatio(black, paper) ? white : black;
  /** The color itself, or the nearest one toward black or white that is readable. */
  function readableTone(id: string, paper: ThemeRgba, minimum: number) {
    const own = paintOver(color(id), paper);
    if (contrastRatio(own, paper) >= minimum) return `var(${cssVar(id)})`;
    let ink = own;
    for (let step = 1; contrastRatio(ink, paper) < minimum; ++step) {
      const { r, g, b } = blend(own, extreme(paper), step / 20);
      ink = rgba(Math.round(r), Math.round(g), Math.round(b));
    }
    return formatCssColor(ink);
  }
  function role(
    name: string,
    id: string,
    fill: string,
    minimum: number,
    fallback?: string,
    surface = editor,
  ) {
    const paper = paintOver(color(fill), surface);
    const selected = (fallback ? [id, fallback, "foreground"] : [id])
      .find((candidate) => contrastRatio(paintOver(color(candidate), paper), paper) >= minimum);
    // An accent has no fixed polarity. Without a theme fallback, use the
    // higher-contrast extreme rather than the window's foreground.
    result[`--workbench-contrast-${name}`] = selected
      ? `var(${cssVar(selected)})`
      : fallback ? readableTone(id, paper, minimum) : formatCssColor(extreme(paper));
  }
  /** Unlike role(), keeps the hue where it says something: a link, an error, the focus, a muted label. */
  function tone(name: string, id: string, fill: string, minimum: number, surface = editor) {
    result[`--workbench-contrast-${name}`] = readableTone(id, paintOver(color(fill), surface), minimum);
  }
  role("input-border", "input.border", "input.background", 3, "descriptionForeground");
  role("placeholder", "input.placeholderForeground", "input.background", 4.5, "descriptionForeground");
  role("property-label", "descriptionForeground", "sideBar.background", 4.5, "sideBar.foreground");
  role("property-secondary", "icon.foreground", "sideBar.background", 4.5, "sideBar.foreground");
  role("property-disabled", "disabledForeground", "input.background", 4.5, "descriptionForeground");
  role("property-border", "input.border", "input.background", 3, "icon.foreground");
  role("property-thumb", "progressBar.background", "sideBar.background", 3, "focusBorder");
  role("property-focus", "focusBorder", "input.background", 3, "input.foreground");
  role("checkbox-border", "checkbox.border", "checkbox.background", 3, "icon.foreground");
  role("checkbox-mark", "button.foreground", "button.background", 4.5);
  role("checkbox-hover-mark", "button.foreground", "button.hoverBackground", 4.5);
  role("button-border", "button.secondaryBorder", "button.secondaryBackground", 3, "descriptionForeground");
  role("panel-action-border", "panel.border", "panel.background", 3, "descriptionForeground");
  role("activity-separator", "descriptionForeground", "activityBar.background", 3, "activityBar.foreground");
  role("activity-label", "activityBar.inactiveForeground", "activityBar.background", 4.5, "activityBar.foreground");
  const panel = paintOver(panelColor, editor);
  role("timeline-clip", "editor.foreground", "charts.blue", 4.5, undefined, panel);
  role("timeline-clip-muted", "editor.foreground", "disabledForeground", 4.5, undefined, panel);
  role("timeline-clip-selected", "editor.foreground", "list.activeSelectionBackground", 4.5, undefined, panel);
  role("muted", "disabledForeground", "sideBar.background", 4.5, "descriptionForeground");
  role("menu-muted", "disabledForeground", "menu.background", 4.5, "descriptionForeground");
  role("status-muted", "disabledForeground", "statusBar.background", 4.5, "statusBar.foreground");
  role("selection", "list.focusAndSelectionOutline", "list.activeSelectionBackground", 3, "menu.selectionBorder");
  const dialog = paintOver(color("editorWidget.background"), editor);
  tone("dialog-label", "descriptionForeground", "editorWidget.background", 4.5);
  tone("dialog-link", "textLink.foreground", "editorWidget.background", 4.5);
  tone("dialog-error", "errorForeground", "editorWidget.background", 4.5);
  tone("dialog-focus", "focusBorder", "editorWidget.background", 3);
  tone("dialog-field", "input.foreground", "input.background", 4.5, dialog);
  tone("dialog-button", "button.foreground", "button.background", 4.5, dialog);
  tone("dialog-button-hover", "button.foreground", "button.hoverBackground", 4.5, dialog);
  tone("dialog-secondary-hover", "button.secondaryForeground", "button.secondaryHoverBackground", 4.5, dialog);
  const picker = paintOver(color("quickInput.background"), editor);
  tone("quick-pick-detail", "descriptionForeground", "quickInput.background", 4.5);
  tone("quick-pick-heading", "pickerGroup.foreground", "quickInput.background", 4.5);
  tone("quick-pick-selection", "quickInputList.focusForeground", "quickInputList.focusBackground", 4.5, picker);
  result["--window-control-hover"] = light ? "#0000001a" : "#ffffff1a";
  result["--window-close-hover"] = "#e81123e6";
  if (hc) {
    for (const token of WORKBENCH_CONTRAST_TOKENS) {
      result[token.name] = result[cssVar(token.colorId)];
    }
  }
  return result;
}
