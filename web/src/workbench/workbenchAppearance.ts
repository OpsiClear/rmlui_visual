import { createMemo, createRenderEffect, onCleanup } from "solid-js";
import { DESIGN_METRIC_TOKENS } from "../theme/generated/designTokens.generated.ts";
import { watchControlFrames } from "./controlFrames.ts";
import { COMPACT_ACTIVITY_BAR_WIDTH_PX } from "./layout/responsiveLayout.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";
import { watchChromeFocus } from "./chromeFocus.ts";

const pixels: Record<string, number> = {};
for (const [name, value] of Object.entries(DESIGN_METRIC_TOKENS)) {
  // Relative lengths already inherit the adjusted font size.
  if (value.endsWith("px")) pixels[name] = Number.parseFloat(value);
}
// Inset roles share one em per line ratio. Unlike layout boxes, their
// logical line sizes follow text scaling even below 100%.
const insetEm = pixels["--font-body"] / pixels["--line-tight"];
pixels["--font-inset-body"] = pixels["--line-tight"];
pixels["--font-inset-caption"] = pixels["--line-badge"];

// Match the native workbench's reductions from the generated logical sizes.
const compactReduction: Record<string, number> = {
  "--size-row": 2,
  "--size-control": 2,
  "--size-header": 5,
  "--size-view-header": 4,
  "--size-input": 4,
  "--size-menu-item": 2,
  "--size-quick-pick-separator": 4,
};
// Chrome lays out the controls at their natural pitch, then snaps the
// boundary shared with the next pane (not every control in the row).
const naturalSizes: Record<string, string> = {
  "--size-row": "--workbench-row-height",
  "--size-control": "--workbench-control-size",
  "--size-header": "--workbench-header-size",
  "--size-view-header": "--workbench-view-header-size",
};
const lineBoxes: Record<string, string> = {
  "--line-row": "--size-row",
  "--line-detail": "--size-row",
  "--line-control": "--size-control",
  "--line-header": "--size-header",
  "--line-view-header": "--size-view-header",
  "--line-tab": "--size-header",
  "--line-editor-tab": "--size-header",
  "--line-menu-item": "--size-menu-item",
  "--line-quick-pick-separator": "--size-quick-pick-separator",
  "--line-rail": "--size-rail",
};

const zoomCommands = [
  ["local.zoomIn", "Zoom In", "Ctrl+=", 1],
  ["local.zoomOut", "Zoom Out", "Ctrl+-", -1],
  ["local.resetZoom", "Reset Zoom", "Ctrl+0", 0],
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
      category: "View",
      placements: [{ surface: "menubar.view", group: 8, order }],
    }, () => preferences.stepZoom(step)));
  }

  const root = document.documentElement;
  const { style } = root;
  const motion = "data-workbench-reduced-motion";
  const previousMotion = root.hasAttribute(motion);
  const screenType = "data-workbench-screen-type";
  const previousScreenType = root.getAttribute(screenType);
  const windows = globalThis.navigator?.platform?.startsWith("Win") ?? false;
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
    if (previousScreenType === null) root.removeAttribute(screenType);
    else root.setAttribute(screenType, previousScreenType);
  });

  createRenderEffect(() => {
    root.toggleAttribute(motion, preferences.values().reducedMotion);
  });
  override("--workbench-inset-scale", String(insetEm));
  const zoomLevel = createMemo(() => preferences.values().zoom);
  const textScale = createMemo(() => preferences.values().textSize);
  const textExtra = createMemo(() => Math.max(0, Math.round(pixels["--line-body"] * (textScale() - 1))));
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
    const extra = textExtra();
    const borderScale = Math.max(1, zoom);
    root.toggleAttribute(screenType, windows && text * zoom <= 1.5);
    override("--workbench-zoom", zoom === 1 ? undefined : String(zoom));
    for (const name in pixels) {
      const base = pixels[name];
      const box = lineBoxes[name] ?? name;
      let size = base * zoom;
      if (compactReduction[box] !== undefined) {
        const height = pixels[box] + extra - (compact ? compactReduction[box] : 0);
        // Table virtualization measures integer offsetHeight. Keep the line
        // inside the rounded box, reserving both borders even below 100%.
        const scaled = Math.round(height * zoom * 1000) / 1000;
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
      } else if (box === "--size-rail") {
        const width = rail ? COMPACT_ACTIVITY_BAR_WIDTH_PX : pixels[box];
        size = width * zoom - (pixels[box] - base) * borderScale;
      } else if (name.startsWith("--border-")) {
        size = base * borderScale;
        if (name === "--border-width") {
          // CSS truncates fractional borders. Only opt-in chrome uses native rounding.
          const snapped = Math.round(size);
          override("--workbench-border-width", snapped === size ? undefined : `${snapped}px`);
        }
      } else if (name.startsWith("--font-") || name === "--size-icon-s" ||
        name === "--size-icon-search" || name === "--size-icon-toast") {
        size *= text;
        // Enlarged retained labels use the whole-pixel em of the native face.
        // Keep fractional advances for inset text and sub-default text sizes.
        if (name === "--font-body" || name === "--font-caption") {
          // Resolve half pixels toward the smaller face without losing a
          // whole pixel to truncation when text scaling and zoom combine.
          override(`--workbench-grid${name.slice(1)}`, size > base ? `${Math.ceil(size - 0.5)}px` : undefined);
        }
      } else if (name === "--size-editor-tab") {
        size = (base * Math.max(1, text) - (compact ? 12 : 0)) * zoom;
      } else if (name === "--size-tab-close" || name === "--size-tab-min" || name === "--line-tight") {
        size = (base + extra) * zoom;
      } else if (name === "--line-body") {
        size = (base + extra - (compact ? compactReduction["--size-row"] : 0)) * zoom;
      } else if (name.startsWith("--size-badge") || name.startsWith("--line-badge")) {
        size = (base + Math.round(extra * 0.6)) * zoom;
      } else if (compact && name.startsWith("--space-") && name !== "--space-menu-separator") {
        size = Math.round(base * 0.8) * zoom;
      }
      size = Math.round(size * 1000) / 1000;
      override(name, size === base ? undefined : `${size}px`);
    }
  });
  onCleanup(watchControlFrames(root, pixels, override));
}
