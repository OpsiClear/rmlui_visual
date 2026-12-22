import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  filterQuickPickItems,
  initialQuickPickSelection,
  moveQuickPickSelection,
} from "./quickPickModel.ts";
import type { QuickPickItem } from "./types.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";

const items: QuickPickItem[] = [
  {
    id: "zoom",
    title: "Zoom Scene",
    category: "Camera",
    keywords: "orbit",
    detail: "Perspective",
    enabled: false,
  },
  { id: "reset", title: "Reset Scene", category: "Camera", priority: 10 },
  { id: "scene", title: "Scene", category: "View" },
  { id: "tree", title: "Scene Tree", category: "View" },
  { id: "other", title: "Frame Scene", category: "Camera", priority: 10 },
];

Deno.test("Quick Pick ranks exact, prefix and substring matches with stable priority", () => {
  const matches = filterQuickPickItems("sCeNe", items, "Picker");
  assertEquals(matches.map(({ index }) => index), [2, 3, 1, 4, 0]);
  assertEquals(
    filterQuickPickItems("scene", items, "Menu").map(({ index }) => index),
    [0, 1, 2, 3, 4],
  );
});

Deno.test("Quick Pick filters combined terms and highlights title and category", () => {
  const result = filterQuickPickItems(
    "  ZOOM\tCAM orbit perspective ",
    items,
    "Picker",
  );
  assertEquals(result, [{
    item: items[0],
    index: 0,
    titleMatches: [{ start: 0, end: 4 }],
    categoryMatches: [{ start: 0, end: 3 }],
  }]);
  assertEquals(filterQuickPickItems("scene nosuchword", items, "Picker"), []);
});

Deno.test("Quick Pick ranks a translated item by its English title as well", () => {
  const translated: QuickPickItem[] = [
    { id: "list", title: "场景树", alias: "Scene Tree" },
    { id: "scene", title: "场景", alias: "Scene" },
  ];
  const order = (query: string) => filterQuickPickItems(query, translated, "Search").map(({ item }) => item.id);
  assertEquals(order("scene"), ["scene", "list"]);
  assertEquals(order("场景"), ["scene", "list"]);
  assertEquals(order("sctr"), ["list"]);
  assertEquals(filterQuickPickItems("scene", translated, "Search")[0].titleMatches, []);
});

Deno.test("Quick Pick Search recognizes fuzzy matches and preserves original grapheme boundaries", () => {
  assertEquals(filterQuickPickItems("zms", items, "Picker"), []);
  const [result] = filterQuickPickItems("zms", items, "Search");
  assertEquals(result.index, 0);
  assertEquals(result.titleMatches, [
    { start: 0, end: 1 },
    { start: 3, end: 4 },
    { start: 5, end: 6 },
  ]);
  const [unicode] = filterQuickPickItems("é ss", [{
    id: "unicode",
    title: "🙂 e\u0301 ß",
  }], "Picker");
  assertEquals(unicode.titleMatches, [{ start: 3, end: 5 }, {
    start: 6,
    end: 7,
  }]);
});

Deno.test("Quick Pick selection uses original item indices and wraps past disabled items", () => {
  const results = filterQuickPickItems("camera", items, "Picker");
  assertEquals(initialQuickPickSelection(results), 1);
  assertEquals(moveQuickPickSelection(null, 1, results), 1);
  assertEquals(moveQuickPickSelection(1, 1, results), 4);
  assertEquals(moveQuickPickSelection(4, 1, results), 1);
  assertEquals(moveQuickPickSelection(1, -1, results), 4);
  const disabled = filterQuickPickItems("zoom", items, "Picker");
  assertEquals(initialQuickPickSelection(disabled), null);
  assertEquals(moveQuickPickSelection(0, 1, disabled), null);
  assertEquals(moveQuickPickSelection(null, -1, []), null);
});

Deno.test("Quick Pick ignores out-of-order pages and cancels searches on clear and dismiss", async () => {
  const store = createWorkbenchStore();
  const pages = new Map<string, { signal: AbortSignal; finish: (items: QuickPickItem[]) => void }>();
  const accepted: string[] = [];
  const open = () => store.showQuickPick({
    presentation: "Search", placeholder: "Find", empty: "No matches",
    items: [{ id: "recent", title: "Recently opened" }],
    onAccept: (id) => accepted.push(id),
  }, (query, signal) => {
    const { promise, resolve } = Promise.withResolvers<QuickPickItem[]>();
    pages.set(query, { signal, finish: resolve });
    return promise;
  });
  open();
  store.setQuickPickQuery("one");
  store.setQuickPickQuery("two");
  assertEquals(pages.get("one")!.signal.aborted, true);
  assertEquals(store.acceptQuickPick(), false);
  pages.get("two")!.finish([{ id: "match", title: "Matched by metadata" }]);
  await Promise.resolve();
  pages.get("one")!.finish([{ id: "stale", title: "Stale" }]);
  await Promise.resolve();
  store.acceptQuickPick();
  assertEquals(accepted, ["match"]);

  open();
  store.setQuickPickQuery("three");
  store.setQuickPickQuery("");
  assertEquals(pages.get("three")!.signal.aborted, true);
  assertEquals(store.quickPick()?.results[0].item.id, "recent");
  store.setQuickPickQuery("four");
  store.dismissQuickPick();
  assertEquals(pages.get("four")!.signal.aborted, true);
  pages.get("four")!.finish([{ id: "late", title: "Late" }]);
  await Promise.resolve();
  assertEquals(store.quickPick(), null);
});

Deno.test("Empty Command Palette orders contributions by category and title without changing menus or typed ties", () => {
  const store = createWorkbenchStore();
  const surface = "menubar.tools";
  for (const [id, category, title, order] of [
    ["plot", "Tools", "Inspect Plot", 1],
    ["report", "File", "Inspect Report", 0],
    ["draft", "file", "inspect Draft", 2],
  ] as const) {
    store.addAction({ id, category, title, placements: [{ surface, group: 0, order }] });
  }
  store.addAction({ id: "close", title: "Close Draft", placements: [{ surface: "editor.draft.close", group: 0, order: 0 }] });
  store.bindEditorCloseTarget("close", { view: "draft" });
  const first = () => store.quickPick()!.results.slice(0, 3).map(({ item }) => item.id);
  store.invokeAction("workbench.action.showCommands");
  assertEquals(first(), ["draft", "report", "plot"]);
  assertEquals(store.quickPick()!.prompt.items[store.quickPick()!.selectedIndex!].id, "draft");
  store.setQuickPickQuery("Inspect");
  assertEquals(first(), ["plot", "report", "draft"]);
  store.setQuickPickQuery(">  ");
  assertEquals(first(), ["draft", "report", "plot"]);
  assertEquals(store.actionsAt(surface).map(({ definition }) => definition.id), ["report", "plot", "draft"]);
});

Deno.test("Command Palette remembers successful IDs per store but resolves the current target and typed ranking", () => {
  const store = createWorkbenchStore();
  const visits: string[] = [];
  const palette = "workbench.action.showCommands";
  const clear = "local.clearCommandHistory";
  const open = (item: string) => store.invokeAction(palette, { item });
  const results = () => store.quickPick()!.results;
  const pick = (query: string) => {
    store.setQuickPickQuery(query);
    assertEquals(store.acceptQuickPick(), true);
  };
  for (const title of ["Inspect", "Inspect Current", "Inspect Selection"]) {
    store.addAction({ id: title, title, category: "Review", shortcut: "Alt+9", keywords: "property", placements: [] },
      ({ item }) => visits.push(`${title}:${item}`));
  }
  open("A");
  assertEquals(results().some(({ item }) => item.id === palette || item.id === clear), false);
  pick("Inspect Selection");
  open("B");
  assertEquals(results()[0].item.id, "Inspect Selection");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(visits, ["Inspect Selection:A", "Inspect Selection:B"]);
  store.quickOpen();
  store.setQuickPickQuery("> ");
  assertEquals(results().filter(({ item }) => item.id === "Inspect Selection").length, 1);
  store.setQuickPickQuery(">Inspect");
  assertEquals(results().slice(0, 3).map(({ item }) => item.id), ["Inspect", "Inspect Current", "Inspect Selection"]);
  pick(">Review property Alt+9 Current");
  open("C");
  assertEquals(results().slice(0, 2).map(({ item }) => item.id), ["Inspect Current", "Inspect Selection"]);
  assertEquals(createWorkbenchStore().describeAction(clear)?.status.visible, false);
  pick("Clear Command History");
  open("D");
  assertEquals(results().some(({ item }) => item.id === clear || (item.priority ?? 0) > 0), false);
});

Deno.test("Command history drops unavailable rows and cannot run a removed or rebound action", () => {
  const store = createWorkbenchStore();
  const open = () => store.invokeAction("workbench.action.showCommands");
  const id = "host.inspect";
  const command = { id, title: "Inspect Frame", placements: [] };
  let runs = 0;
  store.addAction(command, () => runs++);
  open();
  store.setQuickPickQuery("Inspect Frame");
  assertEquals(store.acceptQuickPick(), true);
  store.setRemoteActionStatuses({ [id]: { enabled: false, disabledReason: "Select a specimen" } });
  open();
  assertEquals(store.quickPick()!.results.some(({ item }) => item.id === id), false);
  store.setQuickPickQuery("specimen");
  assertEquals(store.quickPick()!.results[0].item.disabledReason, "Select a specimen");
  assertEquals(store.quickPick()!.selectedIndex, null);
  assertEquals(store.acceptQuickPick(), false);
  store.clearRemoteActionStatuses();
  open();
  assertEquals(store.quickPick()!.results[0].item.id, id);
  store.removeAction(id);
  store.addAction(command, () => runs += 10);
  assertEquals(store.acceptQuickPick(), false);
  store.refreshQuickPick();
  assertEquals(store.quickPick()!.results.some(({ item }) => item.id === id), false);
  store.removeAction(id);
  open();
  assertEquals(store.quickPick()!.results.some(({ item }) => item.id === id), false);
  assertEquals(runs, 1);
});

Deno.test("Command history is bounded and never promotes a private picker result", () => {
  const store = createWorkbenchStore();
  const accepted: string[] = [];
  for (let i = 0; i < 6; i++) {
    const id = `history-${i}`;
    store.addAction({ id, title: id, placements: [] }, () => accepted.push(id));
    store.openQuickAccess(">");
    store.setQuickPickQuery(id);
    assertEquals(store.acceptQuickPick(), true);
  }
  store.showQuickPick({
    presentation: "Search", placeholder: "Select document", empty: "No documents",
    items: [{ id: "history-0", title: "First" }], onAccept: (id) => accepted.push(id),
  });
  assertEquals(store.acceptQuickPick(), true);
  store.openQuickAccess(">");
  assertEquals(accepted, ["history-0", "history-1", "history-2", "history-3", "history-4", "history-5", "history-0"]);
  assertEquals(store.quickPick()!.results.filter(({ item }) => (item.priority ?? 0) > 0).map(({ item }) => item.id),
    ["history-5", "history-4", "history-3", "history-2", "history-1"]);
});

Deno.test("Quick Open scopes identical command and document IDs without changing ordinary pickers", () => {
  const store = createWorkbenchStore();
  const id = "workbench.action.togglePanel";
  store.openEditorTab({ id, title: "Toggle Panel", kind: "custom" });
  store.openEditorTab({ id: "review", title: "Review", kind: "custom" });
  store.quickOpen();
  store.setQuickPickQuery("Toggle Panel");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(store.activeEditorGroup().activeTabId, id);
  assertEquals(store.panelCollapsed(), false);
  store.quickOpen();
  store.setQuickPickQuery("> Toggle Panel");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(store.panelCollapsed(), true);
  assertEquals(store.activeEditorGroup().activeTabId, id);

  const values: string[] = [];
  store.showQuickPick({
    presentation: "Search", placeholder: "Find text", empty: "No text",
    items: [{ id: "literal", title: "> Toggle Panel" }],
    onAccept: (value) => values.push(value),
  });
  store.setQuickPickQuery("> Toggle Panel");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(values, ["literal"]);
  assertEquals(store.panelCollapsed(), true);
});

Deno.test("Quick Open preserves a navigated item through filtering and provider help without leaking to another store", () => {
  const store = createWorkbenchStore();
  const other = createWorkbenchStore();
  const visits: string[] = [];
  const remove = store.registerQuickPickProvider("@", {
    open: () => ({
      presentation: "Search", placeholder: "Find in page", empty: "No features",
      items: [
        { id: "left", title: "Point one" },
        { id: "right", title: "Point two" },
      ],
      onAccept: (id) => visits.push(id),
    }),
  });
  other.quickOpen();
  other.setQuickPickQuery("@point");
  assertEquals(other.quickPick()!.results, []);
  store.quickOpen();
  store.setQuickPickQuery("@");
  store.navigateQuickPick(1);
  store.setQuickPickQuery("@point");
  store.setQuickPickQuery("?object");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(visits, ["right"]);
  store.quickOpen();
  store.setQuickPickQuery("@point");
  remove();
  assertEquals(store.quickPick(), null);
  assertEquals(other.quickPick()?.query, "@point");
  assertEquals(visits, ["right"]);
});

Deno.test("menu edges and pointer targets skip disabled and filtered commands", () => {
  const results = filterQuickPickItems("camera", items, "Menu");
  const last = moveQuickPickSelection(1, "last", results);
  assertEquals(last, 4);
  assertEquals(moveQuickPickSelection(last, "first", results), 1);
  assertEquals(moveQuickPickSelection(last, { index: 0 }, results), 4);
  assertEquals(moveQuickPickSelection(last, { index: 2 }, results), 4);
  assertEquals(moveQuickPickSelection(last, { index: 1 }, results), 1);
  const disabled = filterQuickPickItems("zoom", items, "Menu");
  assertEquals(moveQuickPickSelection(null, "last", disabled), null);
});
