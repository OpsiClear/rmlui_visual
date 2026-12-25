import { createEffect, createMemo, createSignal, createUniqueId, For, Index, onCleanup, Show } from "solid-js";
import { Portal } from "solid-js/web";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { shouldShowEditorTabBar } from "../editorGroups.ts";
import { EditorSash, splitTracks } from "../editorWindowsSplit.tsx";
import { t } from "../locale.ts";
import type { EditorGroupLeaf, EditorSplitNode } from "../types.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { createEditorDrag, type EditorDropCue } from "./editorDrag.ts";
import { createEditorSurfaces, type EditorAreaProps } from "./editorSurfaces.tsx";
import { type EditorControls, EditorTabStrip } from "./EditorTabStrip.tsx";
import { revealSelectedTab, tabId } from "./tabNavigation.ts";
import "./editorArea.css";

interface EditorTreeProps {
  store: WorkbenchStore;
  node: EditorSplitNode;
  controls: EditorControls;
  hideSingleEditorTab?: boolean;
  registerBody: (id: string, element: HTMLDivElement) => () => void;
  cue?: EditorDropCue;
}

function EditorTree(props: EditorTreeProps) {
  const leaf = () => props.node.kind === "leaf" ? props.node : undefined;
  const split = () => props.node.kind === "split" ? props.node : undefined;

  return (
    <Show
      when={leaf()}
      fallback={
        <Show when={split()}>
          {(branch) => (
            <div class="workbench-editor-split" style={splitTracks(branch().orientation, branch().ratio)}>
              <EditorTree {...props} node={branch().first} />
              <EditorSash
                orientation={branch().orientation}
                ratio={branch().ratio}
                resize={(ratio) => props.store.resizeEditorSplit(branch().id, ratio)}
              />
              <EditorTree {...props} node={branch().second} />
            </div>
          )}
        </Show>
      }
    >
      {(group) => <EditorGroup {...props} group={group()} />}
    </Show>
  );
}

function EditorGroup(props: EditorTreeProps & { group: EditorGroupLeaf }) {
  const { store, controls } = props;
  let mount!: HTMLDivElement;
  const panelId = createUniqueId();
  const groupId = createMemo(() => props.group.id);
  const selected = createMemo(() => props.group.activeTabId);
  const active = createMemo(() => store.activeEditorGroupId() === groupId());
  const floating = createMemo(() => {
    const id = selected();
    return id && controls.floating(id) ? id : undefined;
  });
  const toolbar = createMemo(() => {
    const id = selected();
    return id && !floating() ? controls.toolbar(id) : undefined;
  });
  const selectedTab = createMemo(() => props.group.tabs.find((tab) => tab.id === selected()));
  const fixedEditor = createMemo(() => {
    const group = props.group;
    if (group.tabs.length !== 1 || group.locked || toolbar()) return false;
    // Only a host that explicitly disallows secondary views can omit the group commands.
    const tab = group.tabs[0];
    return tab.closable === false && controls.canRenderSecondary?.(tab) === false &&
      store.editorGroups().kind === "leaf" && !store.editorToolbar();
  });
  const regionLabel = createMemo(() => {
    if (!props.hideSingleEditorTab || !fixedEditor() || floating()) return;
    const tab = selectedTab();
    if (!tab || tab.pinned || tab.preview || tab.split || store.editorTabModified(tab)) return;
    if (tab.viewId && store.actionsAt(`editor.${tab.viewId}.close`, { view: tab.viewId }).length) return;
    return accessibleIconName(store.editorTabLabel(tab), tab.id);
  });
  // Capture focus before Show removes the strip, e.g. on saving the last dirty tab.
  const hadTabFocus = createMemo(() => {
    if (!regionLabel() || !mount) return false;
    const strip = mount.ownerDocument.activeElement?.closest(".workbench-editor-tabs");
    return !!strip && strip.parentElement === mount.parentElement?.parentElement;
  });
  createEffect(() => {
    if (!hadTabFocus()) return;
    const { activeElement, body } = mount.ownerDocument;
    if (activeElement === body || !activeElement?.isConnected) {
      mount.parentElement?.focus({ preventScroll: true });
    }
  });
  const showTabs = createMemo(() =>
    !regionLabel() && (store.editorGroups().kind === "split" || shouldShowEditorTabBar(props.group))
  );
  const view = createMemo(() => selectedTab()?.viewId ?? selected() ?? undefined);
  const crumbs = createMemo(() => toolbar() && !props.group.breadcrumbs.length
    ? store.actionsAt("editor.breadcrumb", { view: view() })
    : []);
  const compact = createMemo(() => {
    const [tab] = props.group.tabs;
    return props.group.tabs.length === 1 && tab.closable === false && !tab.pinned &&
      !props.group.breadcrumbs.length && !crumbs().length;
  });
  const reopen = () => {
    const action = store.describeAction("local.editor.reopenClosed");
    return action?.status.enabled && action.definition;
  };
  const cue = () => props.cue?.target.groupId === groupId() ? props.cue : undefined;
  // An inline condition would compile to a memo that can outlive a split group.
  const lockLabel = () => props.group.locked ? t("Locked") : undefined;
  createEffect(() => onCleanup(props.registerBody(groupId(), mount)));

  return (
    <section
      class="workbench-editor-group"
      data-group-id={groupId()}
      classList={{
        active: active(),
        "is-dimmed": !active() && store.preferences.values().dimInactive,
        locked: props.group.locked,
      }}
      aria-label={active() ? t("Active editor group") : t("Editor group")}
      aria-description={lockLabel()}
      onPointerDown={(event) => {
        if (!(event.target as Element).closest(".workbench-editor-tab")) store.setActiveEditorGroup(groupId());
      }}
      onFocusIn={(event) => {
        if (event.currentTarget.contains(event.target as Node)) store.setActiveEditorGroup(groupId());
      }}
    >
      <Show when={showTabs() || !selected()}>
        <EditorTabStrip
          store={store} group={props.group} panelId={panelId} controls={controls}
          toolbar={toolbar()} compact={compact()} view={view()}
          fixedEditor={fixedEditor() && !store.describeAction("local.editor.reopenClosed")?.status.visible}
        />
      </Show>
      <Show when={props.group.breadcrumbs.length || crumbs().length}>
        <nav class="workbench-breadcrumbs" aria-label={t("Breadcrumbs")}>
          <Index each={crumbs()}>
            {(action, index) => {
              const label = createMemo(() => {
                const { id, title } = action().definition;
                const tab = selectedTab();
                const labels = tab?.breadcrumbLabels;
                if (labels && Object.hasOwn(labels, id)) return labels[id] || t(title);
                if (tab?.retained && !active()) return t(title);
                const collections = store.collections();
                return Object.hasOwn(collections, id) && collections[id].label || t(title);
              });
              return <>
                <Show when={index > 0}><WorkbenchIcon name="chevron_right" /></Show>
                <button
                  type="button"
                  class="workbench-breadcrumb-action"
                  title={action().status.disabledReason ? t(action().status.disabledReason!) : label()}
                  disabled={!action().status.enabled}
                  onClick={() => store.invokeAction(action().definition.id, { view: view() }, "click")}
                >
                  {label()}
                </button>
              </>;
            }}
          </Index>
          <For each={props.group.breadcrumbs}>
            {(item, index) => (
              <>
                <Show when={index() > 0}>
                  <WorkbenchIcon name="chevron_right" />
                </Show>
                <span class="workbench-breadcrumb-label" title={item.label}>
                  <Show when={item.icon}>
                    <WorkbenchIcon name={item.icon!} />
                  </Show>
                  <IconLabel text={item.label} />
                </span>
              </>
            )}
          </For>
        </nav>
      </Show>
      <div
        class="workbench-editor-body"
        id={panelId}
        role={regionLabel() ? "region" : showTabs() && selected() ? "tabpanel" : undefined}
        aria-label={regionLabel()}
        aria-labelledby={showTabs() && selected()
          ? tabId(panelId, selected()!)
          : undefined}
        tabIndex={regionLabel() || showTabs() && selected() ? 0 : -1}
      >
        <div ref={mount} class="workbench-editor-surface" hidden={!selected() || !!floating()} />
        <Show when={floating()}>
          {(id) => (
            <div class="workbench-editor-start">
              <button type="button" onClick={() => controls.toggleWindow(id())}>
                <WorkbenchIcon name="open_in_new" />
                {t("Return Editor to Main Window")}
              </button>
            </div>
          )}
        </Show>
        <Show when={!selected()}>
          <div class="workbench-editor-start">
            <button
              type="button"
              aria-keyshortcuts={store.preferences.shortcut("workbench.action.showCommands")?.replace("Ctrl+", "Control+")}
              onClick={() => store.invokeAction("workbench.action.showCommands", {}, "click")}
            >
              <WorkbenchIcon name="terminal" />
              {t("Command Palette")}
              <Show when={store.preferences.shortcut("workbench.action.showCommands")}>
                {(label) => <kbd class="workbench-keybinding-chip" aria-hidden="true">{label()}</kbd>}
              </Show>
            </button>
            <Show when={reopen()}>
              {(action) => (
                <button
                  type="button"
                  aria-label={t(action().title)}
                  aria-keyshortcuts={action().shortcut?.replace("Ctrl+", "Control+")}
                  onClick={() => store.invokeAction(action().id, {}, "click")}
                >
                  <WorkbenchIcon name="history" />
                  {t(action().title)}
                  <Show when={action().shortcut}>
                    {(label) => <kbd class="workbench-keybinding-chip" aria-hidden="true">{label()}</kbd>}
                  </Show>
                </button>
              )}
            </Show>
            <Show when={store.editorLeaves().some((group) => group.tabs.length)}>
              <button type="button" onClick={() => store.quickOpen()}>
                <WorkbenchIcon name="search" />
                {t("Show Open Editors")}
              </button>
            </Show>
          </div>
        </Show>
      </div>
      <Show when={cue()}>
        {(drop) => (
          <div
            class="workbench-editor-drop-target"
            aria-hidden="true"
            data-drop={drop().position}
            style={drop().style}
          />
        )}
      </Show>
    </section>
  );
}

export function WorkbenchEditorArea(props: EditorAreaProps) {
  const { store } = props;
  let area!: HTMLElement;
  const mounts = new Map<string, HTMLDivElement>();
  const [mountVersion, changed] = createSignal(0);
  function registerBody(id: string, mount: HTMLDivElement) {
    mounts.set(id, mount);
    changed((version) => version + 1);
    return () => {
      if (mounts.get(id) !== mount) return;
      mounts.delete(id);
      changed((version) => version + 1);
    };
  }
  function focusEditor() {
    if (store.dialog()?.open || store.quickPick()) return;
    const group = store.activeEditorGroup();
    if (group.activeTabId && windows.focus(group.activeTabId)) return;
    const body = mounts.get(group.id)?.parentElement;
    const target = body?.parentElement?.querySelector<HTMLElement>(
      '.workbench-editor-tab-label[tabindex="0"], .workbench-editor-start button',
    );
    const list = target?.closest<HTMLElement>(".workbench-editor-tab-list");
    if (list) revealSelectedTab(list);
    const control = body?.ownerDocument.activeElement;
    if (control && body?.contains(control) &&
      control.closest<HTMLElement>("[data-editor-id]")?.dataset.editorId === group.activeTabId) return;
    (target ?? body)?.focus({ preventScroll: true });
  }
  function groupHost(id: string) {
    mountVersion();
    return mounts.get(id);
  }
  const { windows, toolbar, EditorSurfaces } = createEditorSurfaces(props, groupHost, focusEditor);
  const drag = createEditorDrag(store, () => area, windows.detach);
  const controls: EditorControls = {
    toolbar,
    get canRenderSecondary() { return props.canRenderSecondary; },
    focusEditor,
    floating: windows.floating,
    toggleWindow: windows.toggle,
    windowActions: windows.menu,
    beginDrag: drag.begin,
    allowsClick: drag.allowsClick,
  };
  onCleanup(store.onEditorFocus(focusEditor));

  return (
    <main ref={area} class="workbench-editor-area">
      <EditorTree
        store={store}
        node={store.maximizedEditorGroupId() ? store.activeEditorGroup() : store.editorGroups()}
        hideSingleEditorTab={props.hideSingleEditorTab}
        registerBody={registerBody}
        controls={controls}
        cue={drag.cue()}
      />
      <Show when={drag.detaching()}>
        <Portal mount={area?.ownerDocument.body ?? document.body}>
          <div class="workbench-window-drop" role="status">{t("Release to open in a new window · Escape to cancel")}</div>
        </Portal>
      </Show>
      <EditorSurfaces />
    </main>
  );
}
