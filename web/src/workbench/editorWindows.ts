import { batch, createEffect, createMemo, createSignal, onCleanup, onMount, untrack } from "solid-js";
import { accessibleIconName } from "../icons/iconNames.ts";
import type { EditorToolbarModel } from "./components/EditorToolbar.tsx";
import { type EditorGroupsState, editorTabDirty, editorTabTargets, listEditorGroups } from "./editorGroups.ts";
import { mountWindow, type WindowCommand, type WindowFrame } from "./editorWindowsChrome.tsx";
import {
  createWindowHistory,
  measureWindow,
  popupBounds,
  restoreWindow,
  type WindowBounds,
  type WindowHistory,
  windowLayout,
} from "./editorWindowsState.ts";
import { message, t } from "./locale.ts";
import type { ActionContext, EditorGroupLeaf, EditorTabItem } from "./types.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";
import "./editorWindows.css";

interface EditorWindow extends WindowFrame {
  topmost: boolean;
  bounds: WindowBounds;
  history: WindowHistory;
  appearance: MutationObserver;
}

interface PictureInPicture {
  window?: Window | null;
  requestWindow: (options: { width: number; height: number }) => Promise<Window>;
}

interface Target {
  group: EditorGroupLeaf;
  tab: EditorTabItem;
}

function inheritAppearance(doc: Document) {
  const base = doc.createElement("base");
  base.href = document.baseURI;
  doc.head.appendChild(base);
  // Only styles, never the bootstrap script that would create another session.
  for (const node of document.head.querySelectorAll('style, link[rel~="stylesheet"]')) {
    doc.head.appendChild(doc.importNode(node, true));
  }

  function mirror(source: HTMLElement, target: HTMLElement) {
    const shared = (name: string) => name === "class" || name === "style" || name === "lang" ||
      name === "dir" || name.startsWith("data-");
    for (const name of target.getAttributeNames()) {
      if (shared(name) && !source.hasAttribute(name)) target.removeAttribute(name);
    }
    for (const { name, value } of source.attributes) {
      if (shared(name) && target.getAttribute(name) !== value) target.setAttribute(name, value);
    }
  }
  function sync() {
    mirror(document.documentElement, doc.documentElement);
    mirror(document.body, doc.body);
  }
  sync();
  const observer = new MutationObserver(sync);
  observer.observe(document.documentElement, { attributes: true });
  observer.observe(document.body, { attributes: true });
  return observer;
}

function openEditorWindow(bounds: WindowBounds) {
  const { width, height, left, top } = bounds;
  try {
    const view = document.defaultView!.open("", "_blank", `popup,width=${width},height=${height},left=${left},top=${top}`);
    return view && !view.closed && view.document ? view : null;
  } catch (error) {
    if (!["SecurityError", "NotAllowedError"].includes((error as DOMException).name)) throw error;
    return null;
  }
}

export function createEditorWindows(options: {
  store: WorkbenchStore;
  focusEditor: () => void;
  canRenderSecondary: (tab: EditorTabItem) => boolean;
  toolbar: (id: string) => EditorToolbarModel | undefined;
}) {
  const { store, focusEditor, canRenderSecondary } = options;
  const mainView = document.defaultView!;
  const pip = (mainView as Window & { documentPictureInPicture?: PictureInPicture }).documentPictureInPicture;
  const history = createMemo(() => createWindowHistory(store.preferences.workspaceScope()));
  const windows = new Set<EditorWindow>();
  const byEditor = new Map<string, EditorWindow>();
  const [version, changed] = createSignal(0);
  const [focusedCopy, setFocusedCopy] = createSignal<string>();
  const [requesting, setRequesting] = createSignal<EditorWindow>();
  let closedTimer: number | undefined;

  function popupFor(id: string) {
    version();
    return byEditor.get(id);
  }
  function locate(id: string, groupId?: string): Target | undefined {
    for (const group of store.editorLeaves()) {
      if (groupId && group.id !== groupId) continue;
      const tab = group.tabs.find((tab) => tab.id === id);
      if (tab) return { group, tab };
    }
  }
  function title(id: string) {
    const tab = locate(id)?.tab;
    const bar = options.toolbar(id);
    const label = bar?.caption || accessibleIconName(tab ? store.editorTabLabel(tab) : id, id);
    return (tab && editorTabDirty(tab)) || bar?.modified ? `* ${label}` : label;
  }
  function engage(id: string, copy: boolean) {
    const group = locate(id)?.group;
    if (!group) return false;
    batch(() => {
      setFocusedCopy(copy ? id : undefined);
      if (group.activeTabId !== id || store.activeEditorGroupId() !== group.id) {
        store.activateEditorTab(group.id, id);
      }
    });
    return true;
  }
  function dispose(popup: EditorWindow, pageHide = false) {
    windows.delete(popup);
    if (!windows.size && closedTimer !== undefined) {
      mainView.clearInterval(closedTimer);
      closedTimer = undefined;
    }
    popup.appearance.disconnect();
    popup.dispose();
    if (!pageHide && !popup.view.closed) popup.view.close();
  }
  function release(popup: EditorWindow, reason: "dock" | "pagehide" | "dispose", only?: string) {
    if (!windows.has(popup) || (only && byEditor.get(only) !== popup)) return;
    const id = only ?? popup.activeGroup().activeTabId!;
    const target = popup.lastFocus.get(id);
    const whole = !only || popup.hosts.size === 1;
    if (whole) {
      if (!popup.topmost && !popup.view.closed) popup.bounds = measureWindow(popup.view);
      popup.history.remember(popup.layout(), popup.bounds, popup.copy, popup.compact());
      for (const key of popup.hosts.keys()) byEditor.delete(key);
    } else byEditor.delete(id);
    // Change ownership before closing the old document, including browser pagehide.
    const restore = batch(() => {
      const copy = focusedCopy();
      if (copy && !byEditor.has(copy)) setFocusedCopy(undefined);
      changed((n) => n + 1);
      return reason !== "dispose" && engage(id, false);
    });
    if (whole) dispose(popup, reason === "pagehide");
    else popup.remove(id);
    if (!restore || store.quickPick() || store.dialog()?.open) return;
    mainView.focus();
    if (target?.isConnected && target.ownerDocument === document && !target.closest("[hidden], [inert]")) {
      target.focus({ preventScroll: true });
    }
    if (!target || document.activeElement !== target) focusEditor();
  }
  function focus(id: string) {
    const popup = byEditor.get(id);
    if (!popup || popup.copy) {
      setFocusedCopy(undefined);
      return false;
    }
    if (popup.view.closed) release(popup, "pagehide");
    else popup.focus(id);
    return true;
  }
  function watchWindows() {
    // Some browsers discard windows without delivering pagehide. Capture the
    // position too: moving a window does not necessarily dispatch resize.
    for (const popup of windows) {
      const { view, bounds } = popup;
      if (view.closed) release(popup, "pagehide");
      else if (!popup.topmost && (bounds.left !== view.screenX || bounds.top !== view.screenY ||
        bounds.width !== view.innerWidth || bounds.height !== view.innerHeight)) popup.bounds = measureWindow(view);
    }
  }
  function promote(layout: EditorGroupsState) {
    for (const group of listEditorGroups(layout)) {
      for (const { id } of group.tabs) {
        const source = locate(id);
        if (source?.tab.preview) store.keepEditorTab(source.group.id, id);
      }
    }
  }
  function mount(
    view: Window,
    layout: EditorGroupsState,
    copy: boolean,
    compact: boolean,
    bounds: WindowBounds,
    previous?: EditorWindow,
  ) {
    const appearance = inheritAppearance(view.document);
    const popup: EditorWindow = {
      ...mountWindow(view, {
        store, layout, copy, compact, title,
        activate: (id) => engage(id, copy),
        dock: (id) => release(popup, "dock", id),
        pageHide: () => release(popup, "pagehide"),
        menu: (id) => commands(locate(id), [...splitCommands, ...windowCommands]),
      }),
      appearance, bounds,
      topmost: !!previous && !previous.topmost,
      history: previous?.history ?? history(),
    };
    windows.add(popup);
    if (closedTimer === undefined) closedTimer = mainView.setInterval(watchWindows, 1000);
    for (const id of popup.hosts.keys()) {
      byEditor.set(id, popup);
      const last = previous?.lastFocus.get(id) ?? document.activeElement as HTMLElement | null;
      if (last && last.closest<HTMLElement>("[data-editor-id]")?.dataset.editorId === id) {
        popup.lastFocus.set(id, last);
      }
    }
    const active = popup.activeGroup().activeTabId!;
    batch(() => {
      promote(layout);
      engage(active, copy);
      changed((n) => n + 1);
    });
    if (previous) dispose(previous);
    if (!store.quickPick() && !store.dialog()?.open) popup.focus(active);
  }
  function blocked(retry: () => void, topmost = false) {
    store.showQuickPick({
      get placeholder() { return topmost ? t("Always on Top is unavailable") : t("Editor window blocked"); },
      get empty() { return t("No matching commands"); },
      presentation: "Picker",
      items: [{
        id: "retry", title: t("Try Again"),
        detail: topmost ? t("Allow picture-in-picture for this site, then try again from the main window.")
          : t("Allow pop-ups for this site. Your editors have not moved."),
      }],
      onAccept: retry,
    });
  }
  function open(layout: EditorGroupsState, copy: boolean, compact: boolean, bounds: WindowBounds) {
    for (const group of listEditorGroups(layout)) {
      for (const tab of group.tabs) {
        const current = locate(tab.id)?.tab;
        if (!current || byEditor.has(tab.id) || current.kind !== tab.kind || current.viewId !== tab.viewId ||
          (copy && !canRenderSecondary(current))) return;
      }
    }
    const view = openEditorWindow(bounds);
    if (!view) return blocked(() => open(layout, copy, compact, bounds));
    mount(view, layout, copy, compact, bounds);
  }
  function openTabs(tabs: EditorTabItem[], active: string, copy: boolean, point?: MouseEvent) {
    const prior = history().records().find((record) => record.active === active && record.copy === copy);
    open(windowLayout(tabs, active), copy, prior?.compact ?? false, popupBounds(mainView, prior?.bounds, point));
  }
  function detach(group: string, id: string, pointer: PointerEvent) {
    const target = locate(id, group);
    if (!target || store.quickPick() || store.dialog()?.open) return;
    const existing = byEditor.get(id);
    if (existing) return existing.focus(id);
    const tabs = editorTabTargets(target.group, target.tab);
    const copy = pointer.ctrlKey || pointer.metaKey;
    if (copy && !tabs.every(canRenderSecondary)) {
      store.showQuickPick({
        get placeholder() { return t("This editor supports one view only"); },
        presentation: "Menu",
        get empty() { return t("No matching commands"); },
        items: [{ id: "move", title: t("Move to Floating Window Instead") }],
        onAccept: () => openTabs(tabs, id, false, pointer),
      });
      return;
    }
    openTabs(tabs, id, copy, pointer);
  }
  function addToWindow(target: Target) {
    const tabs = editorTabTargets(target.group, target.tab);
    const candidates = [...windows].filter((item) => !item.copy && !item.view.closed);
    store.showQuickPick({
      get placeholder() { return t("Move to Editor Window"); },
      presentation: "Picker",
      get empty() { return t("No matching windows"); },
      items: candidates.map((item, index) => ({ id: String(index), title: title(item.activeGroup().activeTabId!) })),
      onAccept: (index) => {
        const popup = candidates[Number(index)];
        if (!windows.has(popup) || popup.view.closed ||
          tabs.some((tab) => byEditor.has(tab.id) || !locate(tab.id, target.group.id))) return;
        popup.add(tabs, target.tab.id);
        for (const tab of tabs) byEditor.set(tab.id, popup);
        batch(() => {
          promote(popup.layout());
          changed((n) => n + 1);
        });
        popup.focus(target.tab.id);
      },
    });
  }
  async function toggleTopmost(popup: EditorWindow) {
    if (!pip || !windows.has(popup) || requesting()) return;
    if (popup.topmost) {
      const view = openEditorWindow(popupBounds(mainView, popup.bounds));
      if (!view) return blocked(() => void toggleTopmost(popup));
      mount(view, popup.layout(), popup.copy, popup.compact(), popup.bounds, popup);
      return;
    }
    const bounds = measureWindow(popup.view);
    setRequesting(popup);
    let view: Window;
    try {
      view = await pip.requestWindow({ width: bounds.width, height: bounds.height });
    } catch (error) {
      if (!["NotAllowedError", "NotSupportedError", "InvalidStateError", "SecurityError"].includes((error as DOMException).name)) {
        throw error;
      }
      if (windows.has(popup)) blocked(() => void toggleTopmost(popup), true);
      return;
    } finally {
      setRequesting(undefined);
    }
    if (!windows.has(popup) || popup.view.closed || view.closed) {
      if (!view.closed) view.close();
      return;
    }
    mount(view, popup.layout(), popup.copy, popup.compact(), bounds, popup);
  }

  createEffect(() => {
    version();
    if (!windows.size) return;
    for (const [id, popup] of byEditor) {
      const tab = locate(id)?.tab;
      if (!tab || popup.copy && !canRenderSecondary(tab)) untrack(() => release(popup, "dispose", id));
    }
    const selected = store.activeEditorGroup().activeTabId;
    if (selected) untrack(() => byEditor.get(selected)?.reveal(selected));
    if (store.dialog()?.open) mainView.focus();
  });
  function disposeAll() {
    for (const popup of windows) release(popup, "dispose");
  }
  onMount(() => {
    const focusMain = () => {
      if (!store.quickPick() && !store.dialog()?.open) setFocusedCopy(undefined);
    };
    mainView.addEventListener("focus", focusMain);
    mainView.addEventListener("pagehide", disposeAll);
    onCleanup(() => {
      mainView.removeEventListener("focus", focusMain);
      mainView.removeEventListener("pagehide", disposeAll);
      disposeAll();
    });
  });

  function target(ctx: ActionContext) {
    const explicit = ctx.scope === "local.editor";
    const group = explicit ? store.editorLeaves().find((group) => group.id === ctx.view) : store.activeEditorGroup();
    const tab = group?.tabs.find((tab) => tab.id === (explicit && ctx.item ? ctx.item : group.activeTabId));
    if (group && tab) return { group, tab };
  }
  function register(
    name: string,
    label: string,
    run: (target: Target) => void,
    visible: (target: Target) => boolean,
    details?: (target: Target) => { checked?: boolean; disabledReason?: string },
    order?: number,
  ) {
    onCleanup(store.registerLocalAction({
      id: "local.editor." + name, title: label, category: message("View"),
      keywords: message("editor pop out new window float dock split"),
      placements: order === undefined ? [] : [{ surface: "menubar.view", group: 3, order }],
    }, (ctx) => {
      const current = target(ctx);
      if (current) run(current);
    }, (ctx) => {
      const current = target(ctx);
      if (!current || !visible(current)) return { visible: false };
      const status = details?.(current);
      return { ...status, enabled: !status?.disabledReason && !store.dialog()?.open };
    }));
  }
  function supported(tabs: readonly EditorTabItem[]) {
    const singleton = tabs.find((tab) => !canRenderSecondary(tab));
    return {
      disabledReason: singleton ? t("{editor} supports one view only", { editor: title(singleton.id) }) : undefined,
    };
  }
  function updateSplit({ group, tab }: Target, split: EditorTabItem["split"]) {
    store.updateEditorTab(group.id, { ...tab, split });
    store.activateEditorTab(group.id, tab.id);
    const popup = byEditor.get(tab.id);
    if (popup && (!popup.copy || focusedCopy() === tab.id)) popup.focus(tab.id);
    else focusEditor();
  }
  const splitCommands = ["splitInGroup", "toggleSplitOrientation", "joinInGroup"];
  const windowCommands = typeof pip?.requestWindow === "function" ? ["compact", "alwaysOnTop"] : ["compact"];
  register("splitInGroup", message("Split Editor in Group"), (entry) => updateSplit(entry, "horizontal"),
    ({ tab }) => !tab.split, ({ tab }) => supported([tab]));
  register("toggleSplitOrientation", message("Toggle Split Editor Layout"),
    (entry) => updateSplit(entry, entry.tab.split === "horizontal" ? "vertical" : "horizontal"),
    ({ tab }) => !!tab.split);
  register("joinInGroup", message("Join Editor in Group"), (entry) => updateSplit(entry, undefined),
    ({ tab }) => !!tab.split);
  for (const group of [false, true]) {
    const targets = (entry: Target) => group ? entry.group.tabs : editorTabTargets(entry.group, entry.tab);
    const available = (entry: Target) => targets(entry).every((tab) => !popupFor(tab.id));
    register(group ? "floatGroup" : "float",
      group ? message("Move Editor Group into Floating Window") : message("Move Editor into Floating Window"),
      (entry) => openTabs(targets(entry), entry.tab.id, false), available, undefined, group ? undefined : 10);
    register(group ? "copyGroup" : "copy",
      group ? message("Copy Editor Group into Floating Window") : message("Copy Editor into Floating Window"),
      (entry) => openTabs(targets(entry), entry.tab.id, true), available, (entry) => supported(targets(entry)));
  }
  register("addToWindow", message("Move Editor to Existing Window"), addToWindow,
    ({ group, tab }) => editorTabTargets(group, tab).every((item) => !popupFor(item.id)) &&
      [...windows].some((popup) => !popup.copy));
  register("focusWindow", message("Focus Floating Window"), ({ tab }) => byEditor.get(tab.id)!.focus(tab.id),
    ({ tab }) => !!popupFor(tab.id));
  register("dock", message("Return Editor to Main Window"), ({ tab }) => release(byEditor.get(tab.id)!, "dock", tab.id),
    ({ tab }) => !!popupFor(tab.id), undefined, 10);
  register("dockGroup", message("Return Editor Group to Main Window"), ({ group, tab }) => {
    const active = byEditor.get(tab.id);
    const members = new Set(group.tabs.map((item) => item.id));
    for (const popup of windows) {
      if (popup === active) continue;
      if ([...popup.hosts.keys()].every((id) => members.has(id))) release(popup, "dispose");
      else for (const id of popup.hosts.keys()) {
        if (members.has(id)) release(popup, "dispose", id);
      }
    }
    if (!active) return focusEditor();
    if ([...active.hosts.keys()].every((id) => members.has(id))) return release(active, "dock");
    for (const id of active.hosts.keys()) {
      if (id !== tab.id && members.has(id)) release(active, "dispose", id);
    }
    release(active, "dock", tab.id);
  }, ({ group }) => group.tabs.some((tab) => !!popupFor(tab.id)));
  register("compact", message("Toggle Compact Mode"), ({ tab }) => byEditor.get(tab.id)!.setCompact((value) => !value),
    ({ tab }) => !!popupFor(tab.id), ({ tab }) => ({ checked: byEditor.get(tab.id)!.compact() }));
  if (typeof pip?.requestWindow === "function") {
    register("alwaysOnTop", message("Toggle Always on Top"), ({ tab }) => void toggleTopmost(byEditor.get(tab.id)!),
      ({ tab }) => !!popupFor(tab.id), ({ tab }) => {
        const popup = byEditor.get(tab.id)!;
        return {
          checked: popup.topmost,
          disabledReason: requesting() ? message("Opening picture-in-picture")
            : !popup.topmost && pip.window && !pip.window.closed
            ? message("Another picture-in-picture window is open") : undefined,
        };
      });
  }
  const reopen = createMemo(() => {
    version();
    for (const record of history().records()) {
      const layout = restoreWindow(record, (id) => {
        if (byEditor.has(id)) return;
        const tab = locate(id)?.tab;
        if (tab && (!record.copy || canRenderSecondary(tab))) return tab;
      });
      if (layout) return { record, layout };
    }
  });
  onCleanup(store.registerLocalAction({
    id: "local.editor.reopenWindow", title: message("Reopen Last Editor Window"), category: message("View"),
    keywords: message("restore floating popup"), placements: [{ surface: "menubar.view", group: 3, order: 11 }],
  }, () => {
    const last = reopen();
    if (last) open(last.layout, last.record.copy, last.record.compact, popupBounds(mainView, last.record.bounds));
  }, () => ({ visible: !!reopen(), enabled: !store.dialog()?.open })));

  function commands(entry: Target | undefined, names: string[]) {
    const items: WindowCommand[] = [];
    if (!entry) return items;
    const ctx = { scope: "local.editor", view: entry.group.id, item: entry.tab.id };
    for (const name of names) {
      const id = "local.editor." + name;
      const action = store.describeAction(id, ctx);
      if (!action?.status.visible) continue;
      const { title, shortcut } = action.definition;
      const { enabled, disabledReason, checked } = action.status;
      items.push({
        id, label: t(title), shortcut, enabled, disabledReason: disabledReason && t(disabledReason),
        checked: windowCommands.includes(name) ? checked : undefined,
        run: (trigger) => store.invokeAction(id, ctx, trigger),
      });
    }
    return items;
  }
  function menu(groupId: string, tabId?: string) {
    const entry = target({ scope: "local.editor", view: groupId, item: tabId });
    if (!entry) return [];
    const single = tabId || entry.group.tabs.length === 1;
    const items = commands(entry, [
      ...splitCommands,
      ...(single ? ["float", "copy", "addToWindow", "focusWindow", "dock"] : ["floatGroup", "copyGroup", "dockGroup"]),
      ...windowCommands,
      ...(tabId ? [] : ["reopenWindow"]),
    ]);
    if (items.length) items[0].separatorBefore = true;
    return items;
  }
  return {
    menu, detach, engage, focus, focusedCopy,
    showing: (id: string) => popupFor(id)?.groupFor(id)?.activeTabId === id,
    floating: (id: string) => {
      const popup = popupFor(id);
      return !!popup && !popup.copy;
    },
    host: (id: string) => {
      const popup = popupFor(id);
      return popup?.copy ? undefined : popup?.hosts.get(id);
    },
    copyHost: (id: string) => {
      const popup = popupFor(id);
      return popup?.copy ? popup.hosts.get(id) : undefined;
    },
    toggle(id: string) {
      const popup = byEditor.get(id);
      if (popup) release(popup, "dock", id);
      else {
        const entry = locate(id);
        if (entry) openTabs([entry.tab], id, false);
      }
    },
  };
}
