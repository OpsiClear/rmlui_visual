import { formatCssColor, parseThemeColor } from "../../theme/colorResolver.ts";
import {
  grid_dot_contrast,
  grid_line_contrast,
  grid_major_dot_contrast,
  grid_major_line_contrast,
} from "../../theme/generated/visualLayout.ts";
import type { GraphColor } from "./types.ts";

function mix(a: string, b: string, amount: number, alpha = 255) {
  const x = parseThemeColor(a)!, y = parseThemeColor(b)!;
  return formatCssColor({
    r: x.r * (1 - amount) + y.r * amount,
    g: x.g * (1 - amount) + y.g * amount,
    b: x.b * (1 - amount) + y.b * amount,
    a: alpha / 255,
  });
}

function linear(channel: number) {
  const v = channel / 255;
  return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4;
}

function luminance(color: string) {
  const { r, g, b } = parseThemeColor(color)!;
  return 0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b);
}

type Emphasis = "normal" | "hover" | "incident" | "tint";

interface SurfaceColors {
  fill: string;
  border: string;
}

export interface GraphPalette {
  light: boolean;
  font: string;
  background: string;
  /** Canvas pattern: the ordinary marks, then the major ones. */
  dots: readonly [string, string];
  lines: readonly [string, string];
  text: string;
  muted: string;
  secondary: string;
  quiet: string;
  link: string;
  card: string;
  alt: string;
  facet: string;
  border: string;
  rule: string;
  hover: string;
  selected: string;
  selection: string;
  edge: string;
  ink(color: string, emphasis?: Emphasis): string;
  bar(role?: GraphColor): SurfaceColors;
  shadowNear: string;
  shadowFar: string;
  group(role: GraphColor): SurfaceColors;
  groupHeader: string;
  colors: Record<Exclude<GraphColor, `#${string}`>, string>;
  color(role: GraphColor): string;
  surface(role: GraphColor): string;
  tint(role: GraphColor): string;
}

/** Same workbench roles and surface elevations as make_node_graph_palette. */
export function graphPalette(style: CSSStyleDeclaration): GraphPalette {
  const token = (name: string, fallback: string) => {
    const text = style.getPropertyValue(`--vscode-${name}`).trim();
    const parsed = parseThemeColor(text);
    return parsed ? formatCssColor({ ...parsed, a: 1 }) : fallback;
  };
  const editor = token("editor-background", "#18181b");
  const rgb = parseThemeColor(editor)!;
  const light = 0.2126 * rgb.r + 0.7152 * rgb.g + 0.0722 * rgb.b > 128;
  const background = light ? "#f1f4f8" : mix(editor, "#000", 0.36);
  const foreground = token("editor-foreground", light ? "#181d24" : "#eaeef4");
  const muted = token("descriptionForeground", light ? "#5c6878" : "#909aaa");
  const card = light ? mix(token("editorWidget-background", editor), "#fff", 0.98) : "#1e222b";
  const alt = token("sideBar-background", light ? "#f6f8fb" : "#181c24");
  const rule = light
    ? mix(token("editorWidget-border", mix(card, foreground, 0.18)), "#cbd5e1", 0.5)
    : "#353c4c";
  const blue = token("charts-blue", light ? "#1a5cff" : "#57a3f8");
  const green = token("charts-green", light ? "#288a3c" : "#70cc84");
  const purple = token("charts-purple", light ? "#723aaa" : "#ad80d7");
  const red = token("charts-red", light ? "#c02e2e" : "#ef8773");
  const amber = token("charts-yellow", light ? "#b47a10" : "#e0b97f");
  const orange = token("charts-orange", light ? "#d18616" : "#e0943e");
  const cyan = mix(blue, green, 0.42);
  const accent = token("button-background", blue);
  const colors = {
    neutral: muted, accent, blue, green, purple, red, amber, orange, cyan,
    teal: mix(green, cyan, 0.45), indigo: mix(blue, purple, 0.48), pink: mix(purple, red, 0.5),
  };
  const facet = light ? "#f4f7fb" : "#252a36";
  const group = light ? "#e6ecf3" : "#161a22";
  const groupTint = light ? 0.05 : 0.08;
  const groupHeader = light ? "#dce4eef2" : "#1d222df2";

  // Match make_node_graph_palette. Reserve the stronger graphic floor for tinted cards.
  const extreme = light ? "#000" : "#fff";
  const selected = mix(card, accent, light ? 0.045 : 0.075);
  const tintAmount = light ? 0.12 : 0.22;
  const worst = light ? Math.min : Math.max;
  const paper = worst(
    luminance(background), luminance(mix(group, extreme, groupTint)), luminance(groupHeader),
    luminance(card), luminance(alt), luminance(facet), luminance(selected),
  );
  const tinted = worst(paper, luminance(mix(card, extreme, tintAmount)));
  const limit = (surface: number, ratio: number) => (surface + 0.05) * (light ? 1 / ratio : ratio) - 0.05;
  const graphic = limit(paper, 3), tintedGraphic = limit(tinted, 3);
  const plainText = limit(paper, 4.5), tintedText = limit(tinted, 4.5);
  function contrast(base: string, target: string, threshold: number, steps = 8) {
    for (let step = 0; step <= steps; ++step) {
      const candidate = step === 0 ? base : mix(base, target, step / steps);
      const value = luminance(candidate);
      if (light ? value <= threshold : value >= threshold) return candidate;
    }
    return extreme;
  }
  const text = contrast(foreground, extreme, light ? tintedText : Math.max(0.7, tintedText));
  const inks = {
    normal: new Map<string, string>(), hover: new Map<string, string>(), incident: new Map<string, string>(),
    tint: new Map<string, string>(),
  };
  function ink(color: string, emphasis: Emphasis = "normal") {
    const cache = inks[emphasis], cached = cache.get(color);
    if (cached) return cached;
    const base = mix(color, text, emphasis === "hover" ? 0.35 : emphasis === "incident" ? 0.2 : 0);
    const value = contrast(base, text, emphasis === "tint" ? tintedGraphic : graphic);
    cache.set(color, value);
    return value;
  }

  const quiet = contrast(muted, text, plainText);
  // The faintest theme ink that reaches the ratio, so every theme shows the same pattern.
  const canvas = luminance(background);
  const pattern = (ratio: number) => contrast(background, quiet, limit(canvas, ratio), 64);

  const border = ink(rule);
  const edge = ink(light ? mix(muted, text, 0.18) : mix(rule, muted, 0.78));
  const groups = new Map<GraphColor, SurfaceColors>();
  const bars = new Map<GraphColor, SurfaceColors>([["neutral", { fill: facet, border: edge }]]);
  const surfaces = new Map<GraphColor, string>();
  return {
    light, background, text, muted, quiet, card, alt, border, rule, selected, edge, colors, facet, groupHeader, ink,
    dots: [pattern(grid_dot_contrast), pattern(grid_major_dot_contrast)],
    lines: [pattern(grid_line_contrast), pattern(grid_major_line_contrast)],
    // Canvas labels use the native Plex masters. The dark chrome's negative
    // grade thins the 14px graph body below a device pixel at 1x.
    font: style.getPropertyValue("--workbench-plex-inset").trim() ||
      style.getPropertyValue("--workbench-inset-family").trim() || style.fontFamily || "system-ui, sans-serif",
    secondary: contrast(mix(text, muted, 0.34), text, tintedText),
    link: contrast(blue, text, tintedText),
    hover: ink(mix(border, text, 0.35), "tint"),
    selection: contrast(token("focusBorder", blue), text, plainText),
    shadowNear: light ? "#0f172a18" : "#00000048",
    shadowFar: light ? "#0f172a0a" : "#00000022",
    group(role) {
      let pair = groups.get(role);
      if (!pair) {
        const color = this.color(role);
        pair = {
          fill: mix(group, color, groupTint, light ? 172 : 185),
          border: ink(mix(light ? "#b8c5d6" : "#323846", color, 0.30)),
        };
        groups.set(role, pair);
      }
      return pair;
    },
    bar(role: GraphColor = "neutral") {
      let pair = bars.get(role);
      if (!pair) {
        const fill = ink(this.color(role));
        pair = { fill, border: mix(fill, text, 0.2) };
        bars.set(role, pair);
      }
      return pair;
    },
    color(role: GraphColor) {
      return role in colors ? colors[role as keyof typeof colors] : role;
    },
    surface(role: GraphColor) {
      return role in colors ? this.tint(role) : role;
    },
    tint(role: GraphColor) {
      let fill = surfaces.get(role);
      if (!fill) {
        fill = mix(card, this.color(role), tintAmount);
        surfaces.set(role, fill);
      }
      return fill;
    },
  };
}

