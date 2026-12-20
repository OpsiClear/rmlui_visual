import { formatCssColor, parseThemeColor, type ThemeRgba } from "../../theme/colorResolver.ts";
import { coverage } from "../../utils/cornerCoverage.ts";

type Pixel = { r: number; g: number; b: number; a: number };
type Shade = (outer: number, inner: number) => ThemeRgba;

// Canvas theme vertices truncate the premultiplied bytes. Compose the stroke over the fill before
// sharing the pixel between the two, then round the uncovered panel's contribution separately.
function over(ink: ThemeRgba, base?: Pixel): Pixel {
  const a = Math.round(ink.a * 255);
  const channel = (c: "r" | "g" | "b") =>
    Math.floor(ink[c] * a / 255) + Math.round((base?.[c] ?? 0) * (255 - a) / 255);
  return { r: channel("r"), g: channel("g"), b: channel("b"), a: a + Math.round((base?.a ?? 0) * (255 - a) / 255) };
}

function paint(paper: ThemeRgba | null, ink: ThemeRgba | null, stroke?: ThemeRgba | null): Shade | undefined {
  if (!ink || paper?.a !== 1) return;
  const fill = over(ink), edge = stroke ? over(stroke, fill) : fill;
  return (outer: number, inner: number) => {
    const sample = (c: keyof Pixel) => Math.round((edge[c] * (outer - inner) + fill[c] * inner) / 64);
    const uncovered = 255 - sample("a");
    const channel = (c: "r" | "g" | "b") => sample(c) + Math.round(paper[c] * uncovered / 255);
    return { r: channel("r"), g: channel("g"), b: channel("b"), a: 1 };
  };
}

// Rasterize each state once per appearance change. A diagonal CSS gradient can dither even a hard stop.
function markerTiles(doc: Document, half: number, density: number) {
  const side = Math.floor(half + Math.SQRT1_2), size = 2 * side;
  const canvas = doc.createElement("canvas");
  canvas.width = canvas.height = size;
  const context = size > 0 ? canvas.getContext("2d") : null;
  const image = context?.createImageData(size, size);
  const feather = (distance: number) => Math.round(64 * Math.max(0, Math.min(1, 0.5 + distance * Math.SQRT1_2)));
  return (shade: Shade | undefined, border = 0) => {
    if (!shade || !context || !image) return "";
    const inner = half - border * Math.SQRT2;
    const pixels = image.data, stride = 4 * size;
    // All states share the same silhouette. Only write covered diagonals, leaving the rest transparent.
    for (let d = 1; d <= side; ++d) {
      const outer = feather(half - d);
      if (!outer) continue;
      const color = shade(outer, border ? feather(inner - d) : outer);
      for (let x = 0; x < d; ++x) {
        const row = (side - d + x) * stride;
        const left = row + 4 * (side - 1 - x), right = row + 4 * (side + x);
        pixels[left] = pixels[right] = color.r;
        pixels[left + 1] = pixels[right + 1] = color.g;
        pixels[left + 2] = pixels[right + 2] = color.b;
        pixels[left + 3] = pixels[right + 3] = 255;
      }
    }
    for (let y = 0; y < side; ++y) {
      pixels.copyWithin((size - 1 - y) * stride, y * stride, (y + 1) * stride);
    }
    context.putImageData(image, 0, 0);
    return `url(${canvas.toDataURL()}) center / ${size / density}px ${size / density}px no-repeat`;
  };
}

export function trackEdges(body: HTMLElement, style: CSSStyleDeclaration, density: number) {
  const color = (name: string) => parseThemeColor(style.getPropertyValue(`--vscode-${name}`).trim());
  const px = (token: string) => Number.parseFloat(style.getPropertyValue(token)) * density;
  const paper = color("panel-background"), focus = color("focusBorder");
  const selected = paint(paper, color("list-activeSelectionBackground"), focus);
  const muted = paint(paper, color("disabledForeground"));
  const half = (px("--size-swatch") + px("--radius-indicator")) / 2;
  const width = Math.max(1, px("--radius-indicator"));
  const radius = Math.round(px("--radius-s"));
  const css = (x: number) => `${x / density}px`;
  const marker = markerTiles(body.ownerDocument, half, density);
  const clip = (shade: Shade | undefined, border = 0) => {
    if (!shade) return "";
    const layers: string[] = [];
    for (let y = 0; y < radius; ++y) {
      const stops: string[] = [];
      for (let x = 0; x < radius; ++x) {
        const outer = coverage(x, y, radius);
        const inner = border ? coverage(x - border, y - border, radius - border) : outer;
        stops.push(`${formatCssColor(shade(outer, inner))} ${css(x)} ${css(x + 1)}`);
      }
      const row = stops.join(", ");
      const size = `${css(y)} / min(50%, ${css(radius)}) ${css(1)} no-repeat`;
      const left = `linear-gradient(to right, ${row}) left`, right = `linear-gradient(to left, ${row}) right`;
      layers.push(`${left} top ${size}`, `${left} bottom ${size}`, `${right} top ${size}`, `${right} bottom ${size}`);
    }
    return layers.join(", ");
  };
  const border = Math.round(width);
  body.style.setProperty("--key-ink", marker(paint(paper, color("charts-yellow"))));
  body.style.setProperty("--summary-ink", marker(paint(paper, color("charts-orange"))));
  body.style.setProperty("--muted-ink", marker(muted));
  body.style.setProperty("--selected-ink", marker(selected, focus ? width : 0));
  body.style.setProperty("--clip-ink", clip(paint(paper, color("charts-blue"))));
  body.style.setProperty("--muted-clip-ink", clip(muted));
  body.style.setProperty("--selected-clip-ink", clip(selected, border));
  body.style.setProperty("--clip-stroke", css(border));
  body.style.setProperty("--clip-rail", selected && focus ? formatCssColor(selected(64, 0)) : "");
}
