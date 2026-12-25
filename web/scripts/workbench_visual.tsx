import { render } from "solid-js/web";
import fixture from "../../tests/parity/workbench_visual.json" with { type: "json" };
import { VSCODE_BUILTIN_THEMES } from "../src/theme/generated/vscodeBuiltinThemes.generated.ts";
import { ThemeProvider } from "../src/theme/ThemeProvider.tsx";
import { WorkbenchActivityBar } from "../src/workbench/components/WorkbenchActivityBar.tsx";
import { WorkbenchTitleBar } from "../src/workbench/components/WorkbenchTitleBar.tsx";
import { JobsView } from "../src/workbench/views/JobsView.tsx";
import { TableView } from "../src/workbench/views/TableView.tsx";
import { useWorkbenchAppearance } from "../src/workbench/workbenchAppearance.ts";
import { createWorkbenchStore } from "../src/workbench/workbenchStore.ts";
import {
  key,
  mouse,
  painted,
  saveVisualDiff,
  screenshot,
  viewport,
  visualBaseline,
} from "./workbenchBrowser.ts";

const { width, height, selected, tolerance } = fixture;

function unexpected(event: unknown): never {
  throw new Error(`Web C06: expected idle views, actual ${JSON.stringify(event)}`);
}

function Scene() {
  const store = createWorkbenchStore();
  useWorkbenchAppearance(store);
  store.setTitleBar({
    visible: true,
    appIcon: "$(view_in_ar)",
    title: "Search",
    commandCenter: true,
    layoutControls: false,
    menus: fixture.menus,
  });
  store.configureLayout(fixture.activity.map(({ id, title }) => ({
    id,
    title,
    defaultArea: "PrimarySideBar" as const,
  })));
  store.setActivityDestinations(fixture.activity.map((item) => ({
    ...item,
    area: "PrimarySideBar" as const,
  })));
  store.revealContainer("PrimarySideBar", fixture.activity[0].id);
  const rows = fixture.rows.map(({ id, cells }) => ({
    id,
    cells: cells.map((text) => ({ text })),
    selected: id === selected,
    badge: "",
  }));
  return (
    <ThemeProvider
      initialVSCodeTheme={JSON.stringify(VSCODE_BUILTIN_THEMES.dark2026)}
      persistAppearance={false}
    >
      <div style={{ display: "grid", height: "100%", "grid-template-rows": "auto minmax(0, 1fr)" }}>
        <WorkbenchTitleBar store={store} />
        <div
          style={{
            display: "grid",
            "grid-template-rows": "minmax(0, 1fr)",
            "grid-template-columns": `auto ${fixture.tableWidth}px minmax(0, 1fr)`,
          }}
        >
          <WorkbenchActivityBar store={store} />
          <TableView
            snapshot={{
              viewId: "records",
              revision: 1,
              columns: fixture.columns,
              rows,
              totalRows: rows.length,
              totalUnfiltered: rows.length,
              primaryId: selected,
              anchorId: selected,
              selectedIds: [selected],
              query: {
                sortColumn: "",
                ascending: true,
                offset: 0,
                limit: 100,
                filterText: "",
              },
            }}
            interactTable={unexpected}
          />
          <JobsView
            snapshot={{ viewId: "tasks", revision: 1, entries: fixture.jobs }}
            sendJobCommand={unexpected}
          />
        </div>
      </div>
    </ThemeProvider>
  );
}

// IBM Plex Sans Regular and Material Symbols are bundled, but DirectWrite and
// FreeType can give a glyph edge different coverage. Never move a long rule to match it.
function solidRun(a: ImageData, b: ImageData, i: number, step: number) {
  for (let j = i - 8 * step; j <= i + 8 * step; j += step) {
    if (a.data[j] !== a.data[i] || b.data[j] !== b.data[i]) return false;
  }
  return true;
}

function nearEdge(image: ImageData, x: number, y: number, c: number, value: number) {
  let low = 255, high = 0;
  for (let j = Math.max(0, y - 1); j <= Math.min(image.height - 1, y + 1); j++) {
    for (let i = Math.max(0, x - 1); i <= Math.min(image.width - 1, x + 1); i++) {
      const sample = image.data[4 * (j * image.width + i) + c];
      low = Math.min(low, sample);
      high = Math.max(high, sample);
    }
  }
  return value >= low - tolerance.edge && value <= high + tolerance.edge;
}

function changed(a: ImageData, b: ImageData, x: number, y: number) {
  if (x >= a.width || y >= a.height || x >= b.width || y >= b.height) return true;
  for (let c = 0; c < 3; c++) {
    const i = 4 * (y * a.width + x) + c;
    const actual = a.data[i], expected = b.data[4 * (y * b.width + x) + c];
    if (Math.abs(actual - expected) <= tolerance.channel) continue;
    if (
      a.width === b.width &&
      ((x >= 8 && x + 8 < a.width && solidRun(a, b, i, 4)) ||
        (y >= 8 && y + 8 < a.height && solidRun(a, b, i, 4 * a.width)))
    ) return true;
    if (!nearEdge(a, x, y, c, expected) || !nearEdge(b, x, y, c, actual)) {
      return true;
    }
  }
  return false;
}

function reviewedDiff(actual: ImageData, expected: ImageData, failures: string[]) {
  const w = Math.max(expected.width, actual.width);
  const h = Math.max(expected.height, actual.height);
  const differences: number[] = [];
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      if (changed(actual, expected, x, y)) differences.push(y * w + x);
    }
  }
  if (
    expected.width === actual.width && expected.height === actual.height &&
    differences.length <= tolerance.pixels
  ) return;
  const diff = new ImageData(w, h);
  for (let y = 0; y < actual.height; y++) {
    for (let x = 0; x < actual.width; x++) {
      const i = 4 * (y * w + x);
      for (let c = 0; c < 3; c++) {
        diff.data[i + c] = actual.data[4 * (y * actual.width + x) + c] / 2;
      }
      diff.data[i + 3] = 255;
    }
  }
  const highlight = [255, 0, 128, 255];
  for (const index of differences) diff.data.set(highlight, 4 * index);
  const first = `${differences[0] % w},${Math.floor(differences[0] / w)}`;
  failures.push(
    `expected tests/parity/screenshots/web.png ${expected.width}x${expected.height} with <= ${tolerance.pixels} changed pixels, actual ${actual.width}x${actual.height} with ${differences.length} (first at ${first}); see web.diff.png`,
  );
  return diff;
}

function parseColor(value: string): [number, number, number, number] | undefined {
  const probe = document.createElement("span").style;
  probe.color = value.trim();
  const normalized = probe.color;
  const match = normalized.match(/^rgba?\(\s*([\d.]+),\s*([\d.]+),\s*([\d.]+)(?:,\s*([\d.]+))?\s*\)$/);
  if (!match) return undefined;
  return [
    Math.round(Number(match[1])),
    Math.round(Number(match[2])),
    Math.round(Number(match[3])),
    match[4] === undefined ? 1 : Number(match[4]),
  ];
}

function relativeLuminance([r, g, b]: [number, number, number, number]) {
  const channel = (value: number) => {
    const s = value / 255;
    return s <= 0.04045 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4;
  };
  return 0.2126 * channel(r) + 0.7152 * channel(g) + 0.0722 * channel(b);
}

function contrastRatio(a: [number, number, number, number], b: [number, number, number, number]) {
  const la = relativeLuminance(a);
  const lb = relativeLuminance(b);
  return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05);
}

function effectiveBackground(node: Element): [number, number, number, number] | undefined {
  let current: Element | null = node;
  while (current) {
    const parsed = parseColor(getComputedStyle(current).backgroundColor);
    if (parsed && parsed[3] >= 1) return parsed;
    current = current.parentElement;
  }
  return undefined;
}

function tokenVar(role: string) {
  return `--vscode-${role.replaceAll(".", "-")}`;
}

function checkTokensAndContrast(root: HTMLElement, failures: string[]) {
  const style = getComputedStyle(document.documentElement);
  for (const region of fixture.regions) {
    const node = root.querySelector(region.web);
    if (!node) continue;
    const bgRole = region.tokens.background;
    const fgRole = region.tokens.foreground;
    const expectedBg = parseColor(style.getPropertyValue(tokenVar(bgRole)));
    const expectedFg = parseColor(style.getPropertyValue(tokenVar(fgRole)));
    if (!expectedBg || !expectedFg) {
      failures.push(`${region.name}: unresolved theme tokens ${bgRole} / ${fgRole}`);
      continue;
    }
    const actualBg = effectiveBackground(node);
    if (!actualBg || actualBg[0] !== expectedBg[0] || actualBg[1] !== expectedBg[1] || actualBg[2] !== expectedBg[2]) {
      failures.push(
        `${region.name}: expected background ${bgRole} rgb(${expectedBg.slice(0, 3)}), actual ${
          actualBg ? `rgb(${actualBg.slice(0, 3)})` : "transparent"
        }`,
      );
    }
    const ratio = contrastRatio(expectedFg, expectedBg);
    if (ratio < region.minContrast) {
      failures.push(
        `${region.name}: contrast ${fgRole} on ${bgRole} is ${ratio.toFixed(2)}:1, expected >= ${region.minContrast}:1`,
      );
    }
  }
}

function checkLayout(root: HTMLElement, failures: string[]) {
  // Check border edges, not text advances. An intrinsic edge has no fixed coordinate.
  let area = 0;
  function measure(selector: string, boxes: (number | null)[][]) {
    const nodes = root.querySelectorAll(selector);
    if (nodes.length !== boxes.length) {
      failures.push(`${selector}: expected ${boxes.length} boxes, actual ${nodes.length}`);
      return;
    }
    nodes.forEach((node, index) => {
      const { left, top, right, bottom } = node.getBoundingClientRect();
      const edges = [left, top, right, bottom];
      const expected = boxes[index];
      if (
        !node.checkVisibility({ visibilityProperty: true, opacityProperty: true }) ||
        right <= left || bottom <= top ||
        expected.some((v, i) => v !== null && Math.abs(edges[i] - v) > .5)
      ) {
        failures.push(`${selector}[${index}]: expected visible edges ${JSON.stringify(expected)}, actual [${edges}]`);
      }
    });
  }
  for (const region of fixture.regions) {
    const [left, top, right, bottom] = region.edges;
    area += (right - left) * (bottom - top);
    measure(region.web, [region.edges]);
    for (const control of region.controls) measure(control.web, control.edges);
  }
  if (area !== width * height) {
    failures.push(`C06 regions must cover the whole frame: expected ${width * height}, actual ${area}`);
  }
}

function eachPixel(edges: number[], visit: (index: number) => void) {
  const [left, top, right, bottom] = edges;
  if (left < 0 || top < 0 || right > width || bottom > height || left >= right || top >= bottom) {
    throw new Error(`Invalid C06 rectangle [${edges}]`);
  }
  for (let y = top; y < bottom; y++) {
    for (let x = left; x < right; x++) visit(y * width + x);
  }
}

function rgbError(a: ImageData, b: ImageData, i: number) {
  return Math.abs(a.data[i] - b.data[i]) +
    Math.abs(a.data[i + 1] - b.data[i + 1]) +
    Math.abs(a.data[i + 2] - b.data[i + 2]);
}

function compareRenderers(web: ImageData, native: ImageData, failures: string[]) {
  const report: string[] = [];
  let total = 0, different = 0, error = 0;
  for (const region of fixture.regions) {
    let pixels = 0, changed = 0, sum = 0;
    eachPixel(region.edges, (index) => {
      const delta = rgbError(web, native, index * 4);
      if (delta) changed++;
      sum += delta;
      pixels++;
    });
    total += pixels;
    different += changed;
    error += sum;
    const mae = sum / (3 * pixels);
    const line = `${region.name}: ${changed}/${pixels} different, RGB MAE ${mae.toFixed(6)}`;
    report.push(line);
    if (changed > region.maxDifferentPixels || mae > region.maxMae) {
      failures.push(`${line}; limits ${region.maxDifferentPixels} pixels, MAE ${region.maxMae}`);
    }
    // Straight borders and fills must match exactly, in addition to the full-region budgets.
    for (const probe of region.probes) {
      let first = -1;
      eachPixel(probe, (index) => {
        if (first < 0 && rgbError(web, native, index * 4)) first = index;
      });
      if (first >= 0) {
        failures.push(`${region.name} probe [${probe}]: different at ${first % width},${Math.floor(first / width)}`);
      }
    }
  }
  if (total !== width * height) throw new Error("C06 regions must cover the whole frame");
  report.push(`frame: ${different}/${total} different, RGB MAE ${(error / (3 * total)).toFixed(6)}`);
  return report.join("\n");
}

function heatmap(web: ImageData, native: ImageData) {
  const diff = new ImageData(width, height);
  for (let i = 0; i < web.data.length; i += 4) {
    const delta = rgbError(web, native, i);
    if (delta) {
      diff.data[i] = 48 + delta;
      diff.data[i + 1] = Math.max(0, delta - 207);
    } else {
      for (let c = 0; c < 3; c++) diff.data[i + c] = web.data[i + c] / 3;
    }
    diff.data[i + 3] = 255;
  }
  return diff;
}

const rawRgb = Boolean((globalThis as { __RMLUI_VISUAL_RAW_RGB__?: boolean }).__RMLUI_VISUAL_RAW_RGB__) ||
  new URLSearchParams(location.search).get("rawRgb") === "1";

async function compare(root: HTMLElement, actual: ImageData) {
  const failures: string[] = [];
  const reviewed = await visualBaseline("web");
  checkLayout(root, failures);
  checkTokensAndContrast(root, failures);
  const diff = reviewed.image && reviewedDiff(actual, reviewed.image, failures);
  if (!reviewed.image) failures.push(`${reviewed.error}: ${reviewed.path}`);
  let report = "", cross: ImageData | undefined;
  if (rawRgb) {
    const native = await visualBaseline("native");
    if (!native.image) {
      failures.push(`${native.error}: ${native.path}`);
    } else if (
      actual.width !== width || actual.height !== height ||
      native.image.width !== width || native.image.height !== height
    ) {
      failures.push(`expected ${width}x${height}, web ${actual.width}x${actual.height}, ${native.path} ${native.image.width}x${native.image.height}`);
    } else {
      report = `Web C06 vs ${native.path} (raw RGB)\n${compareRenderers(actual, native.image, failures)}`;
      if (reviewed.exportImages || failures.length) cross = heatmap(actual, native.image);
    }
  }
  const save = reviewed.exportImages || failures.length;
  const dir = await saveVisualDiff(report, save ? actual : undefined, diff, cross);
  if (failures.length) {
    throw new Error(`Web C06: ${failures.join("\n")}\nSee ${dir}`);
  }
}

export async function check_visual() {
  const { innerWidth, innerHeight, devicePixelRatio } = globalThis;
  await viewport(width, height);
  const root = document.getElementById("root")!;
  const dispose = render(Scene, root);
  try {
    await mouse(width - 1, height - 1);
    await key("Tab");
    const grid = root.querySelector<HTMLElement>('[role="grid"]');
    grid?.focus();
    if (!grid || document.activeElement !== grid) {
      throw new Error(`Web C06: expected focused records, actual ${document.activeElement?.tagName}`);
    }
    await document.fonts.ready;
    await painted();
    await compare(root, await screenshot());
  } finally {
    dispose();
    await viewport(innerWidth, innerHeight, devicePixelRatio);
  }
}
