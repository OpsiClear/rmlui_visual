import { strict as assert } from "node:assert";
import { type Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal } from "solid-js";
import { createWorkbenchViewRenderer } from "../renderWorkbenchView.tsx";
import { createDocumentStore } from "../../protocol/documentStore.ts";
import { createLayer1BridgeState, createLayer1Sender, createLayer1ViewInteractions } from "../../protocol/layer1Handler.ts";
import { type ActionContext, type CollectionRow, type CollectionSnapshot } from "../../workbench/types.ts";
import { createAreaTabs, SideBarTabs, WorkbenchViewContainer } from "../../workbench/components/WorkbenchViewContainer.tsx";
import { ViewLayout } from "../../workbench/viewLayout.ts";
import { createWorkbenchStore } from "../../workbench/workbenchStore.ts";
import { type CollectionInteraction, CollectionView } from "../../modules/scene/CollectionView.tsx";
import { mountCollection } from "../../visual/collection.tsx";
import { mount, selectedPanel, waitFor } from "../../workbench/views/workbenchViewsHarness.tsx";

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

Deno.test("Gallery actions edit the inspected row even while search hides it, without losing line breaks", async () => {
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
    const choice = await waitFor(() => host.querySelector("select"), "select");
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
