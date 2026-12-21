import { formatCssColor, parseThemeColor, type ThemeRgba } from "../theme/colorResolver.ts";
import { coverage } from "../utils/cornerCoverage.ts";

const clear = { r: 0, g: 0, b: 0, a: 0 };

// Ink is straight RGBA; the accumulated surface is premultiplied.
function over(ink: ThemeRgba, base: ThemeRgba) {
  const a = Math.round(ink.a * 255);
  if (!a) return base;
  if (a === 255) return ink;
  const blend = (c: "r" | "g" | "b") => Math.round((ink[c] * a + base[c] * (255 - a)) / 255);
  return { r: blend("r"), g: blend("g"), b: blend("b"), a: (a + Math.round(base.a * (255 - a))) / 255 };
}

// Retained scrollbar geometry truncates the premultiplied ink before
// blending it with the dock surface, rather than rounding the combined color.
function scrollbarFill(ink: ThemeRgba | null, back: ThemeRgba | null) {
  if (!ink || ink.a === 1 || !ink.a || back?.a !== 1) return;
  const alpha = Math.round(ink.a * 255);
  const channel = (c: "r" | "g" | "b") =>
    Math.trunc(ink[c] * alpha / 255) + Math.round(back[c] * (255 - alpha) / 255);
  return formatCssColor({ r: channel("r"), g: channel("g"), b: channel("b"), a: 1 });
}

function rasterize(
  context: CanvasRenderingContext2D, radius: number, border: number, squareLeft: boolean,
  back: ThemeRgba, edge: ThemeRgba, fill: ThemeRgba, end: ThemeRgba, solid: boolean, inset: boolean,
  overlayOn?: ThemeRgba,
) {
  // One straight pixel beside the stretch strip keeps bilinear sampling
  // from pulling a partially covered corner across the entire edge.
  const slice = radius + 1;
  const size = 2 * slice + 1;
  const { canvas } = context;
  if (canvas.width !== size) canvas.width = canvas.height = size;
  const image = context.createImageData(size, size);
  const pixels = image.data;
  const stride = 4 * size;
  const edgeAlpha = Math.round(edge.a * 255);
  const fillAlpha = Math.round(fill.a * 255);
  const channel = (c: "r" | "g" | "b", outer: number, inner: number, paper: ThemeRgba, alpha: number) => {
    const ink = (paper[c] * (64 - outer) + edge[c] * (outer - inner) + fill[c] * inner + 32) >> 6;
    if (alpha === 255) return ink;
    // The retained renderer blends the rounded premultiplied sample, not
    // each subsample. Only unpremultiply for PNG over an unknown backdrop.
    if (overlayOn?.a === 1) return ink + Math.round(overlayOn[c] * (255 - alpha) / 255);
    return alpha ? Math.round(ink * 255 / alpha) : 0;
  };
  // Pills and swatches own their center. Fields paint text as a background
  // image, underneath the border image.
  for (let y = 0; y <= slice; y++) {
    for (let x = 0; x <= slice; x++) {
      if (!solid && (x >= radius || y >= radius) && x >= border && y >= border) continue;
      const outer = coverage(x, y, radius);
      const inner = !inset && edge === fill ? outer : coverage(x - border, y - border, radius - border);
      if (solid && !(inset ? inner : outer)) continue;
      const alpha = overlayOn ? (edgeAlpha * (outer - inner) + fillAlpha * inner + 32) >> 6 : 255;
      const r = channel("r", outer, inner, back, alpha);
      const g = channel("g", outer, inner, back, alpha);
      const b = channel("b", outer, inner, back, alpha);
      const left = squareLeft ? (x < border || y < border ? edge : fill) : undefined;
      const start = (y * size + x) * 4;
      const right = (y * size + size - 1 - x) * 4;
      pixels[start] = left?.r ?? r;
      pixels[start + 1] = left?.g ?? g;
      pixels[start + 2] = left?.b ?? b;
      pixels[start + 3] = overlayOn?.a === 0 ? alpha : 255;
      pixels[right] = end === back ? r : channel("r", outer, inner, end, alpha);
      pixels[right + 1] = end === back ? g : channel("g", outer, inner, end, alpha);
      pixels[right + 2] = end === back ? b : channel("b", outer, inner, end, alpha);
      pixels[right + 3] = pixels[start + 3];
    }
    if (y < slice) pixels.copyWithin((size - 1 - y) * stride, y * stride, (y + 1) * stride);
  }
  context.putImageData(image, 0, 0);
  return `url(${canvas.toDataURL()})`;
}

// Unlike theme roles, a swatch's paint belongs to one live property. Share
// the document's raster cache and theme/density invalidation with its fields.
interface Swatches {
  colors: Map<HTMLElement, ThemeRgba | null>;
  paint?: (node: HTMLElement, value: ThemeRgba | null) => void;
}

const swatches = new WeakMap<Document, Swatches>();

function documentSwatches(doc: Document): Swatches {
  let state = swatches.get(doc);
  if (!state) {
    state = { colors: new Map() };
    swatches.set(doc, state);
  }
  return state;
}

export function watchSwatchFrame(node: HTMLElement, value: string | undefined) {
  const state = documentSwatches(node.ownerDocument);
  const paint = value ? parseThemeColor(value) : null;
  state.colors.set(node, paint);
  state.paint?.(node, paint);
  return () => {
    state.colors.delete(node);
    node.style.removeProperty("--wb-frame-swatch");
  };
}

type Override = (name: string, value?: string) => void;

export function watchControlFrames(root: HTMLElement, metrics: Record<string, number>, override: Override) {
  const view = root.ownerDocument.defaultView!;
  // The CSS borders stand on their own. Only subscribe to theme mutations
  // when this document can paint the pixel-aligned border images.
  const context = root.ownerDocument.createElement("canvas").getContext("2d");
  const frames = context && watchFrameImages(root, metrics, override, context);
  let density: MediaQueryList;
  function resolutionChanged() {
    const dpr = view.devicePixelRatio;
    density = view.matchMedia(`(resolution: ${dpr}dppx)`);
    density.addEventListener("change", resolutionChanged, { once: true });
    override("--workbench-device-pixel", `${1 / dpr}px`);
    frames?.refresh();
  }
  resolutionChanged();
  return () => {
    density.removeEventListener("change", resolutionChanged);
    frames?.dispose();
  };
}

function watchFrameImages(
  root: HTMLElement, metrics: Record<string, number>, override: Override, context: CanvasRenderingContext2D,
) {
  const view = root.ownerDocument.defaultView!;
  const images = new Map<string, string>();
  const live = documentSwatches(root.ownerDocument);
  const { style } = root;
  const observer = new view.MutationObserver(refresh);

  function refresh() {
    const dpr = view.devicePixelRatio;
    const scale = (Number(style.getPropertyValue("--workbench-zoom")) || 1) * dpr;
    const stroke = Math.max(1, Math.round(metrics["--border-width"] * scale));
    const colors = new Map<string, ThemeRgba | null>();
    function color(role: string) {
      let value = style.getPropertyValue(role.startsWith("--") ? role : `--vscode-${role}`);
      // Contrast aliases point at the theme role chosen for legibility on this fill.
      if (value.startsWith("var(--")) value = style.getPropertyValue(value.slice(4, -1));
      let resolved = colors.get(value);
      if (resolved === undefined) {
        resolved = parseThemeColor(value);
        colors.set(value, resolved);
      }
      return resolved;
    }
    function frame(
      name: string, back: ThemeRgba | { overlayOn: ThemeRgba } | null, surface: string | ThemeRgba | null,
      line?: string | null,
      metric: string | number | { radius: number; track?: string } = "--radius", splitOver?: string,
      target?: HTMLElement,
    ) {
      const variable = `--wb-frame-${name}`;
      let overlayOn: ThemeRgba | undefined;
      if (back && "overlayOn" in back) {
        overlayOn = back.overlayOn;
        back = clear;
      }
      const pill = typeof metric !== "string";
      const solid = pill || !!target || overlayOn?.a === 0;
      const bar = typeof metric === "object" ? metric : undefined;
      const radius = pill ? (typeof metric === "number" ? metric : metric.radius) : Math.round(metrics[metric] * scale);
      const paint = typeof surface === "string" ? color(surface) : surface;
      const ink = line && color(line);
      const track = bar?.track && color(bar.track);
      if (!radius || !back || (!overlayOn && back.a !== 1) || !paint || (line && !ink) || (bar?.track && !track)) {
        if (target) target.style.removeProperty(variable);
        else override(variable);
        return false;
      }
      const underlay = splitOver && color(splitOver);
      const end = track ? over(track, back) : back;
      const fill = over(paint, underlay ? over(underlay, back) : end);
      // A null line reserves the transparent border around a padding-box badge.
      const inset = line === null;
      const edge = inset ? back : ink ? over(ink, fill) : fill;
      const border = line || inset ? stroke : 0;
      const key = `${radius}:${border}:${!!splitOver}:${solid}:${inset}:${formatCssColor(back)}` +
        `${formatCssColor(edge)}${formatCssColor(fill)}${end === back ? "" : formatCssColor(end)}` +
        (overlayOn ? formatCssColor(overlayOn) : "");
      let image = images.get(key);
      if (image) {
        images.delete(key);
        images.set(key, image);
      } else {
        image = rasterize(context, radius, border, !!splitOver, back, edge, fill, end, solid, inset, overlayOn);
        if (images.size >= 256) {
          const oldest = images.keys().next().value;
          if (oldest !== undefined) images.delete(oldest);
        }
        images.set(key, image);
      }
      // Pills have no space for the guard pixel along their short axis.
      const slice = pill ? radius : radius + 1;
      const value = bar
        ? `${image} ${slice} ${slice + 1} fill / ${slice / dpr}px ${(slice + 1) / dpr}px`
        : `${image} ${slice}${solid ? " fill" : ""} / ${slice / dpr}px`;
      if (target) {
        if (target.style.getPropertyValue(variable) !== value) target.style.setProperty(variable, value);
      } else if (style.getPropertyValue(variable) !== value) override(variable, value);
      return true;
    }
    const title = color("titleBar-activeBackground");
    frame("command", title, "commandCenter-background", "commandCenter-border", "--radius-l");
    frame("command-hover", title, "commandCenter-activeBackground", "commandCenter-activeBorder", "--radius-l");
    const split = frame("palette", title, "commandCenter-activeBackground", "commandCenter-border",
      "--radius-l", "commandCenter-background");
    frame("palette-hover", title, "toolbar-hoverBackground", "commandCenter-activeBorder",
      "--radius-l", "commandCenter-activeBackground");
    override("--wb-frame-overflow", split ? "visible" : undefined);
    // The text painter samples the CSS fill. Resolve it on the same surface
    // as the frame so glyphs and corners share the same rounded channels.
    const menu = color("menu-background");
    function menuFill(name: string, role: string) {
      const ink = color(role);
      const fill = menu?.a === 1 && ink ? over(ink, menu) : null;
      override(`--wb-frame-menu-${name}-fill`, fill ? formatCssColor(fill) : undefined);
      return fill;
    }
    const popup = frame("menu", { overlayOn: clear }, menu?.a === 1 ? menu : null, "menu-border", "--radius-xl");
    override("--wb-frame-menu-clip", popup ? "content-box" : undefined);
    const selection = menuFill("selection", "menu-selectionBackground");
    const chip = menuFill("chip", "keybindingLabel-background");
    frame("menu-selection", menu, selection, undefined, "--radius-l");
    const ring = frame("menu-focus", menu, selection, "menu-selectionBorder", "--radius-l");
    override("--wb-frame-menu-outline", ring ? "none" : undefined);
    frame("menu-chip", menu, chip, "keybindingLabel-border", "--radius-row");
    frame("menu-chip-selected", selection && { overlayOn: selection }, clear, "keybindingLabel-border", "--radius-row");
    const rail = color("activityBar-background");
    for (const suffix of ["", "-s"]) {
      // Native badges paint only the padding box. Clamp the fill radius to
      // its height before including the transparent border in the slice.
      const token = `--size-badge${suffix}`;
      const height = Math.round((Number.parseFloat(style.getPropertyValue(token)) || metrics[token]) * dpr);
      const radius = Math.min(Math.floor(height / 2), Math.round(metrics[`--radius-badge${suffix}`] * scale) + stroke);
      frame(`badge${suffix}`, rail, "activityBarBadge-background", null, radius);
      frame(`badge-alert${suffix}`, rail, "activityWarningBadge-background", null, radius);
    }
    const height = Number.parseFloat(style.getPropertyValue("--space-2")) * dpr || metrics["--space-2"] * scale;
    const radius = Math.min(Math.round(metrics["--radius-s"] * scale), Math.floor(Math.round(height) / 2));
    const bar = { radius };
    const partial = { radius, track: "input-background" };
    for (const area of ["editor", "sideBar", "panel"]) {
      const back = color(`${area}-background`);
      frame(`${area}-filter`, back, "input-background", "--workbench-contrast-input-border");
      frame(`${area}-job`, back, `${area}-background`, "panel-border");
      frame(`${area}-job-action`, back, "button-secondaryBackground", "--workbench-contrast-button-border");
      frame(`${area}-job-hover`, back, "button-secondaryHoverBackground", "--workbench-contrast-button-border");
      frame(`${area}-job-track`, back, "input-background", undefined, bar);
      frame(`${area}-job-fill`, back, "progressBar-background", undefined, partial);
      frame(`${area}-job-full`, back, "progressBar-background", undefined, bar);
    }
    frame("sideBar-selection", color("sideBar-background"), "list-inactiveSelectionBackground", undefined, "--radius-l");
    const panel = color("panel-background");
    frame("panel-outline", panel, "panel-background", "--workbench-contrast-panel-action-border");
    frame("panel-outline-hover", panel, "toolbar-hoverBackground", "--workbench-contrast-panel-action-border");
    frame("panel-loop", panel, "toolbar-activeBackground", undefined, "--radius-hover");
    frame("panel-input", panel, "input-background", "input-border", "--radius-s");
    frame("panel-dropdown", panel, "dropdown-background", "dropdown-border", "--radius-s");
    const thumb = color("scrollbarSlider-background");
    for (const area of ["sideBar", "panel"]) {
      const back = color(`${area}-background`);
      override(`--wb-frame-${area}-scrollbar-fill`, scrollbarFill(thumb, back));
      frame(`${area}-action`, back, "button-background", "button-border");
      frame(`${area}-action-hover`, back, "button-hoverBackground", "contrastActiveBorder");
      frame(`${area}-secondary`, back, "button-secondaryBackground");
      frame(`${area}-hover`, back, "button-secondaryHoverBackground");
      frame(`${area}-field`, back, "input-background", "--workbench-contrast-property-border");
      frame(`${area}-property`, back, "input-background", "--workbench-contrast-property-border", "--radius-s");
      frame(`${area}-choice`, back, "dropdown-background", "--workbench-contrast-property-border");
      frame(`${area}-choice-hover`, back, "button-secondaryHoverBackground", "--workbench-contrast-property-border");
    }
    live.paint = (node, value) => {
      const area = node.closest(".workbench-sidebar, .workbench-panel-area");
      if (!area || !node.closest(".workbench-property-panel:not(.workbench-inspector)")) return;
      const back = area.classList.contains("workbench-sidebar") ? color("sideBar-background") : panel;
      frame("swatch", back, value ?? back, "input-border", "--radius-s", undefined, node);
    };
    for (const [node, value] of live.colors) live.paint(node, value);
    observer.takeRecords();
  }

  observer.observe(root, { attributes: true, attributeFilter: ["style"] });
  return {
    refresh,
    dispose() {
      observer.disconnect();
      live.paint = undefined;
      for (const node of live.colors.keys()) node.style.removeProperty("--wb-frame-swatch");
    },
  };
}
