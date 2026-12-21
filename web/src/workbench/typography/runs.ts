import { symbolOnSurface } from "../../icons/symbolPaths.ts";
import type { TextEngine, TextOptions } from "./engine.ts";

export type Field = HTMLInputElement | HTMLSelectElement | HTMLTextAreaElement;

export function isField(node: HTMLElement): node is Field {
  switch (node.localName) {
    case "textarea": return true;
    case "select": {
      const select = node as HTMLSelectElement;
      return !select.multiple && select.size <= 1;
    }
    case "input": return /^(text|number|search|email|url|tel)$/.test((node as HTMLInputElement).type);
    default: return false;
  }
}

export function fieldValue(node: Field) {
  if (node.localName === "select") return (node as HTMLSelectElement).selectedOptions[0]?.label ?? "";
  return node.value;
}

export interface Paint {
  kind: "label" | "field" | "symbol";
  images: string;
  mask?: boolean;
  bleed?: string;
  positions: string;
  sizes: string;
  advance?: string;
  single?: boolean;
  layoutOnly?: boolean;
  height?: string;
  block?: string;
}

function displayText(text: string, style: CSSStyleDeclaration, inline = false) {
  switch (style.whiteSpace) {
    case "normal":
    case "nowrap":
      text = text.replace(/[\t\r\n\f ]+/g, " ");
      if (!inline) text = text.replace(/^ | $/g, "");
      break;
    case "pre-line": text = text.replace(/[\t\f ]+/g, " ").replace(/^ | $/gm, ""); break;
  }
  switch (style.textTransform) {
    case "uppercase": return text.toUpperCase();
    case "lowercase": return text.toLowerCase();
    default: return text;
  }
}

function alignment(style: CSSStyleDeclaration) {
  const align = style.display.endsWith("flex") && style.flexDirection.startsWith("row")
    ? style.justifyContent : style.textAlign;
  if (align === "center") return 0.5;
  if (align === "left") return 0;
  if (align === "right") return 1;
  return (align === "end" || align === "flex-end") !== (style.direction === "rtl") ? 1 : 0;
}

const px = Number.parseFloat;

// Keep measured boxes responsive to zoom until the next paint. Resolve em at
// the midpoint of a layout unit so truncation cannot move a following baseline.
function measuredLength(length: number, fontSize: number) {
  const units = Math.ceil(length * 64);
  return `${(units + 0.5) / (64 * fontSize)}em`;
}

// Adjacent status readings have separate actions but the retained fitter
// shapes them as one line. Keep the fractional pen across the dividers.
function joinedPrefix(node: HTMLElement) {
  let slot = node.closest(".workbench-status-joined");
  if (!slot || slot.hasAttribute("inert") || slot.querySelector(".workbench-icon")) return "";
  let prefix = "";
  while (slot?.classList.contains("workbench-status-joined")) {
    const previous: Element | null = slot.previousElementSibling;
    if (!previous || previous.hasAttribute("inert") || previous.querySelector(".workbench-icon")) break;
    const divider = slot.querySelector(".workbench-status-divider");
    const label = previous.querySelector(".workbench-status-item");
    if (!divider || !label) break;
    prefix = label.textContent + (divider.textContent ?? "") + prefix;
    slot = previous;
  }
  return prefix;
}

export type RunPainter = (node: HTMLElement, value?: string) => Paint | null | undefined;

export function createRunPainter(doc: Document, engine: TextEngine): RunPainter {
  const view = doc.defaultView!;
  const range = doc.createRange();
  const canvas = doc.createElement("canvas");
  const context = canvas.getContext("2d", { willReadFrequently: true });
  if (!context) throw new Error("Cannot create text bitmap surface");
  const urls = new WeakMap<ImageData, string>();
  function bitmap(image: ImageData) {
    const existing = urls.get(image);
    if (existing) return existing;
    if (canvas.width !== image.width) canvas.width = image.width;
    if (canvas.height !== image.height) canvas.height = image.height;
    context!.putImageData(image, 0, 0);
    const png = canvas.toDataURL();
    if (png === "data:,") throw new Error(`Cannot encode ${image.width}×${image.height} text bitmap`);
    const url = `url(${png})`;
    urls.set(image, url);
    return url;
  }

  // Resolve CSS Color 4 as well as theme RGB values in the canvas's sRGB space.
  const colors = new Map<string, number>();
  function rgba(color: string, opacity = 1) {
    let rgb = colors.get(color);
    if (rgb === undefined) {
      context!.clearRect(0, 0, 1, 1);
      context!.fillStyle = color;
      context!.fillRect(0, 0, 1, 1);
      const [r, g, b, a] = context!.getImageData(0, 0, 1, 1).data;
      rgb = (r << 24) | (g << 16) | (b << 8) | a;
      if (colors.size >= 128) colors.clear();
      colors.set(color, rgb);
    }
    return ((rgb & ~255) | Math.round((rgb & 255) * opacity)) >>> 0;
  }

  type Ink = Pick<TextOptions, "color" | "background" | "solid" | "inset">;
  function surface(node: HTMLElement, style: CSSStyleDeclaration, options: Ink, result: Paint, vertexOpacity = false) {
    const field = result.kind === "field";
    let tints: number[] | undefined;
    for (;;) {
      if (style.transitionDuration !== "0s" || style.animationName !== "none" ||
        style.mixBlendMode !== "normal" || style.filter !== "none" || (!vertexOpacity && style.opacity !== "1") ||
        (options.color & 255) !== 255) {
        if (!field) {
          result.mask = true;
          options.color = 0xffffffff;
        }
        return;
      }
      const image = node.dataset.workbenchTextRun === "field" ? node.style.backgroundImage : style.backgroundImage;
      if ((image && image !== "none") || style.boxShadow.includes("inset")) return;
      let background = rgba(style.backgroundColor);
      if ((background & 255) === 255) {
        // Flat selection and hover tints are CSS layers. Composite them
        // back-to-front with the browser's byte-premultiplied source-over.
        while (tints?.length) {
          const tint = tints.pop()!;
          const alpha = tint & 255;
          let composed = 255;
          for (let shift = 8; shift <= 24; shift += 8) {
            const source = Math.round(((tint >>> shift) & 255) * alpha / 255);
            const back = Math.round(((background >>> shift) & 255) * (255 - alpha) / 255);
            composed |= (source + back) << shift;
          }
          background = composed >>> 0;
        }
        options.background = background;
        options.solid = !options.inset && !tints;
        return;
      }
      // Isolated controls can paint a selection tile behind their glyphs in
      // the same stacking context. The outer toolbar isn't their backdrop.
      if (style.isolation === "isolate" || style.position === "absolute" || style.position === "fixed" ||
        !node.parentElement) return;
      if (background & 255) (tints ??= []).push(background);
      vertexOpacity = false;
      node = node.parentElement;
      style = view.getComputedStyle(node);
    }
  }

  // undefined: no paintable slot. null: keep native text until all glyphs resolve.
  return function paint(node, value) {
    const field = value !== undefined;
    if (node.isContentEditable || (field && node === doc.activeElement)) return;
    const rect = node.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    // Overflow menus still measure their hidden tabs before revealing them.
    const intrinsic = node.parentElement?.classList.contains("workbench-icon-label");
    if (rect.bottom <= 0 || rect.top >= view.innerHeight ||
      (!intrinsic && (rect.right <= 0 || rect.left >= view.innerWidth))) return;
    const style = view.getComputedStyle(node);
    if ((!intrinsic && style.visibility !== "visible") || style.writingMode !== "horizontal-tb") return;
    if (node.classList.contains("workbench-symbol")) {
      if (px(style.getPropertyValue("--workbench-inset-em"))) return;
      let host = node.parentElement!;
      let layer = view.getComputedStyle(host);
      // A pointer-transparent field adornment is positioned above the
      // input's fill, not the containing row's background.
      if (layer.position === "absolute" && layer.pointerEvents === "none") {
        const under = doc.elementFromPoint(rect.left + rect.width / 2, rect.top + rect.height / 2);
        if (under instanceof view.HTMLElement && isField(under) && under.parentElement === host.parentElement) {
          host = under;
          layer = view.getComputedStyle(host);
        }
      }
      const ink: Ink = { color: rgba(style.color) };
      const result: Paint = { kind: "symbol", images: "", sizes: "", positions: "" };
      surface(host, layer, ink, result);
      if (!ink.solid || ink.background === undefined) return;
      const image = symbolOnSurface(node, ink.color, ink.background);
      if (!image) return;
      result.images = image;
      return result;
    }
    if (field) {
      const image = node.dataset.workbenchTextRun === "field" ? node.style.backgroundImage : style.backgroundImage;
      if (image && image !== "none") return;
    }
    // A fragmented inline's bounding box includes space occupied by its neighbours.
    if (style.display === "inline" && node.getClientRects().length > 1) return;
    const placeholder = field && !value && node.matches(":placeholder-shown");
    const font = placeholder ? view.getComputedStyle(node, "::placeholder") : style;
    const density = view.devicePixelRatio;
    const snap = (css: number) => Math.round(css * density);
    const length = (device: number) => `${device / density}px`;
    const fontSize = px(font.fontSize);
    const insetEm = px(style.getPropertyValue("--workbench-inset-em"));
    // Snap the logical line before applying framebuffer density, like ImGui.
    // Multiplying by em/line keeps integral ink sizes exact (13/16 is binary).
    const size = Math.floor(insetEm ? Math.round(fontSize / insetEm) * density * insetEm : fontSize * density);
    if (!size) return;
    const left = rect.left + px(style.borderLeftWidth);
    const top = rect.top + px(style.borderTopWidth);
    const x = left + px(style.paddingLeft);
    const y = top + px(style.paddingTop);
    const right = rect.right - px(style.borderRightWidth) - px(style.paddingRight);
    const bottom = rect.bottom - px(style.borderBottomWidth) - px(style.paddingBottom);
    const width = snap(right) - snap(x);
    if (width <= 0 || bottom <= y) return;
    const lineHeight = px(style.lineHeight) || size * 1.3 / density;
    const multiline = node.localName === "textarea";
    const scroll = (!field || multiline) && (style.overflowY === "auto" || style.overflowY === "scroll") &&
      node.scrollHeight > node.clientHeight;
    const height = scroll ? node.scrollHeight - px(style.paddingTop) - px(style.paddingBottom) : bottom - y;
    // Suppressing fallback wrapping turns normal into nowrap and pre-wrap
    // into pre. Both must still be measured as wrappable on the next pass.
    const wrap = (!field || multiline) && (node.hasAttribute("data-workbench-text-single") ||
      (style.whiteSpace !== "pre" && style.whiteSpace !== "nowrap"));
    const ellipsis = !wrap && style.textOverflow === "ellipsis";
    const multi = wrap || (!field && !ellipsis && style.whiteSpace === "pre");
    const options: TextOptions = {
      px: size,
      weight: px(font.fontWeight),
      spacing: Math.trunc((px(font.letterSpacing) || 0) * density),
      width,
      mode: 0,
      color: rgba(font.color, placeholder ? px(font.opacity) : 1),
      inset: !!insetEm,
    };
    const result: Paint = { kind: field ? "field" : "label", images: "", sizes: "", positions: "" };
    const opacity = !field && !insetEm ? px(style.getPropertyValue("--wb-text-opacity")) : 1;
    surface(node, style, options, result, opacity < 1);
    if (opacity < 1) {
      if (options.background !== undefined) {
        options.opacity = opacity;
        options.solid = true;
      } else {
        result.mask = true;
        options.color = 0xffffffff;
      }
    }
    const maxWidth = Math.min(32767, Math.floor(4194304 / (size * 2)));
    function line(text: string, start: number, end: number, center: number, align: number, mode: TextOptions["mode"]) {
      const available = snap(end) - snap(start);
      if (available <= 0) return;
      options.mode = mode === 0 && text.length * size * 2 > maxWidth ? 1 : mode;
      options.width = Math.min(available, maxWidth);
      const prefix = intrinsic && !options.mode ? joinedPrefix(node) : "";
      const joined = prefix && (prefix.length + text.length) * size * 2 <= maxWidth;
      const offset = joined ? engine.measure(prefix, options) : 0;
      const run = engine.render(joined ? prefix + text : text, options);
      if (run.missing) return null;
      // Wrap consumes at least one cluster, even if it is wider than the slot.
      const advance = run.width - offset;
      if (multi && (advance > available || !run.consumed)) return;
      const image = run.image;
      if (image) {
        const dx = Math.round((start + (end - start) * align) * density - advance * align) - snap(left) + run.left - offset;
        const dy = Math.round(center * density - (run.ascent + run.descent) / 2) - snap(top) + run.top;
        // Inset ellipsis clips each run to its own slot, even at its natural
        // advance. An overhang must not paint into an adjacent status run.
        if (!joined && result.advance && advance <= available && !scroll && !(insetEm && ellipsis)) {
          const bleed = Math.max(-dx, dx + image.width - (snap(rect.right - px(style.borderRightWidth)) - snap(left)));
          if (bleed > 0) result.bleed = length(bleed);
        }
        const sep = result.images ? "," : "";
        result.images += sep + bitmap(image);
        result.positions += `${sep}${length(dx)} ${length(dy)}`;
        result.sizes += `${sep}${length(image.width)} ${length(image.height)}`;
      }
      return joined ? run.consumed - prefix.length : run.consumed;
    }

    const summary = node.localName === "summary";
    const binding = node.parentElement?.classList.contains("workbench-shortcut");
    const menuText = binding || (intrinsic && !!node.closest(".workbench-menu"));
    if (field || binding || (!summary && !node.childElementCount)) {
      let text = field
        ? placeholder ? (node as HTMLInputElement).placeholder : value
        : displayText(node.textContent ?? "", style);
      if (!text) return;
      if (text.length > 32768 || size > 512) return null;
      // A flex label's preferred width is the shaped advance, not the width
      // of its hidden browser glyphs. The flex container can still shrink it.
      const parent = !field && !intrinsic && style.flexBasis === "auto" && style.flexGrow === "0"
        ? view.getComputedStyle(node.parentElement!) : undefined;
      const fit = intrinsic || (parent?.display.endsWith("flex") && parent.flexDirection.startsWith("row"));
      const advance = fit && !text.includes("\n") ? engine.measure(text, options) : undefined;
      if (advance !== undefined) {
        const inset = style.boxSizing === "border-box" ? rect.width - (right - x) : 0;
        result.advance = measuredLength(advance / density + inset, fontSize);
        // A narrower browser face can make a flex label appear to need a
        // second line before its shaped width has participated in layout.
        // Menus also need both columns sized together even when shrinking.
        if (wrap && (menuText || advance > width) && node.style.getPropertyValue("--wb-text-advance") !== result.advance) {
          result.single = menuText;
          result.layoutOnly = true;
          return result;
        }
      }
      const centered = !multiline && (field || node.localName === "button" ||
        style.alignItems === "center" || style.display === "inline");
      const rows = Math.max(1, Math.floor((height + 0.5 / density) / lineHeight));
      const flow = multi && !field && (style.overflowY === "visible" || menuText) && style.display === "block";
      const align = alignment(style);
      const first = centered && (!multi || rows === 1) ? (y + bottom) / 2 : y + lineHeight / 2;
      const mode = advance !== undefined && advance <= width ? 0 : wrap ? 3 : ellipsis ? 2 : field ? 1 : 0;
      // Measure and draw a single shortcut run. Only a constrained hint
      // needs the modifier break opportunities from its <wbr> elements.
      if (binding && mode === 3 && node.childElementCount) {
        text = "";
        for (let child = node.firstChild; child; child = child.nextSibling) {
          if (child.nodeType === Node.TEXT_NODE) text += (child as Text).data;
          else if (child.nodeName === "WBR") text += "\u200b";
        }
      }
      let count = 0;
      while (text) {
        // The browser's row count bounds a fixed slot, not the shaper's line breaks.
        if (!flow && count === rows) return;
        const center = first + Math.round(count * lineHeight * density) / density;
        const used = line(text, x, right, center, align, mode);
        if (used == null) return used;
        count++;
        if (!multi || used === text.length) break;
        text = text.slice(used);
      }
      // A pre-wrapped tooltip without a newline has a measured advance too.
      // Suppress wrapping of the invisible fallback, not whitespace preservation.
      result.single = wrap && advance !== undefined && count === 1;
      if (scroll && !field) result.height = `${count * lineHeight + px(style.paddingTop)}px`;
      if (flow && count > 1) {
        // Preserve the final wrapped line when browser and engine advances
        // differ. Fixed rows and scrollports keep their original bounds.
        const inset = style.boxSizing === "border-box" ? rect.height - (bottom - y) : 0;
        result.block = measuredLength(count * lineHeight + inset, fontSize);
      }
    } else {
      // Ranges also account for generated flex items such as a summary's
      // disclosure arrow, which has no corresponding DOM child.
      for (let child = node.firstChild; child; child = child.nextSibling) {
        if (child.nodeType !== Node.TEXT_NODE) continue;
        const first = child as Text;
        let text = first.data;
        while (child.nextSibling && child.nextSibling.nodeType !== Node.ELEMENT_NODE) {
          child = child.nextSibling;
          if (child.nodeType === Node.TEXT_NODE) text += (child as Text).data;
        }
        if (!/\S/.test(text)) continue;
        if (text.length > 32768 || size > 512) return null;
        text = displayText(text, style, !summary);
        range.setStart(first, 0);
        range.setEndAfter(child);
        const fragments = range.getClientRects();
        const next = child.nextSibling as Element | null;
        const sibling = next?.getClientRects()[0];
        const rtlSummary = summary && style.direction === "rtl";
        let lastTop: number | undefined;
        for (const slot of fragments) {
          if (!slot.width || !slot.height || slot.top === lastTop) continue;
          lastTop = slot.top;
          const start = rtlSummary ? x : slot.left + node.scrollLeft;
          const adjacent = sibling && sibling.top < slot.bottom && sibling.bottom > slot.top && sibling.left > slot.left;
          const end = rtlSummary ? slot.right + node.scrollLeft
            : adjacent ? Math.min(right, sibling.left + node.scrollLeft) : right;
          const center = slot.top + slot.height / 2 + node.scrollTop;
          const used = line(text, start, end, center, rtlSummary ? 1 : 0, wrap ? 3 : ellipsis ? 2 : adjacent ? 1 : 0);
          if (used == null) return used;
          if (!multi || used === text.length) {
            text = "";
            break;
          }
          text = text.slice(used);
        }
        if (text) return;
      }
    }
    // Fully clipped text must not turn the empty mask into a solid rectangle.
    if (!result.images) result.images = "linear-gradient(transparent, transparent)";
    return result;
  };
}
