import { strict as assert } from "node:assert";
import { type Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal } from "solid-js";
import { type PropertyField, type TableSnapshot } from "../../workbench/types.ts";
import { GuiRangeSlider } from "../../modules/inspector/GuiDataControls.tsx";
import { PropertyPanelView } from "../../modules/inspector/PropertyPanelView.tsx";
import { type ProjectedGuiNode } from "../../modules/scene/documentGuiProjection.ts";
import { JobsView } from "../../workbench/views/JobsView.tsx";
import { TableView } from "../../workbench/views/TableView.tsx";
import { WorkbenchQuickPick } from "../../workbench/components/WorkbenchQuickPick.tsx";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import { mount } from "../../workbench/views/workbenchViewsHarness.tsx";

Deno.test("PropertyPanelView separates summaries from unavailable and editable fields as selection changes", () => {
  const [field, setField] = createSignal<PropertyField>({
    id: "source", kind: "Text", label: "Source", draft: "First line\nSecond line", enabled: false,
  });
  const { host, cleanup } = mount(() => <PropertyPanelView fields={[field()]} />);
  try {
    assert.equal(host.querySelector("dt")?.textContent, "Source");
    assert.equal(host.querySelector("dd")?.textContent, field().draft);
    assert.equal(host.querySelector("input"), null);
    setField({ ...field(), draft: "" });
    assert.equal(host.querySelector("h3")?.textContent, "Source");
    setField({ ...field(), placeholder: "No selection" });
    assert.equal(host.querySelector<HTMLInputElement>("input")?.disabled, true);
    setField({ ...field(), enabled: true, draft: "New name" });
    const input = host.querySelector<HTMLInputElement>("input")!;
    assert.equal(input.disabled, false);
    assert.equal(input.value, "New name");
    setField({ ...field(), enabled: false, placeholder: undefined });
    assert.equal(host.querySelector("dd")?.textContent, "New name");
    assert.equal(host.querySelector("input"), null);
  } finally {
    cleanup();
  }
});

Deno.test("PropertyPanelView commits a vector edit once and preserves invalid drafts through the palette", async () => {
  const store = createWorkbenchStore();
  const picker = mount(() => <WorkbenchQuickPick store={store} />);
  const [value, setValue] = createSignal("1");
  const [selection, setSelection] = createSignal(["first"]);
  const edits: unknown[] = [];
  const keys: unknown[] = [];
  const { host, cleanup } = mount(() => (
    <PropertyPanelView
      selection={selection()}
      fields={[{
        id: "location", label: "Location", kind: "Vector", draft: "", min: -10, max: 10,
        components: [
          { suffix: "x", label: "X", draft: value(), key: "Animated" },
          { suffix: "y", label: "Y", draft: "0", key: "Keyed" },
        ],
      }]}
      onKey={(id, index) => keys.push([id, index])}
      onComponentChange={(id, index, next, draft) => {
        edits.push([id, index, next, draft]);
        setValue(draft);
      }}
    />
  ));
  try {
    const group = host.querySelector('[role="group"][aria-label="Location"]')!;
    const y = group.querySelector<HTMLInputElement>('input[aria-label="Location Y"]')!;
    assert.equal(group.querySelector(`label[for="${y.id}"]`)?.textContent, "Y");
    const key = group.querySelector<HTMLButtonElement>('button[aria-label="Key Location Y"]')!;
    assert.equal(key.getAttribute("aria-pressed"), "true");
    key.click();
    assert.deepEqual(keys, [["location", 1]]);
    const input = host.querySelector<HTMLInputElement>('[aria-label="Location X"]')!;
    const enter = (text: string) => {
      input.value = text;
      input.dispatchEvent(new Event("input", { bubbles: true }));
    };
    input.focus();
    setValue("2");
    assert.equal(input.value, "2");
    enter("-2");
    enter("-2.5");
    setSelection(["first"]);
    setValue("3");
    assert.equal(input.value, "-2.5");
    assert.deepEqual(edits, []);
    input.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    input.blur();
    assert.deepEqual(edits, [["location", 0, -2.5, "-2.5"]]);

    input.focus();
    enter("42");
    assert.equal(input.getAttribute("aria-invalid"), "true");
    const message = host.querySelector('[role="alert"]')!;
    assert.equal(message.id, input.getAttribute("aria-errormessage"));
    assert.match(message.textContent!, /-10.*10/);
    store.invokeAction("workbench.action.showCommands");
    assert.notEqual(document.activeElement, input);
    store.dismissQuickPick();
    assert.equal(document.activeElement, input);
    assert.equal(input.value, "42");
    assert.equal(input.getAttribute("aria-invalid"), "true");
    assert.equal(edits.length, 1);
    input.blur();
    assert.equal(host.querySelector('[role="alert"]'), null);
    assert.equal(input.value, "-2.5");
    input.focus();
    enter("6");
    input.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    assert.equal(input.value, "-2.5");
    enter("7");
    input.blur();
    assert.deepEqual(edits.at(-1), ["location", 0, 7, "7"]);
    input.focus();
    enter("8");
    store.invokeAction("workbench.action.showCommands");
    assert.deepEqual(edits.at(-1), ["location", 0, 8, "8"]);
    store.dismissQuickPick();
    enter("9");
    setSelection(["second"]);
    setValue("4");
    assert.equal(host.querySelector<HTMLInputElement>('[aria-label="Location X"]')!.value, "4");
    assert.equal(edits.length, 3);
  } finally {
    picker.cleanup();
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Read-only histograms discard stale samples and keep the text alternative", async () => {
  const [counts, setCounts] = createSignal([0, 2, 5]);
  const [high, setHigh] = createSignal(6);
  const { host, cleanup } = mount(() => (
    <PropertyPanelView
      fields={[{
        id: "sample", label: "Sample", kind: "Vector", enabled: false, min: 0, max: 10,
        draft: "Counts in 3 bins", value: { histogram: counts(), low: 1, high: high() },
      }]}
    />
  ));
  try {
    const plot = () => host.querySelector('[role="img"]');
    assert.equal(plot()?.getAttribute("aria-label"), "Sample: Counts in 3 bins");
    assert.equal(host.querySelectorAll(".workbench-property-histogram i").length, 2);
    setHigh(0);
    assert.ok(plot(), "An invalid window must not hide an otherwise valid sample");
    assert.equal(host.querySelector(".workbench-property-histogram i"), null);
    for (const invalid of [[], [0, 0, 0], [1, -1], [2, NaN], [Infinity]]) {
      setCounts(invalid);
      assert.equal(plot(), null);
      assert.ok(host.textContent?.includes("Counts in 3 bins"));
    }
    setCounts([1, 0, 2]);
    assert.ok(plot());
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("PropertyPanelView preserves alpha when picking a color and keys non-numeric fields", () => {
  const changes: unknown[] = [];
  const { host, cleanup } = mount(() => (
    <PropertyPanelView
      fields={[
        { id: "tint", label: "Tint", kind: "Color", draft: "#ABCDEF80" },
        { id: "name", label: "Name", kind: "Text", draft: "Cube", key: "Unkeyed" },
        { id: "mode", label: "Mode", kind: "Choice", draft: "solid", key: "Keyed", enabled: false },
      ]}
      onFieldChange={(id, value) => changes.push([id, value])}
      onKey={(id) => changes.push(["key", id])}
    />
  ));
  try {
    const picker = host.querySelector<HTMLInputElement>('input[type="color"]')!;
    picker.value = "#225588";
    picker.dispatchEvent(new Event("change", { bubbles: true }));
    host.querySelector<HTMLButtonElement>('[aria-label="Key Name"]')!.click();
    const key = host.querySelector<HTMLButtonElement>('[aria-label="Key Mode"]')!;
    assert.equal(key.getAttribute("aria-pressed"), "true");
    assert.equal(key.disabled, true);
    assert.deepEqual(changes, [["tint", "#22558880"], ["key", "name"]]);
  } finally {
    cleanup();
  }
});

Deno.test("PropertyPanelView isolates focused drafts, shows scalar key buttons, and marks mixed checkboxes indeterminate", () => {
  const [fields, setFields] = createSignal<PropertyField[]>([
    { id: "name", label: "Name", kind: "Text", draft: "Alpha", enabled: true },
    { id: "count", label: "Count", kind: "Integer", draft: "5", key: "Keyed", enabled: true },
    { id: "scale", label: "Scale", kind: "Real", draft: "1.5", key: "Animated", enabled: true },
    { id: "flag", label: "Visible", kind: "Boolean", draft: "", placeholder: "Mixed", enabled: true },
  ]);
  const { host, cleanup } = mount(() => <PropertyPanelView fields={fields()} />);
  try {
    const nameInput = host.querySelector<HTMLInputElement>('input[aria-label="Name"]')!;
    nameInput.focus();
    nameInput.dispatchEvent(new FocusEvent("focus"));
    nameInput.value = "Editing";
    nameInput.dispatchEvent(new Event("input", { bubbles: true }));
    setFields((prev) => [{ ...prev[0], draft: "Remote" }, ...prev.slice(1)]);
    assert.equal(nameInput.value, "Editing");
    nameInput.dispatchEvent(new FocusEvent("blur"));
    assert.equal(nameInput.value, "Remote");

    assert.ok(host.querySelector('button[aria-label="Key Count"]'));
    assert.ok(host.querySelector('button[aria-label="Key Scale"]'));
    const checkbox = host.querySelector<HTMLInputElement>('input[aria-label="Visible"]')!;
    assert.equal(checkbox.indeterminate, true);
  } finally {
    cleanup();
  }
});

Deno.test("GuiRangeSlider promotes Minimum thumb when both reach upper bound and JobsView/TableView preserve DOM nodes", () => {
  const rangeNode: ProjectedGuiNode = {
    id: "range",
    type: "gui_range_slider",
    label: "Window",
    hint: "",
    order: 0,
    visible: true,
    disabled: false,
    properties: {
      bounds_min: 0,
      bounds_max: 100,
      range: { $type: "vec3", value: [100, 100, 1] },
    },
    children: [],
  };
  const r = mount(() => (
    <GuiRangeSlider node={rangeNode} blobCache={null} commit={() => {}} />
  ));
  try {
    const minInput = r.host.querySelector<HTMLInputElement>('input[aria-label="Minimum"]')!;
    assert.equal(minInput.classList.contains("gui-range-top"), true);
  } finally {
    r.cleanup();
  }

  const [jobs, setJobs] = createSignal({
    viewId: "jobs",
    revision: 1,
    entries: [{
      id: "j1",
      label: "Analyze",
      phase: "Running",
      error: "",
      fraction: 0.25,
      running: true,
      finished: false,
      cancelled: false,
      cancellable: true,
    }],
  });
  const j = mount(() => <JobsView snapshot={jobs()} sendJobCommand={() => {}} />);
  try {
    const firstLi = j.host.querySelector("li.wb-job")!;
    setJobs({
      viewId: "jobs",
      revision: 2,
      entries: [{ ...jobs().entries[0], fraction: 0.5 }],
    });
    assert.equal(j.host.querySelector("li.wb-job"), firstLi);
  } finally {
    j.cleanup();
  }

  const baseTable: TableSnapshot = {
    viewId: "t",
    revision: 1,
    totalRows: 1,
    totalUnfiltered: 1,
    columns: [{ id: "c", label: "Col", sortable: true, numeric: false, widthDp: 80 }],
    rows: [{ id: "r1", cells: [{ text: "One" }], selected: false, badge: "" }],
    primaryId: "",
    anchorId: "",
    selectedIds: [],
    query: { offset: 0, limit: 10, sortColumn: "", ascending: true, filterText: "" },
  };
  const [tbl, setTbl] = createSignal(baseTable);
  const t = mount(() => <TableView snapshot={tbl()} interactTable={() => {}} />);
  try {
    const firstRow = t.host.querySelector(".wb-table-row")!;
    setTbl({
      ...baseTable,
      revision: 2,
      rows: [{ ...baseTable.rows[0], selected: true }],
    });
    assert.equal(t.host.querySelector(".wb-table-row"), firstRow);
  } finally {
    t.cleanup();
  }
});
