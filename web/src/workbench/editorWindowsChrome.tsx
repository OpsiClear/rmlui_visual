import { createEffect, createMemo, createSignal, createUniqueId, For, on, type Setter, Show } from "solid-js";
import { clearDelegatedEvents, delegateEvents, DelegatedEvents, render } from "solid-js/web";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { isEditableKeyboardElement } from "../utils/keyboardEventUtils.ts";
import { createEditorDrag } from "./components/editorDrag.ts";
import { nextTab, tabId, watchTabRow } from "./components/tabNavigation.ts";
import { attachEditorDocument } from "./editorDocuments.ts";
import {
  activateEditorTab,
  closeEditorTab,
  type EditorGroupsState,
  listEditorGroups,
  moveEditorTab,
  openEditorTab,
  resetEditorGroups,
  resizeEditorSplit,
} from "./editorGroups.ts";
import { EditorSash, splitTracks } from "./editorWindowsSplit.tsx";
import { language, t } from "./locale.ts";
import type { ActionTrigger, EditorGroupLeaf, EditorSplitNode, EditorTabItem } from "./types.ts";
import { ToolButton } from "./ui/HoverTooltip.tsx";
import { ContextMenu, type ContextMenuItem } from "./views/ContextMenu.tsx";
import type { WorkbenchStore } from "./workbenchStore.ts";

export interface WindowCommand extends ContextMenuItem {
  run: (trigger?: ActionTrigger) => void;
}

interface WindowControls {
  store: WorkbenchStore;
  layout: EditorGroupsState;
  compact: boolean;
  copy: boolean;
  title: (id: string) => string;
  menu: (id: string) => WindowCommand[];
  activate: (id: string) => void;
  dock: (id?: string) => void;
  pageHide: () => void;
}

export interface WindowFrame {
  view: Window;
  layout: () => EditorGroupsState;
  compact: () => boolean;
  setCompact: Setter<boolean>;
  hosts: Map<string, HTMLDivElement>;
  lastFocus: Map<string, HTMLElement>;
  focus: (id: string) => void;
  activeGroup: () => EditorGroupLeaf;
  groupFor: (id: string) => EditorGroupLeaf | undefined;
  reveal: (id: string) => void;
  copy: boolean;
  add: (tabs: EditorTabItem[], active: string) => void;
  remove: (id: string) => void;
  dispose: () => void;
}

export function mountWindow(view: Window, controls: WindowControls): WindowFrame {
  const doc = view.document;
  const root = doc.createElement("main");
  root.id = "root";
  root.className = "workbench-editor-window";
  doc.body.appendChild(root);
  const [layout, setLayout] = createSignal(controls.layout);
  const [compact, setCompact] = createSignal(controls.compact);
  const hosts = new Map<string, HTMLDivElement>();
  const lastFocus = new Map<string, HTMLElement>();
  let dockButton!: HTMLButtonElement;
  let groups!: () => EditorGroupLeaf[];

  function groupFor(id: string) {
    return groups().find((group) => group.tabs.some((tab) => tab.id === id));
  }
  function activeGroup() {
    const model = layout();
    return groups().find((group) => group.id === model.activeGroupId)!;
  }
  function reveal(id: string) {
    const group = groupFor(id);
    if (group && (group.activeTabId !== id || group.id !== layout().activeGroupId)) {
      setLayout(activateEditorTab(layout(), group.id, id));
    }
  }
  function select(id: string) {
    reveal(id);
    controls.activate(id);
  }
  function focusContent(id: string) {
    const host = hosts.get(id);
    if (!host) return;
    const previous = lastFocus.get(id);
    const target = previous && host.contains(previous) && !previous.closest("[hidden], [inert]")
      ? previous : host.querySelector<HTMLElement>(
        '[tabindex="0"], input:not(:disabled, [type="hidden"]), textarea:not(:disabled), [contenteditable="true"]',
      );
    target?.focus({ preventScroll: true });
    if (!host.contains(doc.activeElement)) host.focus({ preventScroll: true });
  }
  function focus(id: string) {
    select(id);
    view.focus();
    focusContent(id);
  }
  function remember(event: FocusEvent) {
    const target = event.target as HTMLElement;
    const id = target.closest<HTMLElement>("[data-editor-id]")?.dataset.editorId;
    if (!id || !hosts.has(id)) return;
    lastFocus.set(id, target);
    select(id);
  }
  function preserveDraft(event: FocusEvent) {
    const target = event.target as HTMLElement;
    if (!isEditableKeyboardElement(target)) return;
    const next = event.relatedTarget as HTMLElement | null;
    if (!doc.hasFocus() || next?.closest?.(".workbench-window-header, .workbench-editor-tabs, .wb-context-menu")) {
      event.stopPropagation();
    }
  }
  function cycle(event: KeyboardEvent) {
    if (event.key !== "F6" || event.defaultPrevented || event.isComposing ||
      event.altKey || event.ctrlKey || event.metaKey) return;
    event.preventDefault();
    if (doc.activeElement === dockButton) focusContent(activeGroup().activeTabId!);
    else dockButton.focus();
  }
  const activate = () => controls.activate(activeGroup().activeTabId!);
  root.addEventListener("focusin", remember);
  root.addEventListener("blur", preserveDraft, true);
  root.addEventListener("focusout", preserveDraft, true);
  view.addEventListener("focus", activate);
  view.addEventListener("keydown", cycle);
  view.addEventListener("pagehide", controls.pageHide);
  // Solid delegates events on the destination document, not on adopted nodes.
  delegateEvents([...DelegatedEvents], doc);
  const detach = attachEditorDocument(controls.store, doc);

  const dispose = render(() => {
    groups = createMemo(() => listEditorGroups(layout()));
    const multiple = createMemo(() => groups().length > 1 || groups()[0].tabs.length > 1);
    const [menu, setMenu] = createSignal<{ anchor: HTMLElement; items: WindowCommand[] }>();
    const title = createMemo(() => controls.title(activeGroup().activeTabId!));
    // Menu items keep the text they opened with.
    createEffect(on(language, () => setMenu(undefined), { defer: true }));
    const dockTitle = () => controls.copy ? t("Close Editor Copy") : multiple()
      ? t("Return Editor Group to Main Window") : t("Return Editor to Main Window");
    createEffect(() => {
      doc.title = title();
      root.setAttribute("aria-label", title());
    });
    createEffect(() => {
      root.classList.toggle("compact", compact());
    });
    createEffect(() => {
      const modal = !!controls.store.dialog()?.open;
      root.inert = modal;
      if (modal || controls.store.quickPick()) setMenu(undefined);
    });

    const drag = createEditorDrag({
      editorLeaves: groups,
      moveEditorTab(sourceId, tabId, drop) {
        setLayout(moveEditorTab(layout(), sourceId, tabId, drop));
        focus(tabId);
      },
    }, () => root, (_, id) => controls.dock(id));

    function showMenu(anchor: HTMLElement) {
      const { id, activeTabId, tabs } = activeGroup();
      const items: WindowCommand[] = [];
      if (multiple()) {
        items.push({
          id: "dock", label: controls.copy ? t("Close Active Editor Copy") : t("Return Editor to Main Window"),
          run: () => controls.dock(activeTabId!),
        });
      }
      if (tabs.length > 1) {
        for (const edge of ["right", "down"] as const) {
          items.push({
            id: edge, label: edge === "right" ? t("Split Editor Right") : t("Split Editor Down"),
            run: () => {
              setLayout(moveEditorTab(layout(), id, activeTabId!, { groupId: id, edge }));
              focus(activeTabId!);
            },
          });
        }
      }
      if (groups().length > 1) {
        items.push({
          id: "join", label: t("Join All Editor Groups"),
          run: () => {
            setLayout(resetEditorGroups(layout()));
            focus(activeTabId!);
          },
        });
      }
      items.push(...controls.menu(activeTabId!));
      setMenu({ anchor, items });
    }

    function WindowGroup(props: { group: EditorGroupLeaf }) {
      const panel = createUniqueId();
      const active = () => props.group.activeTabId!;
      const cue = () => drag.cue()?.target.groupId === props.group.id ? drag.cue() : undefined;
      function navigate(event: KeyboardEvent, tab: EditorTabItem) {
        if (event.isComposing || event.defaultPrevented) return;
        if (event.key === "ContextMenu" || event.key === "F10" && event.shiftKey) {
          event.preventDefault();
          event.stopPropagation();
          select(tab.id);
          showMenu(event.currentTarget as HTMLElement);
          return;
        }
        if (event.key === "Delete" && !event.repeat && !event.ctrlKey && !event.metaKey && !event.altKey) {
          event.preventDefault();
          event.stopPropagation();
          controls.dock(tab.id);
          return;
        }
        const next = nextTab(event, props.group.tabs, tab);
        if (!next) return;
        select(next.id);
        doc.getElementById(tabId(panel, next.id))?.focus({ preventScroll: true });
      }
      function body(tab: EditorTabItem) {
        // Splitting and joining replace the grid, not the live editor hosts.
        let host = hosts.get(tab.id);
        if (!host) {
          host = doc.createElement("div");
          host.className = "workbench-editor-surface";
          host.tabIndex = -1;
          hosts.set(tab.id, host);
        }
        return (
          <div
            class="workbench-editor-body"
            id={tabId(panel, tab.id) + "-body"}
            role={multiple() ? "tabpanel" : undefined}
            aria-labelledby={multiple() ? tabId(panel, tab.id) : undefined}
            hidden={active() !== tab.id}
            onPointerDown={() => select(tab.id)}
          >
            {host}
          </div>
        );
      }
      return (
        <section
          class="workbench-editor-group"
          data-group-id={props.group.id}
          classList={{ active: props.group.id === layout().activeGroupId }}
          aria-label={t("Floating editor group")}
        >
          <Show when={multiple()}>
            <div class="workbench-editor-tabs">
              <div
                class="workbench-editor-tab-list"
                role="tablist"
                aria-label={t("Editor tabs")}
                ref={(row) => watchTabRow(row, () => props.group.tabs, active)}
              >
                <For each={props.group.tabs}>
                  {(tab) => (
                    <div class="workbench-editor-tab" role="presentation" data-tab-id={tab.id}>
                      <button
                        type="button"
                        class="workbench-editor-tab-label"
                        id={tabId(panel, tab.id)}
                        role="tab"
                        aria-controls={tabId(panel, tab.id) + "-body"}
                        aria-selected={active() === tab.id}
                        aria-haspopup="menu"
                        aria-keyshortcuts="Shift+F10 Delete"
                        tabIndex={active() === tab.id ? 0 : -1}
                        title={controls.title(tab.id)}
                        onPointerDown={(event) => drag.begin(event, props.group.id, tab.id)}
                        onClick={(event) => {
                          if (drag.allowsClick(event)) focus(tab.id);
                        }}
                        onContextMenu={(event) => {
                          event.preventDefault();
                          select(tab.id);
                          showMenu(event.currentTarget);
                        }}
                        onKeyDown={(event) => navigate(event, tab)}
                      >
                        <span class="workbench-editor-caption">{controls.title(tab.id)}</span>
                      </button>
                      <ToolButton
                        class="workbench-editor-tab-close"
                        tabIndex={-1}
                        aria-label={controls.copy ? t("Close copy of {editor}", { editor: controls.title(tab.id) })
                          : t("Return {editor} to Main Window", { editor: controls.title(tab.id) })}
                        onClick={() => controls.dock(tab.id)}
                      >
                        <WorkbenchIcon name={controls.copy ? "close" : "dock_to_left"} />
                      </ToolButton>
                    </div>
                  )}
                </For>
              </div>
            </div>
          </Show>
          <For each={props.group.tabs}>{body}</For>
          <Show when={cue()}>
            {(drop) => (
              <div class="workbench-editor-drop-target" aria-hidden="true" data-drop={drop().position} style={drop().style} />
            )}
          </Show>
        </section>
      );
    }

    function WindowTree(props: { node: EditorSplitNode }) {
      const leaf = () => props.node.kind === "leaf" ? props.node : undefined;
      const split = () => props.node.kind === "split" ? props.node : undefined;
      return (
        <Show when={leaf()} fallback={
          <Show when={split()}>
            {(branch) => (
              <div class="workbench-editor-split" style={splitTracks(branch().orientation, branch().ratio)}>
                <WindowTree node={branch().first} />
                <EditorSash
                  orientation={branch().orientation}
                  ratio={branch().ratio}
                  resize={(ratio) => setLayout(resizeEditorSplit(layout(), branch().id, ratio))}
                />
                <WindowTree node={branch().second} />
              </div>
            )}
          </Show>
        }>
          {(group) => <WindowGroup group={group()} />}
        </Show>
      );
    }
    return (
      <>
        <header class="workbench-window-header" onMouseDown={(event) => event.preventDefault()}>
          <span>{title()}</span>
          <ToolButton
            ref={dockButton}
            class="workbench-icon-button"
            aria-label={dockTitle()}
            aria-keyshortcuts="F6"
            hint={`${dockTitle()} (F6)`}
            onClick={() => controls.dock()}
          >
            <WorkbenchIcon name={controls.copy ? "close" : "dock_to_left"} />
          </ToolButton>
          <ToolButton
            class="workbench-icon-button"
            aria-label={t("Toggle Compact Mode")}
            aria-pressed={compact()}
            onClick={() => setCompact(!compact())}
          >
            <WorkbenchIcon name={compact() ? "expand_more" : "expand_less"} />
          </ToolButton>
          <ToolButton
            class="workbench-icon-button"
            aria-label={t("More Window Actions")}
            aria-haspopup="menu"
            aria-expanded={!!menu()}
            onClick={(event) => showMenu(event.currentTarget)}
          >
            <WorkbenchIcon name="more_horiz" />
          </ToolButton>
        </header>
        <WindowTree node={layout().root} />
        <Show when={drag.detaching()}>
          <div class="workbench-window-drop" role="status">{t("Release to return to the main window · Escape to cancel")}</div>
        </Show>
        <Show when={menu()} keyed>
          {(current) => (
            <ContextMenu
              ownerDocument={doc}
              anchor={current.anchor}
              label={t("Window Actions")}
              items={current.items}
              close={() => setMenu(undefined)}
              invokeAction={(id) => current.items.find((item) => item.id === id)?.run("menu")}
            />
          )}
        </Show>
      </>
    );
  }, root);

  return {
    view, layout, compact, setCompact, hosts, lastFocus, focus, activeGroup, groupFor, reveal,
    copy: controls.copy,
    add(tabs: EditorTabItem[], active: string) {
      let next = layout();
      for (const tab of tabs) {
        next = openEditorTab(next, tab.preview ? { ...tab, preview: false } : tab, next.activeGroupId);
      }
      setLayout(activateEditorTab(next, next.activeGroupId, active));
    },
    remove(id: string) {
      const group = groupFor(id)!;
      setLayout(closeEditorTab(layout(), group.id, id, "unregister"));
      hosts.delete(id);
      lastFocus.delete(id);
    },
    dispose() {
      view.removeEventListener("pagehide", controls.pageHide);
      view.removeEventListener("focus", activate);
      view.removeEventListener("keydown", cycle);
      root.removeEventListener("focusin", remember);
      root.removeEventListener("blur", preserveDraft, true);
      root.removeEventListener("focusout", preserveDraft, true);
      detach();
      dispose();
      clearDelegatedEvents(doc);
      root.remove();
    },
  };
}
