import { render } from "solid-js/web";
import { createWorkbenchViewRenderer } from "../src/app/renderWorkbenchView.tsx";
import type { DocumentSnapshotMessage } from "../src/protocol/layer1Messages.ts";
import { useViewer, ViewerProvider } from "../src/session/ViewerContext.tsx";
import { VSCODE_BUILTIN_THEMES } from "../src/theme/generated/vscodeBuiltinThemes.generated.ts";
import { ThemeProvider } from "../src/theme/ThemeProvider.tsx";
import Panel from "../src/workbench/components/Panel.tsx";
import { WorkbenchPanelArea } from "../src/workbench/components/WorkbenchPanelArea.tsx";
import { WorkbenchViewContainer } from "../src/workbench/components/WorkbenchViewContainer.tsx";
import AppShell from "../src/workbench/layout/AppShell.tsx";
import type { CollectionSnapshot, PropertyField } from "../src/workbench/types.ts";
import { ViewLayout } from "../src/workbench/viewLayout.ts";
import { useWorkbenchAppearance } from "../src/workbench/workbenchAppearance.ts";
import type { WorkbenchStore } from "../src/workbench/workbenchStore.ts";
import { click, forcedColors, key, mouse, viewport } from "./workbenchBrowser.ts";

const cases = [
  { width: 660, height: 760, dpr: 1, density: "compact", zoom: 1, text: 1, theme: "dark2026", inset: true, axisColumns: 1 },
  { width: 1320, height: 900, dpr: 1, density: "default", zoom: 1, text: 1, theme: "light2026", inset: false, axisColumns: 3 },
  { width: 840, height: 720, dpr: 1.25, density: "default", zoom: 1.5, text: 1.3, theme: "light2026", inset: true, axisColumns: 1 },
  { width: 900, height: 760, dpr: 1, density: "compact", zoom: 1.2, text: 1.1, theme: "highContrastDark", inset: false, axisColumns: 1 },
  { width: 900, height: 760, dpr: 1, density: "default", zoom: 1, text: 1, theme: "highContrastLight", inset: false, axisColumns: 3 },
] as const;

const long = "identifier0123456789".repeat(12);
const entry: PropertyField = {
  id: "entry", kind: "Choice", label: "Entry", draft: "new",
  choices: [{ value: "new", label: "Add metadata" }, { value: "existing", label: long }],
};
const name: PropertyField = { id: "key", kind: "Text", label: "Key", draft: `first\n${long}` };
const value: PropertyField = { id: "value", kind: "Text", label: "Value", draft: `  ${long}\nlast line  ` };
const query: PropertyField = { id: "query", kind: "Text", label: "Query", draft: long };
const offset: PropertyField = {
  id: "offset", kind: "Vector", label: "Offset", draft: "",
  components: [
    { suffix: "x", label: "X", draft: "-12.25", key: "Unkeyed" },
    { suffix: "y", label: "Y", draft: "0", key: "Animated" },
    { suffix: "z", label: "Z", draft: "1", key: "Keyed" },
  ],
};
const section: PropertyField = { id: "source", kind: "Text", label: "Source", draft: long, enabled: false };
const gain: PropertyField = { id: "gain", kind: "Real", label: "Gain", draft: "1.25", min: 0, max: 2 };
const note: PropertyField = { id: "note", kind: "Text", label: long, draft: `${long}\n2`, enabled: false };

function folders(): DocumentSnapshotMessage {
  const objects: DocumentSnapshotMessage["objects"] = {};
  for (let depth = 1; depth <= 6; depth++) {
    const id = `folder${depth}`, parent = depth === 1 ? "" : `folder${depth - 1}`;
    const children = depth < 6 ? [`folder${depth + 1}`] : [];
    objects[id] = { id, parent, children, type: "gui_folder", properties: { label: `Group ${depth} ${long}` } };
    if (depth === 2 || depth === 6) {
      const field = `field${depth}`;
      children.push(field);
      objects[field] = {
        id: field, parent: id, children: [], type: "gui_text", properties: { label: `Level ${depth}`, value: long },
      };
    }
  }
  objects.folder1.children.push("toggle");
  objects.toggle = {
    id: "toggle", parent: "folder1", children: [], type: "gui_checkbox",
    properties: { label: long, value: true, disabled: true },
  };
  objects.folder6.children.push("gain");
  objects.gain = {
    id: "gain", parent: "folder6", children: [], type: "gui_slider",
    properties: { label: "Gain", value: 1.25, min: 0, max: 2, step: 0.05 },
  };
  return { type: "DocumentSnapshotMessage", revision: 1, roots: ["folder1"], objects };
}

function configure(store: WorkbenchStore) {
  store.replaceLayout(new ViewLayout([
    { id: "gallery", defaultArea: "PrimarySideBar" }, { id: "task", defaultArea: "SecondarySideBar" },
    { id: "inspector.controls", defaultArea: "Editor" }, { id: "properties", defaultArea: "Panel" },
    { id: "batch", defaultArea: "Panel" }, { id: "tree", defaultArea: "Panel" },
  ]));
  const gallery: CollectionSnapshot = {
    id: "gallery", label: "Records", state: "Ready", primaryId: "one",
    rows: [{ id: "one", title: long, depth: 0 }],
    gallery: {
      title: "", section: "", filterHint: "Find", detailsTitle: "Metadata",
      details: [["Source", long]], search: [], thumbnails: [],
    },
  };
  const task: CollectionSnapshot = { id: "task", label: `Choose ${long}`, state: "Empty", rows: [] };
  store.setCollections({ gallery, task, batch: { ...task, id: "batch" }, tree: { ...gallery, id: "tree", tree: true } });
  store.setPropertyPanels({
    gallery: [entry, name, value], task: [offset, entry, query], tree: [entry, query],
    properties: [section, entry, query, gain, note], batch: [section, entry, query, gain, note],
  });
  function action(id: string, title: string, ...surfaces: string[]) {
    store.addAction({ id, title, placements: surfaces.map((surface) => ({ surface, group: 0, order: 0 })) });
  }
  action("apply", "Apply changes", "collection.gallery.editor", "collection.gallery.editor.primary");
  action("cancel", "Cancel", "collection.gallery.editor");
  action("reload", "$(refresh) Reload", "collection.gallery.details", "property.properties.title.source", "property.batch.title.source");
  store.addAction({
    id: "reset", title: "Restore source and defaults",
    placements: [{ surface: "property.properties.title.source", group: 0, order: 0 }],
  }, undefined, () => ({ enabled: false }));
  action("choose", "Choose source", "collection.task.menu", "collection.batch.menu");
}

function near(label: string, actual: number, expected: number) {
  if (!(Math.abs(actual - expected) <= 1)) throw new Error(`${label}: expected ${expected}px ±1, got ${actual}px`);
}

function find(selector: string, root: ParentNode = document) {
  const node = root.querySelector<HTMLElement>(selector);
  if (!node) throw new Error(`Missing ${selector}`);
  return node;
}

function box(node: HTMLElement) {
  const rect = node.getBoundingClientRect();
  if (!rect.width || !rect.height || !node.checkVisibility({ visibilityProperty: true, opacityProperty: true })) {
    throw new Error(`Expected visible ${node.className}`);
  }
  return rect;
}

function hit(node: HTMLElement): [number, number] {
  const rect = box(node);
  const x = rect.left + rect.width / 2, y = rect.top + rect.height / 2;
  if (!node.contains(document.elementFromPoint(x, y))) throw new Error(`${node.className} unreachable at ${x},${y}`);
  return [x, y];
}

function field<K extends "select" | "textarea" | "input">(root: HTMLElement, tag: K, text: string) {
  for (const control of root.querySelectorAll(tag)) {
    const label = control.labels?.[0];
    if (label?.textContent === text) return { label, control };
  }
  throw new Error(`Missing ${tag} with associated label ${text} in ${root.className}`);
}

function noOverflow() {
  for (const node of document.querySelectorAll<HTMLElement>(
    ".workbench-view-content, .workbench-gallery, .workbench-gallery-details, .workbench-gallery-editor, " +
    ".workbench-property-panel, .workbench-property-row, .workbench-inspector-commands, .workbench-inspector-choice, " +
    ".workbench-inspector-slider, .workbench-property-readout dd, .workbench-property-readout dt, " +
    ".workbench-property-section .workbench-inspector-heading, .workbench-property-section h3, " +
    ".workbench-collection-task, .workbench-collection-inspector, .gui-folder-body",
  )) {
    if (node.scrollWidth > node.clientWidth + 1) {
      throw new Error(`${node.className}: ${node.scrollWidth}px wide in ${node.clientWidth}px`);
    }
  }
}

interface Edges {
  left: number;
  right: number;
}

// Scrollbars belong to the scrollport, not to the gutter or a nested field renderer.
function edges(panel: HTMLElement, gutter = 0): Edges {
  const start = box(panel).left + panel.clientLeft;
  return { left: start + gutter, right: start + panel.clientWidth - gutter };
}

function span(node: HTMLElement, column: Edges) {
  const rect = box(node);
  near(`${node.className} start`, rect.left, column.left);
  near(`${node.className} end`, rect.right, column.right);
  return rect;
}

function metric(name: string) {
  return Number.parseFloat(getComputedStyle(document.documentElement).getPropertyValue(name));
}

function stacked<K extends "select" | "textarea" | "input">(
  root: HTMLElement, column: Edges, tag: K, text: string, previous?: HTMLElement,
) {
  const { label, control } = field(root, tag, text);
  const rect = span(control, column), title = box(label);
  near(`${text} label start`, title.left, column.left);
  near(`${text} label gap`, rect.top - title.bottom, metric("--space-1"));
  if (previous) near(`${text} row gap`, title.top - box(previous).bottom, metric("--space-3"));
  if (tag === "textarea") {
    if (rect.height < 2 * metric("--size-row") - 1) throw new Error(`${text}: fewer than two rows`);
  } else near(`${text} target`, rect.height, metric("--size-input"));
  return control;
}

function checkSlider(root: HTMLElement) {
  const { label, control } = field(root, "input", "Gain");
  const number = find('input[aria-label="Gain value"]', root);
  const range = box(control), value = box(number), caption = box(label);
  const pair = box(control.closest<HTMLElement>(".workbench-inspector-slider")!);
  const target = metric("--size-input"), gap = metric("--space-3");
  near("slider target", range.height, target);
  near("number target", value.height, target);
  near("range start", range.left, pair.left);
  if (range.top < caption.bottom && range.left < caption.right) throw new Error("Slider obscures label");
  if (pair.width >= 4 * target + gap) {
    near("slider gap", value.left - range.right, gap);
    near("number alignment", value.top, range.top);
    near("number end", value.right, pair.right);
    near("number width", value.width, 2 * target);
  } else {
    near("wrapped range end", range.right, pair.right);
    near("wrapped value", value.left, range.left);
    near("wrapped gap", value.top - range.bottom, metric("--space-2"));
  }
  return { control, number, caption, pair };
}

async function checkResponsiveForm(store: WorkbenchStore) {
  const histogram: PropertyField = {
    id: "sample", kind: "Vector", label: "Distribution", draft: "No sample", enabled: false,
  };
  const update = (value: { histogram: number[]; pending?: boolean }) =>
    store.setPropertyPanels({ task: [{ ...section, draft: "" }, entry, { ...histogram, value }, gain] });
  store.setCollections({});
  update({ histogram: [], pending: true });
  const ready = document.defaultView!.workbenchTextReady!;
  await ready();
  const root = find(".app-right-panel-area .workbench-inspector");
  const plot = () => find(".workbench-property-histogram", root);
  const target = metric("--size-input"), fieldGap = metric("--space-2");
  const rangeTop = () => box(field(root, "input", "Gain").control).top;
  const loading = rangeTop();
  near("pending plot height", box(plot()).height, 2 * target);
  update({ histogram: [0, 1, 3] });
  await ready();
  near("loaded plot height", box(find("svg", plot())).height, 2 * target);
  near("plot arrival must not move the slider", rangeTop(), loading);
  update({ histogram: [] });
  await ready();
  if (plot().textContent !== histogram.draft || plot().querySelector("svg")) {
    throw new Error("Unavailable plot lost its explanation or retained stale bars");
  }
  near("unavailable plot fits its message", box(plot()).height, metric("--line-badge"));
  near("unavailable plot releases its space", loading - rangeTop(), 2 * target - box(plot()).height);

  // Resize the same mounted inspector; the tab order and the focused edit must survive reflow.
  field(root, "select", "Entry").control.focus();
  await tabTo(field(root, "input", "Gain").control);
  await key("Enter");
  const number = find('input[aria-label="Gain value"]', root);
  const scrollport = root.closest<HTMLElement>(".workbench-view-content")!;
  for (const width of [220, 374]) {
    root.style.maxWidth = `${width}px`;
    await ready();
    near("resized form width", box(root).width, Math.min(width, scrollport.clientWidth));
    const { control, caption, pair } = checkSlider(root);
    const row = box(control.closest<HTMLElement>(".workbench-property-row")!);
    const column = Math.min(row.width * 0.4, 4 * target);
    near("slider caption start", caption.left, row.left);
    near("slider pair end", pair.right, row.right);
    if (row.width - column - fieldGap < 4 * target + metric("--space-3")) {
      near("compact slider start", pair.left, row.left);
      near("compact slider caption gap", pair.top - caption.bottom, fieldGap);
    } else {
      near("slider label track", pair.left - row.left, column + fieldGap);
      near("slider label center", caption.top + caption.height / 2, pair.top + pair.height / 2);
    }
    if (document.activeElement !== number) throw new Error("Slider number lost focus during reflow");
    number.scrollIntoView({ block: "nearest" });
    hit(number);
    hit(control);
    noOverflow();
  }
}

function checkVector(columns: 1 | 3) {
  const vector = find(".app-right-panel-area .workbench-property-controls--vector");
  const bounds = box(vector), gap = metric("--space-2");
  const pitch = (bounds.width + gap) / columns;
  for (const [index, axis] of ["X", "Y", "Z"].entries()) {
    const input = find(`input[aria-label="Offset ${axis}"]`, vector);
    const label = find(`label[for="${input.id}"]`, vector);
    const button = find(`button[aria-label="Key Offset ${axis}"]:enabled`, vector);
    const title = box(label), value = box(input), action = box(button);
    const start = bounds.left + index % columns * pitch;
    near(`${axis} label start`, title.left, start);
    near(`${axis} key end`, action.right, start + pitch - gap);
    const target = Math.max(metric("--size-row"), metric("--size-pointer-target"));
    near(`${axis} key width`, action.width, target);
    near(`${axis} key height`, action.height, target);
    near(`${axis} key center`, action.top + action.height / 2, value.top + value.height / 2);
    if (label.textContent !== axis || (columns === 1 ? title.right > value.left : title.bottom > value.top) ||
        value.right > action.left || input.scrollWidth > input.clientWidth + 1) {
      throw new Error(`${axis} label, value or key clipped or overlapping`);
    }
    hit(input);
    hit(button);
  }
}

async function checkPanels(store: WorkbenchStore) {
  const gutter = metric("--space-3"), target = metric("--size-input");
  const gui = find(".gui-controls");
  const column = edges(gui, metric("--space-4"));
  column.left += 2 * gutter;
  for (const depth of [2, 6]) {
    const { control, label } = field(gui, "input", `Level ${depth}`);
    near(`Level ${depth} label`, box(label).left, column.left);
    near(`Level ${depth} edit`, span(control, column).height, metric("--size-row"));
  }
  checkSlider(gui);
  const task = find(".app-right-panel-area .workbench-collection-task");
  const inline = edges(task, gutter);
  near("Task chooser", span(find("button[aria-haspopup]", task), inline).height, target);
  const select = stacked(task, inline, "select", "Entry");
  stacked(task, inline, "input", "Query", select);

  const panel = find(".workbench-panel-content");
  for (const id of ["properties", "batch", "tree"]) {
    store.revealView(id);
    await document.defaultView!.workbenchTextReady!();
    const embedded = id === "batch";
    const root = find(embedded ? ".workbench-collection-task" : ".workbench-inspector", panel);
    const bounds = edges(root, id === "properties" ? metric("--space-5") : gutter);
    if (embedded) span(find("button[aria-haspopup]", root), bounds);
    const heading = box(find("h3", root));
    near(`${id} heading`, heading.left, bounds.left);
    if (id === "properties") {
      const reset = find('button[aria-label="Restore source and defaults"]:disabled', root);
      if (getComputedStyle(reset).borderImageSource !== "none") {
        throw new Error("Disabled inspector action shows the painted corners of an enabled button");
      }
      const command = box(reset);
      if (heading.width < target || (command.left < heading.right && command.top < heading.bottom)) {
        throw new Error("Section actions obscured their heading");
      }
    }
    const choice = box(find("select", root));
    const text = box(find("input", root));
    const label = box(find(".workbench-property-label", root));
    near(`${id} label`, label.left, bounds.left);
    if (label.bottom <= choice.top) near(`${id} stacked choice`, choice.left, bounds.left);
    else if (label.right > choice.left) throw new Error(`${id}: label overlaps choice`);
    near(`${id} choice height`, choice.height, target);
    near(`${id} edit height`, text.height, target);
    near(`${id} choice end`, choice.right, bounds.right);
    near(`${id} edit end`, text.right, bounds.right);
    near(`${id} edit start`, text.left, id === "tree" ? bounds.left : choice.left);
    if (id !== "tree") {
      checkSlider(root);
      const readout = find("dd", root);
      if (readout.textContent !== note.draft || box(readout).height < 2 * metric("--line-tight") - 1) {
        throw new Error(`${id}: multiline property value was lost or clipped`);
      }
    }
    noOverflow();
  }
}

async function tabTo(node: HTMLElement, shift = false) {
  await key("Tab", { shift });
  if (document.activeElement !== node) throw new Error(`Tab missed ${node.ariaLabel ?? node.className}`);
}

function outline(node: HTMLElement) {
  const style = getComputedStyle(node);
  return style.outlineStyle === "none" || !Number.parseFloat(style.outlineWidth) || style.outlineColor === "rgba(0, 0, 0, 0)"
    ? "" : style.outline;
}

async function checkGallery(store: WorkbenchStore, events: string[], ordinary: boolean) {
  const gallery = find(".workbench-gallery");
  const outer = edges(gallery, metric("--space-3")), target = metric("--size-input");
  near("Gallery search", span(find('input[type="search"]', gallery), outer).height, target);
  const details = find(".workbench-gallery-details", gallery);
  span(details, outer);
  const column = edges(details);
  const heading = box(find("h3", details));
  near("Gallery heading", heading.left, column.left);
  const reload = find('button[aria-label="Reload"]', details);
  const icon = box(find(".workbench-icon", reload));
  const button = box(reload);
  near("Reload end", button.right, column.right);
  near("Reload caption gap", button.left - heading.right, metric("--space-2"));
  near("Reload caption alignment", button.top + button.height / 2, heading.top + heading.height / 2);
  for (const side of ["width", "height"] as const) {
    near(`Reload ${side}`, button[side], target);
    near(`Reload icon ${side}`, icon[side], metric("--size-icon-m"));
  }
  near("Reload icon horizontal center", icon.left + icon.width / 2, button.left + button.width / 2);
  near("Reload icon vertical center", icon.top + icon.height / 2, button.top + button.height / 2);

  const editor = find(".workbench-gallery-editor", details);
  const choice = stacked(editor, column, "select", "Entry");
  const first = stacked(editor, column, "textarea", "Key", choice);
  const last = stacked(editor, column, "textarea", "Value", first);
  near("Multiline target heights", box(first).height, box(last).height);
  if (choice.selectedOptions[0]?.label !== "Add metadata" || first.value !== name.draft || last.value !== value.draft) {
    throw new Error("Gallery lost its selected label, whitespace or multiline values");
  }
  const commands = find(".workbench-inspector-commands", editor);
  const apply = find('button[aria-label="Apply changes"]', commands);
  const cancel = find('button[aria-label="Cancel"]', commands);
  const a = box(apply), b = box(cancel);
  near("Actions after fields", span(commands, column).top - box(last).bottom, metric("--space-3"));
  near("Apply start", a.left, column.left);
  near("Apply height", a.height, target);
  near("Cancel height", b.height, target);
  if (b.top >= a.bottom) {
    near("Wrapped Cancel start", b.left, column.left);
    near("Wrapped action gap", b.top - a.bottom, metric("--space-2"));
  } else {
    near("Adjacent actions", b.top, a.top);
    near("Action separation", b.left - a.right, metric("--space-2"));
  }
  if (ordinary) {
    const style = document.createElement("span").style;
    for (const [node, role] of [[apply, "background"], [cancel, "secondaryBackground"]] as const) {
      style.backgroundColor = getComputedStyle(document.documentElement).getPropertyValue(`--vscode-button-${role}`);
      if (getComputedStyle(node).backgroundColor !== style.backgroundColor) throw new Error(`Expected button.${role} fill`);
    }
    if (getComputedStyle(apply).backgroundColor === getComputedStyle(cancel).backgroundColor) {
      throw new Error("Primary and secondary actions have identical fills");
    }
  }

  await click(...hit(reload));
  await tabTo(choice);
  const [, y] = hit(choice);
  if (document.elementFromPoint(box(choice).right - target / 2, y) !== choice) {
    throw new Error("Entry chevron intercepts the picker");
  }
  await key("End");
  await document.defaultView!.workbenchTextReady!();
  if (choice.selectedOptions[0]?.label !== long || store.propertyPanels().gallery[0].draft !== "existing") {
    throw new Error("Keyboard choice lost the long entry or did not update the panel");
  }
  span(choice, column);
  noOverflow();
  await tabTo(first);
  await key("End", { ctrl: true });
  await key("x");
  if (first.value !== name.draft + "x") throw new Error("Cannot edit multiline key");
  await key("Escape");
  await tabTo(last);
  await key("End", { ctrl: true });
  await key("y");
  await tabTo(apply);
  hit(apply);
  const fields = store.propertyPanels().gallery;
  if (first.value !== name.draft || fields[1].draft !== name.draft || fields[2].draft !== value.draft + "y") {
    throw new Error("Escape or blur changed the wrong value or flattened a multiline edit");
  }
  await tabTo(cancel);
  hit(cancel);
  await key("Enter");

  // Compare the same hovered button: a contrast border is not a keyboard ring.
  await mouse(...hit(apply));
  const resting = outline(apply);
  await click(...hit(apply));
  if (document.activeElement !== apply || outline(apply) !== resting) throw new Error("Pointer left a focus ring");
  await tabTo(cancel);
  await tabTo(apply, true);
  if (!outline(apply) || outline(apply) === resting) throw new Error("No distinct keyboard focus ring");
  await click(...hit(apply));
  if (outline(apply) !== resting) throw new Error("Clicking the focused command retained the keyboard ring");
  if (events.join() !== "reload,cancel,apply,apply") throw new Error(`Unexpected commands: ${events}`);
}

async function checkNarrowChooser(store: WorkbenchStore, ordinary: boolean, inset: boolean) {
  const title = `${long} · Synchronisation suspendue`;
  const { gallery } = store.collections();
  store.addAction({ id: "switch", title: "Switch", placements: [{ surface: "collection.gallery.menu", group: 0, order: 0 }] });
  store.addAction({
    id: "save", title: "$(save) Save project",
    placements: [{ surface: "collection.gallery.title", group: 0, order: 0 }],
  }, undefined, () => ({ enabled: false }));
  store.setCollections({ ...store.collections(), gallery: { ...gallery, gallery: { ...gallery.gallery!, title } } });
  const chooser = find(".workbench-gallery .workbench-collection-chooser");
  chooser.style.maxWidth = "calc(4lh + 2 * var(--space-3) + var(--size-input))";
  await document.defaultView!.workbenchTextReady!();
  const label = box(find("span:first-child", chooser));
  const status = box(find(".workbench-gallery-status", chooser));
  if (Math.min(label.width, status.width) < 1.25 * label.height || label.right > status.left ||
    status.right > box(chooser).right - metric("--size-input") || chooser.title !== title ||
    chooser.getAttribute("aria-label") !== title) {
    throw new Error("Narrow chooser obscures its name, state or full accessible title");
  }

  const save = find('.workbench-gallery .workbench-inspector-heading button[aria-label="Save project"]:disabled');
  const glyph = find(".workbench-symbol", save);
  box(glyph);
  const button = getComputedStyle(save);
  if (!ordinary) {
    if (button.opacity !== "1") throw new Error("Contrast mode faded the disabled gallery action");
    return;
  }
  const theme = getComputedStyle(document.documentElement);
  const expected = document.createElement("span").style;
  expected.color = theme.getPropertyValue(inset ? "--vscode-disabledForeground" : "--vscode-icon-foreground");
  // Masked symbols apply the toolbar fade to the glyph's ink, not the button's opacity.
  const fade = Number(getComputedStyle(glyph).getPropertyValue("--opacity-disabled"));
  if (button.color !== expected.color || fade !== (inset ? 1 : metric("--opacity-disabled")) ||
      (inset && button.opacity !== "1")) {
    throw new Error(`Disabled gallery action: expected ${expected.color}, got ${button.color} with fade ${fade}`);
  }
}

async function checkEmptyTimeline(store: WorkbenchStore, ordinary: boolean) {
  store.setViewKinds({ timeline: "custom" });
  store.addAction({ id: "sequence.add", title: "Add Sequence", placements: [] });
  store.replaceLayout(new ViewLayout([{ id: "timeline", defaultArea: "Panel", title: "Timeline" }]));
  await document.defaultView!.workbenchTextReady!();
  const content = find(".workbench-panel-content .workbench-view-content");
  const message = find('[role="status"]', content), action = find("button", content);
  const text = box(message), button = box(action);
  near("Timeline action alignment", button.top + button.height / 2, text.top + text.height / 2);
  if (button.left <= text.right) throw new Error("Timeline action overlaps its message");
  if (ordinary) {
    const style = document.createElement("span").style;
    style.backgroundColor = getComputedStyle(document.documentElement).getPropertyValue("--vscode-button-background");
    if (getComputedStyle(action).backgroundColor !== style.backgroundColor) throw new Error("Timeline lost its primary action");
  }

  content.style.maxWidth = `${Math.max(text.width, button.width) + 2 * metric("--space-4")}px`;
  await document.defaultView!.workbenchTextReady!();
  if (box(action).top < box(message).bottom || content.scrollWidth > content.clientWidth + 1) {
    throw new Error("Narrow Timeline should wrap its action below the message without horizontal scrolling");
  }
  hit(action);
}

async function exercise(sample: typeof cases[number], forced: boolean) {
  const { width, height, dpr, theme, density, zoom, text, inset } = sample;
  await viewport(width, height, dpr);
  await mouse(width - 1, height - 1);
  const events: string[] = [];
  let store!: WorkbenchStore;
  function Surface() {
    const viewer = useViewer();
    viewer.documentStore.applySnapshot(folders());
    store = viewer.workbenchStore;
    configure(store);
    store.onActionInvoke((id) => events.push(id));
    store.preferences.set("density", density);
    store.preferences.set("zoom", zoom);
    store.preferences.set("textSize", text);
    store.setInsetSidebars(inset);
    useWorkbenchAppearance(store);
    const renderView = createWorkbenchViewRenderer(store, true);
    const view = (id: string) => <WorkbenchViewContainer store={store} containerId={id} renderView={renderView} />;
    return (
      <AppShell
        zoom={zoom} leftPanelWidth="33%" rightPanelWidth="33%" sideBarSashPx={inset ? 6 : undefined}
        leftPanel={<Panel expanded title="Records">{view("gallery")}</Panel>}
        rightPanel={<Panel expanded title="Tasks">{view("task")}</Panel>}
        canvas={view("inspector.controls")}
        panelSize="30%" panel={<WorkbenchPanelArea store={store} renderView={renderView} />}
      />
    );
  }
  const dispose = render(() => (
    <ThemeProvider initialVSCodeTheme={JSON.stringify(VSCODE_BUILTIN_THEMES[theme])} persistAppearance={false}>
      <ViewerProvider messageSource="standalone"><Surface /></ViewerProvider>
    </ThemeProvider>
  ), document.getElementById("root")!);
  try {
    await document.defaultView!.workbenchTextReady!();
    checkVector(sample.axisColumns);
    if (sample.axisColumns === 3) {
      const group = find(".app-right-panel-area .workbench-property-controls--vector");
      const edit = find('input[aria-label="Offset X"]', group);
      edit.focus();
      group.style.maxWidth = `${box(group).width / 2}px`;
      await document.defaultView!.workbenchTextReady!();
      checkVector(1);
      group.style.removeProperty("max-width");
      await document.defaultView!.workbenchTextReady!();
      checkVector(3);
      if (document.activeElement !== edit) throw new Error("Vector reflow replaced the focused edit");
    }
    await checkPanels(store);
    const { control, label } = field(find(".gui-controls"), "input", long);
    const title = box(find(".workbench-property-label", label));
    const mark = box(control);
    if (!control.checked || !control.disabled || title.left - mark.right < metric("--space-3") - 1 ||
        title.height < 2 * metric("--line-tight") - 1 || title.right > box(label).right + 1) {
      throw new Error("Disabled checkbox lost its value or obscured its wrapping label");
    }
    if (forced && getComputedStyle(control).appearance === "none") throw new Error("Forced colors need a native checkbox");
    if (forced) {
      const tab = find('.app-workbench-panel-area .workbench-panel-tab[aria-selected="true"]');
      await click(...hit(tab));
      const marker = getComputedStyle(tab, "::after");
      if (outline(tab) || marker.content === "none" || marker.backgroundColor === "rgba(0, 0, 0, 0)") {
        throw new Error("Forced-color tabs need an active underline, not a second focus indicator");
      }
    }
    const ordinary = !forced && !theme.startsWith("highContrast");
    await checkGallery(store, events, ordinary);
    await checkNarrowChooser(store, ordinary, inset);
    await checkResponsiveForm(store);
    await checkEmptyTimeline(store, ordinary);
  } catch (error) {
    throw new Error(`${width}px ${density} ${zoom}× zoom ${text}× text ${theme} forced=${forced}: ${error}`, { cause: error });
  } finally {
    dispose();
  }
}

export async function checkFormGeometry() {
  const prior = [innerWidth, innerHeight, devicePixelRatio] as const;
  try {
    for (const sample of cases) await exercise(sample, false);
    await forcedColors(true);
    if (!matchMedia("(forced-colors: active)").matches) throw new Error("Forced colors not active");
    await exercise(cases[0], true);
  } finally {
    await forcedColors(undefined);
    await viewport(...prior);
  }
}
