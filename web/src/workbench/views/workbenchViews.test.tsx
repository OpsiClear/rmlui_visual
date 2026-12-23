import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { batch, createSignal, type JSX, onCleanup, Show } from "solid-js";
import { render } from "solid-js/web";
import "../../app/HostIsolationChecks.tsx";
import { Assistant } from "../../app/chrome/Assistant.tsx";
import type { AgentCommand, AgentSnapshot } from "../../protocol/agent.ts";
import { createWorkbenchViewRenderer } from "../../app/renderWorkbenchView.tsx";
import { createDocumentStore } from "../../protocol/documentStore.ts";
import { createLayer1BridgeState, createLayer1Sender, createLayer1ViewInteractions } from "../../protocol/layer1Handler.ts";
import type {
  ActionContext,
  CollectionRow,
  CollectionSnapshot,
  DialogResponse,
  DialogState,
  JobCommand,
  PropertyField,
  TableInteraction,
  TableSnapshot,
  Viewport2DCommand,
  Viewport2DState,
} from "../types.ts";
import {
  GuiFilePicker,
  GuiRangeSlider,
  GuiScatter,
} from "../../modules/inspector/GuiDataControls.tsx";
import { PropertyPanelView } from "../../modules/inspector/PropertyPanelView.tsx";
import { Viewport2DView } from "../../modules/viewport2d/Viewport2DView.tsx";
import type { ProjectedGuiNode } from "../../modules/scene/documentGuiProjection.ts";
import type { BlobCache } from "../../protocol/blobCache.ts";
import { ContextMenu } from "./ContextMenu.tsx";
import { DialogModal } from "./DialogModal.tsx";
import { JobsView } from "./JobsView.tsx";
import { TableView } from "./TableView.tsx";
import { WorkbenchActivityBar } from "../components/WorkbenchActivityBar.tsx";
import { WorkbenchEditorArea } from "../components/WorkbenchEditorArea.tsx";
import { WorkbenchPanelArea } from "../components/WorkbenchPanelArea.tsx";
import { WorkbenchQuickPick } from "../components/WorkbenchQuickPick.tsx";
import { createAreaTabs, SideBarTabs, WorkbenchViewContainer } from "../components/WorkbenchViewContainer.tsx";
import AppShell from "../layout/AppShell.tsx";
import { ViewLayout } from "../viewLayout.ts";
import { createWorkbenchStore } from "../workbenchStore.ts";
import { type CollectionInteraction, CollectionView } from "../../modules/scene/CollectionView.tsx";
import { mountCollection } from "../../visual/collection.tsx";
import { IconLabel } from "../../icons/WorkbenchIcon.tsx";
import { EditorViewContext, moveEditorRoot } from "../editorDocuments.ts";
import { applyUiConfigToRuntime } from "../../protocol/config/uiConfigLoader.ts";
import { parseUiConfig } from "../../protocol/config/uiConfigSchema.ts";
import { useWorkbenchAppearance } from "../workbenchAppearance.ts";

function mount(component: () => JSX.Element) {
  const host = document.createElement("div");
  document.body.append(host);
  const dispose = render(component, host);
  return {
    host,
    cleanup: () => {
      dispose();
      host.remove();
    },
  };
}

function tablePage(offset: number, revision: number): TableSnapshot {
  return {
    viewId: "records",
    revision,
    totalRows: 1000,
    totalUnfiltered: 1000,
    columns: [{
      id: "name",
      label: "Name",
      sortable: true,
      numeric: false,
      widthDp: 120,
    }],
    rows: Array.from({ length: 100 }, (_, i) => ({
      id: String(offset + i),
      cells: [{ text: "Record " + (offset + i) }],
      selected: offset + i === 0,
      badge: "",
    })),
    primaryId: "0",
    anchorId: "0",
    selectedIds: ["0"],
    query: {
      offset,
      limit: 100,
      sortColumn: "",
      ascending: true,
      filterText: "",
    },
  };
}

function tableViewport(host: Element) {
  const viewport = host.querySelector<HTMLElement>('[role="grid"]')!;
  const heading = host.querySelector<HTMLElement>(".wb-table-header")!;
  Object.defineProperty(heading, "clientHeight", { value: 24 });
  Object.defineProperty(heading, "offsetHeight", { value: 25 });
  Object.defineProperty(viewport, "clientHeight", { value: 145 });
  viewport.dispatchEvent(new Event("scroll"));
  return viewport;
}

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

Deno.test("TableView distinguishes an empty source from an empty filter and routes the host action in scope", () => {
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
    const grid = host.querySelector<HTMLElement>('[role="grid"]')!;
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

Deno.test("JobsView renders progress, errors and job commands", () => {
  const events: JobCommand[] = [];
  const { host, cleanup } = mount(() => (
    <JobsView
      snapshot={{
        viewId: "tasks",
        revision: 2,
        entries: [
          {
            id: "a",
            label: "Build",
            phase: "Running",
            error: "",
            fraction: 0.42,
            running: true,
            finished: false,
            cancelled: false,
            cancellable: true,
          },
          {
            id: "b",
            label: "Export",
            phase: "Done",
            error: "Unable to export",
            fraction: 1,
            running: false,
            finished: true,
            cancelled: false,
            cancellable: false,
          },
        ],
      }}
      sendJobCommand={(value) => events.push(value)}
    />
  ));
  try {
    assert.equal(
      host.querySelector('[role="progressbar"]')?.getAttribute("aria-valuenow"),
      "42",
    );
    assert.equal(
      host.querySelector(".wb-job-error")?.textContent,
      "Unable to export",
    );
    const [cancel, dismiss] = host.querySelectorAll("button");
    assert.equal(cancel.textContent, "Cancel");
    assert.equal(dismiss.textContent, "Dismiss");
    cancel.click();
    dismiss.click();
    assert.deepEqual(events, [
      { viewId: "tasks", jobId: "a", command: "cancel" },
      { viewId: "tasks", jobId: "b", command: "dismiss" },
    ]);
  } finally {
    cleanup();
  }
});

Deno.test("JobsView cannot turn an in-flight Cancel activation into Dismiss", () => {
  const [jobs, setJobs] = createSignal({
    viewId: "tasks",
    revision: 1,
    entries: [{
      id: "build",
      label: "Build",
      phase: "Running",
      error: "",
      fraction: 0.4,
      running: true,
      finished: false,
      cancelled: false,
      cancellable: true,
    }],
  });
  const events: JobCommand[] = [];
  const { host, cleanup } = mount(() => (
    <JobsView snapshot={jobs()} sendJobCommand={(event) => events.push(event)} />
  ));
  try {
    const cancel = host.querySelector("button")!;
    cancel.focus();
    setJobs({ ...jobs(), revision: 2, entries: [{ ...jobs().entries[0], fraction: 0.9 }] });
    assert.equal(document.activeElement, cancel);
    setJobs({
      ...jobs(),
      revision: 3,
      entries: [{ ...jobs().entries[0], running: false, finished: true, fraction: 1 }],
    });
    const dismiss = host.querySelector("button")!;
    assert.equal(host.querySelector(".wb-job-heading .workbench-icon")?.getAttribute("title"), "Completed");
    assert.notEqual(document.activeElement, dismiss);
    cancel.click();
    assert.equal(events.length, 0);
    dismiss.click();
    assert.deepEqual(events, [{ viewId: "tasks", jobId: "build", command: "dismiss" }]);
  } finally {
    cleanup();
  }
});

Deno.test("DialogModal renders prompt and file state and responds once per revision", async () => {
  const initial: DialogState = {
    id: "request",
    kind: "prompt",
    title: "Rename",
    message: "Enter a name",
    promptValue: "Before",
    defaultPath: "",
    placeholder: "Name",
    filters: "",
    fileMode: "openFile",
    revision: 1,
    open: true,
    actions: [{
      id: "apply",
      label: "Apply",
      primary: true,
      destructive: false,
    }],
  };
  const [dialog, setDialog] = createSignal(initial);
  const events: DialogResponse[] = [];
  let connected = false;
  const { cleanup } = mount(() => (
    <DialogModal
      dialog={dialog()}
      respondDialog={(value) => {
        if (!connected) return false;
        events.push(value);
        return true;
      }}
    />
  ));
  try {
    await Promise.resolve();
    const modal = document.querySelector('[role="dialog"]')!;
    assert.ok(modal.querySelector("form.wb-dialog-form"));
    assert.ok(modal.textContent?.includes("Enter a name"));
    const input = modal.querySelector("input")!;
    assert.equal(input.value, "Before");
    input.value = "After";
    input.dispatchEvent(
      new KeyboardEvent("keydown", { key: "Enter", bubbles: true }),
    );
    assert.equal(events.length, 0);
    connected = true;
    assert.equal(document.activeElement, input);
    input.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.equal(events.length, 0, "an immediate failure cannot turn field Enter into a retry");
    modal.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    modal.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    assert.equal(events.length, 1);
    assert.equal(events[0].actionId, "apply");
    assert.equal(events[0].inputText, "After");
    assert.equal(events[0].revision, 1);
    setDialog({
      ...initial,
      revision: 2,
      kind: "file",
      defaultPath: "result.bin",
    });
    assert.equal(modal.querySelector("input")!.value, "result.bin");
    modal.querySelector<HTMLButtonElement>(".rvis-dialog-close-button")!
      .click();
    assert.equal(events.length, 2);
    assert.equal(events[1].selectedPath, "result.bin");
    assert.equal(events[1].cancelled, true);
    setDialog({ ...initial, revision: 3, actions: [
      { id: "cancel", label: "Cancel", primary: false, destructive: false },
      { id: "apply", label: "Apply", primary: true, destructive: true },
    ] });
    const cancel = [...modal.querySelectorAll("button")].find((button) => button.textContent === "Cancel")!;
    cancel.focus();
    cancel.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.deepEqual(events[2], { dialogId: initial.id, revision: 3, actionId: "cancel", cancelled: true,
      inputText: initial.promptValue, selectedPath: undefined });
    const reopenedActions = [
      { id: "cancel", label: "Cancel", primary: false, destructive: false },
      { id: "apply", label: "Apply", primary: true, destructive: true },
    ];
    setDialog({ ...initial, open: false, revision: 3, actions: reopenedActions });
    await Promise.resolve();
    setDialog({ ...initial, open: true, revision: 3, actions: reopenedActions });
    await Promise.resolve();
    const reopened = document.querySelector('[role="dialog"]')!;
    reopened.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    reopened.querySelector<HTMLButtonElement>(".wb-view-primary")!.click();
    assert.equal(events.length, 4);
    assert.equal(events[3].actionId, "apply");
    assert.equal(events[3].revision, 3);
    assert.equal(events[3].cancelled, false);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("DialogModal unlocks only the current attempt and requires an explicit retry", async () => {
  const initial: DialogState = {
    id: "rename", kind: "prompt", open: true, revision: 2, title: "Rename", message: "Name",
    promptValue: "Initial", placeholder: "", defaultPath: "", filters: "", fileMode: "openFile",
    actions: [{ id: "apply", label: "Apply", primary: true, destructive: false }],
  };
  const [dialog, setDialog] = createSignal(initial);
  const events: DialogResponse[] = [];
  const timers: Array<() => void> = [];
  const schedule = globalThis.setTimeout;
  const originalNow = Object.getOwnPropertyDescriptor(performance, "now");
  let now = 0;
  const { cleanup } = mount(() => (
    <DialogModal dialog={dialog()} respondDialog={(response) => {
      events.push(response);
      if (events.length === 1) document.querySelector<HTMLFormElement>(".wb-dialog-form")!
        .dispatchEvent(new Event("submit", { bubbles: true, cancelable: true }));
      return true;
    }} />
  ));
  try {
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    Object.defineProperty(performance, "now", { configurable: true, value: () => now });
    globalThis.setTimeout = ((...args: Parameters<typeof setTimeout>) => {
      if (args[1] === 5000 && typeof args[0] === "function") {
        timers.push(args[0] as () => void);
        return 0;
      }
      return schedule(...args);
    }) as typeof setTimeout;
    const key = (key: string, repeat = false) => document.activeElement!.dispatchEvent(
      new KeyboardEvent("keydown", { key, repeat, bubbles: true, cancelable: true }),
    );
    const backdrop = (button = 0) => document.querySelector(".rvis-dialog-overlay")!.dispatchEvent(
      new PointerEvent("pointerdown", { button, bubbles: true, cancelable: true }),
    );
    const input = document.querySelector<HTMLInputElement>(".wb-dialog-input")!;
    const apply = document.querySelector<HTMLButtonElement>(".wb-view-primary")!;
    input.value = "Edited";
    key("Enter");
    setDialog({ ...initial, promptValue: "Republished" });
    setDialog({ ...initial, revision: 1, open: false });
    key("Escape");
    backdrop();
    assert.equal(events.length, 1);
    assert.ok(apply.disabled && input.disabled);
    now = 5000;
    timers[0]();
    assert.ok(!apply.disabled && !input.disabled);
    assert.equal(document.activeElement, input);
    assert.equal(input.value, "Edited");
    assert.match(document.querySelector('[role="alert"]')!.textContent!, /Try again/);
    key("Enter");
    key("Escape", true);
    backdrop(1);
    apply.focus();
    key(" ", true);
    assert.equal(events.length, 1);
    key(" ");
    apply.click();
    assert.deepEqual(events.map((event) => event.inputText), ["Edited", "Edited"]);
    assert.equal(document.querySelector(".wb-dialog-error"), null);
    setDialog({ ...initial, open: false });
    await Promise.resolve();
    setDialog(initial);
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    const current = document.querySelector<HTMLButtonElement>(".wb-view-primary")!;
    current.click();
    now = 10000;
    timers[1]();
    assert.ok(current.disabled, "a queued timeout cannot unlock a reopened revision");
    timers[2]();
    backdrop();
    assert.equal(events.length, 4);
    assert.equal(events[3].cancelled, true);
    now = 15000;
    key("Escape");
    assert.equal(events.length, 5);
    assert.equal(events[4].cancelled, true);
    timers[3]();
    assert.ok(current.disabled, "a delayed timer cannot unlock the cancellation retry");
  } finally {
    globalThis.setTimeout = schedule;
    if (originalNow) Object.defineProperty(performance, "now", originalNow);
    else Reflect.deleteProperty(performance, "now");
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("IconLabel keeps its elements while the item is replaced and the text stays, so a click survives", () => {
  const [item, setItem] = createSignal({ title: "$(play_arrow) Run", enabled: true });
  const view = mount(() => <IconLabel text={item().title} />);
  const parts = () => [...view.host.querySelectorAll(".workbench-icon-label > *")];
  const pressed = parts();
  assert.equal(pressed.length, 2);
  setItem({ title: "$(play_arrow) Run", enabled: false });
  assert.deepEqual(parts().map((part, index) => part === pressed[index]), [true, true]);
  setItem({ title: "$(play_arrow) Stop", enabled: false });
  assert.match(view.host.textContent ?? "", /Stop/);
  view.cleanup();
});

Deno.test("ContextMenu keyboard navigation skips disabled items and activates the focused item", async () => {
  const invoked: string[] = [];
  const { cleanup } = mount(() => <ContextMenu x={0} y={0}
    items={[{ id: "first", label: "First", toolbar: { role: "command" }, checked: true },
      { id: "disabled", label: "Disabled", enabled: false },
      { id: "last", label: "Last" }]}
    close={() => {}} invokeAction={(id) => invoked.push(id)} />);
  try {
    await Promise.resolve();
    const items = document.querySelectorAll('[role="menuitem"]');
    assert.equal(items[0].hasAttribute("aria-checked"), false);
    assert.equal(items[0].querySelector(".workbench-menu-check"), null);
    const key = (value: string) => document.activeElement!.dispatchEvent(
      new KeyboardEvent("keydown", { key: value, bubbles: true }));
    assert.ok(document.activeElement === items[0], "first enabled menu item owns focus");
    key("ArrowUp");
    assert.ok(document.activeElement === items[2], "last enabled menu item owns focus");
    key("ArrowDown");
    assert.ok(document.activeElement === items[0], "first enabled menu item owns focus");
    key("End");
    assert.ok(document.activeElement === items[2], "last enabled menu item owns focus");
    key("Home");
    assert.ok(document.activeElement === items[0], "first enabled menu item owns focus");
    key("Enter");
    assert.deepEqual(invoked, ["first"]);
  } finally {
    cleanup();
  }
});

Deno.test("inspector Browse opens the inline path editor without a handler", () => {
  const node: ProjectedGuiNode = {
    id: "file", type: "gui_file_picker", label: "Output", hint: "", order: 0,
    visible: true, disabled: false, properties: { path: "output.dat" }, children: [],
  };
  const changes: unknown[] = [];
  const { host, cleanup } = mount(() => <GuiFilePicker node={node}
    commit={(property, value) => changes.push([property, value])} />);
  try {
    const input = host.querySelector("input")!;
    host.querySelector("button")!.click();
    assert.ok(document.activeElement === input);
    assert.equal(input.selectionStart, 0);
    assert.equal(input.selectionEnd, "output.dat".length);
    assert.deepEqual(changes, []);
  } finally {
    cleanup();
  }
});

Deno.test("inspector scatter supports Left, Right, Enter and Space", async () => {
  const blob = { $type: "blob" as const, hash: "a".repeat(64), dtype: "uint8" as const, shape: [2], byteSize: 2 };
  const node: ProjectedGuiNode = {
    id: "scatter", type: "gui_scatter", label: "Scatter", hint: "", order: 0,
    visible: true, disabled: false, properties: { x: blob, y: blob, point_ids: "left,right" }, children: [],
  };
  const blobCache = { getTypedArray: () => Promise.resolve(new Uint8Array([0, 1])) } as unknown as BlobCache;
  const changes: unknown[] = [];
  const { host, cleanup } = mount(() => <GuiScatter node={node} blobCache={blobCache}
    commit={(property, value) => changes.push([property, value])} />);
  try {
    await new Promise((resolve) => setTimeout(resolve, 0));
    const points = [...host.querySelectorAll("circle")];
    assert.equal(points.length, 2);
    const key = (point: SVGCircleElement, value: string) => point.dispatchEvent(
      new KeyboardEvent("keydown", { key: value, bubbles: true }));
    points[0].focus();
    key(points[0], "ArrowRight");
    assert.ok(document.activeElement === points[1]);
    key(points[1], "Enter");
    key(points[1], "ArrowLeft");
    assert.ok(document.activeElement === points[0]);
    key(points[0], " ");
    assert.deepEqual(changes, [["selected_ids", "right"], ["selected_ids", "left"]]);
  } finally {
    cleanup();
  }
});

Deno.test("a fixed editor exposes the protected 3D canvas through the tab strip without replacing it", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  function configure(title: string, defaultArea: "Editor" | "Panel" = "Editor", openByDefault = true) {
    applyUiConfigToRuntime({
      workbenchStore: store,
      config: {
        schemaVersion: 1,
        contributions: { views: [{ id: "volume", defaultArea, openByDefault, fixedContainer: true }] },
        views: { volume: { kind: "viewport3d", title } },
      },
      setServerDefaultVSCodeTheme() {},
      setColorCustomizations() {},
    });
  }
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={<canvas />} />
  ));
  try {
    configure("Volume");
    const canvas = host.querySelector("canvas");
    const tab = host.querySelector<HTMLButtonElement>('[role="tab"]');
    assert.ok(canvas && tab);
    assert.equal(tab.getAttribute("aria-label"), "Volume");
    assert.ok(host.querySelector('[aria-label="More Editor Actions"]'));
    assert.equal(host.querySelector(".workbench-editor-tab-close"), null);
    tab.focus();
    configure("Reconstruction");
    assert.equal(document.activeElement, tab);
    assert.equal(tab.getAttribute("aria-label"), "Reconstruction");
    assert.equal(host.querySelectorAll('[role="tab"]').length, 1);
    for (const apply of [
      () => configure("Reconstruction", "Editor", false),
      () => configure("Reconstruction", "Panel"),
      () => configure(""),
    ]) {
      apply();
      assert.equal(host.querySelector('[role="tab"]'), null);
      assert.equal(host.querySelector("canvas"), canvas);
    }
  } finally {
    cleanup();
  }
});

Deno.test("closing the declared scene view parks its live canvas and preserves host edits until the host retires", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const configure = (kind: "viewport3d" | "viewport2d") => applyUiConfigToRuntime({
    workbenchStore: store,
    config: {
      schemaVersion: 1,
      workbench: { editorToolbar: true },
      contributions: { views: [{ id: "volume", defaultArea: "Editor", title: "Volume" }] },
      views: { volume: { kind } },
    },
    setServerDefaultVSCodeTheme() {},
    setColorCustomizations() {},
  });
  let disposals = 0;
  function Viewport() {
    onCleanup(() => { disposals++; });
    return <canvas />;
  }
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={<Viewport />} />
  ));
  const tab = () => host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Volume"]');
  const button = (label: string) => host.querySelector<HTMLButtonElement>(`button[aria-label="${label}"]`)!;
  try {
    configure("viewport3d");
    const canvas = host.querySelector("canvas");
    assert.ok(canvas && tab());
    assert.equal(tab()!.querySelector(".workbench-icon"), null);
    store.setRemoteContextKeys({ "workbench.documentModified": true });
    assert.equal(tab()!.getAttribute("aria-description"), "Modified");
    assert.equal(tab()!.querySelector(".workbench-editor-modified")?.textContent, "*");
    button("Close Volume").click();
    assert.equal(tab(), null);
    assert.equal(store.quickPick(), null);
    assert.equal(canvas.isConnected, false);
    button("Reopen Closed Editor").click();
    assert.equal(document.activeElement, tab());
    assert.equal(tab()!.getAttribute("aria-description"), "Modified");
    assert.equal(host.querySelector(".workbench-editor-body canvas"), canvas);
    assert.ok(store.invokeAction("local.editor.closeSaved"));
    assert.ok(store.invokeAction("local.editor.showViewport"));
    assert.equal(host.querySelector(".workbench-editor-body canvas"), canvas);
    assert.equal(disposals, 0);
    assert.equal(store.invokeAction("local.editor.reopenClosed"), false);
    store.setRemoteContextKeys({ "workbench.documentModified": false });
    assert.equal(tab()!.getAttribute("aria-description"), null);
    button("Close Volume").click();
    configure("viewport3d");
    assert.equal(disposals, 1);
    assert.notEqual(host.querySelector(".workbench-editor-body canvas"), canvas);
    assert.equal(store.invokeAction("local.editor.reopenClosed"), false);
    button("Close Volume").click();
    configure("viewport2d");
    assert.equal(disposals, 2);
    assert.equal(host.querySelector("canvas"), null);
    assert.equal(store.invokeAction("local.editor.showViewport"), false);
    assert.equal(store.invokeAction("local.editor.reopenClosed"), false);
    assert.equal(store.activeEditorGroup().activeTabId, "volume");
  } finally {
    cleanup();
  }
});

Deno.test("3D viewport mounts only for its editor and survives tab switches and parking", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const imageSession = store.openEditorTab({ id: "map", title: "Image", kind: "viewport2d" });
  const group = store.activeEditorGroupId();
  let mounts = 0;
  let disposals = 0;
  function Viewport() {
    mounts++;
    onCleanup(() => { disposals++; });
    return <canvas />;
  }
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={<Viewport />} />
  ));
  try {
    assert.equal(mounts, 0);
    store.setPrimaryViewportEnabled(true);
    store.activateEditorTab(group, "viewer3d");
    const canvas = host.querySelector("canvas");
    assert.ok(canvas);
    store.activateEditorTab(group, "map");
    store.applyEditorSession(imageSession);
    store.applyEditorSession(undefined);
    store.activateEditorTab(group, "viewer3d");
    assert.equal(host.querySelector("canvas"), canvas);
    assert.equal(mounts, 1);
    assert.equal(disposals, 0);

    store.setPrimaryViewportEnabled(false);
    assert.equal(disposals, 1);
    assert.equal(host.querySelector("canvas"), null);
  } finally {
    cleanup();
  }
});

Deno.test("A viewport tab survives updates but retires its toolbar and commands before replacement", async () => {
  const store = createWorkbenchStore();
  store.openEditorTab({ id: "map", viewId: "image", title: "Image", kind: "viewport2d", closable: false });
  store.setPrimaryViewportEnabled(false);
  store.setViewKinds({ image: "viewport2d" });
  store.setViewBindings({ image: "first" });
  const first: Viewport2DState = {
    viewId: "first", revision: 1, activeTool: "select", modified: false,
    camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  };
  const second = { ...first, viewId: "second", camera: { ...first.camera, zoom: 4 } };
  store.setViewport2d({ first, second });
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, () => true);
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={null} renderTab={(tab) => renderView(tab.viewId!)} />
  ));
  const brush = () => host.querySelector<HTMLButtonElement>('.rvis-viewport2d-tools > button[aria-label="Brush"]');
  const modified = () => host.querySelector('[role="tab"][aria-description="Modified"]');
  try {
    const canvas = host.querySelector("canvas");
    assert.ok(canvas);
    store.setViewport2d({ first: { ...first, modified: true, revision: 2 }, second });
    assert.equal(host.querySelector("canvas"), canvas);
    assert.ok(modified());
    const oldTool = brush()!;
    sent.length = 0;
    batch(() => {
      store.setViewBindings({ image: "second" });
      oldTool.click();
    });
    assert.deepEqual(sent, []);
    const next = host.querySelector("canvas");
    assert.ok(next && next !== canvas);
    assert.equal(next.dataset.zoom, "4");
    assert.equal(modified(), null);
    const nextTool = brush()!;
    sent.length = 0;
    batch(() => {
      store.setViewport2d({});
      nextTool.click();
    });
    assert.deepEqual(sent, []);
    assert.equal(host.querySelector("canvas"), null);
    assert.equal(brush(), null);
    store.setViewport2d({ second });
    assert.notEqual(host.querySelector("canvas"), next);
    sent.length = 0;
    brush()!.click();
    assert.deepEqual(sent, [{ type: "WorkbenchViewport2DCommandMessage", viewId: "second", command: "setTool", tool: "brush" }]);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView tools follow the selected canvas through tab changes and splits", async () => {
  const store = createWorkbenchStore();
  const left = store.activeEditorGroupId();
  store.openEditorTab({ id: "a", viewId: "first", title: "First", kind: "viewport2d", closable: false });
  store.setPrimaryViewportEnabled(false);
  store.setToolbarTools({ second: ["in", "polygon", "actual", "scale", "out"] });
  const commands: Viewport2DCommand[] = [];
  const invoked: string[] = [];
  store.addAction({
    id: "fit", title: "$(fit_screen) Fit image", placements: [{ surface: "editor.title", group: 0, order: 0 }],
  }, ({ view }) => invoked.push(view!));
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea
      store={store}
      viewport={null}
      renderTab={(tab) => (
        <Viewport2DView
          state={{
            viewId: tab.viewId!, revision: 1, activeTool: "select",
            camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
            unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
          }}
          invalidations={{}} consumeInvalidations={() => ({})} server=""
          sendViewport2DCommand={(command) => commands.push(command)}
        />
      )}
    />
  ));
  const button = (name: string, root: Element = host) =>
    root.querySelector<HTMLButtonElement>(`button[aria-label="${name}"]`)!;
  try {
    const first = host.querySelector("canvas")!;
    button("Rectangle").click();
    assert.equal(document.activeElement, first);
    store.openEditorTab({ id: "b", viewId: "second", title: "Second", kind: "viewport2d" });
    const labels = () => Array.from(host.querySelectorAll(".rvis-viewport2d-tools > button"),
      (item) => item.getAttribute("aria-label"));
    assert.deepEqual(labels().slice(0, 6), ["Zoom in", "Polygon", "Actual size", "Show scale bar", "Zoom out", "Fit image"]);
    assert.ok(!labels().includes("Rectangle"));
    button("Fit image").click();
    button("Polygon").click();
    assert.deepEqual(commands, [
      { viewId: "first", command: "setTool", tool: "rect" },
      { viewId: "second", command: "setTool", tool: "polygon" },
    ]);
    store.setToolbarTools({ second: [] });
    assert.equal(labels()[0], "Fit image");
    button("More tools").click();
    await Promise.resolve();
    const more = document.querySelector('[role="menu"][aria-label="More tools"]')!;
    assert.equal(button("Zoom in", more).getAttribute("role"), "menuitem");
    assert.equal(button("Show scale bar", more).getAttribute("role"), "menuitemcheckbox");
    assert.equal(button("Polygon", more).getAttribute("aria-checked"), "true");
    assert.equal(host.querySelector(".workbench-editor-mode")?.textContent, "Polygon");
    for (const label of ["Rectangle", "Brush", "Measure", "Edit vertices"]) {
      const option = button(label, more);
      assert.equal(option.getAttribute("role"), "menuitemradio");
      assert.equal(option.getAttribute("aria-checked"), "false");
    }
    const brush = button("Brush", more);
    brush.focus();
    brush.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.deepEqual(commands.at(-1), { viewId: "second", command: "setTool", tool: "brush" });
    store.setToolbarTools({});
    assert.equal(button("Brush").getAttribute("aria-pressed"), "true");
    assert.ok(!labels().includes("Zoom in"));
    store.splitEditorGroup("horizontal", left, "b");
    // Maximizing a split remounts its header while retaining the canvas.
    const group = () => host.querySelector<HTMLElement>(`[data-group-id="${left}"]`)!;
    assert.equal(group().querySelector("canvas"), first);
    assert.equal(host.querySelectorAll(".rvis-viewport2d-tools").length, 1);
    assert.equal(group().querySelector(".rvis-viewport2d-tools"), null);
    store.setActiveEditorGroup(left);
    assert.equal(button("Rectangle", group()).getAttribute("aria-pressed"), "true");
    button("Fit image", group()).click();
    assert.deepEqual(invoked, ["second", "first"]);
    store.toggleMaximizedEditorGroup(left);
    store.addAction({
      id: "catalogue", title: "Catalogue", placements: [{ surface: "editor.breadcrumb", group: 0, order: 0 }],
    }, ({ view }) => invoked.push(`catalogue:${view}`));
    store.setCollections({ catalogue: { id: "catalogue", label: "Images (2)", state: "Ready", rows: [] } });
    const crumb = host.querySelector<HTMLButtonElement>('nav[aria-label="Breadcrumbs"] button')!;
    assert.equal(crumb.textContent, "Images (2)");
    crumb.click();
    assert.equal(invoked.at(-1), "catalogue:first");
    const hidden = store.preferences.values().hiddenTools;
    try {
      store.preferences.setEffective("hiddenTools", ["editor.toolbar:first:rect"]);
      assert.equal(button("Rectangle", group()).getAttribute("aria-pressed"), "true");
      button("Measure", group()).click();
      assert.equal(button("Rectangle", group()), null);
      assert.equal(host.querySelector(".workbench-editor-mode")?.textContent, "Measure");
      assert.equal(document.activeElement, first);
      assert.equal(commands.at(-1)?.viewId, "first");
    } finally {
      store.preferences.setEffective("hiddenTools", hidden);
    }
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView binds a hole to one locally armed selection and never converts a stale ring to Polygon", async () => {
  const store = createWorkbenchStore();
  store.openEditorTab({ id: "map", title: "Map", kind: "viewport2d", closable: false });
  store.setPrimaryViewportEnabled(false);
  const commands: Viewport2DCommand[] = [];
  const targets: ActionContext[] = [];
  const [checked, setChecked] = createSignal(false);
  const id = "viewport2d.drawHole";
  store.addAction({
    id, title: "$(donut_large) Draw hole", shortcut: "H", placements: [{ surface: "editor.title", group: 0, order: 1 }],
  }, (ctx) => targets.push(ctx), () => ({ checked: checked() }));
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 4, unitName: "px", unitsPerWorld: 1, activeTool: "polygon",
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    layers: [],
    vectors: [{
      id: "outer", layerId: "ann", label: "Outer", selected: true, hitTestable: true,
      geometry: { kind: "rect", points: [{ x: 0, y: 0 }, { x: 80, y: 80 }], holes: [], label: "" },
      fill: [0, 0, 0, 0], stroke: [255, 255, 255, 255], selectedFill: [0, 0, 0, 0],
      selectedStroke: [255, 255, 255, 255], strokePx: 1, radiusPx: 4,
    }],
  });
  const { host, cleanup } = mount(() => (
    <WorkbenchEditorArea store={store} viewport={null} renderTab={() => (
      <Viewport2DView
        state={state()} invalidations={{}} consumeInvalidations={() => ({})} server=""
        sendViewport2DCommand={(command) => commands.push(command)}
      />
    )} />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    Object.defineProperty(canvas, "getBoundingClientRect", {
      value: () => ({ left: 0, top: 0, width: 100, height: 100, right: 100, bottom: 100 }),
    });
    const canvasExt = canvas as unknown as Record<string, unknown>;
    if (!canvasExt.setPointerCapture) canvasExt.setPointerCapture = () => {};
    const ring = [{ x: 20, y: 20 }, { x: 40, y: 20 }, { x: 40, y: 40 }];
    const trace = () => {
      for (const point of ring) {
        for (const type of ["pointerdown", "pointerup"]) {
          canvas.dispatchEvent(new PointerEvent(type, {
            clientX: point.x, clientY: point.y, button: 0, pointerId: 1, bubbles: true,
          }));
        }
      }
    };
    const finish = () => canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.ok(host.querySelector('.rvis-viewport2d-tools > button[aria-label="Brush"]'));
    assert.ok(host.querySelector('.rvis-viewport2d-tools > button[aria-label="Measure"]'));
    const hole = host.querySelector<HTMLButtonElement>('button[aria-label="Draw hole"]')!;
    const activeTool = () => [...host.querySelectorAll(".rvis-viewport2d-tools > button.selected")]
      .map((button) => button.getAttribute("aria-label"));
    setChecked(true);
    trace();
    finish();
    assert.equal(commands.pop()?.command, "createGeometry");
    setChecked(false);
    assert.equal(store.invokeAction(id, { item: "old", scope: "3" }), false);
    hole.click();
    assert.deepEqual(targets, [{ view: "map", item: "outer", scope: "4" }]);
    setChecked(true);
    assert.deepEqual(activeTool(), ["Draw hole"]);
    trace();
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    finish();
    assert.deepEqual(commands.pop(), { viewId: "map", command: "setTool", tool: "polygon" });
    assert.deepEqual(activeTool(), ["Polygon"]);
    setChecked(false);
    store.invokeAction(id);
    setChecked(true);
    trace();
    setState((s) => ({ ...s, revision: 5 }));
    finish();
    assert.deepEqual(commands, []);
    setChecked(false);
    store.invokeAction(id);
    setChecked(true);
    trace();
    setState((s) => ({ ...s, vectors: [{ ...s.vectors[0], id: "other" }] }));
    finish();
    assert.deepEqual(commands, []);
    setChecked(false);
    store.invokeAction(id);
    setChecked(true);
    trace();
    finish();
    assert.deepEqual(commands, [{
      viewId: "map", itemId: "other", command: "addHole", tool: "polygon",
      geometry: { kind: "polygon", points: ring, holes: [], label: "" },
    }]);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView parks tile work at zero size and resumes an unfocused split without losing tiles", async () => {
  const view = document.defaultView!;
  const { ResizeObserver, requestAnimationFrame, cancelAnimationFrame } = view;
  const fetch = globalThis.fetch;
  const store = createWorkbenchStore();
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, emptyMessage: "Open an image",
    camera: { centerX: 1.5, centerY: 0.5, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select", unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const requests: { url: string; signal: AbortSignal }[] = [];
  const settleTiles = () => {
    const { promise, resolve } = Promise.withResolvers<void>();
    setTimeout(resolve, 0);
    return promise;
  };
  let rect = new DOMRect(0, 0, 64, 64);
  let resize!: (width: number) => void;
  let frame: FrameRequestCallback | undefined;
  const tick = () => {
    const draw = frame;
    assert.ok(draw);
    frame = undefined;
    draw(0);
  };
  let cleanup: (() => void) | undefined;
  try {
    view.ResizeObserver = class extends ResizeObserver {
      constructor(notify: ResizeObserverCallback) {
        super(notify);
        resize = (width) => {
          rect = new DOMRect(0, 0, width, 64);
          notify([{ contentRect: rect } as ResizeObserverEntry], this);
        };
      }
    };
    view.requestAnimationFrame = (draw) => { frame = draw; return 1; };
    view.cancelAnimationFrame = () => { frame = undefined; };
    const mounted = mount(() => (
      <EditorViewContext.Provider value={{ active: () => false, secondary: false }}>
        <Viewport2DView state={state()} server="https://tiles.example"
          invalidations={store.viewport2dInvalidations().map ?? {}}
          consumeInvalidations={() => store.consumeViewport2dInvalidations("map")}
          sendViewport2DCommand={(command) => assert.fail(command.command)} />
      </EditorViewContext.Provider>
    ));
    cleanup = mounted.cleanup;
    view.ResizeObserver = ResizeObserver;
    const canvas = mounted.host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => rect;
    // Happy DOM has no WebGL. Count submitted tiles while running the actual renderer and HTTP source.
    let draws = 0;
    const resource = () => ({});
    const gl = new Proxy({ getParameter: () => 4096, drawArrays: () => draws++ }, {
      get: (target, key) => Reflect.get(target, key) ?? resource,
    });
    Object.defineProperty(canvas, "getContext", { value: () => gl });
    globalThis.fetch = (url, options) => {
      const signal = options!.signal!;
      requests.push({ url: String(url), signal });
      if (requests.length === 1) return Promise.resolve(new Response(new Uint8Array([1]), {
        headers: { "X-Tile-Format": "R8", "X-Tile-Width": "1", "X-Tile-Height": "1", "X-Tile-Revision": "1" },
      }));
      if (requests.length === 2) return Promise.reject(new Error("Tile unavailable"));
      const { promise, reject } = Promise.withResolvers<Response>();
      signal.addEventListener("abort", () => reject(signal.reason), { once: true });
      return promise;
    };
    setState({ ...state(), emptyMessage: undefined, layers: [{
      id: "image", kind: "pyramid", label: "", visible: true, opacity: 1, blend: "normal",
      width: 3, height: 1, pixelSize: 1, tileSize: 1, levelScales: [], maxLevel: 0, channels: [],
      palette: [], outlineWidthPx: 1, tileUrlTemplate: "/tiles/{x}", revision: 1,
    }] });
    tick();
    assert.equal(requests.length, 3);
    await settleTiles();
    assert.ok(frame);
    resize(0);
    assert.ok(requests[2].signal.aborted);
    setState({ ...state(), revision: 2 });
    assert.equal(frame, undefined);

    // Resume before the cancelled fetch rejects. Both it and the failed tile need new requests.
    resize(64);
    assert.equal(draws, 1);
    assert.deepEqual(requests.slice(3).map((r) => r.url), [requests[1].url, requests[2].url]);
    await settleTiles();
    assert.equal(frame, undefined);
    resize(0);
    assert.ok(requests[3].signal.aborted && requests[4].signal.aborted);
    store.setViewport2dInvalidations({ map: { image: { revision: 2, rects: [], fullLayer: true } } });
    assert.equal(frame, undefined);
    assert.ok(store.viewport2dInvalidations().map);
    resize(64);
    assert.equal(store.viewport2dInvalidations().map, undefined);
    assert.deepEqual(requests.slice(5).map((r) => new URL(r.url).searchParams.get("rev")), ["2", "2", "2"]);

    moveEditorRoot(mounted.host, document.createElement("div"));
    assert.ok(requests.slice(5).every((r) => r.signal.aborted));
    assert.equal(frame, undefined);
    moveEditorRoot(mounted.host, document.body);
    tick();
    assert.deepEqual(requests.slice(8).map((r) => r.url), requests.slice(5, 8).map((r) => r.url));
  } finally {
    cleanup?.();
    globalThis.fetch = fetch;
    Object.assign(view, { ResizeObserver, requestAnimationFrame, cancelAnimationFrame });
    await (view as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView reports only changed CSS dimensions, including across editor windows", async () => {
  const commands: Viewport2DCommand[] = [];
  const [connected, setConnected] = createSignal(true);
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, reportSize: true, emptyMessage: "Open an image",
    camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select", unitName: "um", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <Viewport2DView state={state()} connected={connected()} server="" invalidations={{}} consumeInvalidations={() => ({})}
      sendViewport2DCommand={(command) => commands.push(command)} />
  ));
  const mainView = document.defaultView!;
  const popup = mainView.open("", "_blank", "popup");
  try {
    assert.ok(popup);
    const canvas = host.querySelector("canvas")!;
    let width = 802.6;
    const height = 400.4;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, width, height);
    const tick = (view: Window = mainView) => {
      const { promise, resolve } = Promise.withResolvers<number>();
      view.requestAnimationFrame(resolve);
      return promise;
    };
    await tick();
    const first = { viewId: "map", command: "resize", width: 803, height: 400 };
    assert.deepEqual(commands, [first]);
    assert.equal(host.querySelector('[role="status"]')?.textContent, "Open an image");
    assert.equal(host.querySelector("button"), null);
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowUp" }));
    width = 803.1;
    setState({ ...state(), revision: 2, emptyMessage: undefined });
    assert.ok(host.querySelector('[aria-label="Rectangle"]'));
    await tick();
    width = 0;
    mainView.dispatchEvent(new Event("resize"));
    await tick();
    assert.deepEqual(commands, [first]);
    width = 805;
    Object.defineProperty(popup, "devicePixelRatio", { configurable: true, value: 2 });
    moveEditorRoot(host, popup.document.body);
    await tick(popup);
    width = 820;
    popup.dispatchEvent(new Event("resize"));
    await tick(popup);
    assert.deepEqual(commands, [first, { ...first, width: 805 }, { ...first, width: 820 }]);
    moveEditorRoot(host, document.body);
    setState({ ...state(), reportSize: false });
    await tick();
    assert.equal(commands.length, 3);
    setState({ ...state(), reportSize: true });
    await tick();
    setState({ ...state(), viewId: "other" });
    await tick();
    assert.deepEqual(commands.slice(3), [{ ...first, width: 820 }, { ...first, width: 820, viewId: "other" }]);
    setConnected(false);
    width = 721;
    mainView.dispatchEvent(new Event("resize"));
    await tick();
    assert.equal(commands.length, 5);
    setConnected(true);
    await tick();
    mainView.dispatchEvent(new Event("resize"));
    await tick();
    assert.deepEqual(commands.slice(5), [{ ...first, width: 721, viewId: "other" }]);
  } finally {
    cleanup();
    popup?.close();
    await (mainView as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView fits each surface independently and uses its camera for drawing", async () => {
  const layer = {
    id: "image", kind: "pyramid" as const, label: "", visible: true, opacity: 1, blend: "normal" as const,
    width: 1000, height: 800, pixelSize: 2, tileSize: 128, levelScales: [], maxLevel: 0, channels: [],
    palette: [], outlineWidthPx: 1, tileUrlTemplate: "", revision: 1,
  };
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 3, planeT: 0 },
    activeTool: "rect", unitName: "um", unitsPerWorld: 1, fitLayerId: "image",
    layers: [{ ...layer, id: "other", width: 2000 }, layer], vectors: [],
  });
  const commands: Viewport2DCommand[] = [];
  const surface = (width: number, height: number) => {
    const { host, cleanup } = mount(() => (
      <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
        sendViewport2DCommand={(command) => commands.push(command)} />
    ));
    const canvas = host.querySelector("canvas")!;
    const rect = new DOMRect(0, 0, width, height);
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, rect.width, rect.height);
    return {
      canvas, cleanup, rect,
      zoom: () => host.querySelector<HTMLElement>(".rvis-viewport2d-zoom"),
      calibration: () => host.querySelector(".rvis-viewport2d-calibration")?.textContent,
    };
  };
  const a = surface(500, 600), b = surface(1200, 800);
  const view = document.defaultView!;
  const tick = () => {
    const { promise, resolve } = Promise.withResolvers<number>();
    view.requestAnimationFrame(resolve);
    return promise;
  };
  try {
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.25");
    assert.equal(b.zoom()?.dataset.zoom, "0.5");
    a.rect.width = 750;
    view.dispatchEvent(new Event("resize"));
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.375");
    assert.equal(b.zoom()?.dataset.zoom, "0.5");
    setState({ ...state(), layers: [{ ...layer, width: 1500 }] });
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.25");
    assert.equal(commands.length, 0);
    const canvas = a.canvas;
    canvas.setPointerCapture ??= () => {};
    canvas.dispatchEvent(new PointerEvent("pointerdown", { clientX: 375, clientY: 300, pointerId: 1, bubbles: true }));
    canvas.dispatchEvent(new PointerEvent("pointerup", { clientX: 400, clientY: 325, pointerId: 1, bubbles: true }));
    assert.equal(commands[0]?.command, "createGeometry");
    assert.deepEqual(commands[0].camera, { ...state().camera, centerX: 1500, centerY: 800, zoom: 0.25 });
    assert.deepEqual(commands[0].geometry?.points, [{ x: 1500, y: 800 }, { x: 1600, y: 900 }]);
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    assert.equal(commands.at(-1)?.camera?.zoom, 0.3125);
    a.rect.width = 500.25;
    view.dispatchEvent(new Event("resize"));
    setState({ ...state(), revision: 2 });
    await tick();
    assert.equal(a.zoom()?.dataset.zoom, "0.3125");
    setState({ ...state(), revision: 3, cameraEpoch: 1 });
    assert.equal(Number(a.zoom()?.dataset.zoom), 500.25 / 3000);
    setState({ ...state(), fitLayerId: undefined });
    assert.equal(a.zoom()?.textContent, "100%");
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    assert.equal(commands.at(-1)?.camera?.zoom, 1.25);
    assert.equal(a.zoom()?.textContent, "125%");
    setState({ ...state(), camera: { ...state().camera, zoom: 0.015625 } });
    assert.equal(a.zoom()?.textContent, "1.56%");
    setState({ ...state(), fitLayerId: "image" });
    await tick();
    assert.equal(Number(a.zoom()?.dataset.zoom), 500.25 / 3000);
    const pixels = { ...state(), unitName: "px", unitsPerWorld: 1 };
    setState({ ...pixels, micronsPerWorld: { x: .125, y: .25 }, sourceScaleCaption: "Source 2:1" });
    assert.equal(a.calibration(), "Source 2:1 · 0.25 × 0.5 µm/px");
    assert.equal(b.calibration(), a.calibration());
    setState(pixels);
    assert.equal(a.calibration(), "Calibration unknown");
  } finally {
    a.cleanup();
    b.cleanup();
    await (view as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Viewport2DView host overrides supersede unacknowledged zoom and an unfinished pan", () => {
  const commands: Viewport2DCommand[] = [];
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, cameraEpoch: 0,
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select", unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
      sendViewport2DCommand={(command) => commands.push(command)} />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, 100, 100);
    canvas.setPointerCapture ??= () => {};
    canvas.hasPointerCapture ??= () => false;
    canvas.releasePointerCapture ??= () => {};
    const zoom = () => canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    zoom();
    zoom();
    setState({ ...state(), revision: 2, camera: commands[0].camera! });
    assert.equal(canvas.dataset.zoom, "1.5625");
    setState({ ...state(), revision: 3, cameraEpoch: 1 });
    assert.equal(canvas.dataset.zoom, "1.25");

    const pan = (type: string, clientX: number) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX, clientY: 50, button: 1, pointerId: 1, bubbles: true }));
    pan("pointerdown", 20);
    pan("pointermove", 40);
    setState({ ...state(), revision: 4, cameraEpoch: 2, camera: { ...state().camera, centerX: 80, zoom: 3 } });
    pan("pointerup", 45);
    assert.equal(canvas.dataset.zoom, "3");
    zoom();
    assert.deepEqual(commands.map((c) => [c.cameraEpoch, c.camera?.centerX, c.camera?.zoom]),
      [[0, 50, 1.25], [0, 50, 1.5625], [2, 80, 3.75]]);
  } finally {
    cleanup();
  }
});

Deno.test("Secondary viewport keeps its camera across primary updates and edits the shared document", () => {
  const commands: Viewport2DCommand[] = [];
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "tile:2", revision: 1,
    camera: { centerX: 50, centerY: 50, zoom: 2, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "rect", unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <EditorViewContext.Provider value={{ id: "tile:2", active: () => true, secondary: true }}>
      <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
        sendViewport2DCommand={(command) => commands.push(command)} />
    </EditorViewContext.Provider>
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, 200, 200);
    canvas.setPointerCapture ??= () => {};
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "+", bubbles: true }));
    assert.equal(canvas.dataset.zoom, "2.5");
    setState({ ...state(), revision: 2, camera: { ...state().camera, zoom: 5 } });
    assert.equal(canvas.dataset.zoom, "2.5");
    canvas.dispatchEvent(new PointerEvent("pointerdown", { clientX: 100, clientY: 100, pointerId: 1, bubbles: true }));
    canvas.dispatchEvent(new PointerEvent("pointerup", { clientX: 125, clientY: 125, pointerId: 1, bubbles: true }));
    assert.deepEqual(commands.map((c) => [c.viewId, c.command, c.camera?.zoom]), [["tile:2", "createGeometry", 2.5]]);
    assert.deepEqual(commands[0].geometry?.points, [{ x: 50, y: 50 }, { x: 60, y: 60 }]);
    setState({ ...state(), viewId: "tile:3" });
    assert.equal(canvas.dataset.zoom, "5");
  } finally {
    cleanup();
  }
});

Deno.test("Viewport2DView cancels editing on read-only snapshots without disabling navigation", () => {
  const commands: Viewport2DCommand[] = [];
  const [state, setState] = createSignal<Viewport2DState>({
    viewId: "map", revision: 1, camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "rect", unitName: "um", unitsPerWorld: 1, layers: [], vectors: [],
  });
  const { host, cleanup } = mount(() => (
    <Viewport2DView state={state()} server="" invalidations={{}} consumeInvalidations={() => ({})}
      sendViewport2DCommand={(command) => commands.push(command)} />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    canvas.getBoundingClientRect = () => new DOMRect(0, 0, 200, 200);
    canvas.setPointerCapture ??= () => {};
    canvas.hasPointerCapture ??= () => false;
    canvas.releasePointerCapture ??= () => {};
    const pointer = (type: string, x: number, shiftKey = false) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX: x, pointerId: 1, bubbles: true, shiftKey }));
    pointer("pointerdown", 10);
    setState({ ...state(), readOnly: true });
    pointer("pointerup", 20);
    assert.equal(commands.length, 0);
    assert.equal(host.querySelector<HTMLButtonElement>('[aria-label="Rectangle"]')!.disabled, true);
    assert.equal(host.querySelector<HTMLButtonElement>('[aria-label="Edit vertices"]')!.disabled, true);
    pointer("pointerdown", 10, true);
    pointer("pointerup", 10, true);
    assert.equal(commands.length, 0);
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true }));
    assert.equal(commands.at(-1)?.command, "setCamera");
    pointer("pointerdown", 10);
    pointer("pointerup", 10);
    assert.equal(commands.at(-1)?.command, "select");
    setState({ ...state(), readOnly: false });
    pointer("pointerdown", 10);
    pointer("pointerup", 20);
    assert.equal(commands.at(-1)?.command, "createGeometry");
  } finally {
    cleanup();
  }
});

Deno.test("Viewport2DView supports middle-click pan, brush, measure and vertexEdit tools", () => {
  const commands: Viewport2DCommand[] = [];
  const state: Viewport2DState = {
    viewId: "map",
    revision: 1,
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select",
    unitName: "um",
    unitsPerWorld: 2,
    layers: [],
    vectors: [{
      id: "poly",
      layerId: "ann",
      label: "Poly",
      geometry: {
        kind: "polygon",
        points: [{ x: 10, y: 10 }, { x: 30, y: 10 }, { x: 30, y: 30 }],
        holes: [],
        label: "",
      },
      fill: [0, 0, 0, 0],
      stroke: [255, 255, 255, 255],
      selectedFill: [255, 200, 0, 64],
      selectedStroke: [255, 220, 0, 255],
      strokePx: 1,
      radiusPx: 4,
      selected: false,
      hitTestable: true,
    }],
  };
  const { host, cleanup } = mount(() => (
    <Viewport2DView
      state={state}
      invalidations={{}}
      consumeInvalidations={() => ({})}
      server=""
      sendViewport2DCommand={(command) => commands.push(command)}
    />
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    Object.defineProperty(canvas, "getBoundingClientRect", {
      value: () => ({ left: 0, top: 0, width: 100, height: 100, right: 100, bottom: 100 }),
    });
    const canvasExt = canvas as unknown as Record<string, unknown>;
    if (!canvasExt.setPointerCapture) canvasExt.setPointerCapture = () => {};
    if (!canvasExt.hasPointerCapture) canvasExt.hasPointerCapture = () => false;
    if (!canvasExt.releasePointerCapture) canvasExt.releasePointerCapture = () => {};
    const pointer = (type: string, clientX: number, clientY: number, button = 0) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX, clientY, button, pointerId: 1, bubbles: true }));
    const buttonByLabel = (label: string) =>
      host.querySelector<HTMLButtonElement>(`button[aria-label="${label}"]`)!;

    pointer("pointerdown", 50, 50, 1);
    pointer("pointermove", 60, 50, 1);
    pointer("pointerup", 60, 50, 1);
    assert.equal(commands.at(-1)?.command, "setCamera");
    assert.equal(commands.at(-1)?.camera?.centerX, 40);

    buttonByLabel("Measure").click();
    assert.deepEqual(commands.at(-1), { viewId: "map", command: "setTool", tool: "measure" });
    pointer("pointerdown", 50, 50, 0);
    pointer("pointermove", 53, 54, 0);
    pointer("pointerup", 53, 54, 0);
    assert.equal(commands.at(-1)?.command, "createGeometry");
    assert.equal(commands.at(-1)?.tool, "measure");
    assert.equal(commands.at(-1)?.geometry?.kind, "polyline");
    assert.equal(commands.at(-1)?.geometry?.label, "10 µm");

    buttonByLabel("Brush").click();
    pointer("pointerdown", 20, 20, 0);
    pointer("pointermove", 25, 25, 0);
    pointer("pointerup", 25, 25, 0);
    assert.equal(commands.at(-1)?.command, "createGeometry");
    assert.equal(commands.at(-1)?.tool, "brush");
    assert.equal(commands.at(-1)?.geometry?.kind, "polyline");
    assert.ok((commands.at(-1)?.geometry?.points.length ?? 0) >= 2);

    buttonByLabel("Edit vertices").click();
    // With camera center (40, 50) on a 100x100 canvas, world (10, 10) sits at view (20, 10).
    pointer("pointerdown", 20, 10, 0);
    pointer("pointermove", 24, 15, 0);
    pointer("pointerup", 24, 15, 0);
    assert.equal(commands.at(-1)?.command, "editGeometry");
    assert.equal(commands.at(-1)?.itemId, "poly");
    assert.equal(commands.at(-1)?.tool, "vertexEdit");
    assert.deepEqual(commands.at(-1)?.geometry?.points[0], { x: 14, y: 15 });
  } finally {
    cleanup();
  }
});

Deno.test("WorkbenchActivityBar follows live primary placement independently of the secondary toggle", () => {
  const store = createWorkbenchStore();
  store.replaceLayout(
    new ViewLayout([
      { id: "v.proj", defaultArea: "PrimarySideBar", title: "Project", openByDefault: true },
      { id: "v.ann", defaultArea: "PrimarySideBar", title: "Objects", openByDefault: true },
      { id: "v.sel", defaultArea: "SecondarySideBar", title: "Selection", openByDefault: true },
    ], [
      { id: "c.proj", defaultArea: "PrimarySideBar", views: ["v.proj"], title: "Project" },
      { id: "c.ann", defaultArea: "PrimarySideBar", views: ["v.ann"], title: "Objects" },
      { id: "c.sel", defaultArea: "SecondarySideBar", views: ["v.sel"], title: "Selection" },
    ]),
  );
  store.setActivityDestinations([
    { id: "c.proj", area: "PrimarySideBar", title: "Project", icon: "folder_open" },
    { id: "c.ann", area: "PrimarySideBar", title: "Objects", icon: "layers" },
    { id: "c.sel", area: "SecondarySideBar", title: "Selection", icon: "tune" },
  ]);
  const { host, cleanup } = mount(() => <WorkbenchActivityBar store={store} />);
  try {
    const items = () => [...host.querySelectorAll<HTMLButtonElement>(".workbench-activity-item")];
    assert.deepEqual(items().map((el) => el.getAttribute("aria-label")), ["Project", "Objects"]);
    const checkCurrent = (id?: string) => {
      for (const item of items()) {
        const current = item.dataset.containerId === id;
        assert.equal(item.classList.contains("active"), current);
        assert.equal(item.getAttribute("aria-current"), current ? "true" : null);
        assert.equal(item.getAttribute("aria-expanded"), String(current));
      }
    };
    assert.equal(host.querySelector("nav [aria-pressed]"), null);
    checkCurrent("c.proj");
    items()[1].click();
    assert.equal(store.selectedContainer("PrimarySideBar"), "c.ann");
    store.invokeAction("workbench.action.toggleAuxiliaryBar");
    assert.ok(store.secondarySideBarCollapsed());
    checkCurrent("c.ann");
    items()[1].click();
    assert.ok(store.primarySideBarCollapsed());
    store.invokeAction("workbench.action.toggleAuxiliaryBar");
    assert.equal(store.selectedContainer("SecondarySideBar"), "c.sel");
    checkCurrent();
    items()[1].click();
    assert.equal(store.selectedContainer("PrimarySideBar"), "c.ann");
    checkCurrent("c.ann");

    assert.ok(store.moveContainer("c.sel", "PrimarySideBar", "c.ann"));
    assert.deepEqual(items().map((el) => el.getAttribute("aria-label")), ["Project", "Selection", "Objects"]);
    checkCurrent("c.sel");
    assert.ok(store.resetContainerLocation("c.sel"));
    assert.deepEqual(items().map((el) => el.getAttribute("aria-label")), ["Project", "Objects"]);
    assert.equal(store.selectedContainer("SecondarySideBar"), "c.sel");
  } finally {
    cleanup();
  }
});

Deno.test("rail presses keep roving focus but only keyboard navigation and activation request the ring", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "files", defaultArea: "PrimarySideBar", title: "Files" },
    { id: "issues", defaultArea: "PrimarySideBar", title: "Issues" },
  ]);
  const { host, cleanup } = mount(() => {
    useWorkbenchAppearance(store);
    return <><WorkbenchActivityBar store={store} /><input /></>;
  });
  try {
    const [files, issues] = host.querySelectorAll<HTMLButtonElement>(".workbench-activity-item");
    files.focus();
    assert.ok(tabKey(files, "ArrowDown"));
    assert.equal(document.activeElement, issues);
    issues.dispatchEvent(new PointerEvent("pointermove", { bubbles: true }));
    assert.equal(issues.dataset.workbenchFocus, "keyboard");
    assert.equal(files.getAttribute("aria-current"), "true");
    for (const type of ["pointerdown", "pointerup"]) {
      issues.dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerId: 1 }));
      assert.equal(issues.dataset.workbenchFocus, "pointer");
    }
    issues.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    assert.equal(document.activeElement, issues);
    assert.equal(issues.getAttribute("aria-current"), "true");
    assert.equal(issues.tabIndex, 0);
    tabKey(issues, "=", { ctrlKey: true });
    assert.equal(issues.dataset.workbenchFocus, "pointer");
    tabKey(issues, " ");
    assert.equal(issues.dataset.workbenchFocus, "keyboard");
    files.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    assert.equal(document.activeElement, files);
    assert.equal(files.dataset.workbenchFocus, "pointer");
    assert.equal(issues.dataset.workbenchFocus, undefined);
    tabKey(files, "p", { ctrlKey: true });
    assert.equal(files.dataset.workbenchFocus, "pointer");
    issues.focus();
    assert.equal(issues.dataset.workbenchFocus, "keyboard");
    const input = host.querySelector("input")!;
    input.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true }));
    input.focus();
    assert.equal(input.dataset.workbenchFocus, undefined);
    assert.equal(files.dataset.workbenchFocus, undefined);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("closing a portalled menu returns focus using the dismissal gesture, not the opening gesture", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([{ id: "files", defaultArea: "PrimarySideBar", title: "Files" }]);
  const { host, cleanup } = mount(() => {
    useWorkbenchAppearance(store);
    const tabs = createAreaTabs(store, "PrimarySideBar");
    return <SideBarTabs tabs={tabs} />;
  });
  try {
    const trigger = host.querySelector<HTMLButtonElement>(".workbench-sidebar-layout")!;
    trigger.focus();
    assert.ok(tabKey(trigger, "F10", { shiftKey: true }));
    await Promise.resolve();
    const overlay = document.querySelector<HTMLElement>(".wb-context-overlay")!;
    assert.ok(overlay.contains(document.activeElement));
    overlay.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true, cancelable: true }));
    assert.equal(document.activeElement, trigger);
    assert.equal(trigger.dataset.workbenchFocus, "pointer");
    trigger.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    await Promise.resolve();
    const row = document.activeElement as HTMLButtonElement;
    assert.ok(row.matches(".wb-context-menu-item"));
    assert.equal(row.dataset.workbenchFocus, "pointer");
    assert.ok(tabKey(row, "Escape"));
    assert.equal(document.activeElement, trigger);
    assert.equal(trigger.dataset.workbenchFocus, "keyboard");
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

function selectedPanel(tab: HTMLButtonElement) {
  const list = tab.closest('[role="tablist"]')!;
  const panel = document.getElementById(tab.getAttribute("aria-controls")!)!;
  assert.equal(panel.getAttribute("role"), "tabpanel");
  assert.equal(panel.getAttribute("aria-labelledby"), tab.id);
  assert.equal(document.getElementById(tab.id), tab);
  for (const item of list.querySelectorAll<HTMLButtonElement>('[role="tab"]')) {
    assert.equal(item.getAttribute("aria-controls"), panel.id);
    assert.equal(item.getAttribute("aria-selected"), String(item === tab));
    assert.equal(item.tabIndex, item === tab ? 0 : -1);
    assert.equal(item.hasAttribute("aria-pressed"), false);
  }
  return panel;
}

function tabKey(tab: HTMLElement, key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
  tab.dispatchEvent(event);
  return event.defaultPrevented;
}

Deno.test("primary headings follow the mounted rail without duplicating its tabs or replacing the body", async () => {
  const store = createWorkbenchStore();
  const area = "PrimarySideBar";
  store.replaceLayout(new ViewLayout([
    { id: "catalog", title: "Catalog", defaultArea: area },
    { id: "image", title: "Image", defaultArea: area },
    { id: "layers", title: "Layers", defaultArea: area },
  ], [
    { id: "files", defaultArea: area, views: ["catalog"] },
    { id: "inspect", title: "Inspect", defaultArea: area, views: ["image", "layers"], stacked: true },
  ]));
  store.setActivityDestinations([{ id: "files", area, title: "Project", icon: "folder_open", badge: "2" }]);
  const [showRail, setShowRail] = createSignal(false);
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, area);
    return (
      <div class="app-workspace-area">
        <Show when={showRail()}><WorkbenchActivityBar store={store} /></Show>
        <div class="app-left-panel-area">
          <SideBarTabs tabs={tabs} />
          <WorkbenchViewContainer tabs={tabs} renderView={(id) => <input aria-label={id} />} />
        </div>
      </div>
    );
  });
  try {
    const tab = () => host.querySelector<HTMLButtonElement>('[role="tab"][aria-selected="true"]')!;
    const heading = () => host.querySelector<HTMLElement>('[role="heading"]')!;
    const body = selectedPanel(tab());
    const field = body.querySelector("input")!;
    field.value = "pending";
    tab().focus();
    setShowRail(true);
    const menu = host.querySelector<HTMLButtonElement>('[aria-label="Primary Side Bar Layout"]')!;
    assert.equal(document.activeElement, menu);
    assert.equal(host.querySelector('[role="tablist"], [role="tab"]'), null);
    assert.equal(heading().textContent, "Project");
    assert.equal(heading().getAttribute("aria-label"), "Project");
    assert.equal(heading().getAttribute("aria-level"), "2");
    assert.equal(body.getAttribute("role"), "region");
    assert.equal(document.getElementById(body.getAttribute("aria-labelledby")!), heading());
    assert.ok(tabKey(menu, "F10", { shiftKey: true }));
    await Promise.resolve();
    const checked = document.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-checked="true"]')!;
    assert.equal(checked.getAttribute("aria-label"), "Project");
    assert.ok(tabKey(checked, "Escape"));
    assert.equal(document.activeElement, menu);
    field.focus();
    store.setActivityBarPosition("Hidden");
    assert.equal(selectedPanel(tab()), body);
    assert.equal(document.activeElement, field);
    store.setActivityBarPosition("Bottom");
    assert.equal(field.value, "pending");
    assert.equal(document.activeElement, field);
    assert.equal(heading().textContent, "Project");
    menu.click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-label="Inspect"]')!.click();
    const inspect = host.querySelector<HTMLButtonElement>('[data-container-id="inspect"]')!;
    assert.equal(inspect.getAttribute("aria-current"), "true");
    assert.equal(heading().textContent, "Inspect");
    const sections = body.querySelectorAll<HTMLButtonElement>(".workbench-section-header");
    assert.deepEqual([...sections].map((section) => section.title), ["Image", "Layers"]);
    const controlled = document.getElementById(sections[0].getAttribute("aria-controls")!)!;
    assert.ok(controlled.querySelector('[aria-label="image"]'));
    sections[0].click();
    assert.equal(sections[0].hasAttribute("aria-controls"), false);
    assert.equal(body.querySelector('[aria-label="image"]'), null);
    assert.ok(body.querySelector('[aria-label="layers"]'));
    inspect.focus();
    setShowRail(false);
    await Promise.resolve();
    assert.equal(document.activeElement, tab());
    assert.equal(tab().title, "Inspect");
    assert.equal(selectedPanel(tab()), body);
    assert.equal(sections[0].getAttribute("aria-expanded"), "false");
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("sidebar tabs follow rail selection and keep nested views reachable when the rail hides", async () => {
  const store = createWorkbenchStore();
  const area = "PrimarySideBar";
  store.replaceLayout(new ViewLayout([
    { id: "catalog", title: "Catalog", defaultArea: area },
    { id: "details", title: "Details", defaultArea: area },
    { id: "closed", title: "Closed", defaultArea: area, openByDefault: false },
    { id: "image", title: "Image", defaultArea: area },
    { id: "notes", title: "Notes", defaultArea: area, openByDefault: false },
  ], [
    { id: "empty", defaultArea: area, views: [] },
    { id: "project", title: "Project", defaultArea: area, views: ["catalog", "details", "closed"] },
  ]));
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, area);
    return (
      <>
        <WorkbenchActivityBar store={store} />
        <SideBarTabs tabs={tabs} />
        <WorkbenchViewContainer tabs={tabs} renderView={(id) => <span>{id}</span>} />
      </>
    );
  });
  try {
    const list = host.querySelector<HTMLElement>('[role="tablist"][aria-label="Primary Side Bar"]')!;
    const views = [...list.querySelectorAll<HTMLButtonElement>('[role="tab"]')];
    assert.deepEqual(views.map((tab) => tab.title), ["Catalog", "Details"]);
    assert.equal(selectedPanel(views[0]).textContent, "catalog");
    const image = host.querySelector<HTMLButtonElement>('.workbench-activity-item[aria-label="Image"]')!;
    image.click();
    assert.equal(host.querySelector('[role="heading"]')?.textContent, "Image");
    assert.equal(host.querySelector('[role="tab"]'), null);
    assert.equal(host.querySelector('[role="region"]')?.textContent, "image");
    assert.ok(document.activeElement === host.querySelector('[role="region"]'), "a view without a control");
    store.setActivityBarPosition("Hidden");
    const tabs = [...list.querySelectorAll<HTMLButtonElement>('[role="tab"]')];
    assert.deepEqual(tabs.map((tab) => tab.title), ["Project", "Image", "Notes"]);
    Object.defineProperty(list, "clientWidth", { value: 90 });
    for (const tab of tabs) Object.defineProperty(tab, "offsetWidth", { value: 64 });
    tabs[0].click();
    tabs[1].click();
    assert.equal(selectedPanel(tabs[1]).textContent, "image");
    assert.equal(tabs[0].getAttribute("aria-hidden"), "true");
    tabs[1].focus();
    assert.equal(tabKey(tabs[1], "End", { ctrlKey: true }), false);
    assert.equal(document.activeElement, tabs[1]);
    assert.equal(tabKey(tabs[1], "End"), true);
    assert.equal(document.activeElement, tabs[2]);
    assert.equal(selectedPanel(tabs[2]).textContent, "notes");
    assert.equal(tabs[2].hasAttribute("aria-hidden"), false);
    assert.equal(store.selectedContainer(area), "notes");
    const menu = host.querySelector<HTMLButtonElement>('[aria-label="Primary Side Bar Layout"]')!;
    assert.equal(tabKey(tabs[2], "F10", { shiftKey: true }), true);
    await Promise.resolve();
    const choices = () => [...document.querySelectorAll<HTMLButtonElement>('[role="menuitemradio"]')];
    const selection = () => choices().filter((item) => item.getAttribute("aria-checked") === "true")
      .map((item) => item.getAttribute("aria-label"));
    assert.deepEqual(selection(), ["Notes"]);
    const project = choices()[0];
    assert.equal(project.getAttribute("aria-label"), "Project");
    assert.equal(project.getAttribute("aria-checked"), "false");
    assert.equal(document.activeElement, project);
    assert.ok(tabKey(project, "Enter"));
    assert.equal(document.activeElement, tabs[0]);
    menu.click();
    await Promise.resolve();
    assert.equal(document.querySelector('[role="menu"] [aria-label="Closed"]'), null);
    assert.deepEqual(selection(), ["Project", "Catalog"]);
    const catalog = choices().find((item) => item.getAttribute("aria-label") === "Catalog")!;
    assert.equal(catalog.previousElementSibling?.getAttribute("role"), "separator");
    assert.ok(catalog.querySelector(".workbench-menu-check .workbench-icon"));
    catalog.focus();
    assert.ok(tabKey(catalog, "ArrowDown"));
    const details = choices().find((item) => item.getAttribute("aria-label") === "Details")!;
    assert.equal(document.activeElement, details);
    assert.equal(details.getAttribute("aria-checked"), "false");
    assert.ok(tabKey(details, " "));
    const children = selectedPanel(tabs[0]).querySelectorAll<HTMLButtonElement>('[role="tab"]');
    assert.deepEqual([...children].map((item) => item.title), ["Catalog", "Details"]);
    assert.equal(selectedPanel(children[1]).textContent, "details");
    assert.equal(selectedPanel(tabs[0]).tabIndex, -1);
    assert.equal(tabs[0].hasAttribute("aria-hidden"), false);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("a saved panel extent occupies no workspace until a view is open and the panel is visible", async () => {
  const store = createWorkbenchStore();
  store.configureLayout(
    [{ id: "jobs", defaultArea: "Panel", openByDefault: false }],
    [{ id: "empty", defaultArea: "Panel", views: [] }],
  );
  const { host, cleanup } = mount(() => (
    <AppShell
      leftPanelWidth="0px"
      rightPanelWidth="0px"
      canvas={<canvas />}
      panelSize="30%"
      panel={
        <Show when={store.selectedContainer("Panel")}>
          <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
        </Show>
      }
    />
  ));
  try {
    const workspace = host.querySelector<HTMLElement>(".app-workspace-area")!;
    const emptyRows = workspace.style.getPropertyValue("grid-template-rows");
    assert.ok(!workspace.querySelector(".app-workbench-panel-area"));
    store.revealContainer("Panel", "jobs");
    assert.equal(workspace.querySelector(".workbench-panel-tab")?.textContent, "jobs");
    assert.notEqual(workspace.style.getPropertyValue("grid-template-rows"), emptyRows);
    workspace.querySelector<HTMLButtonElement>('[aria-label="Close Panel"]')!.click();
    assert.ok(!workspace.querySelector(".app-workbench-panel-area"));
    assert.equal(workspace.style.getPropertyValue("grid-template-rows"), emptyRows);
    store.toggleArea("Panel");
    assert.equal(workspace.querySelector(".workbench-view-content")?.textContent, "jobs");
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("WorkbenchPanelArea flattens single non-stacked container views into one tab bar", () => {
  const store = createWorkbenchStore();
  store.replaceLayout(
    new ViewLayout([
      { id: "v.meas", defaultArea: "Panel", title: "Measurements", openByDefault: true },
      { id: "v.jobs", defaultArea: "Panel", title: "Jobs", openByDefault: true },
    ], [
      { id: "c.analysis", defaultArea: "Panel", views: ["v.meas", "v.jobs"], title: "Analysis" },
    ]),
  );
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    assert.equal(host.querySelectorAll('[role="tablist"]').length, 1);
    const list = host.querySelector<HTMLElement>('[role="tablist"][aria-label="Panel views"]')!;
    const tabs = [...list.querySelectorAll<HTMLButtonElement>('[role="tab"]')];
    assert.deepEqual(tabs.map((el) => el.textContent?.trim()), ["Measurements", "Jobs"]);
    const panel = selectedPanel(tabs[0]);
    assert.equal(panel.tabIndex, 0);
    Object.defineProperties(list, { clientWidth: { value: 64 }, scrollWidth: { value: 128 } });
    tabs.forEach((tab, i) => {
      Object.defineProperties(tab, { offsetLeft: { value: i * 64 }, offsetWidth: { value: 64 } });
    });
    tabs[1].click();
    assert.equal(selectedPanel(tabs[1]), panel);
    assert.equal(panel.textContent, "v.jobs");
    assert.equal(list.scrollLeft, 64);
    tabs[1].focus();
    assert.equal(tabKey(tabs[1], "ArrowRight"), true);
    assert.equal(document.activeElement, tabs[0]);
    assert.equal(list.scrollLeft, 0);
    assert.equal(selectedPanel(tabs[0]).textContent, "v.meas");
    assert.equal(tabKey(tabs[0], "ArrowLeft"), true);
    assert.equal(document.activeElement, tabs[1]);
    assert.equal(selectedPanel(tabs[1]).textContent, "v.jobs");
  } finally {
    cleanup();
  }
});

Deno.test("container and nested view tabs navigate independently and reveal closed views", () => {
  const store = createWorkbenchStore();
  store.replaceLayout(new ViewLayout([
    { id: "one", title: "First", defaultArea: "Panel" },
    { id: "two #2", title: "$(search) Second", defaultArea: "Panel" },
    { id: "log", title: "Log", defaultArea: "Panel", openByDefault: false },
  ], [{ id: "group", title: "Group", defaultArea: "Panel", views: ["one", "two #2"] }]));
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    const [group, log] = host.querySelectorAll<HTMLButtonElement>('[aria-label="Panel views"] [role="tab"]');
    const inner = () => host.querySelectorAll<HTMLButtonElement>('[aria-label="Views"] [role="tab"]');
    const [first, second] = inner();
    const parent = selectedPanel(group);
    assert.equal(parent.tabIndex, -1);
    assert.equal(parent.contains(selectedPanel(first)), true);
    assert.equal(selectedPanel(first).tabIndex, 0);
    assert.equal(second.getAttribute("aria-label"), "Second");
    first.focus();
    for (const modifier of [{ shiftKey: true }, { altKey: true }, { metaKey: true }, { isComposing: true }]) {
      assert.equal(tabKey(first, "End", modifier), false);
      assert.equal(document.activeElement, first);
    }
    assert.equal(tabKey(first, "End"), true);
    assert.equal(document.activeElement, second);
    assert.equal(selectedPanel(second).textContent, "two #2");
    assert.equal(selectedPanel(group), parent);
    store.setViewCollapsed("two #2", true);
    assert.equal(selectedPanel(second).textContent, "");
    second.click();
    assert.equal(selectedPanel(second).textContent, "two #2");

    group.focus();
    assert.equal(tabKey(group, "ArrowRight"), true);
    assert.equal(document.activeElement, log);
    assert.equal(selectedPanel(log).textContent, "log");
    assert.equal(inner().length, 0);
    assert.equal(tabKey(log, "Home"), true);
    assert.equal(document.activeElement, group);
    assert.equal(selectedPanel(group), parent);
    assert.equal(selectedPanel(inner()[1]).textContent, "two #2");
    inner()[1].focus();
    assert.equal(tabKey(inner()[1], "Home"), true);
    assert.equal(document.activeElement, inner()[0]);
    assert.equal(selectedPanel(inner()[0]).textContent, "one");
  } finally {
    cleanup();
  }
});

Deno.test("Inset panel actions operate on the selected view without replacing its saved tabs", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "records", defaultArea: "Panel", title: "Records" },
    { id: "queue", defaultArea: "Panel", title: "Queue" },
  ], [{ id: "tools", defaultArea: "Panel", views: ["records", "queue"] }]);
  store.revealView("queue");
  const saved = store.serializeLayout();
  store.setInsetSidebars(true);
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    const queue = host.querySelector<HTMLButtonElement>('[aria-label="Panel views"] [aria-label="Queue"]')!;
    const body = selectedPanel(queue);
    assert.ok(tabKey(queue, "F10", { shiftKey: true }));
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menu"][aria-label="View actions"] [aria-label="Collapse View"]')!.click();
    assert.equal(body.textContent, "");
    queue.click();
    assert.equal(body.textContent, "queue");
    host.querySelector<HTMLButtonElement>('button[aria-label="View actions"]')!.click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Focus panel content"]')!.click();
    assert.equal(document.activeElement, body);
    host.querySelector<HTMLButtonElement>('[aria-label="Maximize Panel"]')!.click();
    assert.ok(store.panelExtent().maximized);
    host.querySelector<HTMLButtonElement>('[aria-label="Restore Panel"]')!.click();
    assert.ok(tabKey(queue, "ArrowLeft"));
    assert.equal(body.textContent, "records");
    assert.ok(store.restoreLayout(saved));
    assert.equal(body.textContent, "queue");
  } finally {
    cleanup();
  }
});

Deno.test("inset panels keep both keyboard stops in the header and restore the chosen view after switching groups", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "results", defaultArea: "Panel", title: "Results" },
    { id: "queue", defaultArea: "Panel", title: "Jobs" },
    { id: "selection", defaultArea: "Panel", title: "Selection" },
    { id: "notices", defaultArea: "Panel", title: "Notifications" },
  ], [
    { id: "analysis", defaultArea: "Panel", title: "Analysis", views: ["results", "queue", "selection"] },
    { id: "activity", defaultArea: "Panel", title: "Activity", views: ["notices"] },
  ]);
  store.setInsetSidebars(true);
  store.revealView("queue");
  const saved = store.serializeLayout();
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    const header = host.querySelector("header")!;
    const [analysis, activity, results, jobs, selection] = header.querySelectorAll<HTMLButtonElement>('[role="tab"]');
    assert.deepEqual([analysis, activity, results, jobs, selection].map((button) => button.title),
      ["Analysis", "Activity", "Results", "Jobs", "Selection"]);
    assert.equal(host.querySelectorAll('[role="tablist"]').length, 2);
    const body = selectedPanel(jobs);
    assert.ok(selectedPanel(analysis).contains(body));
    assert.equal(body.textContent, "queue");

    const strip = header.querySelector<HTMLElement>(".workbench-panel-tabs")!;
    Object.defineProperty(strip, "clientWidth", { value: 140 });
    for (const tab of strip.querySelectorAll("button")) Object.defineProperty(tab, "offsetWidth", { value: 64 });
    assert.ok(tabKey(jobs, "End"));
    assert.equal(document.activeElement, selection);
    assert.equal(selectedPanel(selection).textContent, "selection");
    assert.equal(analysis.hasAttribute("aria-hidden"), false);
    assert.equal(selection.hasAttribute("aria-hidden"), false);
    assert.equal(results.getAttribute("aria-hidden"), "true");
    assert.ok(tabKey(selection, "F10", { shiftKey: true }));
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-label="Results"]')!.click();
    assert.equal(selectedPanel(results).textContent, "results");
    assert.equal(results.hasAttribute("aria-hidden"), false);
    assert.ok(tabKey(analysis, "ArrowRight"));
    assert.equal(document.activeElement, activity);
    assert.equal(selectedPanel(activity).textContent, "notices");
    assert.equal(header.querySelectorAll('[role="tablist"]').length, 1);
    assert.ok(tabKey(activity, "Home"));
    assert.equal(selectedPanel(analysis).textContent, "results");
    assert.ok(store.restoreLayout(saved));
    const restored = header.querySelector<HTMLButtonElement>('[aria-label="Jobs"]')!;
    assert.equal(selectedPanel(restored).textContent, "queue");
    header.querySelector<HTMLButtonElement>('[aria-label="View actions"]')!.click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Focus panel content"]')!.click();
    assert.equal(document.activeElement, selectedPanel(restored));
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("default panel context gestures target inactive tabs without revealing them or invoking the active view", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "a", title: "First", defaultArea: "Panel" },
    { id: "b", title: "Second", defaultArea: "Panel", moveTargets: ["other"] },
    { id: "c", title: "Third", defaultArea: "Panel" },
  ], [
    { id: "group", title: "Group", defaultArea: "Panel", views: ["a", "b"] },
    { id: "other", title: "Other", defaultArea: "Panel", views: ["c"] },
  ]);
  const invoked: string[] = [];
  store.addAction({
    id: "test.inspect", title: "Inspect target", placements: [{ surface: "view.title", group: 0, order: 0 }],
  }, ({ view }) => { invoked.push(view!); });
  const { host, cleanup } = mount(() => <WorkbenchPanelArea store={store} renderView={(id) => <input aria-label={id} />} />);
  try {
    const second = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Second"]')!;
    const other = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Other"]')!;
    const action = (name: string) => document.querySelector<HTMLButtonElement>(`[role="menuitem"][aria-label="${name}"]`)!;
    const original = store.serializeLayout();
    second.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    await Promise.resolve();
    action("Inspect target").click();
    assert.deepEqual(invoked, ["b"]);
    assert.equal(store.serializeLayout(), original);
    assert.ok(!tabKey(second, "F10", { ctrlKey: true, shiftKey: true }));
    assert.ok(tabKey(second, "F10", { shiftKey: true }));
    await Promise.resolve();
    assert.equal(action("Reset View Location"), null);
    action("Move View…").click();
    assert.equal(store.serializeLayout(), original);
    assert.ok(store.quickPick()?.results.some(({ item }) => item.title === "Move Before First"));
    store.dismissQuickPick();

    assert.ok(tabKey(other, "ContextMenu"));
    await Promise.resolve();
    assert.equal(store.serializeLayout(), original);
    assert.equal(action("Move Group to Primary Side Bar"), null);
    action("Move Other to Primary Side Bar").click();
    assert.equal(store.containerArea("other"), "PrimarySideBar");
    assert.equal(store.preferredView("group"), "a");

    const active = host.querySelector<HTMLButtonElement>('[role="tab"][aria-selected="true"]')!;
    assert.ok(tabKey(active, "ContextMenu"));
    await Promise.resolve();
    const stale = action("Collapse View");
    store.revealView("b");
    assert.equal(document.querySelector('[role="menu"]'), null);
    stale.click();
    assert.equal(store.viewCollapsed("a"), false);
    assert.equal(store.viewCollapsed("b"), false);
  } finally {
    cleanup();
  }
});

Deno.test("a moved pane's merged heading can reset just that view without moving its new neighbours", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "records", title: "Records", defaultArea: "Panel", moveTargets: ["mount"] },
    { id: "queue", title: "Queue", defaultArea: "Panel", fixedContainer: true },
    { id: "files", title: "Files", defaultArea: "PrimarySideBar" },
  ], [
    { id: "home", defaultArea: "Panel", views: ["records", "queue"] },
    { id: "mount", title: "Primary Side Bar", defaultArea: "PrimarySideBar", views: [], policy: { explicitMembers: true } },
  ]);
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, "PrimarySideBar");
    return <>
      <WorkbenchActivityBar store={store} />
      <SideBarTabs tabs={tabs} />
      <WorkbenchViewContainer tabs={tabs} />
      <WorkbenchPanelArea store={store} />
    </>;
  });
  try {
    assert.ok(store.moveView("records", "mount"));
    const heading = host.querySelector<HTMLElement>('[role="heading"]')!;
    assert.equal(heading.textContent, "Records");
    assert.equal(heading.dataset.dockView, "records");
    assert.equal(heading.dataset.dockContainer, "mount");
    assert.ok(tabKey(heading, "F10", { shiftKey: true }));
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Reset View Location"]')!.click();
    assert.equal(store.viewContainer("records"), "home");
    assert.equal(store.viewContainer("queue"), "home");
    assert.equal(store.viewContainer("files"), "files");
    assert.equal(heading.textContent, "Files");
    const tab = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Records"]')!;
    assert.equal(document.activeElement, selectedPanel(tab));
  } finally {
    cleanup();
  }
});

Deno.test("stack resizing skips collapsed siblings, commits once and preserves the chosen section when unstacking", async () => {
  const published: string[] = [];
  const store = createWorkbenchStore({ onLayoutChange: (snapshot) => published.push(snapshot) });
  store.configureLayout([
    { id: "one", title: "One", defaultArea: "Panel" },
    { id: "two", title: "Two", defaultArea: "Panel" },
    { id: "three", title: "Three", defaultArea: "Panel" },
  ], [{ id: "group", title: "Group", defaultArea: "Panel", views: ["one", "two", "three"] }]);
  const { host, cleanup } = mount(() => <WorkbenchPanelArea store={store} renderView={(id) => <input aria-label={id} />} />);
  try {
    const command = (label: string) => document.querySelector<HTMLButtonElement>(`[role="menuitem"][aria-label="${label}"]`)!;
    host.querySelector<HTMLButtonElement>('[aria-label="View actions"]')!.click();
    await Promise.resolve();
    command("Stack Views").click();
    const sections = host.querySelectorAll<HTMLElement>(".workbench-view-section");
    const headers = host.querySelectorAll<HTMLButtonElement>(".workbench-section-header");
    assert.equal(host.querySelectorAll(".workbench-stack-sash").length, 2);
    headers[1].click();
    assert.equal(headers[1].getAttribute("aria-expanded"), "false");
    assert.equal(host.querySelectorAll(".workbench-stack-sash").length, 1);
    const handle = host.querySelector<HTMLElement>('[role="separator"][aria-label="Resize One and Three"]')!;
    assert.ok(!tabKey(handle, "ArrowDown", { altKey: true }));
    assert.ok(tabKey(handle, "ArrowDown"));
    assert.equal(handle.getAttribute("aria-valuenow"), "55");
    assert.equal(store.stackWeight("two"), 1);
    assert.ok(store.stackWeight("one") > store.stackWeight("three"));
    const before = published.length;
    for (const section of [sections[0], sections[2]]) {
      section.getBoundingClientRect = () => new DOMRect(0, 0, 120, 100);
    }
    const pointer = (type: string, clientY: number) => handle.dispatchEvent(new PointerEvent(type, {
      pointerId: 7, bubbles: true, cancelable: true, clientY, button: 0,
    }));
    pointer("pointerdown", 100);
    pointer("pointermove", 130);
    assert.equal(published.length, before);
    assert.ok(tabKey(handle, "Escape"));
    pointer("pointerup", 130);
    assert.equal(published.length, before);
    pointer("pointerdown", 100);
    pointer("pointermove", 80);
    pointer("pointerup", 80);
    assert.equal(published.length, before + 1);
    assert.equal(handle.getAttribute("aria-valuenow"), "45");
    assert.equal(store.stackWeight("two"), 1);
    assert.equal(store.viewCollapsed("two"), true);
    assert.ok(tabKey(headers[1], "F10", { shiftKey: true }));
    await Promise.resolve();
    command("Unstack Views").click();
    const collapsed = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Two"]')!;
    assert.equal(document.activeElement, collapsed);
    assert.equal(selectedPanel(collapsed).tabIndex, -1);
    assert.equal(store.viewCollapsed("two"), true);
    collapsed.click();
    assert.ok(selectedPanel(collapsed).querySelector('[aria-label="two"]'));
  } finally {
    cleanup();
  }
});

Deno.test("a cramped mixed header yields the parent stop to overflow and keeps provider pages selectable, not movable", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "other", title: "Other", defaultArea: "Panel" },
    { id: "alpha", title: "Alpha", defaultArea: "Panel" },
    { id: "beta", title: "Beta", defaultArea: "Panel" },
  ], [
    { id: "output", title: "Output", defaultArea: "Panel", views: ["other"] },
    { id: "forms", title: "Forms", defaultArea: "Panel", views: ["alpha", "beta"], policy: { hostManaged: true } },
  ]);
  store.setInsetSidebars(true);
  store.revealView("alpha");
  const { host, cleanup } = mount(() => <WorkbenchPanelArea store={store} />);
  try {
    const strip = host.querySelector<HTMLElement>(".workbench-panel-tabs")!;
    const more = host.querySelector<HTMLButtonElement>('[aria-label="View actions"]')!;
    const choices = strip.querySelectorAll<HTMLButtonElement>('[role="tab"]');
    Object.defineProperty(strip, "clientWidth", { value: 38 });
    Object.defineProperty(more, "offsetWidth", { value: 24 });
    for (const tab of choices) Object.defineProperty(tab, "offsetWidth", { value: 36 });
    assert.ok(tabKey(choices[2], "End"));
    assert.equal(document.activeElement, choices[3]);
    assert.equal(choices[3].getAttribute("aria-selected"), "true");
    assert.deepEqual([...strip.querySelectorAll('[tabindex="0"]')], [choices[3]]);
    assert.equal(choices[1].getAttribute("aria-hidden"), "true");
    more.click();
    await Promise.resolve();
    const menu = document.querySelector('[role="menu"]')!;
    for (const label of ["Move View…", "Collapse View", "Stack Views", "Reset View Location"]) {
      assert.equal(menu.querySelector(`[aria-label="${label}"]`), null);
    }
    menu.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-label="Output"]')!.click();
    assert.equal(store.selectedContainer("Panel"), "output");
    assert.equal(choices[0].getAttribute("aria-hidden"), null);
    assert.equal(choices[0].tabIndex, 0);
  } finally {
    cleanup();
  }
});

Deno.test("Assistant keeps typed drafts and explicit context through streaming and a failed send", () => {
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "remote", model: "", phase: "running", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [{ id: "a", title: "First" }],
    messages: [], approval: null, providers: [{ id: "remote", label: "Remote", login: false }],
  });
  const commands: AgentCommand[] = [];
  let accepting = true;
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { commands.push(command); return accepting; }} />
  ));
  try {
    const input = host.querySelector("textarea")!;
    const key = (key: string, shiftKey = false) =>
      input.dispatchEvent(new KeyboardEvent("keydown", { key, shiftKey, bubbles: true, cancelable: true }));
    input.focus();
    input.value = "Next\nrequest";
    input.dispatchEvent(new Event("input", { bubbles: true }));
    input.setSelectionRange(2, 5);
    setState({ ...state(), revision: 2, messages: [{ role: "assistant", text: "<img src=x>", images: 0 }] });
    assert.equal(document.activeElement, input);
    assert.equal(input.selectionStart, 2);
    assert.equal(input.selectionEnd, 5);
    assert.equal(host.querySelector("img"), null);
    assert.match(host.querySelector('[role="log"]')!.textContent!, /<img src=x>/);
    assert.ok(key("Enter", true));
    key("Enter");
    key("Escape");
    key("Escape");
    assert.deepEqual(commands, [{ op: "cancel" }]);
    setState({ ...state(), revision: 3, phase: "cancelled" });
    const context = host.querySelector<HTMLInputElement>('input[type="checkbox"]')!;
    context.click();
    accepting = false;
    key("Enter");
    assert.equal(input.value, "Next\nrequest");
    assert.ok(context.checked);
    assert.ok(host.querySelector('[role="alert"]'));
    accepting = true;
    key("Enter");
    assert.deepEqual(commands.at(-1), { op: "send", text: "Next\nrequest", selection: true });
    assert.equal(input.value, "");
    assert.equal(context.checked, false);
    assert.equal(host.querySelector('[role="alert"]'), null);
  } finally {
    cleanup();
  }
});

Deno.test("Assistant never reuses an approval button for a new request and permits a refused decision to retry", () => {
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "remote", model: "", phase: "approval", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [{ id: "a", title: "First" }], messages: [],
    approval: { id: "first", name: "rename", arguments: "{}" }, providers: [{ id: "remote", label: "Remote", login: true }],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  try {
    assert.equal(host.querySelector('[aria-label="Tool permissions"]'), null);
    assert.equal(host.querySelector(".wb-agent-approval")!.textContent!.includes("Allow for session"), false);
    const first = host.querySelector<HTMLButtonElement>(".wb-agent-approval .wb-view-primary")!;
    setState({ ...state(), revision: 2, approval: { id: "second", name: "edit_record", arguments: "<button/>" } });
    assert.equal(first.isConnected, false);
    first.click();
    assert.deepEqual(sent, []);
    assert.match(host.querySelector(".wb-agent-approval")!.textContent!, /Edit record/);
    assert.equal(host.querySelector(".wb-agent-operation")!.getAttribute("title"), "edit_record");
    assert.equal(host.querySelector("pre")!.textContent, "<button/>");
    const next = host.querySelector<HTMLButtonElement>(".wb-agent-approval .wb-view-primary")!;
    next.click();
    next.click();
    assert.deepEqual(sent, [{ op: "approve", approval: "second" }]);
    setState({ ...state(), status: "The selection changed" });
    host.querySelector<HTMLButtonElement>(".wb-agent-approval button")!.click();
    assert.deepEqual(sent.at(-1), { op: "reject", approval: "second" });
  } finally {
    cleanup();
  }
});

Deno.test("Assistant edits the selected registration without discarding a draft or retargeting a removed tool", () => {
  const wrapper = {
    id: "host-1", name: "run_action", source: "host", description: "Run a command",
    rule: "default", effective: "ask", alwaysAsk: true,
  } as const;
  const remote = {
    id: "sdk-1", name: "measure", source: "remote", description: "<button>Measure</button>",
    rule: "default", effective: "ask", alwaysAsk: false,
  } as const;
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "local", model: "", phase: "idle", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [{ id: "a", title: "First" }], providers: [],
    messages: [{ role: "assistant", text: "Review the result", images: 0 }], approval: null,
    access: "standard", tools: [wrapper, remote],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  const select = (label: string) => host.querySelector<HTMLSelectElement>(`select[aria-label="${label}"]`)!;
  function choose(control: HTMLSelectElement, value: string) {
    control.focus();
    control.value = value;
    control.dispatchEvent(new Event("change", { bubbles: true }));
  }
  try {
    const input = host.querySelector("textarea")!;
    input.value = "Keep this draft";
    input.dispatchEvent(new Event("input", { bubbles: true }));
    input.setSelectionRange(1, 6);
    host.querySelector<HTMLInputElement>('input[type="checkbox"]')!.click();
    const history = host.querySelector<HTMLElement>('[role="log"]')!;
    history.scrollTop = 37;
    const open = host.querySelector<HTMLButtonElement>('button[aria-label="Tool permissions"]')!;
    open.click();
    assert.ok(input.closest("[hidden]"));
    assert.equal(document.activeElement, select("Tool access"));
    assert.equal(select("Tool access").querySelector('[value="dangerous"]'), null);
    assert.equal(select("Permission").querySelector('[value="allow"]'), null);
    const reset = host.querySelector<HTMLButtonElement>(".wb-agent-permissions .wb-view-action")!;
    assert.ok(reset.disabled);
    reset.click();
    choose(select("Tool access"), "standard");
    choose(select("Permission"), "default");
    assert.deepEqual(sent, []);
    choose(select("Tool"), remote.id);
    const description = host.querySelector('[aria-label="Tool description"]')!;
    assert.equal(description.textContent, remote.description);
    assert.equal(description.querySelector("button"), null);
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /Remote SDK/);
    const rule = select("Permission");
    choose(rule, "allow");
    assert.deepEqual(sent, [{ op: "permission", tool: remote.id, rule: "allow" }]);
    assert.equal(rule.value, "default");
    assert.equal(document.activeElement, rule);
    const allowed = { ...remote, rule: "allow", effective: "allow" } as const;
    setState({ ...state(), revision: 2, tools: [allowed, wrapper] });
    assert.equal(select("Tool").value, remote.id);
    assert.equal(rule.value, "allow");
    assert.ok(!reset.disabled);
    choose(select("Tool access"), "off");
    assert.deepEqual(sent.at(-1), { op: "access", access: "off" });
    setState({ ...state(), revision: 3, access: "off", tools: [{ ...allowed, effective: "deny" }] });
    assert.equal(rule.value, "allow");
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /Effective: Blocked/);
    reset.click();
    assert.deepEqual(sent.at(-1), { op: "resetPermissions" });
    rule.focus();
    setState({ ...state(), revision: 4, access: "standard", tools: [{ ...remote, id: "sdk-2" }] });
    assert.ok(reset.disabled);
    assert.equal(document.activeElement, select("Tool"));
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /no longer registered/);
    choose(select("Tool"), "sdk-2");
    choose(rule, "allow");
    assert.equal(sent.length, 3);
    assert.equal(select("Permission").value, "default");
    setState({ ...state(), revision: 5, phase: "running" });
    assert.ok(select("Permission").disabled && select("Tool access").disabled && reset.disabled);
    select("Tool").dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
    assert.equal(document.activeElement, open);
    assert.equal(sent.length, 3);
    assert.equal(input.closest("[hidden]"), null);
    assert.equal(input.selectionStart, 1);
    assert.equal(input.selectionEnd, 6);
    assert.equal(history.scrollTop, 37);
    setState({ ...state(), revision: 6, phase: "idle" });
    input.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    assert.deepEqual(sent.at(-1), { op: "send", text: "Keep this draft", selection: true });
  } finally {
    cleanup();
  }
});

Deno.test("Assistant requires fresh consent to skip prompts and restores Standard without resetting tool rules", () => {
  const dispatcher = {
    id: "dispatch", name: "project_action", description: "Run an application command", source: "host",
    rule: "default", effective: "ask", alwaysAsk: true,
  } as const;
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "local", model: "", phase: "idle", status: "", account: "",
    connected: true, canUndo: false, models: [], providers: [], conversations: [], messages: [], approval: null,
    access: "standard", dangerousAvailable: true, tools: [dispatcher],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  const button = (label: string) => Array.from(host.querySelectorAll<HTMLButtonElement>("button"))
    .find((item) => item.textContent?.trim() === label || item.getAttribute("aria-label") === label)!;
  function requestSkip() {
    const access = host.querySelector<HTMLSelectElement>('select[aria-label="Tool access"]')!;
    access.focus();
    access.value = "dangerous";
    access.dispatchEvent(new Event("change", { bubbles: true }));
    assert.equal(access.value, "standard");
    assert.equal(document.activeElement, button("Cancel"));
    return access;
  }
  try {
    button("Tool permissions").click();
    const access = requestSkip();
    assert.match(button("Cancel").getAttribute("aria-description")!, /edit your project or disclose data/);
    button("Cancel").click();
    assert.equal(document.activeElement, access);
    requestSkip();
    button("Cancel").dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
    assert.equal(document.activeElement, access);
    requestSkip();
    const expired = button("Enable without prompts");
    setState({ ...state(), revision: 2, dangerousAvailable: false });
    assert.equal(document.activeElement, access);
    assert.equal(access.querySelector('[value="dangerous"]'), null);
    expired.click();
    setState({ ...state(), revision: 3, dangerousAvailable: true });
    requestSkip();
    const abandoned = button("Enable without prompts");
    button("Back to chat").click();
    button("Tool permissions").click();
    const reopened = requestSkip();
    abandoned.click();
    assert.deepEqual(sent, []);
    const confirm = button("Enable without prompts");
    confirm.click();
    confirm.click();
    assert.deepEqual(sent, [{ op: "dangerouslySkipPermissions" }]);
    assert.equal(reopened.value, "standard");
    setState({ ...state(), revision: 4, access: "dangerous", tools: [{ ...dispatcher, effective: "allow" }] });
    assert.equal(reopened.value, "dangerous");
    assert.ok(!button("Reset permissions").disabled);
    assert.match(host.querySelector(".wb-agent-permissions")!.textContent!, /Effective: Allowed/);
    assert.equal(host.querySelector('select[aria-label="Permission"] option[value="allow"]'), null);
    assert.match(host.querySelector(".wb-agent-danger")!.textContent!, /Approvals skipped/);
    button("Back to chat").click();
    const restore = button("Restore approvals");
    setState({ ...state(), revision: 5, phase: "running" });
    assert.ok(restore.disabled);
    const stop = button("Stop");
    assert.ok(!stop.disabled);
    assert.equal(stop.getAttribute("aria-keyshortcuts"), "Escape");
    assert.ok(stop.querySelector(".workbench-icon"));
    assert.ok(!stop.textContent?.includes("Stop"));
    stop.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    assert.equal(document.querySelector('[role="tooltip"]')?.textContent, "Stop (Escape)");
    setState({ ...state(), revision: 6, phase: "idle" });
    restore.click();
    assert.deepEqual(sent.at(-1), { op: "access", access: "standard" });
    setState({ ...state(), revision: 7, access: "standard", tools: [dispatcher] });
    assert.equal(host.querySelector(".wb-agent-danger"), null);
  } finally {
    cleanup();
  }
});

Deno.test("Assistant surfaces a new review over permissions and grants only the current eligible approval", async () => {
  const tool = {
    id: "py-1", name: "measure_cells", source: "python", description: "Measure cells",
    rule: "default", effective: "ask", alwaysAsk: false,
  } as const;
  const approval = { id: "review-1", name: tool.name, arguments: "{}" };
  const [state, setState] = createSignal<AgentSnapshot>({
    revision: 1, conversation: "a", provider: "local", model: "", phase: "running", status: "", account: "",
    connected: true, canUndo: false, models: [], conversations: [], messages: [], approval: null,
    providers: [], access: "ask", tools: [tool],
  });
  const sent: AgentCommand[] = [];
  const { host, cleanup } = mount(() => (
    <Assistant state={state()} send={(command) => { sent.push(command); return true; }} />
  ));
  const grant = () => Array.from(host.querySelectorAll<HTMLButtonElement>(".wb-agent-approval button"))
    .find((button) => button.textContent === "Allow for session");
  try {
    const toggle = host.querySelector<HTMLButtonElement>('button[aria-label="Tool permissions"]')!;
    toggle.click();
    const back = host.querySelector<HTMLButtonElement>('button[aria-label="Back to chat"]')!;
    assert.equal(document.activeElement, back);
    back.click();
    assert.equal(document.activeElement, toggle);
    toggle.click();
    setState({ ...state(), revision: 2, phase: "approval", approval });
    await Promise.resolve();
    assert.equal(document.activeElement, host.querySelector('[aria-label="Operation arguments"]'));
    assert.equal(grant(), undefined);
    setState({ ...state(), revision: 3, access: "standard", tools: [{ ...tool, alwaysAsk: true }] });
    assert.equal(grant(), undefined);
    setState({ ...state(), revision: 4, tools: [tool] });
    const stale = grant()!;
    setState({ ...state(), revision: 5, approval: { ...approval, id: "review-2" } });
    stale.click();
    assert.deepEqual(sent, []);
    grant()!.click();
    assert.deepEqual(sent, [{ op: "allow", approval: "review-2" }]);
    assert.equal(document.activeElement, host.querySelector("textarea"));
    setState({ ...state(), status: "The active editor changed" });
    assert.match(host.querySelector(".wb-agent-approval")!.textContent!, /active editor changed/);
    grant()!.click();
    assert.equal(sent.length, 2);
  } finally {
    cleanup();
  }
});

Deno.test("Jobs uses host empty actions only when available and routes running commands to the bound queue", () => {
  const store = createWorkbenchStore();
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const [connected, setConnected] = createSignal(true);
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, connected);
  const { config, error } = parseUiConfig({
    schemaVersion: 1,
    contributions: { actions: [{ id: "launch", title: "Start processing" }] },
    views: {
      queue: {
        kind: "jobs", jobsBinding: "worker",
        collection: {
          id: "queue", label: "Queue", scope: "session", message: "No pending work.",
          emptyAction: { id: "launch", label: "Start a run..." },
        },
      },
    },
  });
  assert.ok(config, error);
  applyUiConfigToRuntime({
    config, workbenchStore: store, onAction: sender.invokeAction,
    setServerDefaultVSCodeTheme() {}, setColorCustomizations() {},
  });
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => renderView("queue"));
  try {
    const button = () => host.querySelector("button");
    assert.equal(host.querySelector('[role="status"]')?.textContent, "No pending work.");
    assert.equal(button()?.textContent, "Start a run...");
    store.setRemoteActionStatuses({ launch: { enabled: false, disabledReason: "Busy" } });
    assert.ok(button()?.disabled);
    assert.equal(button()?.title, "Busy");
    button()!.click();
    assert.deepEqual(sent, []);
    store.setRemoteActionStatuses({ launch: { visible: false } });
    assert.equal(button(), null);
    store.clearRemoteActionStatuses();
    setConnected(false);
    assert.equal(button(), null);
    setConnected(true);
    button()!.click();
    assert.deepEqual(sent.pop(), {
      type: "WorkbenchActionInvokeMessage", id: "launch", context: { view: "queue", scope: "session", item: undefined },
    });
    store.setJobs({ worker: {
      viewId: "worker", revision: 1,
      entries: [{
        id: "run", label: "Build", phase: "", error: "", fraction: 0,
        running: true, finished: false, cancelled: false, cancellable: true,
      }],
    } });
    assert.equal(button()?.textContent, "Cancel");
    button()!.click();
    assert.deepEqual(sent.pop(), { type: "WorkbenchJobCommandMessage", viewId: "worker", jobId: "run", command: "cancel" });
    store.removeAction("launch");
    store.setJobs({ worker: { viewId: "worker", revision: 2, entries: [] } });
    assert.equal(host.querySelector('[role="status"]')?.textContent, "No pending work.");
    assert.equal(button(), null);
  } finally {
    cleanup();
  }
});

Deno.test("Jobs row open targets the displayed job, never a replacement row or queue", () => {
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const store = createWorkbenchStore({ onActionInvoke: sender.invokeAction });
  const bridge = createLayer1BridgeState();
  bridge.setLayer1Active(true);
  const [connected, setConnected] = createSignal(true);
  const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, connected);
  store.setViewKinds({ queue: "jobs" });
  store.setViewBindings({ queue: "worker" });
  store.setCollections({
    queue: { id: "queue", label: "Jobs", state: "Ready", scope: "session", primaryId: "other", rows: [] },
  });
  const job = {
    id: "run-1", label: "Build", phase: "", error: "", fraction: 0,
    running: true, finished: false, cancelled: false, cancellable: true,
  };
  store.setJobs({ worker: { viewId: "worker", revision: 1, entries: [job] } });
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => renderView("queue"));
  try {
    const open = () => host.querySelector<HTMLButtonElement>('button[aria-label="Open task Build"]');
    assert.equal(open(), null);
    store.addAction({
      id: "inspect", title: "Open task",
      placements: [{ surface: "jobs.queue.open", group: 0, order: 0 }],
    });
    store.openQuickAccess(">");
    assert.equal(store.quickPick()!.prompt.items.some(({ id }) => id === "inspect"), false);
    store.dismissQuickPick();
    const first = open()!;
    first.focus();
    store.setJobs({ worker: { viewId: "worker", revision: 2, entries: [{ ...job, fraction: 0.5 }] } });
    assert.equal(document.activeElement, first);
    const replacement = { ...job, id: "run-2", running: false, finished: true };
    store.setJobs({
      worker: { viewId: "worker", revision: 3, entries: [replacement] },
      archive: { viewId: "archive", revision: 1, entries: [replacement] },
    });
    first.click();
    const second = open()!;
    second.click();
    assert.deepEqual(sent, [{
      type: "WorkbenchActionInvokeMessage", id: "inspect",
      context: { view: "queue", scope: "session", item: "run-2" },
    }]);
    sent.length = 0;
    store.setViewBindings({ queue: "archive" });
    second.click();
    store.setRemoteActionStatuses({ inspect: { enabled: false, disabledReason: "Busy" } });
    assert.ok(open()!.disabled);
    assert.equal(open()!.title, "Busy");
    open()!.click();
    store.setRemoteActionStatuses({ inspect: { visible: false } });
    assert.equal(open(), null);
    store.clearRemoteActionStatuses();
    assert.ok(open());
    setConnected(false);
    assert.equal(open(), null);
    assert.deepEqual(sent, []);
    setConnected(true);
    host.querySelector<HTMLButtonElement>('[aria-label="Dismiss Build"]')!.click();
    assert.deepEqual(sent, [{ type: "WorkbenchJobCommandMessage", viewId: "archive", jobId: "run-2", command: "dismiss" }]);
  } finally {
    cleanup();
  }
});

Deno.test("JobsView renders empty state when there are no jobs", () => {
  const { host, cleanup } = mount(() => (
    <JobsView
      snapshot={{ viewId: "tasks", revision: 1, entries: [] }}
      sendJobCommand={() => {}}
    />
  ));
  try {
    assert.equal(host.querySelector(".workbench-view-empty")?.textContent, "No jobs.");
    assert.equal(host.querySelector("ul.wb-jobs"), null);
  } finally {
    cleanup();
  }
});

Deno.test("Viewport2DView samples slow brush drags, renders measure HUD, distinguishes right-click vs right-drag, and ignores remote camera echoes during pan", () => {
  const commands: Viewport2DCommand[] = [];
  const baseState: Viewport2DState = {
    viewId: "map",
    revision: 1,
    camera: { centerX: 50, centerY: 50, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    activeTool: "select",
    unitName: "um",
    unitsPerWorld: 2,
    layers: [],
    vectors: [],
  };
  const [state, setState] = createSignal(baseState);
  let contextBubbled = false;
  let contextDefaultPrevented: boolean | null = null;
  const { host, cleanup } = mount(() => (
    <div
      onContextMenu={(event) => {
        contextBubbled = true;
        contextDefaultPrevented = event.defaultPrevented;
      }}
    >
      <Viewport2DView
        state={state()}
        invalidations={{}}
        consumeInvalidations={() => ({})}
        server=""
        sendViewport2DCommand={(command) => commands.push(command)}
      />
    </div>
  ));
  try {
    const canvas = host.querySelector("canvas")!;
    Object.defineProperty(canvas, "getBoundingClientRect", {
      value: () => ({ left: 0, top: 0, width: 100, height: 100, right: 100, bottom: 100 }),
    });
    const canvasExt = canvas as unknown as Record<string, unknown>;
    if (!canvasExt.setPointerCapture) canvasExt.setPointerCapture = () => {};
    if (!canvasExt.hasPointerCapture) canvasExt.hasPointerCapture = () => false;
    if (!canvasExt.releasePointerCapture) canvasExt.releasePointerCapture = () => {};
    const pointer = (type: string, clientX: number, clientY: number, button = 0) =>
      canvas.dispatchEvent(new PointerEvent(type, { clientX, clientY, button, pointerId: 1, bubbles: true }));
    const buttonByLabel = (label: string) =>
      host.querySelector<HTMLButtonElement>(`button[aria-label="${label}"]`)!;

    // 1. Slow brush drag moving 1px per move event still accumulates points every >=2px from lastSample.
    buttonByLabel("Brush").click();
    pointer("pointerdown", 10, 10, 0);
    pointer("pointermove", 11, 10, 0);
    pointer("pointermove", 12, 10, 0);
    pointer("pointermove", 13, 10, 0);
    pointer("pointermove", 14, 10, 0);
    pointer("pointerup", 14, 10, 0);
    const brushCmd = commands.at(-1)!;
    assert.equal(brushCmd.command, "createGeometry");
    assert.equal(brushCmd.tool, "brush");
    assert.equal(brushCmd.geometry?.points.length, 3);

    // 2. Measure tool renders visible HUD readout and clears on Escape.
    buttonByLabel("Measure").click();
    pointer("pointerdown", 50, 50, 0);
    pointer("pointermove", 53, 54, 0);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "10 µm");
    pointer("pointerup", 53, 54, 0);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "10 µm");
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    assert.equal(host.querySelector(".rvis-viewport2d-measure"), null);

    const pixels: Viewport2DState = { ...baseState, activeTool: "measure", unitName: "px", unitsPerWorld: 1 };
    setState({ ...pixels, micronsPerWorld: { x: .25, y: .5 } });
    pointer("pointerdown", 50, 50);
    pointer("pointermove", 62, 58);
    pointer("pointerup", 62, 58);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "5 µm");
    setState(pixels);
    assert.equal(host.querySelector(".rvis-viewport2d-measure"), null);
    pointer("pointerdown", 50, 50);
    pointer("pointermove", 53, 54);
    pointer("pointerup", 53, 54);
    assert.equal(host.querySelector(".rvis-viewport2d-measure")?.textContent, "5 px");

    // 3. Stationary right-click bubbles contextmenu without preventDefault; right-drag prevents contextmenu.
    contextBubbled = false;
    contextDefaultPrevented = null;
    pointer("pointerdown", 40, 40, 2);
    pointer("pointerup", 40, 40, 2);
    canvas.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    assert.equal(contextBubbled, true);
    assert.equal(contextDefaultPrevented, false);

    contextBubbled = false;
    contextDefaultPrevented = null;
    pointer("pointerdown", 40, 40, 2);
    pointer("pointermove", 50, 40, 2);
    pointer("pointerup", 50, 40, 2);
    canvas.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    assert.equal(contextBubbled, true);
    assert.equal(contextDefaultPrevented, true);

    // 4. A remote snapshot changes tool and calibration without interrupting a local pan.
    pointer("pointerdown", 50, 50, 1);
    pointer("pointermove", 65, 50, 1);
    setState({ ...baseState, revision: 2 });
    assert.equal(canvas.dataset.tool, "select");
    assert.equal(host.querySelector(".rvis-viewport2d-measure"), null);
    pointer("pointerup", 65, 50, 1);
    assert.equal(commands.at(-1)?.command, "setCamera");
    assert.equal(commands.at(-1)?.camera?.centerX, 25);
  } finally {
    cleanup();
  }
});

Deno.test("Bridged collection rows activate once without replacing selection or swallowing disclosure", () => {
  const store = createWorkbenchStore();
  const state = createLayer1BridgeState();
  state.setLayer1Active(true);
  const sent: unknown[] = [];
  const sender = createLayer1Sender((message) => sent.push(message));
  const live = createLayer1ViewInteractions(store, createDocumentStore(), state, sender, () => true);
  const files = {
    id: "files", label: "Files", scope: "folder:7", tree: true, state: "Ready" as const,
    primaryId: "folder", selectedIds: ["folder"], rowActivation: true,
    rows: [
      { id: "folder", title: "Folder", depth: 0, expanded: true },
      { id: "file", title: "File", depth: 1, parent: "folder" },
      { id: "offline", title: "Offline", depth: 0, disabledReason: "Missing" },
    ],
  };
  store.setCollections({ files });
  const renderView = createWorkbenchViewRenderer(store, false, live);
  const { host, cleanup } = mount(() => renderView("files"));
  try {
    const [folder, file, offline] = host.querySelectorAll<HTMLElement>('[role="treeitem"]');
    const click = (row: Element, detail: number) =>
      row.dispatchEvent(new MouseEvent("click", { bubbles: true, detail }));
    const finishDouble = (row: Element) => {
      click(row, 2);
      row.dispatchEvent(new MouseEvent("dblclick", { bubbles: true, detail: 2 }));
    };
    const key = (row: Element, key: string, repeat = false) =>
      row.dispatchEvent(new KeyboardEvent("keydown", { bubbles: true, key, repeat }));
    const select = { type: "WorkbenchCollectionInteractionMessage", viewId: "files", rowId: "file", scope: files.scope };
    click(file, 1);
    const confirmed = { ...files, primaryId: "file", selectedIds: ["file"] };
    store.setCollections({ files: confirmed });
    finishDouble(file);
    assert.deepEqual(sent.splice(0), [select, { ...select, activate: true }]);

    folder.focus();
    key(folder, "Enter");
    key(folder, "Enter", true);
    key(file, " ");
    assert.deepEqual(sent.splice(0), [{ ...select, rowId: "folder", activate: true }, select]);
    assert.equal(file.getAttribute("aria-selected"), "true");
    assert.equal(folder.getAttribute("aria-selected"), "false");

    click(offline, 1);
    finishDouble(offline);
    key(offline, "Enter");
    const disclosure = folder.querySelector(".workbench-collection-disclosure")!;
    click(disclosure, 1);
    finishDouble(disclosure);
    const toggle = { ...select, rowId: "folder", expandToggle: true };
    assert.deepEqual(sent.splice(0), [toggle, toggle]);

    click(file, 1);
    store.setCollections({ files: { ...confirmed, scope: "folder:8" } });
    finishDouble(file);
    assert.deepEqual(sent.splice(0), [select, { ...select, scope: "folder:8" }]);

    store.setCollections({ files: { ...confirmed, rowActivation: false } });
    click(file, 1);
    finishDouble(file);
    key(file, "Enter");
    assert.deepEqual(sent, [select, select, select]);
  } finally {
    cleanup();
  }
});

Deno.test("CollectionView navigates branches and ranges only across visible rows", () => {
  const [filtering, setFiltering] = createSignal(false);
  const events: CollectionInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <CollectionView
      standalone
      collection={{
        id: "scene", label: "Scene", state: "Ready", tree: true, multiple: true,
        filtering: filtering(),
        rows: [
          { id: "root", title: "Group", depth: 0, expanded: false },
          { id: "child", title: "Child", depth: 1, parent: "root" },
          { id: "middle", title: "Middle", depth: 0 },
          { id: "last", title: "Last", depth: 0 },
        ],
        primaryId: "last",
        selectedIds: ["last"],
      }}
      onInteract={(event) => events.push(event)}
    />
  ));
  try {
    const key = (key: string, shiftKey = false) =>
      document.activeElement!.dispatchEvent(new KeyboardEvent("keydown", { key, shiftKey, bubbles: true }));
    const [root, middle, last] = host.querySelectorAll<HTMLElement>('[role="treeitem"]');
    assert.equal(last.tabIndex, 0);
    last.focus();
    key("Home");
    key("ArrowRight");
    assert.equal(root.getAttribute("aria-expanded"), "true");
    key("ArrowRight");
    assert.equal(document.activeElement?.textContent, "Child");
    key("ArrowLeft");
    assert.ok(document.activeElement === root);
    key("ArrowLeft");
    assert.equal(root.getAttribute("aria-expanded"), "false");
    key("End");
    key("Enter");
    key("Home");
    key("Enter", true);
    assert.deepEqual(events.at(-1), {
      type: "select", id: "root", shift: true, range: ["last", "middle", "root"],
    });
    key("ArrowDown");
    key("Enter", true);
    assert.equal(root.getAttribute("aria-selected"), "false");
    assert.equal(middle.getAttribute("aria-selected"), "true");
    assert.equal(last.getAttribute("aria-selected"), "true");

    setFiltering(true);
    const before = events.length;
    root.querySelector<HTMLElement>(".workbench-collection-disclosure")!.click();
    key("ArrowRight");
    assert.equal(document.activeElement?.textContent, "Child");
    assert.equal(events.length, before);
  } finally {
    cleanup();
  }
});

Deno.test("Tree pages stay navigable without a selection and keep an in-flight filter draft", () => {
  const [last, setLast] = createSignal(false);
  const { host, cleanup } = mount(() => (
    <CollectionView
      collection={{
        id: "catalog", label: "Catalog", state: "Ready", tree: true, scope: "same-document",
        rows: [{ id: last() ? "last" : "first", title: last() ? "Last" : "First", depth: 0 }],
        gallery: {
          title: "", filterHint: "", section: last() ? "2 of 2" : "1 of 2", detailsTitle: "",
          details: [], thumbnails: [], search: [],
        },
      }}
      fields={[{ id: "filter", label: "Find", kind: "Text", draft: "" }]}
      actionsAt={(slot) => slot === "section" ? [{
        definition: { id: "next", title: "$(chevron_right) Next page", placements: [] },
        status: { enabled: !last(), visible: true, checked: false }, group: 0,
      }] : []}
      onAction={(id) => setLast(id === "next")}
    />
  ));
  try {
    const tree = host.querySelector<HTMLElement>('[role="tree"]')!;
    tree.scrollTop = 200;
    const filter = host.querySelector<HTMLInputElement>('input[type="search"]')!;
    filter.value = "pending";
    filter.dispatchEvent(new Event("input", { bubbles: true }));
    const next = host.querySelector<HTMLButtonElement>('[aria-label="Next page"]')!;
    next.click();
    assert.equal(host.querySelector("h3")?.textContent, "2 of 2");
    assert.equal(host.querySelector('[role="treeitem"]')?.textContent, "Last");
    assert.equal(next.disabled, true);
    assert.equal(filter.value, "pending");
    assert.equal(tree.scrollTop, 0);
  } finally {
    cleanup();
  }
});

Deno.test("a row's icon replaces its color swatch, and says what it means in the row's name and on hover", async () => {
  const rows: CollectionRow[] = [
    { id: "step", title: "Open the report", depth: 0, icon: "$(radio_button_unchecked)", iconLabel: "Not done" },
    { id: "close", title: "Close", depth: 0, icon: "$(close)", color: "red", separated: true },
    { id: "series", title: "Revenue", depth: 0, color: "blue" },
    { id: "plain", title: "Plain", depth: 0 },
  ];
  const [collection, setCollection] = createSignal<CollectionSnapshot>({
    id: "marks", label: "Marks", state: "Ready", rows,
  });
  const { host: view, cleanup } = mount(() => <CollectionView collection={collection()} onInteract={() => {}} />);
  const embedded = document.body.appendChild(document.createElement("div"));
  const list = mountCollection(embedded, { snapshot: collection() });
  try {
    for (const host of [view, embedded]) {
      setCollection((current) => ({ ...current, rows }));
      list.update(collection());
      const marks = [...host.querySelectorAll('[role="option"]')]
        .map((row) => row.querySelector<HTMLElement>(".workbench-collection-icon"));
      const [step, close, series, plain] = marks;
      assert.ok(step && close && series);
      assert.equal(plain, null);
      assert.deepEqual(["role", "aria-label", "title", "aria-hidden"].map((name) => step.getAttribute(name)),
        ["img", "Not done", "Not done", null]);
      assert.ok(step.querySelector('[data-symbol="radio_button_unchecked"]'));
      assert.equal(close.getAttribute("aria-hidden"), "true");
      assert.equal(close.style.color, "red");
      assert.equal(close.querySelector(".workbench-collection-swatch"), null);
      assert.equal(series.querySelector<HTMLElement>(".workbench-collection-swatch")!.style.backgroundColor, "blue");
      assert.equal(series.querySelector(".workbench-icon"), null);
      assert.deepEqual([...host.querySelectorAll("[data-separated]")], [close.parentElement]);

      const done = { ...rows[0], icon: "$(check_circle)", iconLabel: "Done", color: "green" };
      setCollection((current) => ({ ...current, rows: [done, ...rows.slice(1)] }));
      list.update(collection());
      assert.ok(step.isConnected);
      assert.equal(step.getAttribute("aria-label"), "Done");
      assert.equal(step.style.color, "green");
      assert.ok(step.querySelector('[data-symbol="check_circle"]'));
    }
  } finally {
    list.dispose();
    embedded.remove();
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Unavailable collection items explain the refusal and are skipped by range selection", () => {
  const events: CollectionInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <CollectionView
      collection={{
        id: "catalog", label: "Catalog", state: "Ready", multiple: true,
        rows: [
          { id: "a", title: "One", depth: 0 },
          { id: "b", title: "Two", depth: 0, disabledReason: "Missing file" },
          { id: "c", title: "Three", depth: 0 },
        ],
        selectedIds: ["a"], primaryId: "a",
      }}
      onInteract={(event) => events.push(event)}
    />
  ));
  try {
    const [, missing, last] = host.querySelectorAll<HTMLElement>('[role="option"]');
    assert.equal(missing.getAttribute("aria-disabled"), "true");
    assert.equal(missing.getAttribute("aria-description"), "Missing file");
    missing.click();
    missing.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    last.dispatchEvent(new MouseEvent("click", { shiftKey: true, bubbles: true }));
    assert.deepEqual(events, [{ type: "select", id: "c", range: ["a", "c"], shift: true }]);
  } finally {
    cleanup();
  }
});

Deno.test("CollectionView searches live gallery metadata without opening or reselecting rows", () => {
  const [scope, setScope] = createSignal("first");
  const [tag, setTag] = createSignal("Série droite");
  const [active, setActive] = createSignal("a");
  const events: CollectionInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <CollectionView
      collection={{
        id: "catalog", scope: scope(), label: "Catalog", state: "Ready",
        rows: [
          { id: "a", title: "Same slide", depth: 0 },
          { id: "b", title: "Same slide", depth: 0 },
        ],
        selectedIds: [active()], primaryId: active(),
        emptyAction: { id: "add", label: "Add entry", enabled: true },
        gallery: {
          title: "Samples", filterHint: "Find by name or tag", section: "Images",
          detailsTitle: "Metadata", details: [["", "Same slide"], ["Source", active()]],
          search: [["b", tag()]],
          thumbnails: [
            { row: "a", width: 2, height: 1, rgba: new Uint8Array(4) },
            { row: "b", width: 1, height: 2, rgba: new Uint8Array(12).subarray(4) },
          ],
        },
      }}
      onInteract={(event) => events.push(event)}
    />
  ));
  try {
    const input = host.querySelector("input")!;
    const search = (text: string) => {
      input.value = text;
      input.dispatchEvent(new Event("input", { bubbles: true }));
    };
    const key = (key: string, repeat = false) =>
      document.activeElement!.dispatchEvent(new KeyboardEvent("keydown", { key, repeat, bubbles: true }));
    const options = () => host.querySelectorAll<HTMLElement>('[role="option"]');
    const [a, b] = options();
    assert.equal(host.querySelector("h3")?.textContent, "Images (2)");
    assert.equal(a.querySelector("canvas"), null);
    const preview = b.querySelector("canvas")!;
    assert.equal(preview.width, 1);
    assert.equal(preview.height, 2);
    input.focus();
    search("SE\u0301RIE");
    assert.equal(host.querySelector("h3")?.textContent, "Images (1/2)");
    assert.equal(options().length, 1);
    assert.equal(options()[0], b);
    assert.equal(b.getAttribute("aria-selected"), "false");
    assert.equal(b.getAttribute("aria-setsize"), "1");
    assert.equal(host.querySelector("dd")?.textContent, "a");
    key("Enter");
    assert.ok(document.activeElement === b);
    key("Enter", true);
    assert.deepEqual(events, []);
    key("Enter");
    assert.deepEqual(events, [{ type: "select", id: "b" }]);
    setActive("b");
    assert.equal(host.querySelector("dd")?.textContent, "b");
    assert.equal(b.getAttribute("aria-selected"), "true");
    input.focus();
    setTag("Left");
    assert.equal(host.querySelector("h3")?.textContent, "Images (0/2)");
    assert.equal(options().length, 0);
    assert.equal(host.querySelector("button"), null);
    key("Enter");
    assert.ok(document.activeElement === input);
    key("Escape");
    assert.equal(input.value, "");
    assert.equal(options().length, 2);
    search("left");
    assert.equal(options().length, 1);
    setActive("removed");
    assert.equal(host.querySelector("dd"), null);
    assert.equal(options()[0].getAttribute("aria-selected"), "false");
    setScope("second");
    assert.equal(input.value, "");
    assert.equal(options().length, 2);
    assert.deepEqual(events, [{ type: "select", id: "b" }]);
  } finally {
    cleanup();
  }
});

Deno.test("Gallery browsing targets the focused item without opening it, even when its file is unavailable", () => {
  const store = createWorkbenchStore();
  store.setViewKinds({ shelf: "collection" });
  store.setCollections({
    shelf: {
      id: "books", scope: "library", label: "Books", state: "Ready", primaryId: "a", selectedIds: ["a"],
      rows: [
        { id: "a", title: "Winter", detail: "Open · #1", depth: 0 },
        { id: "b", title: "$(edit) Winter", detail: "Edition 2", disabledReason: "File missing", depth: 0 },
        { id: "c", title: "Spring", depth: 0 },
      ],
      gallery: {
        title: "Shelf", filterHint: "Find", section: "Books", detailsTitle: "Information",
        details: [["", "Winter"]], search: [], thumbnails: [],
      },
    },
  });
  const browsed: ActionContext[] = [];
  store.addAction({
    id: "browse", title: "Inspect book", placements: [{ surface: "collection.shelf.inspect", group: 0, order: 0 }],
  }, (context) => browsed.push(context));
  const renderView = createWorkbenchViewRenderer(store, true);
  const { host, cleanup } = mount(() => renderView("shelf"));
  try {
    const [a, b, c] = host.querySelectorAll<HTMLElement>('[role="option"]');
    assert.equal(a.getAttribute("aria-label"), "Winter");
    assert.equal(a.getAttribute("aria-description"), "Open · #1");
    assert.equal(b.querySelector(".workbench-collection-title")?.textContent, "$(edit) Winter");
    assert.match(b.getAttribute("aria-description")!, /File missing/);
    const key = (key: string, ctrlKey = false) =>
      document.activeElement!.dispatchEvent(new KeyboardEvent("keydown", { key, ctrlKey, bubbles: true }));
    a.focus();
    key("ArrowDown");
    assert.equal(document.activeElement, b);
    assert.deepEqual(browsed, [{ view: "shelf", scope: "library", item: "b" }]);
    key("Enter");
    assert.equal(a.getAttribute("aria-selected"), "true");
    key("ArrowDown", true);
    assert.equal(document.activeElement, c);
    key(" ");
    assert.deepEqual(browsed.map(({ item }) => item), ["b", "c"]);
    assert.equal(a.getAttribute("aria-selected"), "true");
    store.setRemoteActionStatuses({ browse: { enabled: false, disabledReason: "Finish editing first" } });
    key("Home");
    key("End");
    key(" ");
    assert.deepEqual(browsed.map(({ item }) => item), ["b", "c"]);
    assert.equal(a.getAttribute("aria-selected"), "true");
    store.clearRemoteActionStatuses();
    key("Enter");
    assert.equal(c.getAttribute("aria-selected"), "true");
  } finally {
    cleanup();
  }
});

Deno.test("Gallery copy writes only the designated value locally and keeps focus after permission denial", async () => {
  const store = createWorkbenchStore();
  store.setViewKinds({ samples: "collection" });
  const path = "C:\\Images\\Résumé  sample.tif";
  store.setCollections({
    samples: {
      id: "samples", label: "Samples", state: "Ready", primaryId: "a", selectedIds: ["a"],
      rows: [{ id: "a", title: "First", depth: 0 }],
      gallery: {
        title: "Run", filterHint: "Search", section: "Samples", detailsTitle: "Notes",
        details: [["File", "Custom field"], ["", "Storage"], ["File", path]], search: [], thumbnails: [],
      },
    },
  });
  store.addAction({
    id: "editBook", title: "Edit",
    placements: [
      { surface: "collection.samples.details", group: 0, order: 0 },
      { surface: "collection.samples.disclosure.Storage", group: 0, order: 0 },
    ],
  }, () => assert.fail("Local disclosure must not start editing"));
  store.addAction({
    id: "copyFile", title: "$(content_copy) Copy file", when: "file.available",
    placements: [{ surface: "collection.samples.copy.File", group: 0, order: 0 }],
  }, () => assert.fail("Copy must not dispatch to the host"));
  const browser = (window as unknown as TestWindow).navigator;
  const permission = await browser.permissions.query({ name: "clipboard-write" });
  const initial = permission.state;
  const saved = await browser.clipboard.read();
  const renderView = createWorkbenchViewRenderer(store, true);
  const { host, cleanup } = mount(() => renderView("samples"));
  try {
    const storage = host.querySelector("details")!;
    assert.equal(storage.open, false);
    assert.equal(storage.querySelector("summary")?.textContent, "Storage");
    assert.equal(host.querySelector("dd")?.textContent, "Custom field");
    assert.equal(host.querySelector("dd button"), null);
    storage.open = true;
    store.setRemoteContextKeys({ "file.available": true });
    assert.equal(storage.querySelector("dd > span")?.getAttribute("title"), path);
    const buttons = host.querySelectorAll<HTMLButtonElement>('dd button[aria-label="Copy file"]');
    assert.equal(buttons.length, 1);
    const button = buttons[0];
    store.setRemoteActionStatuses({ copyFile: { enabled: false, disabledReason: "Unavailable" } });
    assert.ok(button.disabled);
    store.clearRemoteActionStatuses();
    button.focus();
    permission.state = "denied";
    button.click();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    assert.match(host.querySelector('[role="alert"]')!.textContent!, /copy it manually/);
    assert.ok(document.activeElement === button);
    permission.state = "granted";
    button.click();
    assert.equal(await browser.clipboard.readText(), path);
    assert.equal(host.querySelector('[role="alert"]'), null);
    assert.ok(document.activeElement === button);
    store.setCollections({ samples: { ...store.collections().samples, scope: "another-library" } });
    assert.equal(host.querySelector("details")?.open, false);
  } finally {
    cleanup();
    permission.state = "granted";
    await browser.clipboard.write(saved);
    permission.state = initial;
  }
});

Deno.test("Gallery actions edit the inspected row even while search hides it, without losing line breaks", () => {
  const store = createWorkbenchStore();
  store.setViewKinds({ samples: "collection" });
  store.setCollections({
    samples: {
      id: "samples", scope: "batch", label: "Samples", state: "Ready",
      rows: [{ id: "a", title: "First", depth: 0 }, { id: "b", title: "Second", depth: 0 }],
      selectedIds: ["a"], primaryId: "a",
      gallery: {
        title: "Run", filterHint: "Search", section: "Samples", detailsTitle: "Notes",
        details: [["", "First"]], search: [], thumbnails: [],
      },
    },
  });
  store.addAction({
    id: "edit", title: "$(edit) Edit notes",
    placements: [{ surface: "collection.samples.details", group: 0, order: 0 }],
  }, ({ view, scope, item }) => {
    store.setPropertyPanels({
      [view!]: [
        {
          id: "entry", label: "Entry", kind: "Choice", draft: "existing",
          choices: [{ value: "new", label: "Add entry" }, { value: "existing", label: "Previous entry" }],
        },
        { id: "key", label: "Key", kind: "Text", draft: " A\nB " },
        { id: `${scope}:${item}`, label: "Notes", kind: "Text", draft: "Line 1\nLine 2" },
      ],
    });
  });
  const renderView = createWorkbenchViewRenderer(store, true);
  const { host, cleanup } = mount(() => renderView("samples"));
  try {
    const search = host.querySelector("input")!;
    search.value = "Second";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(host.querySelector('[role="option"]')!.textContent, "Second");
    const edit = host.querySelector<HTMLButtonElement>('button[aria-label="Edit notes"]')!;
    store.setRemoteActionStatuses({ edit: { enabled: false, disabledReason: "Read only" } });
    assert.ok(edit.disabled);
    assert.equal(edit.title, "Read only");
    store.clearRemoteActionStatuses();
    edit.click();
    assert.equal(host.querySelector(".workbench-gallery-editor h4")?.textContent, "First");
    const choice = host.querySelector("select")!;
    const [key, text] = host.querySelectorAll("textarea");
    for (const [control, name] of [[choice, "Entry"], [key, "Key"], [text, "Notes"]] as const) {
      assert.equal(host.querySelector(`label[for="${control.id}"]`)?.textContent, name);
    }
    assert.equal(choice.value, "existing");
    choice.value = "new";
    choice.dispatchEvent(new Event("change", { bubbles: true }));
    assert.equal(store.propertyPanels().samples[0].value, "new");
    assert.equal(key.value, " A\nB ");
    key.focus();
    key.value = "Temporary";
    key.dispatchEvent(new Event("input", { bubbles: true }));
    key.setSelectionRange(1, 4);
    const [selected, original, notes] = store.propertyPanels().samples;
    const revised = { ...original, draft: " Revised\nkey " };
    store.setPropertyPanels({ samples: [selected, revised, notes] });
    assert.equal(document.activeElement, key);
    assert.equal(key.value.slice(key.selectionStart, key.selectionEnd), "emp");
    const escape = new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true });
    key.dispatchEvent(escape);
    assert.ok(escape.defaultPrevented);
    assert.equal(key.value, " Revised\nkey ");
    assert.equal(text.value, "Line 1\nLine 2");
    text.focus();
    const draft = " Line 1\nLine 2\n\nLine 3 \n";
    text.value = draft;
    text.dispatchEvent(new Event("input", { bubbles: true }));
    const [entry, name] = store.propertyPanels().samples;
    assert.equal(entry.draft, "new");
    assert.equal(name.draft, " Revised\nkey ");
    store.setPropertyPanels({ samples: [entry, name, { ...notes, draft: "Server refresh" }] });
    text.blur();
    const updated = store.propertyPanels().samples[2];
    assert.equal(updated.id, "batch:a");
    assert.equal(updated.draft, draft);
    assert.equal(updated.value, draft);
  } finally {
    cleanup();
  }
});

Deno.test("Grouped gallery editing keeps the named target and dirty fields while adding another field", () => {
  const store = createWorkbenchStore();
  store.setViewKinds({ stock: "collection" });
  store.setCollections({
    stock: {
      id: "stock", scope: "store", label: "Stock", state: "Ready", selectedIds: ["12"],
      rows: [{ id: "12", title: "Print", depth: 0 }],
      gallery: {
        title: "Orders", section: "Items", filterHint: "Find", detailsTitle: "Details",
        details: [["", "Editing #12 · Print"]], thumbnails: [], search: [],
      },
    },
  });
  store.setPropertyPanels({ stock: [
    { id: "notice", kind: "Text", label: "Order details", draft: "Apply, then save.", enabled: false },
    { id: "attributes", kind: "Text", label: "Custom fields", draft: "", enabled: false },
    { id: "name", kind: "Text", label: "Field name", draft: "" },
    { id: "locked", kind: "Text", label: "Locked", draft: "Keep\nthis", enabled: false },
  ] });
  store.addAction({
    id: "apply", title: "Apply",
    placements: [
      { surface: "collection.stock.editor", group: 0, order: 0 },
      { surface: "property.stock.heading.notice", group: 0, order: 0 },
    ],
  });
  store.addAction({
    id: "add", title: "Add field",
    placements: [{ surface: "property.stock.title.attributes", group: 0, order: 0 }],
  }, ({ item }) => store.setPropertyPanels({ stock: [
    ...store.propertyPanels().stock, { id: `extra:${item}`, kind: "Text", label: "New field", draft: "" },
  ] }));
   const bridge = createLayer1BridgeState();
   bridge.setLayer1Active(true);
   const sent: unknown[] = [];
   const sender = createLayer1Sender((message) => sent.push(message));
   const live = createLayer1ViewInteractions(store, createDocumentStore(), bridge, sender, () => true);
   const renderView = createWorkbenchViewRenderer(store, false, live);
   const { host, cleanup } = mount(() => renderView("stock"));
  try {
    const editor = host.querySelector(".workbench-gallery-editor")!;
    assert.equal(editor.querySelector("h4")?.textContent, "Editing #12 · Print");
    assert.match(editor.textContent!, /Apply, then save\./);
    assert.equal(editor.querySelectorAll('[aria-label="Apply"]').length, 1);
    const locked = editor.querySelector<HTMLTextAreaElement>('textarea[aria-label="Locked"]')!;
    assert.ok(locked.readOnly);
    assert.equal(locked.value, "Keep\nthis");
     const name = editor.querySelector<HTMLTextAreaElement>('textarea[aria-label="Field name"]')!;
     const typeName = (value: string) => {
       name.value = value;
       name.dispatchEvent(new Event("input", { bubbles: true }));
     };
     const changed = (draft: string) => ({
       type: "WorkbenchPropertyChangeMessage", viewId: "stock", fieldId: "name", value: draft, draft,
     });
     name.focus();
     typeName("Fi");
     const earlier = store.propertyPanels().stock;
     typeName("First\nline");
     assert.equal(document.activeElement, name);
     assert.deepEqual(sent, [changed("Fi"), changed("First\nline")]);
     name.setSelectionRange(0, 5);
     store.setPropertyPanels({ stock: earlier });
     assert.equal(name.value.slice(name.selectionStart, name.selectionEnd), "First");
     name.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
     assert.equal(name.value, "");
     assert.deepEqual(sent.at(-1), changed(""));
     typeName("First\nline");
     name.blur();
     assert.deepEqual(sent, [changed("Fi"), changed("First\nline"), changed(""), changed("First\nline")]);
     const add = editor.querySelector<HTMLButtonElement>('button[aria-label="Add field"]')!;
    add.click();
    assert.equal(store.propertyPanels().stock.at(-1)?.id, "extra:12");
    assert.equal(editor.querySelector('textarea[aria-label="Field name"]'), name);
    assert.equal(name.value, "First\nline");
    assert.ok(editor.querySelector('textarea[aria-label="New field"]'));
  } finally {
    cleanup();
  }
});

Deno.test("Task chooser remains available with an active inspector and skips unavailable tasks", async () => {
  const store = createWorkbenchStore();
  store.setViewKinds({ tasks: "propertyPanel" });
  store.setCollections({
    tasks: {
      id: "tasks", label: "Overview", state: "Empty", rows: [], message: "Choose a record.",
      emptyAction: { id: "records", label: "Browse records", enabled: true },
    },
  });
  for (const [order, title] of ["Overview", "Export", "Review"].entries()) {
    store.addAction({
      id: title, title, placements: [{ surface: "collection.tasks.menu", group: 0, order }],
      toolbar: { role: "choice", group: "task" },
    }, () => {
      store.setCollections({ tasks: { ...store.collections().tasks, label: title } });
    });
  }
  store.setRemoteActionStatuses({ Overview: { checked: true }, Export: { enabled: false } });
  const renderView = createWorkbenchViewRenderer(store, true);
  const { host, cleanup } = mount(() => renderView("tasks"));
  try {
    const chooser = host.querySelector<HTMLButtonElement>('[aria-haspopup="menu"]')!;
    assert.equal(chooser.textContent, "Overview");
    store.setPropertyPanels({ tasks: [{ id: "record", label: "Record", kind: "Text", draft: "A" }] });
    assert.equal(host.querySelector("input")?.value, "A");
    assert.equal(host.querySelector('[role="status"]'), null);
    store.addAction({
      id: "clear", title: "Clear record",
      placements: [{ surface: "property.tasks.title.summary", group: 0, order: 0 }],
    }, () => {
      store.setPropertyPanels({ tasks: [{ id: "record", label: "Record", kind: "Text", draft: "" }] });
    });
    store.setPropertyPanels({ tasks: [
      { id: "summary", label: "Selection", kind: "Text", draft: "One record", enabled: false },
      { id: "record", label: "Record", kind: "Text", draft: "A" },
    ] });
    assert.equal(host.querySelector("h3")?.textContent, "Selection");
    assert.equal(host.querySelector<HTMLInputElement>('input[aria-label="Record"]')?.value, "A");
    host.querySelector<HTMLButtonElement>('button[aria-label="Clear record"]')!.click();
    assert.equal(host.querySelector<HTMLInputElement>('input[aria-label="Record"]')?.value, "");
    chooser.focus();
    const key = (key: string) =>
      document.activeElement!.dispatchEvent(new KeyboardEvent("keydown", { key, bubbles: true }));
    key("ArrowDown");
    await Promise.resolve();
    const tasks = document.querySelectorAll('[role="menu"][aria-label="Overview"] [role="menuitemradio"]');
    assert.deepEqual([...tasks].map((item) => item.getAttribute("aria-checked")), ["true", "false", "false"]);
    key("ArrowDown");
    key("Enter");
    assert.equal(chooser.textContent, "Review");
    assert.equal(document.activeElement, chooser);
    store.setPropertyPanels({ tasks: [] });
    assert.equal(host.querySelector('[role="status"]')?.textContent, "Choose a record.");
    assert.equal(host.querySelector(".workbench-view-action")?.textContent, "Browse records");
  } finally {
    cleanup();
  }
});

Deno.test("Empty collections omit only a caption already shown by the current sidebar", () => {
  const store = createWorkbenchStore();
  const area = "PrimarySideBar";
  store.replaceLayout(new ViewLayout([{ id: "sources", title: "Sources", defaultArea: area }], [
    { id: "files", defaultArea: area, views: ["sources"] },
  ]));
  const title = (title: string) => store.setActivityDestinations([{ id: "files", area, title, icon: "folder_open" }]);
  title("$(folder_open) Sources");
  const sources = {
    id: "sources", state: "Empty" as const, label: "Sources", rows: [], message: "No files.",
    emptyAction: { id: "add", label: "Add file", enabled: true },
  };
  store.setCollections({ sources });
  const renderView = createWorkbenchViewRenderer(store, true);
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, area);
    return <>
      <SideBarTabs tabs={tabs} />
      <WorkbenchViewContainer tabs={tabs} renderView={renderView} />
      <WorkbenchViewContainer store={store} containerId="files" showTabs={false} renderView={renderView} />
    </>;
  });
  try {
    const panel = selectedPanel(host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Sources"]')!);
    const region = panel.querySelector('[role="region"]')!;
    assert.equal(region.getAttribute("aria-label"), "Sources");
    assert.equal(region.querySelector("h3"), null);
    assert.equal(region.querySelector('[role="status"]')?.textContent, "No files.");
    assert.equal(region.querySelector("button")?.textContent, "Add file");
    assert.equal(host.querySelector(".workbench-view-container:not([role]) h3")?.textContent, "Sources");
    title("Workspace");
    assert.equal(region.querySelector("h3")?.textContent, "Sources");
    title("Sources");
    assert.equal(region.querySelector("h3"), null);
    store.setCollections({ sources: { ...sources, state: "Error", message: "Unavailable" } });
    assert.equal(region.querySelector("h3")?.textContent, "Sources");
    assert.equal(region.querySelector('[role="alert"]')?.textContent, "Unavailable");
  } finally {
    cleanup();
  }
});

Deno.test("CollectionView labels an empty task separately from its message and action", () => {
  const events: CollectionInteraction[] = [];
  const { host, cleanup } = mount(() => (
    <CollectionView
      collection={{
        id: "task", label: "Measurements", state: "Empty", rows: [],
        message: "Select an annotation.",
        emptyAction: { id: "open", label: "Open annotations", enabled: true },
      }}
      onInteract={(event) => events.push(event)}
    />
  ));
  try {
    assert.equal(host.querySelector("h3")?.textContent, "Measurements");
    assert.equal(host.querySelector('[role="status"]')?.textContent, "Select an annotation.");
    host.querySelector("button")!.click();
    assert.deepEqual(events, [{ type: "action", id: "open" }]);
  } finally {
    cleanup();
  }
});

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
