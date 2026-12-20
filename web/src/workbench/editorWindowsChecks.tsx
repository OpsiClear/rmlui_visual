import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { render } from "solid-js/web";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { WorkbenchEditorArea } from "./components/WorkbenchEditorArea.tsx";
import { WorkbenchQuickPick } from "./components/WorkbenchQuickPick.tsx";
import { moveEditorRoot, onEditorDocument, onEditorWindow } from "./editorDocuments.ts";
import { bindWorkbenchShortcuts } from "./shortcutDispatcher.ts";
import { ContextMenu } from "./views/ContextMenu.tsx";
import { createWorkbenchStore } from "./workbenchStore.ts";

const note = { id: "notes", title: "Notes", kind: "custom", dirty: true } as const;

function mountEditor() {
  const actions: string[] = [];
  const edits: string[] = [];
  const store = createWorkbenchStore({ onActionInvoke: (id) => actions.push(id) });
  const host = document.createElement("div");
  document.body.appendChild(host);
  const detach = onEditorDocument(store, (doc) =>
    bindWorkbenchShortcuts(store, doc, () => false)
  );
  const dispose = render(() => (
    <>
      <WorkbenchEditorArea
        store={store}
        viewport={<canvas tabIndex={0} aria-label="Scene" />}
        renderTab={(tab) => (
          <>
            <WorkbenchIcon name="more_horiz" />
            <textarea
              aria-label={tab.title}
              onInput={(event) => edits.push(event.currentTarget.value)}
            />
          </>
        )}
      />
      <WorkbenchQuickPick store={store} />
    </>
  ), host);
  return {
    store,
    host,
    actions,
    edits,
    async cleanup() {
      dispose();
      detach();
      host.remove();
      await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    },
  };
}

function press(target: HTMLElement, key: string, options?: KeyboardEventInit) {
  const view = target.ownerDocument.defaultView!;
  const event = new view.KeyboardEvent("keydown", {
    key, code: key, bubbles: true, cancelable: true, ...options,
  });
  target.dispatchEvent(event);
  return event.defaultPrevented;
}

Deno.test("floating editor waits for template insertion and tracks only the owning window", async () => {
  const main = document.defaultView!;
  const popup = main.open("", "_blank", "popup")!;
  const fragment = document.createElement("template").content;
  const root = document.createElement("div");
  const canvas = document.createElement("canvas");
  root.append(canvas);
  fragment.append(root);
  const sizes: number[] = [];
  Object.defineProperty(popup, "devicePixelRatio", { configurable: true, value: 2 });
  const detach = onEditorWindow(canvas, (view) => {
    const resize = () => sizes.push(view.devicePixelRatio);
    resize();
    view.addEventListener("resize", resize);
    return () => view.removeEventListener("resize", resize);
  });
  try {
    assert.deepEqual(sizes, []);
    document.body.append(fragment);
    await (main as unknown as TestWindow).happyDOM.waitUntilComplete();
    assert.deepEqual(sizes, [main.devicePixelRatio]);
    moveEditorRoot(root, popup.document.body);
    main.dispatchEvent(new Event("resize"));
    popup.dispatchEvent(new Event("resize"));
    assert.deepEqual(sizes, [main.devicePixelRatio, 2, 2]);
    moveEditorRoot(root, document.body);
    popup.dispatchEvent(new Event("resize"));
    assert.deepEqual(sizes, [main.devicePixelRatio, 2, 2, main.devicePixelRatio]);
  } finally {
    detach();
    root.remove();
    popup.close();
    await (main as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("floating editor keeps the live draft, theme, input events and keyboard focus", async () => {
  const { store, host, actions, edits, cleanup } = mountEditor();
  const style = document.createElement("style");
  style.textContent = '@font-face { font-family: Draft; src: local("Draft"); }';
  document.head.appendChild(style);
  const root = document.documentElement;
  const previous = root.getAttribute("style");
  const token = "--vscode-editor-background";
  root.style.setProperty(token, "navy");
  try {
    store.openEditorTab(note);
    const editor = host.querySelector("textarea")!;
    editor.focus();
    editor.value = "unfinished";
    editor.setSelectionRange(2, 5);
    assert.ok(store.invokeAction("local.editor.float"));
    const doc = editor.ownerDocument;
    assert.ok(doc !== document && !host.contains(editor));
    const view = doc.defaultView!;
    assert.equal(doc.activeElement === editor && doc.querySelector("textarea") === editor, true);
    assert.equal(editor.selectionStart, 2);
    assert.equal(editor.selectionEnd, 5);
    assert.match(doc.title, /\* Notes/);
    assert.ok(doc.head.textContent?.includes("font-family: Draft"));
    assert.equal(doc.documentElement.style.getPropertyValue(token), "navy");
    root.style.setProperty(token, "ivory");
    const { promise, resolve } = Promise.withResolvers<number>();
    document.defaultView!.requestAnimationFrame(resolve);
    await promise;
    assert.equal(doc.documentElement.style.getPropertyValue(token), "ivory");

    editor.value += " draft";
    editor.dispatchEvent(new view.Event("input", { bubbles: true }));
    assert.deepEqual(edits, ["unfinished draft"]);
    store.updateEditorTab(store.activeEditorGroupId(), { ...note, title: "Renamed" });
    assert.match(doc.title, /\* Renamed/);
    assert.ok(doc.querySelector("textarea") === editor);
    store.preferences.setShortcut("local.editor.dock", "F8");
    assert.equal(press(editor, "F8"), false);
    assert.equal(press(editor, "F6"), true);
    const back = doc.querySelector("header button") as HTMLButtonElement;
    assert.ok(doc.activeElement === back);
    assert.equal(press(back, "F8"), true);
    assert.ok(view.closed && host.contains(editor));
    assert.ok(document.activeElement === editor);
    assert.equal(editor.value, "unfinished draft");
    editor.dispatchEvent(new Event("input", { bubbles: true }));
    assert.deepEqual(edits, ["unfinished draft", "unfinished draft"]);
    assert.deepEqual(actions, []);
  } finally {
    style.remove();
    if (previous === null) root.removeAttribute("style");
    else root.setAttribute("style", previous);
    await cleanup();
  }
});

Deno.test("blocked pop-out keeps the viewport docked; pagehide returns the same canvas", async () => {
  const { store, host, cleanup } = mountEditor();
  const mainView = document.defaultView!;
  const open = mainView.open;
  let popup: Window | undefined;
  try {
    const canvas = host.querySelector("canvas")!;
    canvas.focus();
    mainView.open = () => null;
    store.invokeAction("local.editor.float");
    assert.ok(host.contains(canvas));
    assert.match(store.quickPick()!.prompt.placeholder, /blocked/i);
    assert.equal(store.invokeAction("local.editor.dock"), false);
    mainView.open = open;
    assert.ok(store.acceptQuickPick());
    const child = canvas.ownerDocument;
    assert.ok(child !== document && child.activeElement === canvas);
    popup = child.defaultView!;
    store.openEditorTab(note);
    assert.ok(child.contains(canvas));
    popup.dispatchEvent(new Event("pagehide"));
    assert.ok(host.contains(canvas) && document.activeElement === canvas);
    assert.equal(store.invokeAction("local.editor.dock"), false);
    assert.equal(press(child.body, "F1"), false);
    assert.equal(store.quickPick(), null);
  } finally {
    mainView.open = open;
    popup?.close();
    await cleanup();
  }
});

Deno.test("floating editor regains Quick Open focus on Escape, not on switching editors", async () => {
  const { host, store, cleanup } = mountEditor();
  try {
    store.openEditorTab(note);
    store.activateEditorTab(store.activeEditorGroupId(), "viewer3d");
    const canvas = host.querySelector("canvas")!;
    store.invokeAction("local.editor.float");
    const child = canvas.ownerDocument;
    const open = () => {
      assert.ok(press(canvas, "p", { ctrlKey: true }));
      const input = document.querySelector<HTMLInputElement>(".workbench-quick-pick-input")!;
      assert.ok(input && document.activeElement === input);
      assert.ok(child.body.inert);
      // In browsers, making the focused control inert moves focus off the canvas.
      canvas.blur();
      return input;
    };
    assert.ok(press(open(), "Escape"));
    assert.equal(child.body.inert, false);
    assert.equal(child.activeElement === canvas, true);

    const input = open();
    store.setQuickPickQuery("Notes");
    assert.ok(press(input, "Enter"));
    assert.equal(store.activeEditorGroup().activeTabId, note.id);
    assert.ok(host.contains(document.activeElement));
    assert.equal(child.activeElement === canvas, false);
  } finally {
    await cleanup();
  }
});

Deno.test("floating viewport menus stay in their window and accept keyboard actions", async () => {
  const { host, store, cleanup } = mountEditor();
  const overlay = document.createElement("div");
  document.body.appendChild(overlay);
  let disposeMenu: (() => void) | undefined;
  try {
    const canvas = host.querySelector("canvas")!;
    store.invokeAction("local.editor.float");
    const child = canvas.ownerDocument;
    assert.ok(child !== document);
    disposeMenu = render(() => (
      <ContextMenu
        ownerDocument={child}
        x={30}
        y={20}
        items={[
          { id: "disabled", label: "Unavailable", enabled: false },
          { id: "local.editor.dock", label: "Return" },
        ]}
        close={() => {
          disposeMenu?.();
          disposeMenu = undefined;
        }}
        invokeAction={(id) => store.invokeAction(id)}
      />
    ), overlay);
    await Promise.resolve();
    const item = child.querySelector<HTMLButtonElement>('[role="menuitem"]:not(:disabled)')!;
    assert.ok(item && child.activeElement === item);
    assert.ok(press(item, "Enter"));
    assert.ok(document.activeElement === canvas && host.contains(canvas));
  } finally {
    disposeMenu?.();
    overlay.remove();
    await cleanup();
  }
});

Deno.test("floating editors return independently and close on tab removal or shell disposal", async () => {
  const { store, host, cleanup } = mountEditor();
  let viewportWindow: Window | undefined;
  try {
    const canvas = host.querySelector("canvas")!;
    store.invokeAction("local.editor.float");
    assert.ok(canvas.ownerDocument !== document);
    viewportWindow = canvas.ownerDocument.defaultView!;
    store.openEditorTab(note);
    const editor = host.querySelector("textarea")!;
    store.invokeAction("local.editor.float");
    assert.ok(editor.ownerDocument !== document && editor.ownerDocument !== canvas.ownerDocument);
    const notesWindow = editor.ownerDocument.defaultView!;
    editor.value = "uncommitted";
    notesWindow.document.querySelector<HTMLButtonElement>("header button")!.click();
    assert.ok(notesWindow.closed && !viewportWindow.closed);
    assert.ok(host.contains(editor) && document.activeElement === editor);
    assert.equal(editor.value, "uncommitted");
    store.invokeAction("local.editor.float");
    const reopened = editor.ownerDocument.defaultView!;
    store.closeEditorTab(store.activeEditorGroupId(), note.id);
    assert.ok(reopened.closed && !viewportWindow.closed);
  } finally {
    await cleanup();
  }
  assert.ok(viewportWindow.closed);
});

function watchPopups() {
  const main = document.defaultView!;
  const open = main.open;
  const popups: { view: Window; features?: string }[] = [];
  main.open = (url, target, features) => {
    const view = open.call(main, url, target, features);
    if (view) popups.push({ view, features });
    return view;
  };
  return {
    popups,
    restore() {
      main.open = open;
      for (const { view } of popups) {
        if (!view.closed) view.close();
      }
    },
  };
}

Deno.test("dragging outside detaches only on release, Escape cancels and dragging back docks the same draft", async () => {
  const { store, host, cleanup } = mountEditor();
  const { popups, restore } = watchPopups();
  try {
    store.openEditorTab(note);
    const editor = host.querySelector("textarea")!;
    editor.value = "retain this";
    const dragOutside = (doc: Document, cancel: boolean) => {
      const view = doc.defaultView!;
      const tab = doc.querySelector<HTMLButtonElement>('[data-tab-id="notes"] [role="tab"]')!;
      const pointer = (type: string, x: number) => new view.PointerEvent(type, {
        bubbles: true, cancelable: true, pointerId: 5, button: 0, clientX: x, clientY: 10, screenX: 300, screenY: 40,
      });
      tab.dispatchEvent(pointer("pointerdown", 80));
      view.dispatchEvent(pointer("pointermove", -20));
      assert.ok(doc.querySelector(".workbench-window-drop"));
      if (cancel) assert.ok(press(tab, "Escape"));
      view.dispatchEvent(pointer("pointerup", -20));
    };
    dragOutside(document, true);
    assert.equal(popups.length, 0);
    assert.ok(host.contains(editor));
    dragOutside(document, false);
    const popup = popups[0].view;
    assert.equal(editor.ownerDocument === popup.document, true);
    assert.equal(store.activeEditorGroup().activeTabId, note.id);
    store.activateEditorTab(store.activeEditorGroupId(), "viewer3d");
    assert.ok(store.invokeAction("local.editor.addToWindow"));
    assert.ok(store.acceptQuickPick());
    const canvas = popup.document.querySelector("canvas")!;
    assert.ok(canvas);
    dragOutside(popup.document, false);
    assert.ok(host.contains(editor) && !popup.closed);
    assert.equal(editor.value, "retain this");
    assert.equal(canvas.ownerDocument === popup.document, true);
    assert.equal(popups.length, 1);
  } finally {
    restore();
    await cleanup();
  }
});

Deno.test("split views and editor copies share the document without duplicate input or singleton renderers", async () => {
  const { store, host, edits, cleanup } = mountEditor();
  const { popups, restore } = watchPopups();
  try {
    assert.equal(store.invokeAction("local.editor.splitInGroup"), false);
    assert.equal(store.invokeAction("local.editor.copy"), false);
    store.openEditorTab(note);
    assert.equal(store.invokeAction("local.editor.copyGroup"), false);
    const original = host.querySelector("textarea")!;
    original.value = "uncommitted";
    assert.ok(store.invokeAction("local.editor.splitInGroup"));
    const second = host.querySelectorAll("textarea")[1];
    assert.equal(second.value, original.value);
    second.focus();
    second.value = "shared edit";
    second.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(original.value, "shared edit");
    const sash = host.querySelector<HTMLElement>('[role="separator"][aria-label="Resize Editor Views"]')!;
    assert.ok(press(sash, "ArrowRight"));
    assert.ok(Number(sash.getAttribute("aria-valuenow")) > 50);
    assert.ok(store.invokeAction("local.editor.toggleSplitOrientation"));
    assert.equal(sash.getAttribute("aria-orientation"), "horizontal");
    assert.ok(host.contains(second));
    assert.ok(store.invokeAction("local.editor.joinInGroup"));
    assert.ok(host.contains(original) && !second.isConnected);
    assert.ok(store.invokeAction("local.editor.copy"));
    const { view } = popups[0];
    const other = view.document.querySelector("textarea")!;
    assert.equal(other.value, "shared edit");
    const icon = view.document.querySelector('[data-editor-id="notes"] [data-symbol="more_horiz"]');
    assert.ok(icon?.isConnected && icon.ownerDocument === other.ownerDocument);
    assert.ok(host.contains(original));
    original.setSelectionRange(1, 3);
    other.value = "from copy";
    const copyWindow = other.ownerDocument.defaultView!;
    other.dispatchEvent(new copyWindow.Event("input", { bubbles: true }));
    assert.equal(original.value, other.value);
    assert.deepEqual([original.selectionStart, original.selectionEnd], [1, 3]);
    original.focus();
    original.value = "from main";
    original.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(other.value, "from main");
    assert.deepEqual(edits, ["shared edit", "from copy", "from main"]);
    assert.deepEqual(store.activeEditorGroup().tabs.map(({ id }) => id), ["viewer3d", note.id]);
    assert.equal(host.querySelectorAll("canvas").length, 1);
    assert.equal(view.document.querySelector("canvas"), null);
    view.document.querySelector<HTMLButtonElement>("header button")!.click();
    assert.ok(view.closed && host.contains(original));
    assert.equal(original.value, "from main");
  } finally {
    restore();
    await cleanup();
  }
});

Deno.test("floating groups split, restore bounds and compact mode, and release closed items individually", async () => {
  const { store, host, cleanup } = mountEditor();
  const { popups, restore } = watchPopups();
  try {
    store.openEditorTab(note);
    const editor = host.querySelector("textarea")!;
    const canvas = host.querySelector("canvas")!;
    editor.value = "never serialize this draft";
    assert.ok(store.invokeAction("local.editor.floatGroup"));
    const doc = editor.ownerDocument;
    assert.ok(doc !== document && doc.contains(canvas));
    assert.ok(!host.contains(canvas) && !host.contains(editor));
    if (!("documentPictureInPicture" in document.defaultView!)) {
      assert.equal(store.describeAction("local.editor.alwaysOnTop"), undefined);
    }
    const tab = doc.querySelector<HTMLButtonElement>('[data-tab-id="notes"] [role="tab"]')!;
    assert.ok(press(tab, "Home"));
    assert.equal(store.activeEditorGroup().activeTabId, "viewer3d");
    assert.ok(press(doc.activeElement as HTMLElement, "End"));
    assert.equal(store.activeEditorGroup().activeTabId, note.id);
    doc.querySelector<HTMLButtonElement>('[aria-label="More Window Actions"]')!.click();
    await Promise.resolve();
    const split = doc.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Split Editor Right"]')!;
    assert.ok(press(split, "Enter"));
    assert.equal(doc.querySelectorAll(".workbench-editor-group").length, 2);
    assert.ok(doc.contains(canvas) && doc.contains(editor));
    assert.ok(!canvas.closest("[hidden]") && !editor.closest("[hidden]"));
    doc.querySelector<HTMLButtonElement>('[aria-label="Toggle Compact Mode"]')!.click();
    Object.defineProperties(popups[0].view, {
      innerWidth: { configurable: true, value: 420 },
      innerHeight: { configurable: true, value: 320 },
      screenX: { configurable: true, value: 20 },
      screenY: { configurable: true, value: 15 },
    });
    assert.ok(store.invokeAction("local.editor.dockGroup"));
    assert.ok(popups[0].view.closed && host.contains(editor) && host.contains(canvas));
    assert.ok(store.invokeAction("local.editor.reopenWindow"));
    const { view, features } = popups[1];
    assert.match(features!, /width=420,height=320,left=20,top=15/);
    assert.equal(view.document.querySelectorAll(".workbench-editor-group").length, 2);
    assert.equal(view.document.querySelector('[aria-label="Toggle Compact Mode"]')?.getAttribute("aria-pressed"), "true");
    assert.equal(editor.value, "never serialize this draft");
    store.closeEditorTab(store.activeEditorGroupId(), note.id);
    assert.ok(!view.closed && view.document.contains(canvas));
    assert.equal(view.document.querySelector("textarea"), null);
    view.document.querySelector<HTMLButtonElement>("header button")!.click();
    assert.ok(host.contains(canvas) && view.closed);
  } finally {
    restore();
    await cleanup();
  }
});

Deno.test("blocked moves do not promote previews, and a host session parks the promoted live draft", async () => {
  const { store, host, cleanup } = mountEditor();
  const main = document.defaultView!;
  const open = main.open;
  try {
    store.openEditorTab({ ...note, dirty: false, preview: true });
    const editor = host.querySelector("textarea")!;
    const current = () => store.activeEditorGroup().tabs.find((tab) => tab.id === note.id);
    main.open = () => null;
    assert.ok(store.invokeAction("local.editor.float"));
    assert.equal(current()?.preview, true);
    store.dismissQuickPick();
    assert.ok(host.contains(editor));
    main.open = open;
    assert.ok(store.invokeAction("local.editor.float"));
    assert.equal(current()?.preview, false);
    editor.value = "detached input";
    const popup = editor.ownerDocument.defaultView!;
    store.applyEditorSession({
      activeGroupId: "host",
      root: {
        kind: "leaf", id: "host", activeTabId: "image", breadcrumbs: [],
        tabs: [{ id: "image", title: "Image", kind: "viewport2d" }],
      },
    });
    assert.ok(popup.closed);
    store.applyEditorSession(undefined);
    assert.ok(host.contains(editor));
    assert.equal(editor.value, "detached input");
    assert.equal(store.activeEditorGroup().activeTabId, note.id);
  } finally {
    main.open = open;
    await cleanup();
  }
});

Deno.test("copying a group retains the originals and restores only still-open documents in the same workspace", async () => {
  const { popups, restore } = watchPopups();
  const before = new Set(Array.from({ length: localStorage.length }, (_, i) => localStorage.key(i)));
  const scope = "editorWindowsChecks/workspace";
  const other = { ...note, id: "second", title: "Second" };
  let mounted = mountEditor();
  try {
    mounted.store.preferences.setWorkspace(scope);
    mounted.store.setPrimaryViewportEnabled(false);
    mounted.store.openEditorTab(note);
    mounted.store.openEditorTab(other);
    const original = mounted.host.querySelector<HTMLTextAreaElement>('textarea[aria-label="Notes"]')!;
    original.value = "private draft";
    assert.ok(mounted.store.invokeAction("local.editor.copyGroup"));
    const copy = popups[0].view.document;
    assert.ok(mounted.host.contains(original));
    copy.querySelector<HTMLButtonElement>('[data-tab-id="notes"] [role="tab"]')!.click();
    assert.equal(copy.querySelectorAll("textarea").length, 2);
    assert.equal(mounted.store.activeEditorGroup().activeTabId, note.id);
    const text = copy.querySelector<HTMLTextAreaElement>('textarea[aria-label="Notes"]')!;
    assert.equal(text.value, "private draft");
    copy.querySelector<HTMLButtonElement>("header button")!.click();
    assert.equal(original.value, "private draft");
    await mounted.cleanup();
    mounted = mountEditor();
    mounted.store.preferences.setWorkspace(scope + "/other");
    mounted.store.openEditorTab(note);
    mounted.store.openEditorTab(other);
    assert.equal(mounted.store.invokeAction("local.editor.reopenWindow"), false);
    mounted.store.preferences.setWorkspace(scope);
    mounted.store.closeEditorTab(mounted.store.activeEditorGroupId(), other.id);
    assert.equal(mounted.store.invokeAction("local.editor.reopenWindow"), false);
    mounted.store.openEditorTab(other);
    assert.ok(mounted.store.invokeAction("local.editor.reopenWindow"));
    const reopened = popups[1].view.document;
    assert.equal(reopened.querySelector<HTMLTextAreaElement>('textarea[aria-label="Notes"]')!.value, "");
    assert.equal(mounted.host.querySelectorAll("textarea").length, 2);
    assert.equal(mounted.store.activeEditorGroup().activeTabId, note.id);
  } finally {
    restore();
    await mounted.cleanup();
    for (let i = localStorage.length - 1; i >= 0; i--) {
      const key = localStorage.key(i)!;
      if (!before.has(key)) localStorage.removeItem(key);
    }
  }
});
