import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { onCleanup } from "solid-js";
import { render } from "solid-js/web";
import type { UiWorkbenchConfig } from "../../protocol/config/index.ts";
import {
  bindLayer1Workbench,
  createLayer1ViewInteractions,
  handleLayer1Message,
  type Layer1InboundMessage,
  resetLayer1Session,
} from "../../protocol/index.ts";
import { useViewer, type ViewerContextValue, ViewerProvider } from "../../session/ViewerContext.tsx";
import { WorkbenchEditorArea } from "../../workbench/components/WorkbenchEditorArea.tsx";
import { WorkbenchQuickPick } from "../../workbench/components/WorkbenchQuickPick.tsx";
import { WorkbenchViewContainer } from "../../workbench/components/WorkbenchViewContainer.tsx";
import { AppShell, useShellLayoutState } from "../../workbench/layout/index.ts";
import { TopPanel } from "../chrome/TopPanel.tsx";
import { createWorkbenchViewRenderer } from "../renderWorkbenchView.tsx";
import { iconGlyph } from "../../icons/iconNames.ts";

function config(name: string, workbench: UiWorkbenchConfig = {}, toolbarTools?: string[],
  commands = ["review", "share"]) {
  // Both views expose the same underlying collection and row IDs. Dispatch by view binding.
  const gallery = (view: string) => ({
    kind: "collection",
    collection: {
      id: "catalog", label: view, state: "Ready",
      gallery: { title: "Catalog", filterHint: `Find ${name} ${view}` },
      rows: [{ id: "item", title: `${name} ${view}` }],
    },
  });
  return {
    schemaVersion: 1,
    workbench: {
      titleBarHeightDp: 28, statusBarHeightDp: 28,
      titleBar: { menus: [{ id: "commands", title: `${name} commands`, surface: "commands" }] },
      ...workbench,
    },
    contributions: {
      views: [
        { id: "drawing", title: `${name} canvas`, defaultArea: "Editor", fixedContainer: true },
        { id: "books", defaultArea: "PrimarySideBar" },
        { id: "notes", defaultArea: "PrimarySideBar" },
      ],
      actions: commands.map((id, order) => ({
        id, title: id === "review" ? `$(fit_screen) Review ${name}` : `Share ${name}`,
        placements: [
          { surface: "toolbar", order }, { surface: "commands", order },
          ...(id === "review" ? [{ surface: "editor.title" }] : []),
        ],
      })),
    },
    views: {
      drawing: { kind: "viewport2d", viewport2dBinding: "surface", toolbarTools },
      books: gallery("books"), notes: gallery("notes"),
    },
  };
}

const amber = config("Amber", { menuControls: true, quickOpenCollection: "books" }, ["in", "polygon", "rect"]);
const blue = config("Blue", { insetSidebars: true, quickOpenCollection: "notes" }, ["rect", "in", "brush"],
  ["share", "review"]);

function mountHost(initial: unknown) {
  const root = document.createElement("div");
  document.body.append(root);
  const sent: unknown[] = [];
  let viewer!: ViewerContextValue;
  function Shell() {
    viewer = useViewer();
    const { workbenchStore: store, documentStore, layer1State, layer1Sender, websocketConnected } = viewer;
    viewer.setLayer1Transport((message) => { sent.push(message); return true; });
    viewer.setWebsocketConnected(true);
    onCleanup(bindLayer1Workbench(store, layer1State, layer1Sender, websocketConnected, documentStore));
    const live = createLayer1ViewInteractions(store, documentStore, layer1State, layer1Sender, websocketConnected);
    const renderView = createWorkbenchViewRenderer(store, false, live, viewer.serverUrl);
    const layout = useShellLayoutState({
      store, messageSource: viewer.messageSource, hasSideRail: () => false,
      primaryAvailable: () => !!store.selectedContainer("PrimarySideBar"), secondaryAvailable: () => false,
      hasFallbackControls: () => false, showPanel: () => false,
    });
    return <>
      <AppShell
        topBar={<TopPanel />}
        leftPanelWidth={layout.leftPanelWidth()} rightPanelWidth={layout.rightPanelWidth()}
        sideBarSashPx={layout.sideBarSashPx()}
        leftPanel={<WorkbenchViewContainer store={store} containerId={store.selectedContainer("PrimarySideBar")}
          renderView={renderView} />}
        canvas={<WorkbenchEditorArea store={store} viewport={null} renderTab={(tab) => renderView(tab.viewId ?? tab.id)} />}
      />
      <WorkbenchQuickPick store={store} />
    </>;
  }
  const dispose = render(() => <ViewerProvider><Shell /></ViewerProvider>, root);
  const deps = {
    workbenchStore: viewer.workbenchStore, documentStore: viewer.documentStore, state: viewer.layer1State,
    setServerDefaultVSCodeTheme() {}, setColorCustomizations() {},
    onDiagnostic: (message: string) => assert.fail(message),
  };
  const receive = (message: Layer1InboundMessage) => handleLayer1Message(message, deps);
  const apply = (config: unknown) => receive({ type: "WorkbenchConfigMessage", config });
  const publishViewport = (revision = 1, modified = false, emptyMessage?: string) => receive({
    type: "Viewport2DStateMessage", viewId: "surface", revision, modified, emptyMessage, activeTool: "select",
    camera: { centerX: 0, centerY: 0, zoom: 1, rotationDeg: 0, planeZ: 0, planeT: 0 },
    unitName: "px", unitsPerWorld: 1, layers: [], vectors: [],
  });
  apply(initial);
  publishViewport();
  const labels = (selector: string) => Array.from(root.querySelectorAll(`${selector} button`),
    (button) => button.getAttribute("aria-label"));
  const button = (selector: string) => root.querySelector<HTMLButtonElement>(selector)!;
  return {
    root, sent, apply, receive, publishViewport, store: viewer.workbenchStore, reset: () => resetLayer1Session(deps),
    menu: () => button(".workbench-menubar-trigger"),
    quickOpen: () => button(".workbench-quick-open"),
    toolbar: () => labels(".workbench-toolbar-command-list"),
    tools: () => labels(".rvis-viewport2d-tools"),
    tool: (label: string) => button(`.rvis-viewport2d-tools button[aria-label="${label}"]`),
    inset: () => root.querySelector<HTMLElement>(".app-workspace-area")!.style.getPropertyValue("--sidebar-sash"),
    cleanup() { dispose(); root.remove(); },
  };
}

function picker(title: string) {
  return document.querySelector<HTMLElement>(`.workbench-quick-pick[aria-label="${title}"]`);
}

Deno.test("Assistant follows the sharing session, including when the host layout arrives after its state", async () => {
  const host = mountHost(amber);
  const id = "workbench.agent";
  const toggle = `${id}.toggle`;
  try {
    assert.equal(host.store.describeAction(toggle), undefined);
    host.receive({ type: "AgentSnapshotMessage", state: {
      revision: 1, conversation: "a", provider: "local", model: "", phase: "idle", status: "", account: "",
      connected: false, canUndo: false, models: [], messages: [], approval: null,
      conversations: [{ id: "a", title: "First" }], providers: [{ id: "local", label: "Local", login: false }],
    } });
    assert.equal(host.store.selectedContainer("SecondarySideBar"), "");
    assert.ok(host.store.invokeAction(toggle));
    assert.equal(host.store.selectedContainer("SecondarySideBar"), id);
    assert.deepEqual(host.sent, [{ type: "WorkbenchLayoutUpdateMessage", snapshot: host.store.serializeLayout() }]);
    host.apply({
      ...amber,
      contributions: {
        ...amber.contributions,
        views: [...amber.contributions.views, { id, title: "Assistant", defaultArea: "PrimarySideBar", openByDefault: false }],
        actions: [...amber.contributions.actions, { id: toggle, title: "Assistant", placements: [{ surface: "menubar.view" }] }],
      },
      views: { ...amber.views, [id]: { kind: "custom" } },
    });
    assert.equal(host.root.querySelector(".wb-agent"), null);
    assert.ok(host.store.invokeAction("local.openView"));
    host.store.setQuickPickQuery("Assistant");
    assert.equal(host.store.quickPick()?.results[0].item.id, id);
    host.receive({ type: "ActionStateSnapshotMessage", states: {
      [toggle]: { enabled: false, visible: true, checked: false, disabledReason: "Not shared" },
    } });
    host.store.acceptQuickPick();
    assert.equal(host.root.querySelector(".wb-agent"), null);
    assert.ok(host.store.invokeAction("local.openView"));
    assert.ok(!host.store.quickPick()?.results.some(({ item }) => item.id === id));
    host.store.dismissQuickPick();
    host.receive({ type: "ActionStateSnapshotMessage", states: {} });
    assert.ok(host.store.invokeAction(toggle));
    let provider: HTMLSelectElement | null = null;
    for (let i = 0; i < 100 && !provider; i++) {
      provider = host.root.querySelector<HTMLSelectElement>('select[aria-label="Provider"]');
      if (!provider) await new Promise((resolve) => setTimeout(resolve, 10));
    }
    assert.equal(provider?.textContent, "Local");
    assert.equal(host.root.querySelector('[aria-label="Message"]')?.tagName, "TEXTAREA");
    assert.ok(host.store.invokeAction(toggle));
    assert.equal(host.store.selectedContainer("PrimarySideBar"), "books");
    host.reset();
    assert.equal(host.store.describeAction(toggle), undefined);
    assert.equal(host.root.querySelector(".wb-agent"), null);
  } finally {
    host.cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Host isolation: shared view and action IDs keep independent rendered tools, menus and dispatch", async () => {
  const a = mountHost(amber);
  const b = mountHost(blue);
  try {
    b.receive({ type: "ActionStateSnapshotMessage", states: {
      review: { enabled: false, visible: true, checked: false, disabledReason: "Blue is locked" },
    } });
    assert.deepEqual(a.toolbar(), ["Review Amber", "Share Amber"]);
    assert.deepEqual(b.toolbar(), ["Share Blue", "Review Blue"]);
    assert.deepEqual(a.tools().slice(0, 4), ["Zoom in", "Polygon", "Rectangle", "Review Amber"]);
    assert.deepEqual(b.tools().slice(0, 4), ["Rectangle", "Zoom in", "Brush", "Review Blue"]);
    assert.ok(!a.tools().includes("Brush") && !b.tools().includes("Polygon"));
    assert.equal(a.inset(), "");
    assert.ok(Number.parseFloat(b.inset()) > 0);
    assert.equal(a.root.querySelector('button[aria-label="Help"]'), null);
    assert.ok(b.root.querySelector('button[aria-label="Help"]'));
    assert.equal(a.tool("Review Amber").disabled, false);
    assert.equal(b.tool("Review Blue").disabled, true);
    assert.equal(b.tool("Review Blue").getAttribute("aria-description"), "Blue is locked");
    a.tool("Polygon").click();
    b.tool("Rectangle").click();
    assert.equal(a.root.querySelector<HTMLCanvasElement>('canvas[aria-label="2D viewport"]')?.dataset.tool, "polygon");
    assert.equal(b.root.querySelector<HTMLCanvasElement>('canvas[aria-label="2D viewport"]')?.dataset.tool, "rect");
    a.tool("Review Amber").click();
    b.tool("Review Blue").click();
    b.menu().click();
    await Promise.resolve();
    const items = document.querySelectorAll<HTMLButtonElement>('[role="menu"][aria-label="Blue commands"] button');
    assert.match(items[0].textContent!, /Share Blue/);
    assert.match(items[1].textContent!, /Review Blue/);
    assert.equal(items[1].disabled, true);
    b.receive({ type: "ActionStateSnapshotMessage", states: {} });
    assert.equal(items[1].disabled, false);
    items[1].click();
    a.tool("More tools").click();
    await Promise.resolve();
    const more = document.querySelector('[role="menu"][aria-label="More tools"]')!;
    assert.equal(more.querySelector('button[aria-label="Polygon"]'), null);
    more.querySelector<HTMLButtonElement>('button[aria-label="Brush"]')!.click();
    assert.deepEqual(a.sent, [
      { type: "WorkbenchViewport2DCommandMessage", viewId: "surface", command: "setTool", tool: "polygon" },
      { type: "WorkbenchActionInvokeMessage", id: "review", context: { view: "drawing" } },
      { type: "WorkbenchViewport2DCommandMessage", viewId: "surface", command: "setTool", tool: "brush" },
    ]);
    assert.deepEqual(b.sent, [
      { type: "WorkbenchViewport2DCommandMessage", viewId: "surface", command: "setTool", tool: "rect" },
      { type: "WorkbenchActionInvokeMessage", id: "review", context: {} },
    ]);
  } finally {
    a.cleanup();
    b.cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("editor toolbar resolves conflicting choices before overflow, independently of pressed toggles", async () => {
  const profile = config("Atlas", {}, ["select", "rect", "scale"]);
  const action = (id: string, title: string, toolbar?: unknown) => ({
    id, title, toolbar, placements: [{ surface: "editor.title" }],
  });
  const drawing = { role: "choice", group: "viewport2d.drawing" };
  const host = mountHost({
    ...profile,
    contributions: {
      ...profile.contributions,
      actions: [
        action("stamp", "$(add) Stamp", drawing),
        action("trace", "Trace", drawing),
        action("roads", "$(visibility) Roads", { role: "toggle", uncheckedIcon: "visibility_off" }),
        action("fit", "$(fit_screen) Fit map", { role: "command" }),
        action("legacy", "$(history) History"),
      ],
    },
  });
  const publish = (roads: boolean) => {
    const on = { enabled: true, visible: true, checked: true };
    host.receive({ type: "ActionStateSnapshotMessage", states: {
      stamp: on, trace: on, roads: { ...on, checked: roads }, fit: on, legacy: on,
    } });
  };
  const selected = () => [...host.root.querySelectorAll(".workbench-editor-tools button.selected")]
    .map((button) => button.getAttribute("aria-label"));
  try {
    publish(true);
    host.tool("Show scale bar").click();
    assert.deepEqual(selected(), ["Select", "History"]);
    assert.equal(host.tool("Stamp").getAttribute("aria-pressed"), "false");
    assert.equal(host.tool("Fit map").hasAttribute("aria-pressed"), false);
    for (const label of ["Roads", "Show scale bar"]) {
      assert.equal(host.tool(label).getAttribute("aria-pressed"), "true");
    }
    assert.ok(host.tool("Roads").querySelector('[data-symbol="visibility"]'));
    host.tool("Rectangle").click();
    publish(false);
    assert.deepEqual(selected(), ["Rectangle", "History"]);
    assert.equal(host.tool("Roads").getAttribute("aria-pressed"), "false");
    const off = host.tool("Roads").querySelector(".workbench-icon");
    assert.ok(off?.querySelector('[data-symbol="visibility_off"]') || off?.textContent === iconGlyph("visibility_off"));
    assert.equal(host.tool("Show scale bar").getAttribute("aria-pressed"), "true");
    host.tool("More tools").click();
    await Promise.resolve();
    const trace = document.querySelector('[role="menu"][aria-label="More tools"] button[aria-label="Trace"]');
    assert.equal(trace?.getAttribute("role"), "menuitemradio");
    assert.equal(trace?.getAttribute("aria-checked"), "false");
  } finally {
    host.cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Host isolation: fixed tabs request close for the owning view and current document", async () => {
  function drawing(name: string) {
    const host = config(name);
    host.contributions.actions.push(
      { id: "dismiss", title: "Close drawing", placements: [{ surface: "editor.drawing.close", order: 0 }] },
      { id: "archive", title: "Archive drawing", placements: [{ surface: "editor.drawing.close", order: 1 }] },
    );
    return host;
  }
  const a = mountHost(amber);
  const b = mountHost(drawing("Blue"));
  const tab = (host: typeof a) =>
    host.root.querySelector<HTMLButtonElement>('.workbench-editor-tab-label[aria-selected="true"]')!;
  const close = (host: typeof a) =>
    tab(host).parentElement!.querySelector<HTMLButtonElement>(".workbench-editor-tab-close");
  const pressDelete = (host: typeof a) =>
    tab(host).dispatchEvent(new KeyboardEvent("keydown", { key: "Delete", bubbles: true, cancelable: true }));
  try {
    const fixed = tab(a);
    assert.equal(close(a), null);
    pressDelete(a);
    assert.equal(tab(a), fixed);
    assert.deepEqual(a.sent, []);

    a.apply(drawing("Amber"));
    a.publishViewport(7, true);
    b.publishViewport(23);
    b.receive({ type: "ActionStateSnapshotMessage", states: {
      dismiss: { enabled: false, visible: true, checked: false, disabledReason: "Drawing locked" },
    } });
    assert.equal(close(b)!.disabled, true);
    close(b)!.click();
    pressDelete(b);
    assert.deepEqual(b.sent, []);

    const documentTab = tab(a);
    const canvas = a.root.querySelector("canvas")!;
    close(a)!.click();
    assert.deepEqual(a.sent, [
      { type: "WorkbenchActionInvokeMessage", id: "dismiss", context: { view: "drawing", scope: "7" } },
    ]);
    assert.equal(tab(a), documentTab);
    assert.ok(canvas.isConnected);
    assert.equal(documentTab.getAttribute("aria-description"), "Modified");
    b.receive({ type: "ActionStateSnapshotMessage", states: {
      dismiss: { enabled: false, visible: false, checked: false },
    } });
    pressDelete(b);
    assert.deepEqual(b.sent, [
      { type: "WorkbenchActionInvokeMessage", id: "archive", context: { view: "drawing", scope: "23" } },
    ]);

    a.sent.length = 0;
    documentTab.focus();
    documentTab.dispatchEvent(new KeyboardEvent("keydown", { key: "ContextMenu", bubbles: true }));
    await Promise.resolve();
    const closeEntry = document.querySelector('[role="menuitem"][aria-label="Close drawing"]');
    assert.ok(closeEntry);
    a.publishViewport(8, false, "No drawing");
    assert.equal(tab(a), documentTab);
    assert.equal(a.root.querySelector(".rvis-viewport2d-status")?.textContent, "No drawing");
    assert.equal(closeEntry.isConnected, false);
    assert.equal(close(a), null);
    assert.doesNotMatch(documentTab.getAttribute("aria-keyshortcuts")!, /Delete/);
    documentTab.dispatchEvent(new MouseEvent("auxclick", { button: 1, bubbles: true, cancelable: true }));
    pressDelete(a);
    assert.deepEqual(a.sent, []);
    const palette = a.root.querySelector<HTMLButtonElement>(".workbench-command-palette")!;
    palette.click();
    const emptyCommands = picker("Type a command")!;
    assert.doesNotMatch(emptyCommands.textContent!, /Close drawing|Archive drawing/);
    emptyCommands.querySelector("input")!.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    a.publishViewport(9);
    close(a)!.click();
    assert.equal(tab(a), documentTab);
    assert.deepEqual(a.sent.at(-1), {
      type: "WorkbenchActionInvokeMessage", id: "dismiss", context: { view: "drawing", scope: "9" },
    });

    a.publishViewport(10);
    palette.click();
    const commands = picker("Type a command")!;
    assert.doesNotMatch(commands.textContent!, /Archive drawing/);
    const dismiss = Array.from(commands.querySelectorAll<HTMLElement>('[role="option"]'))
      .find((row) => row.textContent === "Close drawing")!;
    dismiss.click();
    assert.deepEqual(a.sent.at(-1), {
      type: "WorkbenchActionInvokeMessage", id: "dismiss", context: { view: "drawing", scope: "10" },
    });
    assert.equal(tab(a), documentTab);
  } finally {
    a.cleanup();
    b.cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("Host isolation: reload and reset retire only the replaced host's menu and quick picks", async () => {
  const a = mountHost(amber);
  const b = mountHost(blue);
  try {
    a.quickOpen().click();
    const books = picker("Find Amber books")!.querySelector<HTMLElement>('[role="option"]')!;
    assert.equal(books.textContent, "Amber books (#item)");
    books.click();
    a.quickOpen().click();
    assert.ok(picker("Find Amber books"));
    const mint = config("Mint", { quickOpenCollection: "books", insetSidebars: true }, ["measure"]);
    a.apply(mint);
    assert.equal(picker("Find Amber books"), null);
    assert.equal(a.quickOpen().getAttribute("aria-label"), "Find Mint books");
    assert.deepEqual(a.tools().slice(0, 2), ["Measure", "Review Mint"]);
    b.quickOpen().click();
    const notes = picker("Find Blue notes")!.querySelector<HTMLElement>('[role="option"]')!;
    assert.equal(notes.textContent, "Blue notes (#item)");
    a.apply(mint);
    assert.ok(notes.isConnected);
    notes.click();
    assert.deepEqual(a.sent, [{ type: "WorkbenchCollectionInteractionMessage", viewId: "books", rowId: "item" }]);
    assert.deepEqual(b.sent, [{ type: "WorkbenchCollectionInteractionMessage", viewId: "notes", rowId: "item" }]);

    // Replace before keyboard-open's queued focus transfer, with the very same menu ID.
    a.menu().focus();
    a.menu().dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true, cancelable: true }));
    assert.equal(a.menu().getAttribute("aria-expanded"), "true");
    a.apply(amber);
    await Promise.resolve();
    assert.equal(a.menu().getAttribute("aria-expanded"), "false");
    assert.equal(document.querySelector('[role="menu"]'), null);
    assert.equal(document.activeElement?.closest('[role="menu"]'), null);
    a.receive({ type: "ActionStateSnapshotMessage", states: {
      review: { enabled: false, visible: true, checked: false, disabledReason: "Amber is locked" },
    } });
    assert.equal(a.tool("Review Amber").disabled, true);
    a.root.querySelector<HTMLButtonElement>(".workbench-command-palette")!.click();
    const commands = picker("Type a command")!;
    assert.doesNotMatch(commands.textContent!, /Review Amber/);
    a.store.setQuickPickQuery("Review Amber");
    const disabled = commands.querySelector('[role="option"][aria-disabled="true"]');
    assert.match(disabled!.textContent!, /Review Amber/);
    assert.match(disabled!.textContent!, /Amber is locked/);
    a.reset();
    assert.equal(picker("Type a command"), null);
    assert.equal(a.root.querySelector(".workbench-menubar-trigger, .rvis-viewport2d-tools"), null);
    assert.deepEqual(a.toolbar(), []);
    assert.equal(a.quickOpen().getAttribute("aria-label"), "Quick Open");
    assert.ok(a.root.querySelector('button[aria-label="Help"]'));

    // The same bar heights, galleries and commands must not opt a plain host into any custom policy.
    a.apply(config("Plain"));
    a.publishViewport();
    a.tool("Reset Layout").click();
    assert.equal(a.inset(), "");
    assert.ok(a.root.querySelector('button[aria-label="Help"]'));
    assert.ok(a.tools().includes("Brush") && a.tools().includes("Polygon"));
    assert.ok(!a.tools().includes("Zoom in"));
    assert.equal(a.tool("Review Plain").disabled, false);
    a.quickOpen().click();
    const editors = picker("Quick Open")!;
    assert.match(editors.textContent!, /Plain canvas/);
    editors.querySelector("input")!.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    assert.equal(b.quickOpen().getAttribute("aria-label"), "Find Blue notes");
    assert.ok(Number.parseFloat(b.inset()) > 0);
    assert.deepEqual(b.tools().slice(0, 4), ["Rectangle", "Zoom in", "Brush", "Review Blue"]);
    b.tool("Review Blue").click();
    assert.deepEqual(b.sent.at(-1), { type: "WorkbenchActionInvokeMessage", id: "review", context: { view: "drawing" } });
  } finally {
    a.cleanup();
    b.cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});
