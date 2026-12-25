import { createMemo, createRenderEffect, onCleanup } from "solid-js";
import {
  line_boxes,
  logical_lengths as pixels,
  resolve_length,
  sash_hit,
  text_extra,
} from "../theme/generated/designScale.ts";
import { COMPACT_ACTIVITY_BAR_WIDTH_PX } from "./layout/responsiveLayout.ts";
import { message } from "./locale.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";
import { watchChromeFocus } from "./chromeFocus.ts";

const insetEm = pixels["--font-body"] / pixels["--line-tight"];
const pitchedBoxes = new Set([...Object.values(line_boxes), "--size-input", "--size-divided-row", "--size-command-center"]);
// Chrome lays out the controls at their natural pitch, then snaps the
// boundary shared with the next pane (not every control in the row).
const naturalSizes: Record<string, string> = {
  "--size-row": "--workbench-row-height",
  "--size-control": "--workbench-control-size",
  "--size-header": "--workbench-header-size",
  "--size-view-header": "--workbench-view-header-size",
};

const zoomCommands = [
  ["local.zoomIn", message("Zoom In"), "Ctrl+=", 1],
  ["local.zoomOut", message("Zoom Out"), "Ctrl+-", -1],
  ["local.resetZoom", message("Reset Zoom"), "Ctrl+0", 0],
] as const;

/** Scale the same lengths for the shell and body portals. A transform or CSS
 * zoom would put pointer coordinates and fixed overlays in different spaces. */
export function useWorkbenchAppearance(store: WorkbenchStore) {
  const { preferences } = store;
  onCleanup(watchChromeFocus(store));
  for (const [order, [id, title, shortcut, step]] of zoomCommands.entries()) {
    onCleanup(store.registerLocalAction({
      id,
      title,
      shortcut,
      category: message("View"),
      placements: [{ surface: "menubar.view", group: 8, order }],
    }, () => preferences.stepZoom(step)));
  }

  const root = document.documentElement;
  const { style } = root;
  const motion = "data-workbench-reduced-motion";
  const previousMotion = root.hasAttribute(motion);
  const previous = new Map<string, { value: string; priority: string }>();
  function override(name: string, value?: string) {
    const saved = previous.get(name);
    if (value === undefined) {
      if (!saved) return;
      style.setProperty(name, saved.value, saved.priority);
      previous.delete(name);
    } else {
      if (!saved) {
        previous.set(name, {
          value: style.getPropertyValue(name),
          priority: style.getPropertyPriority(name),
        });
      }
      style.setProperty(name, value);
    }
  }
  onCleanup(() => {
    for (const name of previous.keys()) override(name);
    root.toggleAttribute(motion, previousMotion);
  });

  createRenderEffect(() => {
    root.toggleAttribute(motion, preferences.values().reducedMotion);
  });
  override("--workbench-inset-scale", String(insetEm));
  const zoomLevel = createMemo(() => preferences.values().zoom);
  const textScale = createMemo(() => preferences.values().textSize);
  const textExtra = createMemo(() => text_extra(textScale()));
  const barHeight = (dp: number) => dp ? `${Math.round((dp + textExtra()) * zoomLevel())}px` : undefined;
  createRenderEffect(() => {
    override("--workbench-titlebar-height", barHeight(store.titleBarHeightDp()));
    override("--workbench-statusbar-height", barHeight(store.statusBarHeightDp()));
  });
  const compactRows = createMemo(() => preferences.values().density === "compact");
  const compactRail = createMemo(() => preferences.values().compactRail);
  createRenderEffect(() => {
    const zoom = zoomLevel();
    const text = textScale();
    const compact = compactRows();
    const rail = compactRail();
    const borderScale = Math.max(1, zoom);
    const logical = (name: string) => resolve_length(name, pixels[name], compact, text);
    override("--workbench-zoom", zoom === 1 ? undefined : String(zoom));
    override("--workbench-sash-hit", `${sash_hit * zoom}px`);
    for (const name in pixels) {
      const base = pixels[name];
      const box = line_boxes[name] ?? name;
      let size: number;
      if (box === "--size-rail") {
        const width = rail ? COMPACT_ACTIVITY_BAR_WIDTH_PX : pixels[box];
        size = width * zoom - (pixels[box] - base) * borderScale;
      } else if (pitchedBoxes.has(box)) {
        // Table virtualization measures integer offsetHeight. Keep the line
        // inside the rounded box, reserving both borders even below 100%.
        const scaled = Math.round(logical(box) * zoom * 1000) / 1000;
        const rounded = Math.round(scaled);
        const natural = naturalSizes[name];
        if (natural) override(natural, scaled === rounded ? undefined : `${scaled}px`);
        if (name === "--size-header" || name === "--size-view-header") {
          // The inset host starts the next control at the truncated title edge.
          const inset = Math.floor(scaled);
          const property = name === "--size-header"
            ? "--workbench-sidebar-header-height"
            : "--workbench-view-header-height";
          override(property, inset === rounded ? undefined : `${inset}px`);
        }
        size = rounded - (pixels[box] - base) * borderScale;
      } else if (name.startsWith("--border-")) {
        size = base * borderScale;
        if (name === "--border-width") {
          // CSS truncates fractional borders. Only opt-in chrome uses native rounding.
          const snapped = Math.round(size);
          override("--workbench-border-width", snapped === size ? undefined : `${snapped}px`);
        }
      } else {
        size = logical(name) * zoom;
        // Enlarged retained labels use the whole-pixel em of the native face.
        // Keep fractional advances for inset text and sub-default text sizes.
        if (name === "--font-body" || name === "--font-caption") {
          // Resolve half pixels toward the smaller face without losing a
          // whole pixel to truncation when text scaling and zoom combine.
          override(`--workbench-grid${name.slice(1)}`, size > base ? `${Math.ceil(size - 0.5)}px` : undefined);
        }
      }
      size = Math.round(size * 1000) / 1000;
      override(name, size === base ? undefined : `${size}px`);
    }
  });

  // Track device pixel size so sash/grid edges snap cleanly to physical pixels.
  const view = root.ownerDocument.defaultView;
  if (view) {
    let density: MediaQueryList | undefined;
    let disposed = false;
    const resolutionChanged = () => {
      if (disposed || !view) return;
      density?.removeEventListener("change", resolutionChanged);
      const dpr = view.devicePixelRatio || 1;
      density = view.matchMedia(`(resolution: ${dpr}dppx)`);
      density.addEventListener("change", resolutionChanged, { once: true });
      override("--workbench-device-pixel", `${1 / dpr}px`);
    };
    resolutionChanged();
    onCleanup(() => {
      disposed = true;
      density?.removeEventListener("change", resolutionChanged);
    });
  }
}
