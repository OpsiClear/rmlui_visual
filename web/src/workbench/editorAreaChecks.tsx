import { strict as assert } from "node:assert";
import { render } from "solid-js/web";
import { WorkbenchEditorArea } from "./components/WorkbenchEditorArea.tsx";
import { bindWorkbenchShortcuts } from "./shortcutDispatcher.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";
import { iconGlyph } from "../icons/iconNames.ts";

function mountEditors() {
  const store = createWorkbenchStore();
  for (const id of ["Alpha", "Beta", "Gamma"]) {
    store.openEditorTab({ id, title: id, kind: "custom", dirty: id === "Gamma" });
  }
  const host = document.createElement("div");
  document.body.append(host);
  const dispose = render(() => (
    <WorkbenchEditorArea
      store={store}
      viewport={<input aria-label="Viewport" />}
      renderTab={(tab) => <input aria-label={tab.title} />}
    />
  ), host);
  return {
    store,
    host,
    tab: (name: string) => host.querySelector<HTMLButtonElement>(`[role="tab"][aria-label="${name}"]`)!,
    draft: () => host.querySelector<HTMLInputElement>('input[aria-label="Gamma"]')!,
    order: () => Array.from(host.querySelectorAll('[role="tab"]'), (tab) => tab.getAttribute("aria-label")),
    cleanup() {
      dispose();
      host.remove();
    },
  };
}

function press(element: HTMLElement, key: string, modifiers: KeyboardEventInit = {}, handled = true) {
  const event = new KeyboardEvent("keydown", { bubbles: true, cancelable: true, key, ...modifiers });
  element.dispatchEvent(event);
  assert.equal(event.defaultPrevented, handled, key);
}

Deno.test("modified editors keep their title, pin and close action distinct", () => {
  const { store, host, tab, cleanup } = mountEditors();
  const close = (name: string) => host.querySelector<HTMLButtonElement>(`button[aria-label="Close ${name}"]`);
  const closeGlyph = (name: string) => close(name)!.querySelector<HTMLElement>(".workbench-symbol")?.dataset.symbol;
  const marker = (name: string) => tab(name).querySelector(".workbench-editor-modified");
  try {
    assert.equal(marker("Gamma")?.textContent, "*");
    assert.equal(marker("Gamma")?.getAttribute("aria-hidden"), "true");
    assert.equal(tab("Gamma").getAttribute("aria-description"), "Modified");
    assert.equal(closeGlyph("Gamma"), "close");
    assert.equal(marker("Beta"), null);
    assert.equal(closeGlyph("Beta"), "close");

    store.invokeAction("local.editor.pin");
    assert.equal(tab("Gamma").getAttribute("aria-description"), "Pinned, modified");
    assert.equal(tab("Gamma").querySelector(".workbench-icon")?.textContent, iconGlyph("push_pin"));
    assert.equal(closeGlyph("Gamma"), "close");

    const fixed = { id: "fixed", viewId: "map", title: "Map", kind: "custom", closable: false } as const;
    store.openEditorTab({ ...fixed, dirty: true });
    assert.equal(marker("Map")?.textContent, "*");
    assert.equal(close("Map"), null);
    press(tab("Map"), "Delete");
    close("Gamma")!.click();
    assert.equal(store.acceptQuickPick(), true);
    assert.ok(tab("Gamma"));
    close("Gamma")!.click();
    const discard = store.quickPick()!.results.find((result) => result.item.id === "discard")!;
    assert.equal(store.acceptQuickPick(discard.index), true);
    assert.equal(tab("Gamma"), null);
    assert.equal(tab("Map").getAttribute("aria-selected"), "true");

    store.updateEditorTab(store.activeEditorGroupId(), { ...fixed, dirty: false });
    assert.equal(marker("Map"), null);
    assert.equal(tab("Map").getAttribute("aria-description"), null);
    assert.equal(close("Map"), null);

    let dismissed: string | undefined;
    store.addAction({
      id: "dismiss", title: "Dismiss map", placements: [{ surface: "editor.map.close", group: 0, order: 0 }],
    }, ({ view }) => { dismissed = view; });
    close("Map")!.click();
    assert.equal(dismissed, fixed.viewId);
    assert.ok(tab("Map"));
  } finally {
    cleanup();
  }
});

Deno.test("editor keyboard moves retain the input and draft, focus the moved tab and collapse empty groups", () => {
  const { store, draft, order, tab, cleanup } = mountEditors();
  try {
    const input = draft();
    input.value = "unsaved text";
    input.setSelectionRange(2, 5);
    const modifiers = { altKey: true, shiftKey: true };
    tab("Gamma").focus();
    press(tab("Gamma"), "ArrowLeft", modifiers);
    assert.deepEqual(order(), ["3D Viewport", "Alpha", "Gamma", "Beta"]);
    assert.equal(document.activeElement, tab("Gamma"));
    store.splitEditorGroup("vertical", store.activeEditorGroupId(), "Gamma");
    assert.equal(document.activeElement, tab("Gamma"));
    assert.equal(draft(), input);
    press(tab("Gamma"), "ArrowUp", modifiers);
    assert.equal(store.editorLeaves().length, 1);
    assert.equal(document.activeElement, tab("Gamma"));
    assert.equal(draft(), input);
    press(tab("Gamma"), "Home");
    assert.equal(document.activeElement, tab("3D Viewport"));
    press(tab("3D Viewport"), "End");
    assert.equal(draft(), input);
    assert.equal(input.value, "unsaved text");
    assert.deepEqual([input.selectionStart, input.selectionEnd], [2, 5]);
    assert.equal(document.activeElement, tab("Gamma"));
    assert.equal(input.closest('[role="tabpanel"]')?.getAttribute("aria-labelledby"), tab("Gamma").id);
  } finally {
    cleanup();
  }
});

Deno.test("pointer and keyboard menus act on their invoker, omit invalid actions and protect pinned editors", async () => {
  const { tab, store, order, cleanup } = mountEditors();
  const item = (name: string) => document.querySelector<HTMLButtonElement>(`[role="menuitem"][aria-label="${name}"]`);
  try {
    tab("Alpha").dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    await Promise.resolve();
    item("Pin Tab")!.click();
    assert.deepEqual(order(), ["Alpha", "3D Viewport", "Beta", "Gamma"]);
    assert.equal(store.activeEditorGroup().activeTabId, "Gamma");
    tab("Gamma").focus();
    press(tab("Gamma"), "F10", { shiftKey: true });
    await Promise.resolve();
    assert.equal(item("Move Tab Right"), null);
    assert.equal(item("Unpin Tab"), null);
    item("Close Others")!.click();
    assert.deepEqual(order(), ["Alpha", "3D Viewport", "Gamma"]);
    assert.equal(document.activeElement, tab("Gamma"));
    press(tab("Gamma"), "Home");
    press(tab("Alpha"), "ContextMenu");
    await Promise.resolve();
    assert.equal(item("Pin Tab"), null);
    assert.equal(item("Move Tab Right"), null);
    item("Unpin Tab")!.click();
    assert.equal(store.activeEditorGroup().tabs[0].pinned, false);
    press(tab("Alpha"), "ArrowRight");
    press(tab("3D Viewport"), "ContextMenu");
    await Promise.resolve();
    assert.equal(item("Close Tab"), null);
    press(document.activeElement as HTMLElement, "Escape");
    assert.equal(document.activeElement, tab("3D Viewport"));
  } finally {
    cleanup();
  }
});

Deno.test("tab close menus and Reopen act on the invoker and restore keyboard focus and editor content", async () => {
  const { host, store, tab, order, cleanup } = mountEditors();
  const unbind = bindWorkbenchShortcuts(store, document, () => false);
  const item = (name: string) => document.querySelector<HTMLButtonElement>(`[role="menuitem"][aria-label="${name}"]`);
  const shortcut = { ctrlKey: true, shiftKey: true };
  try {
    tab("Alpha").focus();
    press(tab("Alpha"), "T", shortcut, false);
    press(tab("Alpha"), "F10", { shiftKey: true });
    await Promise.resolve();
    item("Close to the Right")!.click();
    assert.deepEqual(order(), ["3D Viewport", "Alpha", "Gamma"]);
    assert.equal(document.activeElement, tab("Alpha"));
    press(tab("Alpha"), "T", shortcut);
    assert.deepEqual(order(), ["3D Viewport", "Alpha", "Beta", "Gamma"]);
    assert.equal(document.activeElement, tab("Beta"));
    assert.ok(host.querySelector('[data-editor-id="Beta"] input[aria-label="Beta"]'));
    press(tab("Beta"), "T", shortcut, false);
    press(tab("Beta"), "ContextMenu");
    await Promise.resolve();
    assert.equal(item("Close to the Right"), null);
    item("Close Saved")!.click();
    assert.deepEqual(order(), ["3D Viewport", "Gamma"]);
    const input = host.querySelector<HTMLInputElement>('input[aria-label="Gamma"]')!;
    input.focus();
    press(input, "T", shortcut, false);
    store.preferences.setShortcut("local.editor.reopenClosed", "Alt+F7");
    tab("Gamma").focus();
    press(tab("Gamma"), "T", shortcut, false);
    press(tab("Gamma"), "F7", { altKey: true });
    assert.equal(document.activeElement, tab("Beta"));
    store.setPrimaryViewportEnabled(false);
    store.updateEditorTab(store.activeEditorGroupId(), { id: "Gamma", title: "Gamma", kind: "custom", dirty: false });
    press(tab("Beta"), "ContextMenu");
    await Promise.resolve();
    item("Close All")!.click();
    assert.deepEqual(order(), []);
    const reopen = host.querySelector<HTMLButtonElement>('button[aria-label="Reopen Closed Editor"]')!;
    assert.equal(reopen.querySelector("kbd")?.textContent, "Alt+F7");
    reopen.click();
    assert.equal(document.activeElement, tab("Gamma"));
    press(tab("Gamma"), "w", { ctrlKey: true });
    store.preferences.resetShortcut("local.editor.reopenClosed");
    press(document.activeElement as HTMLElement, "T", shortcut);
    assert.equal(document.activeElement, tab("Gamma"));
    assert.ok(store.invokeAction("workbench.action.showCommands"));
    store.setQuickPickQuery("Reopen Closed Editor");
    assert.ok(store.acceptQuickPick());
    assert.equal(document.activeElement, tab("Beta"));
    assert.deepEqual(order(), ["Beta", "Gamma"]);
  } finally {
    unbind();
    cleanup();
  }
});

Deno.test("held Ctrl+Tab traverses MRU in both directions and promotes only on release or blur", () => {
  const { store, tab, cleanup } = mountEditors();
  const unbind = bindWorkbenchShortcuts(store, document, () => false);
  const ctrl = { ctrlKey: true };
  const reverse = { ...ctrl, shiftKey: true };
  try {
    store.setPrimaryViewportEnabled(false);
    tab("Gamma").focus();
    press(tab("Gamma"), "Tab", ctrl);
    assert.equal(document.activeElement, tab("Beta"));
    press(tab("Beta"), "Tab", { ...ctrl, repeat: true });
    assert.equal(document.activeElement, tab("Alpha"));
    press(tab("Alpha"), "Tab", reverse);
    assert.equal(document.activeElement, tab("Beta"));
    tab("Beta").dispatchEvent(new KeyboardEvent("keyup", { key: "Shift", bubbles: true, ...ctrl }));
    press(tab("Beta"), "Tab", ctrl);
    assert.equal(document.activeElement, tab("Alpha"));
    press(tab("Alpha"), "Tab", reverse);
    tab("Beta").dispatchEvent(new KeyboardEvent("keyup", { key: "Control", bubbles: true }));
    press(tab("Beta"), "Tab", ctrl);
    assert.equal(document.activeElement, tab("Gamma"));
    document.defaultView!.dispatchEvent(new Event("blur"));
    press(tab("Gamma"), "Tab", ctrl);
    assert.equal(document.activeElement, tab("Beta"));
    tab("Beta").dispatchEvent(new KeyboardEvent("keyup", { key: "Control", bubbles: true }));
    assert.ok(store.invokeAction("local.editor.back"));
    assert.equal(document.activeElement, tab("Gamma"));
    assert.ok(store.invokeAction("local.editor.forward"));
    assert.equal(document.activeElement, tab("Beta"));
    press(tab("Beta"), "Tab", reverse);
    assert.equal(document.activeElement, tab("Alpha"));
    press(tab("Alpha"), "Tab", reverse);
    assert.equal(document.activeElement, tab("Gamma"));
    tab("Gamma").dispatchEvent(new KeyboardEvent("keyup", { key: "Control", bubbles: true }));
    store.preferences.setShortcut("local.editor.switchRecent", "Alt+F8");
    press(tab("Gamma"), "Tab", ctrl, false);
    press(tab("Gamma"), "F8", { altKey: true });
    assert.equal(document.activeElement, tab("Beta"));
    press(tab("Beta"), "F8", { altKey: true });
    assert.equal(document.activeElement, tab("Alpha"));
    tab("Alpha").dispatchEvent(new KeyboardEvent("keyup", { key: "Alt", bubbles: true }));
    assert.ok(store.invokeAction("local.editor.switchRecent"));
    assert.equal(document.activeElement, tab("Gamma"));
    assert.ok(store.invokeAction("local.editor.switchRecent"));
    assert.equal(document.activeElement, tab("Alpha"));
  } finally {
    unbind();
    cleanup();
  }
});

Deno.test("host acknowledgements keep an in-progress cycle across previously unvisited groups", () => {
  const { store, tab, cleanup } = mountEditors();
  const unbind = bindWorkbenchShortcuts(store, document, () => true);
  const host = (id: string, other?: string) => ({
    id, kind: "leaf" as const, activeTabId: id, breadcrumbs: [],
    tabs: (other ? [id, other] : [id]).map((name) => ({
      id: name, title: name, kind: "custom" as const, retained: true,
    })),
  });
  const sent: string[] = [];
  const stop = store.onEditorSessionChange((model) => {
    sent.push(store.activeEditorGroup().activeTabId!);
    store.applyEditorSession(structuredClone(model));
  });
  try {
    store.applyEditorSession({
      activeGroupId: "One",
      root: {
        kind: "split", id: "split", orientation: "horizontal", ratio: 0.5,
        first: host("One"), second: host("Two", "Three"),
      },
    });
    tab("One").focus();
    press(tab("One"), "Tab", { metaKey: true });
    assert.equal(document.activeElement, tab("Two"));
    press(tab("Two"), "Tab", { metaKey: true });
    assert.equal(document.activeElement, tab("Three"));
    tab("Three").dispatchEvent(new KeyboardEvent("keyup", { key: "Meta", bubbles: true }));
    press(tab("Three"), "Tab", { metaKey: true });
    assert.equal(document.activeElement, tab("One"));
    assert.deepEqual(sent, ["Two", "Three", "One"]);
  } finally {
    stop();
    unbind();
    cleanup();
  }
});

Deno.test("a stale tab menu cannot close replacement tabs, and ordinary form edits survive bulk close", async () => {
  const { host, store, tab, order, cleanup } = mountEditors();
  try {
    tab("Beta").click();
    const draft = host.querySelector<HTMLInputElement>('input[aria-label="Beta"]')!;
    draft.value = "work in progress";
    draft.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(tab("Beta").getAttribute("aria-description"), "Modified");
    tab("Alpha").click();
    const search = host.querySelector<HTMLInputElement>('input[aria-label="Alpha"]')!;
    search.type = "search";
    search.value = "filter";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(tab("Alpha").getAttribute("aria-description"), null);
    press(tab("Alpha"), "ContextMenu");
    await Promise.resolve();
    const old = document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Close All"]')!;
    store.closeEditorTab(store.activeEditorGroupId(), "Alpha", "unregister");
    store.openEditorTab({ id: "Alpha", title: "New Alpha", kind: "custom" });
    old.click();
    assert.deepEqual(order(), ["3D Viewport", "Beta", "Gamma", "New Alpha"]);
    assert.ok(store.invokeAction("local.editor.closeAll"));
    assert.deepEqual(order(), ["3D Viewport", "Beta", "Gamma"]);
    assert.equal(host.querySelector('input[aria-label="Beta"]'), draft);
    assert.equal(draft.value, "work in progress");
  } finally {
    cleanup();
  }
});

Deno.test("group overflow reveals a hidden selection without scrolling the action toolbar or targeting a sibling", () => {
  const { store, tab, cleanup } = mountEditors();
  try {
    const left = store.activeEditorGroupId();
    store.splitEditorGroup("horizontal", left, "Gamma");
    const group = tab("Beta").closest("section")!;
    const actions = group.querySelector<HTMLElement>(".workbench-editor-actions")!;
    const row = group.querySelector<HTMLElement>(".workbench-editor-tab-list")!;
    // The DOM harness has no layout engine. Model a one-tab scroll window.
    Object.defineProperties(row, { clientWidth: { value: 80 }, scrollWidth: { value: 240 } });
    Array.from(row.children).forEach((element, index) => {
      Object.defineProperties(element, { offsetLeft: { value: index * 80 }, offsetWidth: { value: 80 } });
    });
    actions.querySelector<HTMLButtonElement>('[aria-label="Show Editors in Group"]')!.click();
    assert.deepEqual(store.quickPick()?.prompt.items.map((item) => item.title), ["3D Viewport", "Alpha", "Beta"]);
    store.setQuickPickQuery("Alpha");
    assert.equal(store.acceptQuickPick(), true);
    assert.equal(store.activeEditorGroupId(), left);
    assert.equal(document.activeElement, tab("Alpha"));
    assert.equal(row.scrollLeft, 80);
    assert.equal(actions.scrollLeft, 0);
    assert.equal(actions.isConnected, true);
    actions.querySelector<HTMLButtonElement>('[aria-label="Show Open Editors"]')!.click();
    store.setQuickPickQuery("Gamma");
    assert.equal(store.acceptQuickPick(), true);
    assert.equal(document.activeElement, tab("Gamma"));
    assert.equal(store.activeEditorGroup().activeTabId, "Gamma");
  } finally {
    cleanup();
  }
});

Deno.test("pinned rows, dimming and group maximize change presentation without discarding editor state", () => {
  const { host, store, tab, draft, order, cleanup } = mountEditors();
  try {
    const input = draft();
    input.value = "draft";
    store.invokeAction("local.editor.pin");
    const before = order();
    store.preferences.set("pinnedRow", true);
    store.preferences.set("pinnedSizing", "compact");
    assert.deepEqual(order(), before);
    const strip = tab("Gamma").closest('[role="tablist"]')!;
    const selection = () => strip.querySelectorAll('[aria-selected="true"]');
    assert.equal(selection().length, 1);
    assert.equal(selection()[0], tab("Gamma"));
    assert.equal(strip.querySelectorAll('button[tabindex="0"]').length, 1);
    assert.equal(host.querySelectorAll(".workbench-editor-tab-list").length, 2);
    assert.equal(tab("Gamma").closest(".workbench-editor-tab-list")?.children.length, 1);
    assert.ok(tab("Gamma").closest('[data-pinned-sizing="compact"]'));
    tab("Gamma").focus();
    press(tab("Gamma"), "ArrowRight");
    assert.equal(selection().length, 1);
    assert.equal(selection()[0], tab("3D Viewport"));
    assert.equal(document.activeElement, tab("3D Viewport"));
    press(tab("3D Viewport"), "Home");
    assert.equal(document.activeElement, tab("Gamma"));
    const first = store.activeEditorGroupId();
    store.splitEditorGroup("horizontal", first, "Beta");
    store.preferences.set("dimInactive", true);
    assert.equal(tab("Gamma").closest("section")?.classList.contains("is-dimmed"), true);
    assert.equal(tab("Beta").closest("section")?.classList.contains("is-dimmed"), false);
    store.invokeAction("local.editor.toggleMaximized");
    assert.equal(host.querySelectorAll(".workbench-editor-group").length, 1);
    assert.equal(document.activeElement, tab("Beta"));
    store.invokeAction("local.editor.toggleMaximized");
    assert.equal(host.querySelectorAll(".workbench-editor-group").length, 2);
    assert.equal(draft(), input);
    assert.equal(input.value, "draft");
    store.invokeAction("local.editor.focusGroup1");
    assert.equal(document.activeElement, tab("Gamma"));
    assert.equal(tab("Gamma").closest("section")?.classList.contains("is-dimmed"), false);
    store.preferences.set("dimInactive", false);
    assert.equal(host.querySelector(".workbench-editor-group.is-dimmed"), null);
  } finally {
    cleanup();
  }
});

Deno.test("preview reuse stops on double click, an editor input, Keep Open or disabling previews", () => {
  const { host, store, tab, order, cleanup } = mountEditors();
  const preview = (id: string) => store.openEditorTab({ id, title: id, kind: "custom", preview: true });
  try {
    preview("First");
    preview("Second");
    assert.equal(tab("First"), null);
    assert.equal(tab("Second").getAttribute("aria-description"), "Preview");
    tab("Second").dispatchEvent(new MouseEvent("dblclick", { bubbles: true, detail: 2 }));
    assert.equal(tab("Second").getAttribute("aria-description"), null);
    preview("Draft");
    const input = host.querySelector<HTMLInputElement>('input[aria-label="Draft"]')!;
    input.value = "work in progress";
    input.dispatchEvent(new Event("input", { bubbles: true }));
    preview("Third");
    press(tab("Third"), "Enter", { metaKey: true });
    preview("Fourth");
    store.preferences.set("enablePreview", false);
    assert.equal(tab("Fourth").getAttribute("aria-description"), null);
    store.preferences.set("enablePreview", true);
    preview("Fifth");
    assert.deepEqual(order(), ["3D Viewport", "Alpha", "Beta", "Gamma", "Second", "Draft", "Third", "Fourth", "Fifth"]);
    assert.equal(store.invokeAction("local.editor.closeOthers"), true);
    assert.deepEqual(order(), ["3D Viewport", "Gamma", "Draft", "Fifth"]);
    assert.equal(host.querySelector('input[aria-label="Draft"]'), input);
    assert.equal(input.value, "work in progress");
  } finally {
    cleanup();
  }
});

Deno.test("a host removing a preceding tab does not retarget keyboard close to its successor", () => {
  const { store, tab, order, cleanup } = mountEditors();
  try {
    const group = store.activeEditorGroup();
    const apply = (ids: string[]) => store.applyEditorSession({
      root: {
        ...group,
        tabs: ids.map((id) => ({ id, title: `Host ${id}`, kind: "custom", retained: true })),
        activeTabId: "B",
      },
      activeGroupId: group.id,
    });
    apply(["A", "B", "C"]);
    const focused = tab("Host B");
    focused.focus();
    apply(["B", "C"]);
    assert.equal(document.activeElement, focused);
    assert.equal(tab("Host B"), focused);
    press(document.activeElement as HTMLElement, "Delete");
    assert.deepEqual(order(), ["Host C"]);
    assert.equal(document.activeElement, tab("Host C"));
  } finally {
    cleanup();
  }
});

Deno.test("a temporary host session parks the original live editor and restores its draft", () => {
  const { store, draft, order, cleanup } = mountEditors();
  try {
    const input = draft();
    input.value = "pending notes";
    input.setSelectionRange(1, 4);
    store.applyEditorSession({
      root: {
        id: "host", kind: "leaf", activeTabId: "document", breadcrumbs: [],
        tabs: [{ id: "document", title: "Document", kind: "custom", retained: true }],
      },
      activeGroupId: "host",
    });
    assert.deepEqual(order(), ["Document"]);
    store.applyEditorSession(undefined);
    assert.deepEqual(order(), ["3D Viewport", "Alpha", "Beta", "Gamma"]);
    assert.equal(draft(), input);
    assert.equal(input.value, "pending notes");
    assert.deepEqual([input.selectionStart, input.selectionEnd], [1, 4]);
  } finally {
    cleanup();
  }
});

Deno.test("Ctrl, Cmd and Shift select tab actions without adding tab stops or losing the active draft", async () => {
  const { store, tab, host, order, draft, cleanup } = mountEditors();
  const selected = () => Array.from(host.querySelectorAll('[role="tab"][aria-selected="true"]'),
    (node) => node.getAttribute("aria-label"));
  const click = (name: string, modifiers: MouseEventInit) =>
    tab(name).dispatchEvent(new MouseEvent("click", { bubbles: true, cancelable: true, ...modifiers }));
  try {
    const input = draft();
    input.value = "retain";
    click("Alpha", { ctrlKey: true });
    assert.deepEqual(selected(), ["Alpha", "Gamma"]);
    assert.equal(document.activeElement, tab("Alpha"));
    click("Gamma", { metaKey: true });
    assert.deepEqual(selected(), ["Alpha"]);
    click("Gamma", { shiftKey: true });
    assert.deepEqual(selected(), ["Alpha", "Beta", "Gamma"]);
    assert.equal(host.querySelectorAll('[role="tab"][tabindex="0"]').length, 1);
    assert.equal(document.activeElement, tab("Gamma"));
    press(tab("Gamma"), "ArrowLeft", { shiftKey: true });
    assert.deepEqual(selected(), ["Alpha", "Beta"]);
    press(tab("Beta"), "F10", { shiftKey: true });
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Pin Selected Tabs"]')!.click();
    assert.deepEqual(order(), ["Alpha", "Beta", "3D Viewport", "Gamma"]);
    store.invokeAction("local.editor.togglePinnedRow");
    store.preferences.set("pinnedSizing", "compact");
    assert.deepEqual(selected(), ["Alpha", "Beta"]);
    assert.equal(document.activeElement, tab("Beta"));
    press(tab("Beta"), "Delete");
    assert.deepEqual(order(), ["Alpha", "Beta", "3D Viewport", "Gamma"]);
    press(tab("Beta"), "p", { ctrlKey: true, altKey: true });
    press(tab("Beta"), "a", { metaKey: true });
    assert.deepEqual(selected(), order());
    press(tab("Beta"), "Delete");
    assert.deepEqual(order(), ["3D Viewport", "Gamma"]);
    assert.deepEqual(selected(), ["3D Viewport", "Gamma"]);
    assert.equal(draft(), input);
    assert.equal(input.value, "retain");
  } finally {
    cleanup();
  }
});

Deno.test("keyboard focus can skip a tab and add a nonadjacent selection before moving it", () => {
  const { store, tab, order, cleanup } = mountEditors();
  try {
    tab("Gamma").focus();
    press(tab("Gamma"), "Home", { ctrlKey: true });
    press(tab("3D Viewport"), "w", { ctrlKey: true });
    assert.equal(store.quickPick(), null);
    assert.equal(store.activeEditorGroup().activeTabId, "Gamma");
    tab("Gamma").focus();
    press(tab("Gamma"), "ArrowLeft", { ctrlKey: true });
    press(tab("Beta"), "ArrowLeft", { ctrlKey: true });
    assert.equal(document.activeElement, tab("Alpha"));
    assert.equal(store.activeEditorGroup().activeTabId, "Gamma");
    press(tab("Alpha"), " ", { ctrlKey: true });
    assert.deepEqual(store.activeEditorGroup().selectedTabIds, ["Alpha", "Gamma"]);
    press(tab("Alpha"), "ArrowLeft", { altKey: true, shiftKey: true });
    assert.deepEqual(order(), ["Alpha", "3D Viewport", "Gamma", "Beta"]);
    assert.equal(document.activeElement, tab("Alpha"));
    press(tab("Alpha"), "Escape");
    assert.equal(store.activeEditorGroup().selectedTabIds, undefined);
    assert.equal(tab("Alpha").getAttribute("aria-selected"), "true");
    assert.equal(tab("Gamma").getAttribute("aria-selected"), "false");
  } finally {
    cleanup();
  }
});
