import { createSignal, Show } from "solid-js";
import { render } from "solid-js/web";
import fixture from "../../tests/parity/workbench_states.json" with { type: "json" };
import { WorkbenchIcon } from "../src/icons/WorkbenchIcon.tsx";
import { PropertyPanelView } from "../src/modules/inspector/PropertyPanelView.tsx";
import { CollectionView } from "../src/modules/scene/CollectionView.tsx";
import { VSCODE_BUILTIN_THEMES } from "../src/theme/generated/vscodeBuiltinThemes.generated.ts";
import { ThemeProvider } from "../src/theme/ThemeProvider.tsx";
import type { CollectionSnapshot, TableSnapshot } from "../src/workbench/types.ts";
import { JobsView } from "../src/workbench/views/JobsView.tsx";
import { TableView } from "../src/workbench/views/TableView.tsx";
import { click, key, mouse, painted, screenshot, viewport } from "./workbenchBrowser.ts";

const { collection, job, minimumContrast, table } = fixture;

function point(element: HTMLElement): [number, number] {
  const box = element.getBoundingClientRect();
  return [box.x + box.width / 2, box.y + box.height / 2];
}

export function contrastRatio(ink: number[], paper: number[], opacity = 1) {
  function luminance(alpha: number) {
    const linear = (i: number) => {
      const s = (paper[i] + alpha * (ink[i] - paper[i])) / 255;
      return s <= 0.04045 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4;
    };
    return 0.2126 * linear(0) + 0.7152 * linear(1) + 0.0722 * linear(2);
  }
  const a = luminance(opacity * (ink[3] ?? 1)) + 0.05, b = luminance(0) + 0.05;
  return Math.max(a, b) / Math.min(a, b);
}

async function checkTheme(name: keyof typeof fixture.themes, theme: string) {
  function expect(label: string, expected: unknown, actual: unknown) {
    const want = JSON.stringify(expected), got = JSON.stringify(actual);
    if (want !== got) {
      throw new Error(`web ${name} ${label}: expected ${want}, actual ${got}`);
    }
  }

  function visible(selector: string) {
    const node = document.querySelector<HTMLElement>(selector);
    if (!node) throw new Error(`web ${name} ${selector}: expected visible, actual absent`);
    const { width, height } = node.getBoundingClientRect();
    expect(`${selector} visible`, true, width > 0 && height > 0 &&
      node.checkVisibility({ opacityProperty: true, visibilityProperty: true }));
    return node;
  }

  let frame: ImageData;
  function pixel(x: number, y: number) {
    x = Math.round(x);
    y = Math.round(y);
    if (x < 0 || y < 0 || x >= frame.width || y >= frame.height) {
      throw new Error(`web ${name} contrast: expected onscreen pixel, actual ${x},${y}`);
    }
    const i = 4 * (y * frame.width + x);
    return [frame.data[i], frame.data[i + 1], frame.data[i + 2]];
  }

  function contrast(
    label: string,
    kind: keyof typeof minimumContrast,
    ink: number[],
    paper: number[],
    opacity = 1,
  ) {
    const ratio = contrastRatio(ink, paper, opacity);
    if (!(ratio >= minimumContrast[kind])) {
      throw new Error(
        `web ${name} ${label} ${kind} contrast: expected >= ${minimumContrast[kind]}:1, ` +
          `actual ${ratio}:1 (${ink} over ${paper})`,
      );
    }
  }

  // Use computed text ink before glyph antialiasing, over the actual pixels in the adjacent padding.
  function text(label: string, node: HTMLElement, expected: string, paper: number[]) {
    const hint = node instanceof HTMLInputElement && node.matches(":placeholder-shown");
    expect(label, expected, hint ? node.placeholder : node instanceof HTMLInputElement ? node.value : node.textContent);
    const style = getComputedStyle(node, hint ? "::placeholder" : null);
    const ink = style.color.match(/[\d.]+/g)?.map(Number);
    if (!ink || !/^rgba?\(/.test(style.color)) {
      throw new Error(`web ${name} ${label}: expected sRGB text, actual ${style.color}`);
    }
    let opacity = hint ? Number(style.opacity) : 1;
    for (let el: HTMLElement | null = node; el; el = el.parentElement) {
      opacity *= Number(getComputedStyle(el).opacity);
    }
    contrast(label, "text", ink, paper, opacity);
  }

  const [page, setPage] = createSignal<"sources" | "properties" | "table" | "job" | "icons">("sources");
  const [gain, setGain] = createSignal("1");
  const [enabled, setEnabled] = createSignal("true");
  const swatches = new Uint8Array([9, 255, 0, 0, 0, 0, 255]).subarray(1);
  const sources: CollectionSnapshot = {
    id: "sources", label: "Sources", rows: [], state: "Empty", message: collection.empty,
    emptyAction: { ...collection.action, enabled: false },
  };
  const [snapshot, setSnapshot] = createSignal(sources);
   const [editing, setEditing] = createSignal(false);
   const galleryFields = Array.from({ length: 7 }, (_, i) => ({
     id: `field-${i}`, label: `Field ${i + 1}`, kind: "Text" as const, draft: i === 3 ? "Two\nlines" : "",
   }));
  const row = { id: "source", cells: [{ text: table.row }], selected: false, badge: "" };
  const [records, setRecords] = createSignal<TableSnapshot>({
    viewId: "table", revision: 1, totalRows: 1, totalUnfiltered: 1,
    columns: [{ id: "name", label: table.column, widthDp: 120, numeric: false, sortable: true }],
    rows: [row], selectedIds: [], primaryId: "", anchorId: "",
    query: { sortColumn: "", ascending: true, filterText: "", offset: 0, limit: 1 },
  });
  const activated: string[] = [], commands: string[] = [];
  const running = {
    id: "import", label: job.label, phase: job.phase, fraction: job.fraction,
    running: true, finished: false, cancelled: false, cancellable: true, error: "",
  };
  const [entries, setEntries] = createSignal([running]);
  const [emptyState, setEmptyState] = createSignal<CollectionSnapshot["state"]>("Loading");
  let selected = "";
  const dispose = render(() => (
    <ThemeProvider initialVSCodeTheme={theme} persistAppearance={false}>
      <Show when={page() === "sources"}>
         <CollectionView
           collection={snapshot()}
           onInteract={(e) => activated.push(e.id)}
           fields={editing() ? galleryFields : undefined}
           renderProperties={(presentation) => <PropertyPanelView fields={galleryFields} presentation={presentation} />}
         />
      </Show>
      <Show when={page() === "properties"}>
        <div style={{ "background-color": "var(--vscode-sideBar-background)" }}>
          <PropertyPanelView
            fields={[
              { id: "tone", label: "Tone", kind: "Text", draft: "", enabled: false },
              { id: "gain", label: "Gain", kind: "Real", min: 0, max: 2, draft: gain() },
              { id: "enabled", label: "Enable preview", kind: "Boolean", draft: enabled() },
              { id: "resolution", label: "Resolution", kind: "Text", draft: "2.5 µm", enabled: false },
              { id: "path", label: "Destination", kind: "Text", draft: "Locked", placeholder: "File", enabled: false },
              { id: "sample", label: "Sample", kind: "ImagePreview", draft: "", enabled: false,
                image: enabled() === "true"
                  ? { width: 1, height: 2, rgb: swatches, alt: "Red above blue" }
                  : { width: 1, height: 1, rgb: swatches.subarray(3), alt: "Blue" } },
            ]}
            onFieldChange={(id, _value, draft) => id === "enabled" ? setEnabled(draft) : setGain(draft)}
          />
        </div>
      </Show>
      <Show when={page() === "table"}>
        <TableView snapshot={records()} interactTable={(e) => selected = e.rowId ?? ""} />
      </Show>
      <Show when={page() === "job"}>
        <JobsView
          snapshot={{ viewId: "jobs", revision: 1, entries: entries() }}
          emptyState={emptyState()}
          emptyAction={{ id: "retry", label: "Retry", enabled: true }}
          onAction={(id) => commands.push(id)}
          sendJobCommand={(e) => commands.push(e.command)}
        />
      </Show>
      <Show when={page() === "icons"}>
        <div style={{
          display: "flex", background: "black", "--size-icon-m": "20px",
          "--vscode-icon-foreground": "#9da3ab", "--vscode-disabledForeground": "white",
        }}>
          {["0.45", "0"].map((opacity) => (
            <button type="button" class="workbench-icon-button" disabled aria-label="Draw rectangle"
              style={{ "--opacity-disabled": opacity }}>
              <WorkbenchIcon name="draw_rect" size="md" />
            </button>
          ))}
        </div>
      </Show>
    </ThemeProvider>
  ), document.getElementById("root")!);
  try {
    expect("theme class", true, document.documentElement.classList.contains(fixture.themes[name]));
    await document.fonts.ready;
    for (const step of ["empty", "loading", "error"] as const) {
      if (step === "loading") {
        setSnapshot({ ...sources, state: "Loading", message: collection.loading, emptyAction: undefined });
      } else if (step === "error") {
        setSnapshot({
          ...sources, state: "Error", message: collection.error,
          emptyAction: { ...collection.action, enabled: true },
        });
      }
      frame = await screenshot();
      const label = `collection ${step}`;
      const region = visible('[role="region"]');
      expect(`${label} busy`, String(step === "loading"), region.getAttribute("aria-busy"));
      const status = visible('[role="region"] > span');
      expect(`${label} role`, step === "error" ? "alert" : "status", status.getAttribute("role"));
      text(label, status, collection[step], pixel(3, point(status)[1]));
      expect(`${label} marker`, step !== "empty", parseFloat(getComputedStyle(status).borderLeftWidth) > 0);
      if (step === "loading") {
        expect(`${label} action visible`, false, !!region.querySelector("button"));
        continue;
      }
      const button = visible('[role="region"] button');
      expect(`${label} action`, collection.action.label, button.textContent);
      expect(`${label} enabled`, step === "error", button.matches(":enabled"));
      if (step === "empty") {
        text("disabled action", button, collection.action.label, pixel(button.getBoundingClientRect().left + 4, point(button)[1]));
      }
      await click(...point(button));
      expect(`${label} activation`, step === "empty" ? [] : [collection.action.id], activated);
    }

    setSnapshot({
      ...sources, state: "Ready", rows: [{ id: "one", title: "First", detail: "Current", depth: 0 }],
      gallery: {
        title: "", filterHint: "Find", section: "", detailsTitle: "Details",
        details: [["Source", "First"]], search: [],
        thumbnails: [{ row: "one", width: 1, height: 1, rgba: new Uint8Array([32, 64, 128, 255]) }],
      },
    });
    await painted();
    const thumbnail = visible(".workbench-gallery-thumbnail");
    const wide = thumbnail.getBoundingClientRect();
    await viewport(200, fixture.viewport.height);
    const narrow = thumbnail.getBoundingClientRect();
    expect("gallery shrinks previews without stretching", true,
      narrow.width > 0 && narrow.width < wide.width && narrow.width * wide.height === wide.width * narrow.height);
    const title = visible(".workbench-collection-title").getBoundingClientRect();
    const detail = visible(".workbench-collection-detail").getBoundingClientRect();
    expect("gallery preserves name and detail beside preview", true, title.left > narrow.right && detail.top >= title.bottom);
    await viewport(150, fixture.viewport.height);
    expect("gallery yields to text in a very narrow pane", 0, thumbnail.getBoundingClientRect().width);
    expect("gallery gives the preview column back to text", true,
      visible(".workbench-collection-title").getBoundingClientRect().left < title.left);
    await viewport(fixture.viewport.width, fixture.viewport.height);
    const sash = visible('[role="separator"]');
    const list = visible('[role="listbox"]');
    const natural = visible('[role="option"]').getBoundingClientRect().height;
    expect("short gallery fits row", natural, list.getBoundingClientRect().height);
    const [sx, sy] = point(sash);
    // Grab off-centre: neither the hit area nor the unused preferred height is a drag delta.
    await mouse(sx, sy - 2, "mousePressed");
    try {
      await mouse(sx, sy + 10);
      expect("gallery drag from visible edge", natural + 12, Math.round(list.getBoundingClientRect().height));
    } finally {
      await mouse(sx, sy + 10, "mouseReleased");
    }
    const search = visible('input[type="search"]') as HTMLInputElement;
    search.value = "missing";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    expect("gallery split survives filtering", 12, Math.round(point(sash)[1] - sy));
    search.value = "";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    await painted();
    await key("End");
    const limit = point(sash)[1];
    expect("gallery upper bound", sash.getAttribute("aria-valuemax"), sash.getAttribute("aria-valuenow"));
    await key("ArrowUp", { shift: true });
    const step = sash.parentElement!.getBoundingClientRect().height / 100;
    expect("gallery fine step", true, Math.abs(limit - point(sash)[1] - step) < 0.1);
    await key("Enter");
    expect("gallery natural size restored", sy, point(sash)[1]);
    await key("ArrowDown");
    setSnapshot((value) => ({ ...value, gallery: { ...value.gallery!, details: [] } }));
    expect("removing details releases list", natural, visible('[role="listbox"]').getBoundingClientRect().height);
    expect("no divider without details", null, document.querySelector('[role="separator"]'));

    {
     await viewport(fixture.viewport.width, 360);
     setSnapshot((value) => ({
       ...value, primaryId: "two", selectedIds: ["two"],
       rows: [...value.rows, { id: "two", title: "Second", depth: 0 }],
       gallery: { ...value.gallery!, details: [["", "Editing Second"]] },
     }));
     setEditing(true);
     await painted();
     const inspected = visible('[role="option"][aria-selected="true"]');
     inspected.focus();
     await key("ArrowUp");
     const focused = visible('[role="option"][aria-selected="false"]');
     const ring = getComputedStyle(focused);
     expect("keyboard cursor is distinct from inspection", true, document.activeElement === focused &&
       ring.outlineStyle !== "none" && parseFloat(ring.outlineWidth) >=
         parseFloat(ring.getPropertyValue("--border-indicator")));
     if (name === "Dark2026" || name === "Light2026") {
       expect("only the inspected row retains selection fill", false,
         ring.backgroundColor === getComputedStyle(inspected).backgroundColor);
     }
     const scope = visible(".workbench-gallery-editor h4");
     const scopeBox = scope.getBoundingClientRect();
     const pane = visible(".workbench-gallery-form");
     const inputs = [...pane.querySelectorAll("textarea")];
     expect("all gallery fields present", galleryFields.length, inputs.length);
     const checkField = (input: HTMLTextAreaElement) => {
       const field = input.closest(".workbench-property-row")!.getBoundingClientRect();
       const clip = pane.getBoundingClientRect();
       expect("edit target remains in place", scopeBox.top, scope.getBoundingClientRect().top);
       expect("fields cannot paint over the edit target", true, clip.top > scopeBox.bottom);
       expect(`${input.ariaLabel} and label fully visible on focus`, true,
         document.activeElement === input && field.top >= clip.top - 0.5 && field.bottom <= clip.bottom + 0.5);
     };
     inputs[0].focus();
     checkField(inputs[0]);
     for (let i = 1; i < inputs.length; ++i) {
       await key("Tab");
       checkField(inputs[i]);
     }
     expect("keyboard navigation scrolls the form, not the header", true, pane.scrollTop > 0);
     for (let i = inputs.length - 2; i >= 0; --i) {
       await key("Tab", { shift: true });
       checkField(inputs[i]);
     }
     await viewport(fixture.viewport.width, fixture.viewport.height);
    }

    await mouse(innerWidth - 1, innerHeight - 1);
    setPage("properties");
    frame = await screenshot();
    const slider = visible('input[type="range"][aria-label="Gain"]') as HTMLInputElement;
    const number = visible('input[type="number"][aria-label="Gain value"]') as HTMLInputElement;
    const [tx, ty] = point(slider);
    const track = slider.getBoundingClientRect();
    const paper = pixel(track.left + 8, ty - 6);
    const rail = pixel(track.left + 8, ty);
    contrast("slider rail", "boundary", rail, paper);
    for (let x = Math.ceil(track.left) + 2; x < tx - 12; ++x) {
      expect("uniform slider rail", rail, pixel(x, ty));
      expect("uniform slider rail", rail, pixel(x, ty - 1));
    }
    contrast("slider thumb", "boundary", pixel(tx, ty - 6), paper);
    const nx = number.getBoundingClientRect().left;
    contrast("numeric field edge", "boundary", pixel(nx, ty), pixel(nx + 3, ty));
    text("numeric field", number, "1.00", pixel(nx + 3, ty));
    text("summary label", visible("dt"), "Resolution", paper);
    text("summary value", visible("dd"), "2.5 µm", paper);
    const locked = visible('input[aria-label="Destination"]:disabled');
    text("disabled field", locked, "Locked", pixel(locked.getBoundingClientRect().left + 3, point(locked)[1]));

    const preview = () => visible('canvas[role="img"]') as HTMLCanvasElement;
    const sample = () => {
      const canvas = preview();
      return [...canvas.getContext("2d")!.getImageData(0, 0, canvas.width, canvas.height).data];
    };
    expect("property image text alternative", "Red above blue", preview().getAttribute("aria-label"));
    expect("property image RGB order and opacity", [255, 0, 0, 255, 0, 0, 255, 255], sample());
    const toggle = visible('input[type="checkbox"]') as HTMLInputElement;
    const label = toggle.labels![0];
    const box = toggle.getBoundingClientRect();
    const caption = label.querySelector<HTMLElement>(".workbench-icon-label")!;
    expect("checkbox label target", true, label.getBoundingClientRect().height >= 24 &&
      caption.getBoundingClientRect().left - box.right >= 6);
    text("checkbox label", caption, "Enable preview", paper);
    // Sample inside each arm, not just the fill or a computed foreground which may never be drawn.
    const checked = pixel(box.left + 3, box.top + 3);
    contrast("checkbox short stroke", "boundary", pixel(box.left + 5, box.top + 10), checked);
    contrast("checkbox long stroke", "boundary", pixel(box.right - 6, box.top + 7), checked);
    await click(...point(caption));
    expect("label click clears checkbox", "false", enabled());
    expect("new preview replaces both scanlines", [0, 0, 255, 255], sample());
    expect("new preview replaces alternative text", "Blue", preview().getAttribute("aria-label"));
    expect("checkbox pointer ring", "none", getComputedStyle(toggle).outlineStyle);
    await mouse(innerWidth - 1, innerHeight - 1);
    frame = await screenshot();
    const cy = point(toggle)[1];
    const unchecked = pixel(box.left + 4, cy);
    contrast("empty checkbox border", "boundary", pixel(box.left, cy), unchecked);
    contrast("checked fill", "boundary", checked, unchecked);
    await key("Tab", { shift: true });
    await key("Tab");
    expect("Tab focuses checkbox", true, document.activeElement === toggle);
    frame = await screenshot();
    contrast("checkbox keyboard ring", "focus", pixel(box.left - 2, cy), paper);
    await key(" ");
    expect("Space selects checkbox", "true", enabled());

    await click(...point(number));
    expect("numeric field accepts a direct click", true, document.activeElement === number);
    await key("Tab", { shift: true });
    frame = await screenshot();
    expect("slider keyboard focus", true, document.activeElement === slider && slider.matches(":focus-visible"));
    contrast("slider keyboard ring", "focus", pixel(track.left + 8, track.top + 1), paper);
    await key("ArrowRight");
    expect("arrow adjusts the slider and number", ["1.01", "1.01"], [gain(), number.value]);
    await key("F2");
    expect("F2 edits the slider number", true, document.activeElement === number);
    await key("9");
    await key("Enter");
    const explanation = visible('[role="alert"]');
    expect("invalid edit linked to its explanation", explanation.id, number.getAttribute("aria-errormessage"));
    expect("invalid edit not submitted", "1.01", gain());
    await key("Escape");
    expect("Escape restores the live number", "1.01", number.value);
    expect("correction removes the error", null, number.getAttribute("aria-errormessage"));
    await key("Tab", { shift: true });
    await key("Enter");
    await key("0");
    await key("Enter");
    expect("direct edit moves the slider to the lower bound", ["0", "0"], [gain(), slider.value]);
    await mouse(innerWidth - 1, innerHeight - 1);
    setPage("table");
    frame = await screenshot();
    const filter = visible("input.wb-table-filter");
    const x = filter.getBoundingClientRect().left, y = point(filter)[1];
    const border = pixel(x, y);
    contrast("table filter", "boundary", border, pixel(x - 2, y));
    text("table placeholder", filter, table.placeholder, pixel(x + 4, y));
    const line = visible('[role="row"][aria-selected]');
    expect("table default selection", "false", line.getAttribute("aria-selected"));
    text("table default row", visible('[role="gridcell"] .wb-table-text'), table.row,
      pixel(line.getBoundingClientRect().left + 4, point(line)[1]));
    filter.focus();
    frame = await screenshot();
    expect("table filter keyboard focus", true, filter.matches(":focus-visible"));
    const ring = pixel(x, y);
    expect("table filter changed on focus", true, ring.some((v, i) => v !== border[i]));
    contrast("table filter outside", "focus", ring, pixel(x - 2, y));
    contrast("table filter inside", "focus", ring, pixel(x + 4, y));
    await click(...point(line));
    await mouse(innerWidth - 1, innerHeight - 1);
    expect("table row click", row.id, selected);
    setRecords({
      ...records(), revision: 2, rows: [{ ...row, selected: true }],
      primaryId: selected, selectedIds: [selected], anchorId: selected,
    });
    frame = await screenshot();
    const active = visible('[role="row"][aria-selected]');
    expect("table row selection", "true", active.getAttribute("aria-selected"));
    expect("table grid focus", true, document.activeElement === visible('[role="grid"]'));
    const bounds = active.getBoundingClientRect();
    const fill = pixel(bounds.left + 4, point(active)[1]);
    text("table selected row", visible('[role="gridcell"] .wb-table-text'), table.row, fill);
    contrast("table selected row", "focus", pixel(point(active)[0], bounds.bottom - 1), fill);

    setPage("job");
    frame = await screenshot();
    const heading = visible(".wb-job-heading strong");
    const jobPaper = pixel(visible(".wb-job").getBoundingClientRect().left + 4, point(heading)[1]);
    text("job heading", heading, job.label, jobPaper);
    text("job phase", visible(".wb-job-detail > span:first-child"), job.phase, jobPaper);
    const bar = visible('[role="progressbar"]').getBoundingClientRect();
    const filled = visible('[role="progressbar"] > div').getBoundingClientRect().width;
    if (Math.abs(filled - job.fraction * bar.width) > 1) {
      expect("job progress width", job.fraction * bar.width, filled);
    }
    const barY = bar.top + bar.height / 2;
    contrast("job progress", "boundary", pixel(bar.left + bar.width * job.fraction / 2, barY),
      pixel(bar.left + bar.width * (1 + job.fraction) / 2, barY));
    const action = visible(".wb-job-action");
    const [ax, ay] = point(action);
    const right = action.getBoundingClientRect().right - 1;
    const appearance = (state: string) => {
      const fill = pixel(right - 4, ay);
      text(`job action ${state}`, action, job.action, fill);
      // A high-contrast hover can be a dashed outline rather than a new fill.
      const edge = Array.from({ length: 7 }, (_, i) => pixel(right, ay + i - 3));
      for (const sample of edge) {
        contrast(`job action ${state}`, "boundary", sample, pixel(right + 2, ay));
      }
      return { fill, edge };
    };
    const normal = appearance("default");
    await mouse(ax, ay);
    frame = await screenshot();
    expect("job action hover", true, action.matches(":hover"));
    const hover = appearance("hover");
    expect("job action hover feedback", true, JSON.stringify(hover) !== JSON.stringify(normal));
    await mouse(ax, ay, "mousePressed");
    try {
      frame = await screenshot();
      expect("job action pressed", true, action.matches(":active"));
      const down = appearance("pressed");
      expect("job action pressed feedback", true, down.fill.some((v, i) => v !== hover.fill[i]));
      expect("job action before release", [], commands);
    } finally {
      await mouse(ax, ay, "mouseReleased");
    }
    expect("job action released", false, action.matches(":active"));
    expect("job action on release", [job.command], commands);
    setEntries([{ ...running, running: false, phase: "Waiting for slot", fraction: 0 }]);
    expect("queued phase", "Waiting for slot - Queued", visible(".wb-job-detail").innerText);
    expect("queued progress not fabricated", null, document.querySelector('[role="progressbar"]'));
    expect("queued job has no stale Cancel", null, document.querySelector(".wb-job-action"));

    const failure = `Could not read ${"source".repeat(24)}`;
    setEntries([{ ...running, running: false, finished: true, error: failure }]);
    const error = visible('.wb-job-error[role="alert"]');
    expect("job failure", failure, error.innerText);
    expect("job failure wraps", true, error.scrollWidth <= error.clientWidth);
    const dismiss = visible(".wb-job-action");
    expect("job failure action", `Dismiss ${job.label}`, dismiss.getAttribute("aria-label"));
    dismiss.focus();
    await key("Enter");
    expect("job keyboard dismissal", [job.command, "dismiss"], commands);

    setEntries([]);
    const pane = visible(".wb-jobs-empty");
    expect("unpublished jobs are busy", "true", pane.getAttribute("aria-busy"));
    expect("loading jobs", "Loading jobs...", visible('.wb-jobs-empty [role="status"]').innerText);
    expect("no stale job action during loading", null, pane.querySelector("button"));
    setEmptyState("Error");
    expect("job error clears busy", "false", pane.getAttribute("aria-busy"));
    expect("job load error", "Could not load jobs.", visible('.wb-jobs-empty [role="alert"]').innerText);
    visible(".wb-jobs-empty button").focus();
    await key("Enter");
    expect("job retry", [job.command, "dismiss", "retry"], commands);
    setEmptyState("Empty");
    expect("resolved jobs", "No jobs.", visible('.wb-jobs-empty [role="status"]').innerText);
    expect("resolved jobs clear the error", null, pane.querySelector('[role="alert"]'));

    setPage("icons");
    await painted();
    frame = await screenshot();
    const icons = document.querySelectorAll<HTMLElement>(".workbench-icon-button:disabled .workbench-symbol");
    expect("disabled icon count", 2, icons.length);
    const highContrast = name === "HighContrastDark" || name === "HighContrastLight";
    for (const [i, icon] of icons.entries()) {
      const { x, y } = icon.getBoundingClientRect();
      // 45% gives alpha 115: 163 * 115 / 255 rounds to 74, not 73.
      // At 20px the top stroke is solid and the outer left edge is half covered.
      const ink = highContrast ? [255, 255, 255] : i === 0 ? [71, 74, 77] : [0, 0, 0];
      expect(`disabled icon ${i} stroke`, ink, pixel(x + 10, y + 5));
      expect(`disabled icon ${i} edge`, ink.map((c) => Math.round(c * 128 / 255)), pixel(x + 2, y + 10));
    }
  } finally {
    dispose();
  }
}

export async function check_states() {
  const prior = [innerWidth, innerHeight, devicePixelRatio] as const;
  const { width, height } = fixture.viewport;
  await viewport(width, height);
  try {
    // The pixel fixture defines one contrast reference per VS Code theme kind.
    const themes = Object.values(VSCODE_BUILTIN_THEMES);
    for (const name of Object.keys(fixture.themes) as (keyof typeof fixture.themes)[]) {
      const theme = themes.find((entry) => entry.builtin === name);
      if (!theme) throw new Error(`Missing reference theme ${name}`);
      await checkTheme(name, JSON.stringify(theme));
    }
  } finally {
    await viewport(...prior);
  }
}
