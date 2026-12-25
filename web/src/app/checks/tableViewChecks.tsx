import { strict as assert } from "node:assert";
import { createSignal } from "solid-js";
import { createWorkbenchViewRenderer } from "../renderWorkbenchView.tsx";
import { createDocumentStore } from "../../protocol/documentStore.ts";
import { createLayer1BridgeState, createLayer1Sender, createLayer1ViewInteractions } from "../../protocol/layer1Handler.ts";
import { type TableInteraction, type TableSnapshot } from "../../workbench/types.ts";
import { TableView } from "../../workbench/views/TableView.tsx";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import { applyUiConfigToRuntime } from "../../protocol/config/uiConfigLoader.ts";
import { parseUiConfig } from "../../protocol/config/uiConfigSchema.ts";
import { mount, tablePage, tableViewport, waitFor } from "../../workbench/views/workbenchViewsHarness.tsx";

Deno.test("TableView renders a scroll window, sorts, filters and emits selection modifiers", () => {
  const snapshot = tablePage(0, 1);
  const [current, setCurrent] = createSignal(snapshot);
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView
      snapshot={current()}
      interactTable={(value) => events.push(value)}
    />
  ));
  try {
    const viewport = tableViewport(host);
    const heading = host.querySelector<HTMLElement>(".wb-table-header")!;
    const rows = host.querySelectorAll(".wb-table-row");
    assert.equal(rows.length, 6);
    assert.equal(rows[0].getAttribute("aria-selected"), "true");
    rows[0].dispatchEvent(
      new MouseEvent("click", { bubbles: true, ctrlKey: true, shiftKey: true }),
    );
    assert.deepEqual(events.at(-1), {
      viewId: "records",
      rowId: "0",
      ctrl: true,
      shift: true,
    });
    viewport.dispatchEvent(
      new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }),
    );
    assert.equal(events.at(-1)?.rowId, "1");
    const button = heading.querySelector("button")!;
    button.click();
    assert.equal(events.at(-1)?.query?.sortColumn, "name");
    button.click();
    const sorted = { ...snapshot.query, sortColumn: "name", ascending: false };
    assert.deepEqual(events.at(-1)?.query, sorted);
    viewport.scrollTop = 24 * 200;
    viewport.dispatchEvent(new Event("scroll"));
    assert.deepEqual(events.at(-1)?.query, sorted);
    const filter = host.querySelector("input")!;
    filter.value = "test";
    filter.dispatchEvent(new Event("input", { bubbles: true }));
    assert.deepEqual(events.at(-1)?.query, { ...sorted, filterText: "test" });
    filter.value = "test more";
    filter.dispatchEvent(new Event("input", { bubbles: true }));
    setCurrent({ ...snapshot, revision: 2, query: { ...sorted, filterText: "test" } });
    assert.equal(filter.value, "test more");
    button.focus();
    setCurrent({ ...snapshot, revision: 3, columns: [{ ...snapshot.columns[0], label: "Updated" }],
      query: { ...sorted, filterText: "test more" } });
    assert.equal(heading.querySelector("button"), button);
    assert.equal(document.activeElement, button);
    viewport.scrollTop = 24 * 200;
    viewport.dispatchEvent(new Event("scroll"));
    assert.equal(host.querySelectorAll(".wb-table-row").length, 0);
    assert.ok((events.at(-1)?.query?.offset ?? 0) > 100);
  } finally {
    cleanup();
  }
});

Deno.test("TableView follows a published primary, then clears a filtered page without losing sort", () => {
  const page = tablePage(0, 1);
  const [current, setCurrent] = createSignal(page);
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView snapshot={current()} interactTable={(event) => events.push(event)} />
  ));
  try {
    const viewport = tableViewport(host);
    const status = host.querySelector('[role="status"]')!;
    assert.equal(status.textContent, "1000 rows · Loaded 1–100 · 1 selected overall");
    viewport.focus();
    viewport.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }));
    assert.equal(events.at(-1)?.rowId, "1");
    setCurrent({
      ...page,
      revision: 2,
      selectedIds: ["3"],
      primaryId: "3",
      rows: page.rows.map((row) => ({ ...row, selected: row.id === "3" })),
    });
    const selected = host.querySelector('[role="row"][aria-selected="true"]')!;
    assert.equal(viewport.getAttribute("aria-activedescendant"), selected.id);
    viewport.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }));
    assert.equal(events.at(-1)?.rowId, "4");
    const query = { ...page.query, filterText: "Record 3", sortColumn: "name", ascending: false };
    setCurrent({ ...current(), query, revision: 3, totalRows: 1, rows: [current().rows[3]] });
    assert.equal(status.textContent, "1 of 1000 rows · 1 selected overall");
    host.querySelector<HTMLButtonElement>('[aria-label="Clear filter"]')!.click();
    assert.equal(document.activeElement, host.querySelector("input"));
    assert.deepEqual(events.at(-1)?.query, { ...query, filterText: "" });
  } finally {
    cleanup();
  }
});

Deno.test("TableView announces keyboard resizing and follows column IDs across updates", () => {
  const page = tablePage(0, 1);
  const name = page.columns[0];
  const value = { ...name, id: "value", label: "Value", numeric: true, sortable: false };
  const [current, setCurrent] = createSignal<TableSnapshot>({ ...page, columns: [name, value] });
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView snapshot={current()} interactTable={(event) => events.push(event)} />
  ));
  try {
    const viewport = tableViewport(host);
    const [first, second] = host.querySelectorAll<HTMLButtonElement>('[role="columnheader"] button');
    const status = host.querySelector('.wb-table-count[role="status"][aria-live="polite"]')!;
    const announcement = host.querySelector('.workbench-activity-announcement[aria-live="polite"]')!;
    const sizes = () => viewport.style.getPropertyValue("--wb-table-columns").match(/\d+px/g);
    const press = (key: string, shiftKey = false) => {
      const event = new KeyboardEvent("keydown", { key, shiftKey, bubbles: true, cancelable: true });
      document.activeElement!.dispatchEvent(event);
      assert.equal(event.defaultPrevented, true);
    };
    first.focus();
    press("ArrowRight");
    assert.deepEqual(sizes(), ["128px", "120px"]);
    assert.match(first.title, /Name column width: 128 pixels/);
    assert.equal(announcement.textContent, "Name column width: 128 pixels");
    assert.equal(status.textContent, "1000 rows · Loaded 1–100 · 1 selected overall");
    assert.doesNotMatch(host.querySelector(".wb-table-toolbar")!.textContent!, /pixels|resize/);
    assert.equal(document.activeElement, first);
    second.focus();
    press("ArrowLeft", true);
    assert.equal(announcement.textContent, "Value column width: 119 pixels");
    const updated = {
      ...page,
      revision: 2,
      columns: [{ ...value, label: "Total" }, { ...name, widthDp: 160 }],
      rows: page.rows.map((row) => ({ ...row, cells: [{ text: "42" }, ...row.cells] })),
    };
    setCurrent(updated);
    assert.equal(host.querySelector('[role="columnheader"] button'), second);
    assert.equal(document.activeElement, second);
    assert.deepEqual(sizes(), ["119px", "128px"]);
    assert.equal(announcement.textContent, "Total column width: 119 pixels");
    press("ArrowRight");
    assert.deepEqual(sizes(), ["127px", "128px"]);
    first.focus();
    press("Home");
    assert.deepEqual(sizes(), ["127px", "160px"]);
    assert.equal(announcement.textContent, "Name column width: 160 pixels");
    assert.equal(status.textContent, "1000 rows · Loaded 1–100 · 1 selected overall");
    assert.equal(events.length, 0);
    setCurrent({ ...updated, viewId: "another-table", revision: 1 });
    assert.deepEqual(sizes(), ["120px", "160px"]);
    first.click();
    assert.equal(events.at(-1)?.query?.sortColumn, "name");
  } finally {
    cleanup();
  }
});

Deno.test("TableView reaches a clipped measurement by keyboard and buttons without moving the row window", () => {
  const snapshot = tablePage(0, 1);
  const name = snapshot.columns[0];
  snapshot.columns.push(
    { ...name, id: "description", label: "Description", widthDp: 380 },
    { ...name, id: "area", label: "Area", numeric: true, widthDp: 100 },
  );
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView snapshot={snapshot} interactTable={(event) => events.push(event)} />
  ));
  try {
    const viewport = tableViewport(host);
    const headers = host.querySelectorAll<HTMLElement>('[role="columnheader"]');
    let offset = 0;
    headers.forEach((cell, i) => {
      Object.defineProperty(cell, "offsetLeft", { value: offset });
      Object.defineProperty(cell, "offsetWidth", { value: snapshot.columns[i].widthDp });
      offset += snapshot.columns[i].widthDp;
    });
    let width = 180;
    Object.defineProperty(viewport, "clientWidth", { get: () => width });
    Object.defineProperty(viewport, "scrollWidth", { value: offset });
    viewport.scrollTop = 24 * 7;
    viewport.dispatchEvent(new Event("scroll"));
    const previous = host.querySelector<HTMLButtonElement>('[aria-label="Show previous columns"]')!;
    const next = host.querySelector<HTMLButtonElement>('[aria-label="Show next columns"]')!;
    assert.ok(previous.disabled && !next.disabled);
    next.click();
    assert.equal(document.activeElement, viewport);
    assert.ok(viewport.scrollLeft > 0 && !previous.disabled);
    viewport.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowRight", ctrlKey: true, bubbles: true }));
    assert.equal(viewport.scrollLeft, offset - width);
    assert.ok(next.disabled);
    viewport.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true }));
    assert.ok(viewport.scrollLeft < offset - width);
    viewport.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", ctrlKey: true, bubbles: true }));
    assert.equal(viewport.scrollLeft, 0);
    const first = headers[0].querySelector("button")!;
    first.focus();
    first.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowRight", ctrlKey: true, bubbles: true }));
    assert.equal(document.activeElement, headers[2].querySelector("button"));
    assert.equal(viewport.scrollLeft, offset - width);
    assert.equal(viewport.scrollTop, 24 * 7);
    assert.deepEqual(events, []);
    width = offset;
    viewport.scrollLeft = 0;
    viewport.dispatchEvent(new Event("scroll"));
    assert.equal(host.querySelector('[aria-label="Show next columns"]'), null);
  } finally {
    cleanup();
  }
});

Deno.test("TableView distinguishes an empty source from an empty filter and routes the host action in scope", async () => {
  const store = createWorkbenchStore();
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, () => true);
  const { config, error } = parseUiConfig({
    schemaVersion: 1,
    contributions: { actions: [{ id: "create", title: "Create record" }] },
    views: {
      results: {
        kind: "table", tableBinding: "records",
        collection: {
          id: "results", label: "Current sample", scope: "sample-1", message: "No records for this sample.",
          emptyAction: { id: "create", label: "Add record" },
        },
      },
    },
  });
  assert.ok(config, error);
  applyUiConfigToRuntime({
    config, workbenchStore: store, onAction: sender.invokeAction,
    setServerDefaultVSCodeTheme() {}, setColorCustomizations() {},
  });
  const empty = {
    ...tablePage(0, 1), totalRows: 0, totalUnfiltered: 0, rows: [], selectedIds: [], primaryId: "", anchorId: "",
  };
  store.setTables({ records: empty });
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => renderView("results"));
  try {
    const grid = await waitFor(() => host.querySelector<HTMLElement>('[role="grid"]'), "grid");
    assert.equal(grid.getAttribute("aria-label"), "Current sample");
    assert.equal(grid.getAttribute("aria-rowcount"), "0");
    assert.equal(grid.tabIndex, 0);
    assert.equal(host.querySelector(".wb-table-toolbar, [role=columnheader], [role=gridcell]"), null);
    assert.equal(host.querySelector(".wb-table-empty [role=status]")?.id, grid.getAttribute("aria-describedby"));
    assert.equal(host.querySelector(".wb-table-empty [role=status]")?.textContent, "No records for this sample.");
    host.querySelector<HTMLButtonElement>(".wb-table-empty button")!.click();
    assert.deepEqual(sent.pop(), {
      type: "WorkbenchActionInvokeMessage", id: "create", context: { view: "results", scope: "sample-1", item: undefined },
    });
    const query = { ...empty.query, filterText: "unmatched" };
    store.setTables({ records: { ...empty, revision: 2, totalUnfiltered: 5, query } });
    assert.equal(host.querySelector(".wb-table-count")?.textContent, "0 of 5 rows · Current sample");
    assert.match(host.querySelector(".wb-table-empty")!.textContent!, /Clear the filter/);
    assert.equal(host.querySelector(".wb-table-empty button"), null);
    host.querySelector<HTMLButtonElement>('[aria-label="Clear filter"]')!.click();
    assert.equal(host.querySelector(".wb-table-empty")?.textContent, "Loading rows…");
    assert.ok(document.activeElement === host.querySelector("input"), "clear keeps focus in the pending filter");
    store.setTables({ records: { ...empty, revision: 3 } });
    assert.ok(document.activeElement === grid, "the grid takes focus when the cleared filter disappears");
    assert.equal(host.querySelector(".wb-table-empty button")?.textContent, "Add record");
  } finally {
    cleanup();
  }
});

Deno.test("Table actions follow the displayed primary and scope, not a companion selection or replacement target", () => {
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const store = createWorkbenchStore({ onActionInvoke: sender.invokeAction });
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const [connected, setConnected] = createSignal(true);
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, connected);
  store.setViewKinds({ report: "table" });
  store.setViewBindings({ report: "records" });
  const companion = {
    id: "report", label: "Archive", state: "Ready" as const, scope: "sample:1",
    primaryId: "elsewhere", message: "Selected entry seven", rows: [],
  };
  store.setCollections({ report: companion });
  const page = tablePage(0, 1);
  page.primaryId = page.anchorId = page.rows[0].id = "entry:7";
  page.selectedIds = [page.primaryId];
  store.setTables({ records: page });
  for (const [order, id] of ["Current", "Archive"].entries()) {
    store.addAction({ id, title: id, placements: [{ surface: "table.report.sources", group: 0, order }] });
  }
  store.addAction({
    id: "inspect", title: "Inspect", placements: [{ surface: "table.report.actions", group: 0, order: 0 }],
  }, undefined, ({ item }) => ({ enabled: item?.startsWith("entry:") }));
  store.addAction({ id: "add", title: "Add", placements: [] });
  store.setRemoteActionStatuses({ Archive: { checked: true } });
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => renderView("report"));
  const command = () => host.querySelector<HTMLButtonElement>('.wb-table-actions [aria-label="Inspect"]');
  const current = () => host.querySelector<HTMLButtonElement>('.wb-table-actions [aria-label="Current"]')!;
  try {
    assert.deepEqual(
      [...host.querySelectorAll(".wb-table-actions button")].map((b) => [b.textContent, b.getAttribute("aria-pressed")]),
      [["Current", "false"], ["Archive", "true"], ["Inspect", null]],
    );
    assert.equal(host.querySelector(".wb-table-summary")?.textContent, companion.message);
    assert.match(host.querySelector(".wb-table-count")!.textContent!, /selected overall · Archive$/);
    const pane = host.querySelector<HTMLElement>(".wb-table")!;
    Object.defineProperty(pane, "clientHeight", { value: 224 });
    Object.defineProperty(pane, "scrollHeight", { value: 250 });
    host.querySelector<HTMLElement>(".wb-table-row")!.click();
    assert.equal(pane.scrollTop, 26, "a short dock reveals the row window on selection");
    assert.deepEqual(sent.pop(), {
      type: "WorkbenchTableInteractionMessage", viewId: "records", scope: "sample:1",
      rowId: "entry:7", ctrl: false, shift: false,
    });
    store.openQuickAccess(">");
    assert.equal(store.quickPick()!.prompt.items.some(({ id }) => id === "inspect" || id === "Archive"), false);
    store.dismissQuickPick();
    const first = command()!;
    first.focus();
    store.setTables({ records: { ...page, revision: 2 } });
    assert.equal(document.activeElement, first);
    first.click();
    assert.deepEqual(sent.pop(), {
      type: "WorkbenchActionInvokeMessage", id: "inspect",
      context: { view: "report", scope: "sample:1", item: "entry:7" },
    });
    const next = { ...companion, primaryId: "entry:8", message: "Selected entry eight" };
    store.setCollections({ report: next });
    assert.ok(first.disabled);
    assert.equal(host.querySelector(".wb-table-summary"), null);
    first.click();
    store.setTables({ records: {
      ...page, revision: 3, primaryId: next.primaryId, anchorId: next.primaryId, selectedIds: [next.primaryId],
      rows: [{ ...page.rows[0], id: next.primaryId }, ...page.rows.slice(1)],
    } });
    first.click();
    assert.equal(host.querySelector(".wb-table-summary")?.textContent, next.message);
    assert.deepEqual(sent, []);
    command()!.click();
    assert.deepEqual(sent.pop(), {
      type: "WorkbenchActionInvokeMessage", id: "inspect",
      context: { view: "report", scope: "sample:1", item: "entry:8" },
    });
    store.setRemoteActionStatuses({ inspect: { enabled: false, disabledReason: "Locked" } });
    assert.ok(command()!.disabled);
    assert.equal(command()!.getAttribute("aria-description"), "Locked");
    command()!.click();
    setConnected(false);
    assert.ok(current().disabled);
    current().click();
    setConnected(true);
    const previous = current();
    previous.focus();
    store.setCollections({ report: {
      ...companion, scope: "sample:2", state: "Empty", message: "No entries.",
      emptyAction: { id: "add", label: "Add one", enabled: true },
    } });
    assert.equal(document.activeElement, previous);
    assert.equal(previous.getAttribute("aria-disabled"), "true");
    previous.click();
    store.setRemoteActionStatuses({ Current: { checked: true }, inspect: { visible: false } });
    store.setTables({ records: {
      ...page, revision: 4, rows: [], totalRows: 0, totalUnfiltered: 0, selectedIds: [], primaryId: "", anchorId: "",
    } });
    previous.click();
    assert.deepEqual(sent, []);
    assert.equal(document.activeElement, current(), "switching sources keeps focus on the same choice");
    assert.equal(command(), null);
    assert.equal(host.querySelector(".wb-table-summary, .wb-table-empty button"), null);
    assert.equal(host.querySelector(".wb-table-empty")?.textContent, "No entries.");
    assert.ok(host.querySelector("input") && host.querySelector("[role=columnheader]"));
    host.querySelector<HTMLButtonElement>('.wb-table-actions [aria-label="Archive"]')!.click();
    assert.deepEqual(sent.pop(), {
      type: "WorkbenchActionInvokeMessage", id: "Archive",
      context: { view: "report", scope: "sample:2", item: "" },
    });
    store.setRemoteActionStatuses({
      Current: { visible: false }, Archive: { visible: false }, inspect: { visible: false },
    });
    assert.equal(host.querySelector(".wb-table-actions, .wb-table-toolbar, [role=columnheader]"), null);
    assert.equal(host.querySelector(".wb-table-empty button")?.textContent, "Add one");
  } finally {
    cleanup();
  }
});

Deno.test("TableView protects composition and drops pending navigation, pan and drafts across sources", () => {
  const original = tablePage(0, 1);
  const [page, setPage] = createSignal(original);
  const [scope, setScope] = createSignal("sample:1");
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView snapshot={page()} scope={scope()} interactTable={(event) => events.push(event)} />
  ));
  const key = (target: HTMLElement, key: string, isComposing = false) =>
    target.dispatchEvent(new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, isComposing }));
  const type = (input: HTMLInputElement, value: string) => {
    input.value = value;
    input.dispatchEvent(new Event("input", { bubbles: true }));
  };
  try {
    const grid = tableViewport(host);
    Object.defineProperty(grid, "clientWidth", { value: 80 });
    Object.defineProperty(grid, "scrollWidth", { value: 360 });
    grid.dispatchEvent(new Event("scroll"));
    key(grid, "ArrowRight");
    assert.ok(grid.scrollLeft > 0);
    assert.equal(events.length, 0);
    key(grid, "End");
    const fetch = events.shift()!;
    assert.equal(fetch.scope, "sample:1");
    assert.ok(fetch.query!.offset! > 900);
    const second = tablePage(900, 2);
    second.columns = [{ ...original.columns[0], id: "value", label: "Value" }];
    setPage(second);
    assert.equal(grid.scrollLeft, 0);
    assert.equal(grid.scrollTop, 900 * 24);
    assert.equal(events.length, 0, "the replacement page must not fulfill the old End selection");
    const filter = host.querySelector("input")!;
    filter.focus();
    type(filter, "a");
    assert.deepEqual(events.shift(), { viewId: "records", scope: "sample:1", query: { ...second.query, offset: 0, filterText: "a" } });
    filter.dispatchEvent(new Event("compositionstart", { bubbles: true }));
    type(filter, "aβ");
    assert.ok(key(filter, "Escape", true));
    assert.ok(key(filter, "ArrowLeft"));
    setPage({ ...second, revision: 3, query: { ...second.query, filterText: "a" } });
    assert.equal(document.activeElement, filter);
    assert.equal(filter.value, "aβ");
    assert.equal(events.length, 0);
    filter.dispatchEvent(new Event("compositionend", { bubbles: true }));
    assert.equal(events.shift()?.query?.filterText, "aβ");
    type(filter, "aβc");
    assert.equal(events.shift()?.query?.filterText, "aβc");
    setPage({ ...second, revision: 4, query: { ...second.query, filterText: "aβ" } });
    assert.equal(filter.value, "aβc");
    setScope("sample:2");
    assert.ok(filter.readOnly);
    host.querySelector<HTMLButtonElement>(".wb-table-sort")!.click();
    type(filter, "obsolete");
    grid.scrollTop = 24 * 240;
    grid.dispatchEvent(new Event("scroll"));
    setPage({ ...second, revision: 4 });
    assert.ok(filter.readOnly);
    const restored = { ...original, revision: 5, query: { ...original.query, filterText: "stored", sortColumn: "name" } };
    setPage(restored);
    type(filter, "late input");
    assert.equal(host.querySelector("input")?.value, "stored");
    assert.equal(grid.scrollTop, 0);
    assert.equal(host.querySelector("[role=columnheader]")?.getAttribute("aria-sort"), "ascending");
    assert.equal(events.length, 0);
    host.querySelector<HTMLElement>(".wb-table-row")!.click();
    assert.deepEqual(events.shift(), { viewId: "records", scope: "sample:2", rowId: "0", ctrl: false, shift: false });
    host.querySelector<HTMLButtonElement>(".wb-table-sort")!.click();
    assert.deepEqual(events.shift(), { viewId: "records", scope: "sample:2", query: { ...restored.query, ascending: false } });
    setPage({ ...second, revision: 6 });
    assert.equal(host.querySelector("input")?.value, "");
    assert.equal(host.querySelector("[role=columnheader]")?.getAttribute("aria-sort"), null);
    assert.deepEqual(events, []);
  } finally {
    cleanup();
  }
});

Deno.test("TableView restores the measured window and keyboard controls after host guidance", () => {
  const page = tablePage(0, 1);
  const empty = { ...page, totalRows: 0, totalUnfiltered: 0, rows: [], selectedIds: [], primaryId: "", anchorId: "" };
  const [current, setCurrent] = createSignal<TableSnapshot>(empty);
  const [state, setState] = createSignal<"Empty" | "Loading" | "Error">("Empty");
  const [enabled, setEnabled] = createSignal(true);
  const events: TableInteraction[] = [];
  const actions: string[] = [];
  const { host, cleanup } = mount(() => (
    <TableView
      snapshot={current()}
      emptyState={state()}
      emptyMessage={state() === "Error" ? "Failed to load." : state() === "Loading" ? "Reading…" : "No records."}
      emptyAction={{ id: "create", label: "Create", enabled: enabled(), disabledReason: enabled() ? undefined : "Locked" }}
      onAction={(id) => actions.push(id)}
      interactTable={(event) => events.push(event)}
    />
  ));
  try {
    const grid = tableViewport(host);
    Object.defineProperty(grid, "clientWidth", { value: 80 });
    Object.defineProperty(grid, "scrollWidth", { value: 120 });
    const action = host.querySelector<HTMLButtonElement>(".wb-table-empty button")!;
    action.focus();
    setEnabled(false);
    assert.ok(document.activeElement === grid, "disabling the focused action returns focus to the grid");
    assert.equal(action.disabled, true);
    assert.equal(action.title, "Locked");
    action.click();
    assert.deepEqual(actions, []);
    setEnabled(true);
    action.focus();
    setState("Loading");
    assert.ok(document.activeElement === grid, "hiding the action during loading returns focus to the grid");
    setEnabled(false);
    assert.equal(grid.getAttribute("aria-busy"), "true");
    assert.equal(host.querySelector(".wb-table-empty button"), null);
    assert.equal(host.querySelector(".wb-table-empty [role=status]")?.textContent, "Reading…");
    setState("Error");
    assert.equal(host.querySelector("[role=alert]")?.textContent, "Failed to load.");
    setEnabled(true);
    host.querySelector<HTMLButtonElement>(".wb-table-empty button")!.focus();
    setCurrent({ ...page, revision: 2 });
    assert.ok(document.activeElement === grid, "the first rows return focus from the empty action to the grid");
    assert.equal(grid.getAttribute("aria-describedby"), null);
    assert.equal(host.querySelectorAll(".wb-table-row").length, 6);
    assert.ok(host.querySelector('[aria-label="Show next columns"]'));
    grid.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }));
    assert.equal(events.pop()?.rowId, "1");
    const header = host.querySelector<HTMLButtonElement>('[role="columnheader"] button')!;
    header.focus();
    header.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowRight", bubbles: true }));
    assert.match(header.title, /128 pixels/);
    setState("Empty");
    setCurrent({ ...empty, revision: 3 });
    assert.ok(document.activeElement === grid, "removing the last row returns header focus to the grid");
    assert.equal(grid.hasAttribute("aria-keyshortcuts"), false);
    assert.equal(host.querySelector("input, [role=columnheader], .wb-table-pan"), null);
    assert.equal(grid.scrollLeft, 0);
    setCurrent({ ...page, revision: 4 });
    assert.match(host.querySelector<HTMLButtonElement>('[role="columnheader"] button')!.title, /128 pixels/);
    const filter = host.querySelector("input")!;
    filter.focus();
    filter.value = "new";
    filter.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(events.pop()?.query?.filterText, "new");
    setCurrent({ ...empty, revision: 5 });
    assert.ok(document.activeElement === filter, "pending text keeps focus when the source empties");
    assert.equal(filter.value, "new");
    assert.equal(host.querySelector(".wb-table-empty")?.textContent, "Loading rows…");
    setCurrent({ ...empty, revision: 6, query: { ...page.query, filterText: "new" } });
    assert.ok(document.activeElement === filter, "acknowledging the filter keeps focus in the input");
    host.querySelector<HTMLButtonElement>('[aria-label="Clear filter"]')!.click();
    assert.equal(events.pop()?.query?.filterText, "");
    assert.ok(document.activeElement === filter, "clear restores input focus until the next snapshot");
    setCurrent({ ...empty, revision: 7 });
    assert.ok(document.activeElement === grid, "clearing the final query returns focus to the guided grid");
    assert.equal(host.querySelector("input"), null);
  } finally {
    cleanup();
  }
});

Deno.test("TableView keeps query controls for an empty table without host guidance", () => {
  const page = tablePage(0, 1);
  const snapshot = { ...page, totalRows: 0, totalUnfiltered: 0, rows: [], selectedIds: [], primaryId: "", anchorId: "" };
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView snapshot={snapshot} label="Records" interactTable={(event) => events.push(event)} />
  ));
  try {
    assert.equal(host.querySelector(".wb-table-count")?.textContent, "0 rows · Records");
    assert.equal(host.querySelector(".wb-table-empty")?.textContent, "No results yet.");
    host.querySelector<HTMLButtonElement>('[role="columnheader"] button')!.click();
    assert.equal(events.pop()?.query?.sortColumn, "name");
    const filter = host.querySelector("input")!;
    filter.value = "next";
    filter.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(events.pop()?.query?.filterText, "next");
  } finally {
    cleanup();
  }
});

Deno.test("TableView reveals scoped restores and reopens but leaves ordinary selection broadcasts in place", () => {
  function selectedPage(offset: number, revision: number, index: number) {
    const page = tablePage(offset, revision);
    page.primaryId = page.anchorId = String(index);
    page.selectedIds = [page.primaryId];
    for (const row of page.rows) row.selected = row.id === page.primaryId;
    return page;
  }
  const [current, setCurrent] = createSignal(selectedPage(200, 1, 272));
  const [scope, setScope] = createSignal("initial");
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView
      snapshot={current()}
      scope={scope()}
      companionPrimaryId={current().primaryId}
      interactTable={(event) => events.push(event)}
    />
  ));
  try {
    const grid = tableViewport(host);
    const selected = () => grid.querySelector('[aria-selected="true"]')?.textContent;
    assert.equal(grid.scrollTop, 268 * 24);
    assert.equal(selected(), "Record 272");
    grid.scrollTop = 200 * 24;
    grid.dispatchEvent(new Event("scroll"));
    setCurrent(selectedPage(200, 2, 255));
    assert.equal(grid.scrollTop, 200 * 24);
    assert.equal(selected(), undefined);
    setScope("navigate");
    setCurrent(selectedPage(500, 3, 563));
    assert.equal(grid.scrollTop, 559 * 24);
    assert.equal(selected(), "Record 563");
    grid.scrollTop = 500 * 24;
    grid.dispatchEvent(new Event("scroll"));
    setScope("reopen");
    setCurrent(selectedPage(500, 4, 563));
    assert.equal(grid.scrollTop, 559 * 24);
    assert.equal(selected(), "Record 563");
    assert.deepEqual(events, [], "revealing the supplied row must not request the previous window");
  } finally {
    cleanup();
  }
});

Deno.test("TableView accepts an unscoped replacement page without losing in-flight local navigation", () => {
  const [current, setCurrent] = createSignal(tablePage(0, 1));
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView snapshot={current()} interactTable={(event) => events.push(event)} />
  ));
  try {
    const grid = tableViewport(host);
    const before = grid.querySelector<HTMLElement>(".wb-table-row")!;
    setCurrent(tablePage(400, 2));
    assert.equal(grid.scrollTop, 400 * 24);
    assert.equal(grid.querySelector(".wb-table-row")?.textContent, "Record 400");
    before.click();
    assert.deepEqual(events, [] as TableInteraction[], "a retired page cannot select old IDs or provoke a competing fetch");
    grid.dispatchEvent(new KeyboardEvent("keydown", { key: "End", bubbles: true }));
    const request = events.shift()!;
    assert.ok(request.query!.offset! > 900);
    assert.equal(Object.hasOwn(request, "scope"), false);
    setCurrent(tablePage(100, 3));
    assert.equal(grid.scrollTop, 995 * 24);
    assert.equal(grid.querySelector(".wb-table-row"), null);
    assert.deepEqual(events, [], "an unsolicited page cannot satisfy or repeat the pending request");
    setCurrent(tablePage(900, 4));
    assert.equal(grid.scrollTop, 995 * 24);
    assert.deepEqual(events, [{ viewId: "records", rowId: "999", ctrl: false, shift: false }]);
  } finally {
    cleanup();
  }
});

Deno.test("TableView keeps independent windows across selection updates but refreshes them after a same-size edit", () => {
  const [current, setCurrent] = createSignal(tablePage(0, 1));
  const [scope, setScope] = createSignal("original");
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <>
      <TableView snapshot={current()} scope={scope()} interactTable={(event) => events.push(event)} />
      <TableView snapshot={current()} scope={scope()} interactTable={(event) => events.push(event)} />
    </>
  ));
  try {
    const [a, b] = host.querySelectorAll(".wb-table");
    const first = tableViewport(a);
    const second = tableViewport(b);
    second.scrollTop = 24 * 300;
    second.dispatchEvent(new Event("scroll"));
    const offset = events.shift()?.query?.offset;
    assert.ok(offset !== undefined && offset > 0);
    setCurrent({ ...tablePage(offset, 2), selectedIds: ["2"], primaryId: "2" });
    assert.equal(first.querySelector('[aria-selected="true"]')?.textContent, "Record 2");
    assert.equal(second.querySelector(".wb-table-row")?.textContent, "Record 300");
    setCurrent(tablePage(0, 3));
    assert.equal(events.length, 0, "neither viewport requests its own page back");
    second.querySelector<HTMLElement>(".wb-table-row")!.click();
    assert.equal(events.shift()?.rowId, "300");
    setScope("edited");
    setCurrent(tablePage(0, 4));
    assert.equal(second.querySelector(".wb-table-row"), null, "the stale page is no longer selectable");
    assert.equal(events.shift()?.query?.offset, offset);
    const edited = tablePage(offset, 5);
    edited.rows[300 - offset].cells[0].text = "Revised record";
    setCurrent(edited);
    assert.equal(second.querySelector(".wb-table-row")?.textContent, "Revised record");
    assert.equal(first.querySelector(".wb-table-row")?.textContent, "Record 0");
    assert.deepEqual(events, []);
  } finally {
    cleanup();
  }
});

Deno.test("TableView resumes the current window and latest filter after a disconnect", () => {
  const snapshot = tablePage(0, 1);
  const [connected, setConnected] = createSignal(true);
  const events: TableInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <TableView
      snapshot={snapshot}
      connected={connected()}
      interactTable={(event) => events.push(event)}
    />
  ));
  try {
    const viewport = tableViewport(host);
    setConnected(false);
    viewport.scrollTop = 24 * 200;
    viewport.dispatchEvent(new Event("scroll"));
    assert.equal(events.length, 0);
    setConnected(true);
    const request = events.shift();
    assert.ok(request?.query?.offset && request.query.offset > 100);
    setConnected(false);
    setConnected(true);
    assert.deepEqual(events.shift(), request);
    setConnected(false);
    const filter = host.querySelector("input")!;
    for (const value of ["rec", "record 7"]) {
      filter.value = value;
      filter.dispatchEvent(new Event("input", { bubbles: true }));
    }
    assert.equal(events.length, 0);
    setConnected(true);
    assert.deepEqual(events, [{
      viewId: snapshot.viewId,
      query: { ...snapshot.query, filterText: "record 7" },
    }]);
  } finally {
    cleanup();
  }
});
