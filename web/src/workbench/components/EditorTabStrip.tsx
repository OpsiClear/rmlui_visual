import { createEffect, createMemo, createSignal, For, onCleanup, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { tabShortcuts } from "../editorController.ts";
import { canCloseEditorGroup, canCloseEditorSelection } from "../editorGroups.ts";
import { language, message, t } from "../locale.ts";
import type { EditorSelectionMode } from "../editorTabSelection.ts";
import type { ActionTrigger, EditorGroupLeaf, EditorTabItem } from "../types.ts";
import { ToolButton, toolHint } from "../ui/HoverTooltip.tsx";
import { actionMenuItem, ContextMenu, type ContextMenuItem } from "../views/ContextMenu.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { type EditorToolbarModel, EditorToolbarRow, editorCloseAction } from "./EditorToolbar.tsx";
import { nextTab, tabId, watchTabRow } from "./tabNavigation.ts";

export interface EditorControls {
  toolbar: (id: string) => EditorToolbarModel | undefined;
  canRenderSecondary?: (tab: EditorTabItem) => boolean;
  focusEditor: () => void;
  floating: (id: string) => boolean;
  toggleWindow: (id: string) => void;
  windowActions: (groupId: string, tabId?: string) => MenuEntry[];
  beginDrag: (event: PointerEvent, groupId: string, tabId: string) => void;
  allowsClick: (event: MouseEvent) => boolean;
}

interface MenuEntry extends ContextMenuItem {
  run: (trigger?: ActionTrigger) => void;
}

interface EditorMenu {
  group: EditorGroupLeaf;
  closeTarget?: { tab: string; owner: EditorToolbarModel; scope: string };
  label: string;
  location: { x: number; y: number } | { anchor: HTMLElement };
  /** Item text does not change while the menu is open. */
  locale: string;
  items: MenuEntry[];
  /** Opened from the group's More button. */
  groupActions?: boolean;
}

const keys = Object.entries(tabShortcuts);
const tabCommands = {
  close: ["close", "closeOthers", "closeRight", "closeSaved", "closeAll"],
  pin: ["pin", "unpin", "keep"],
  move: ["moveLeft", "moveRight", "splitRight", "splitDown", "splitLeft", "splitUp"],
};
const batchTitles: Record<string, string> = {
  close: message("Close Selected Tabs"),
  pin: message("Pin Selected Tabs"),
  unpin: message("Unpin Selected Tabs"),
  moveLeft: message("Move Selected Tabs Left"),
  moveRight: message("Move Selected Tabs Right"),
};

export function EditorTabStrip(props: {
  store: WorkbenchStore;
  group: EditorGroupLeaf;
  panelId: string;
  controls: EditorControls;
  toolbar?: EditorToolbarModel;
  compact: boolean;
  fixedEditor: boolean;
  view?: string;
}) {
  const { store, controls } = props;
  const [menu, setMenu] = createSignal<EditorMenu>();
  const tabs = createMemo(() => props.group.tabs);
  const selection = createMemo(() => {
    const ids = props.group.selectedTabIds;
    return ids && new Set(ids);
  });
  const canCloseSelection = createMemo(() => {
    if (!selection()) return false;
    const tab = tabs().find((item) => item.id === props.group.activeTabId)!;
    return canCloseEditorSelection(props.group, tab);
  });
  // An inline condition would compile to a memo that can outlive a split group.
  const lockHint = () => props.group.locked ? t("Locked Group: More Editor Actions") : undefined;
  const separate = createMemo(() => store.preferences.values().pinnedRow &&
    !!tabs()[0]?.pinned && !tabs().at(-1)?.pinned);
  const sizing = createMemo(() => store.preferences.values().pinnedSizing);
  createEffect(() => {
    const current = menu();
    if (!current) return;
    const target = current.closeTarget;
    if (current.group !== props.group || current.locale !== language() || store.dialog()?.open || store.quickPick() ||
      (target && (controls.toolbar(target.tab) !== target.owner || target.owner.scope !== target.scope))) {
      setMenu(undefined);
    }
  });

  const splitCommands = store.splitEditorActions;
  const splitRight = splitCommands ? createMemo(() => store.describeAction(splitCommands.right)) : undefined;
  function addSplitCommands(items: MenuEntry[]) {
    if (!splitCommands) return;
    for (const id of [splitCommands.right, splitCommands.down]) {
      const action = store.describeAction(id);
      if (action?.status.visible) {
        items.push({ ...actionMenuItem(action), run: (trigger) => store.invokeAction(id, {}, trigger) });
      }
    }
  }

  function tabMenu(tab: EditorTabItem, location: EditorMenu["location"], hosted: MenuEntry | undefined) {
    const groupId = props.group.id;
    const ctx = { scope: "local.editor", view: groupId, item: tab.id };
    const items: MenuEntry[] = [];
    const batch = selection()?.has(tab.id);
    function addCommands(commands: string[]) {
      for (const command of commands) {
        const id = "local.editor." + command;
        const action = store.describeAction(id, ctx);
        if (!action?.status.enabled) continue;
        items.push({
          id,
          label: t(batch ? batchTitles[command] ?? action.definition.title : action.definition.title),
          shortcut: action.definition.shortcut,
          run: (trigger) => store.invokeAction(id, ctx, trigger),
        });
      }
    }
    function separateSection(start: number) {
      if (start > 0 && start < items.length) items[start].separatorBefore = true;
    }

    if (hosted && !batch) items.push(hosted);
    addCommands(tabCommands.close);
    const pinStart = items.length;
    addCommands(tabCommands.pin);
    separateSection(pinStart);
    const moveStart = items.length;
    addSplitCommands(items);
    addCommands(tabCommands.move);
    for (const [index, group] of store.editorLeaves().entries()) {
      if (group.id === groupId) continue;
      items.push({
        id: "move:" + group.id,
        label: batch ? t("Move Selected Tabs to Group {number}", { number: index + 1 })
          : t("Move Tab to Group {number}", { number: index + 1 }),
        run: () => store.moveEditorTab(groupId, tab.id, { groupId: group.id }),
      });
    }
    separateSection(moveStart);
    if (tabs()[0].pinned) {
      const settingsStart = items.length;
      for (const command of ["togglePinnedRow", "pinnedSizing"]) {
        const id = "local.editor." + command;
        const action = store.describeAction(id);
        if (action?.status.enabled) items.push({
          id,
          label: t(action.definition.title),
          checked: command === "togglePinnedRow" ? action.status.checked : undefined,
          run: (trigger) => store.invokeAction(id, {}, trigger),
        });
      }
      separateSection(settingsStart);
    }
    // The lone tab also owns the group's Reopen Last Editor Window command.
    items.push(...controls.windowActions(groupId, props.fixedEditor ? undefined : tab.id));
    const bar = controls.toolbar(tab.id);
    const closeTarget = hosted && !batch && tab.kind === "viewport2d" && bar?.scope
      ? { tab: tab.id, owner: bar, scope: bar.scope } : undefined;
    setMenu({
      group: props.group, label: bar?.caption || accessibleIconName(store.editorTabLabel(tab), tab.id),
      closeTarget, items, location, locale: language(),
    });
  }

  function groupActions() {
    const { id, locked } = props.group;
    const items: MenuEntry[] = [];
    if (splitCommands) addSplitCommands(items);
    else items.push(
      { id: "right", label: t("Split Editor Right"), icon: "splitscreen", run: () => store.splitEditorGroup("horizontal", id) },
      { id: "down", label: t("Split Editor Down"), run: () => store.splitEditorGroup("vertical", id) },
    );
    items.push({
      id: "lock",
      label: locked ? t("Unlock Editor Group") : t("Lock Editor Group"),
      run: () => store.toggleEditorGroupLock(id),
    });
    const reopen = store.describeAction("local.editor.reopenClosed");
    if (reopen?.status.enabled) items.push({
      id: reopen.definition.id,
      label: t(reopen.definition.title),
      shortcut: reopen.definition.shortcut,
      run: (trigger) => store.invokeAction(reopen.definition.id, {}, trigger),
    });
    items.push(...controls.windowActions(id));
    if (store.editorGroups().kind === "split") {
      items.push({
        id: "maximize",
        label: store.maximizedEditorGroupId() === id ? t("Restore Editor Group") : t("Maximize Editor Group"),
        run: () => store.toggleMaximizedEditorGroup(id),
      });
      if (canCloseEditorGroup(props.group)) {
        items.push({
          id: "close",
          label: t("Close Editor Group"),
          run: () => {
            store.closeEditorGroup(id);
            controls.focusEditor();
          },
        });
      }
    }
    if (props.toolbar || store.editorToolbar()) {
      items.unshift({ id: "search", label: t("Show Open Editors"), icon: "search", run: () => store.quickOpen() });
      if (tabs().length > 1) {
        items.unshift({ id: "group", label: t("Show Editors in Group"), run: () => store.quickOpen(id) });
      }
      if (props.toolbar) items[0].separatorBefore = true;
    }
    return items;
  }

  function close(tab: EditorTabItem, hosted: MenuEntry | undefined, trigger: ActionTrigger) {
    if (tab.closable === false && !selection()?.has(tab.id)) {
      if (hosted?.enabled) hosted.run(trigger);
      return;
    }
    store.invokeAction("local.editor.close", { scope: "local.editor", view: props.group.id, item: tab.id }, trigger);
  }

  function select(tab: EditorTabItem, mode: EditorSelectionMode = "replace") {
    store.activateEditorTab(props.group.id, tab.id, mode);
    controls.focusEditor();
  }

  function navigate(event: KeyboardEvent, tab: EditorTabItem, hosted: MenuEntry | undefined) {
    if (event.defaultPrevented || event.isComposing || store.dialog()?.open || store.quickPick()) return;
    const modifier = event.ctrlKey || event.metaKey;
    const plain = !event.altKey && !modifier;
    if (plain && (event.key === "ContextMenu" || (event.shiftKey && event.key === "F10"))) {
      event.preventDefault();
      event.stopPropagation();
      tabMenu(tab, { anchor: event.currentTarget as HTMLElement }, hosted);
      return;
    }
    for (const [command, shortcut] of keys) {
      const id = "local.editor." + command;
      if (!shortcut && !store.preferences.isBound(id)) continue;
      if (!store.preferences.matches(id, event, shortcut)) continue;
      // A disabled operation on a focused, unselected tab must not bubble
      // to the workbench shortcut handler and act on the active tab instead.
      if ((event.repeat && !command.startsWith("move")) ||
        store.invokeAction(id, { scope: "local.editor", view: props.group.id, item: tab.id }, "shortcut") ||
        props.group.activeTabId !== tab.id) {
        event.preventDefault();
        event.stopPropagation();
        return;
      }
    }
    if (plain && !event.shiftKey && event.key === "Delete") {
      event.preventDefault();
      event.stopPropagation();
      if (!event.repeat) close(tab, hosted, "shortcut");
      return;
    }
    if (plain && !event.shiftKey && event.key === "Escape" && selection()) {
      event.preventDefault();
      event.stopPropagation();
      select(tabs().find((item) => item.id === props.group.activeTabId)!);
      return;
    }
    if (modifier && !event.altKey && !event.shiftKey && (event.key.toLowerCase() === "a" || event.key === " ")) {
      event.preventDefault();
      event.stopPropagation();
      if (!event.repeat) select(tab, event.key === " " ? "toggle" : "all");
      return;
    }
    if (!event.altKey && (modifier || event.shiftKey)) {
      const items = tabs();
      let index: number;
      switch (event.key) {
        case "Home": index = 0; break;
        case "End": index = items.length - 1; break;
        case "ArrowLeft": index = Math.max(0, items.indexOf(tab) - 1); break;
        case "ArrowRight": index = Math.min(items.length - 1, items.indexOf(tab) + 1); break;
        default: return;
      }
      event.preventDefault();
      event.stopPropagation();
      const target = items[index];
      if (event.shiftKey) select(target, modifier ? "addRange" : "range");
      else {
        const doc = (event.currentTarget as HTMLElement).ownerDocument;
        doc.getElementById(tabId(props.panelId, target.id))?.focus();
      }
      return;
    }
    const next = nextTab(event, tabs(), tab);
    if (next) select(next);
  }

  function watchRow(list: HTMLDivElement) {
    watchTabRow(list, () => {
      tabs();
      separate();
    }, () => {
      sizing();
      return props.group.activeTabId;
    });
  }

  function renderRow(items: () => EditorTabItem[]) {
    const row = createMemo(() => {
      const byId = new Map<string, EditorTabItem>();
      for (const tab of items()) byId.set(tab.id, tab);
      return byId;
    });
    return (
      <div ref={watchRow} class="workbench-editor-tab-list" role="presentation">
        <For each={Array.from(row().keys())}>
          {(id) => <Show when={row().get(id)}>{renderTab}</Show>}
        </For>
      </div>
    );
  }

  // Key the button by document, not position or the host's metadata object.
  function renderTab(tab: () => EditorTabItem) {
    const active = () => props.group.activeTabId === tab().id;
    const batch = () => !!selection()?.has(tab().id);
    const selected = () => active() || batch();
    const bar = createMemo(() => controls.toolbar(tab().id));
    const caption = createMemo(() => bar()?.caption);
    const dirty = createMemo(() => store.editorTabModified(tab()) || bar()?.modified);
    const description = createMemo(() => {
      const status = tab().pinned && dirty() ? t("Pinned, modified") : tab().pinned ? t("Pinned")
        : dirty() ? t("Modified") : tab().preview ? t("Preview") : undefined;
      if (!batch()) return status;
      const count = t("{count} tabs selected", { count: selection()!.size });
      return status ? `${status}, ${count}` : count;
    });
    createEffect(() => {
      const item = tab();
      const modified = bar()?.modified;
      if (!item.retained && item.closable !== false && modified !== undefined && !!item.viewDirty !== modified) {
        store.updateEditorTab(props.group.id, { ...item, viewDirty: modified });
      } else if (item.preview && (modified || !store.preferences.values().enablePreview)) {
        store.keepEditorTab(props.group.id, item.id);
      }
    });
    const label = () => store.editorTabLabel(tab());
    const title = createMemo(() => caption() || accessibleIconName(label(), tab().id));
    const closeTitle = () => batch() ? t("Close Selected Tabs") : t("Close {editor}", { editor: title() });
    const hostedClose = createMemo(() => {
      const { closable, kind, viewId } = tab();
      if (closable !== false || !viewId) return;
      const owner = bar();
      // An empty 2D view keeps its fixed tab but unregisters the document's revision.
      if (kind === "viewport2d" && !owner?.scope) return;
      return editorCloseAction(store, viewId, owner);
    });
    const canClose = () => batch() ? canCloseSelection() : tab().closable !== false || !!hostedClose()?.enabled;
    createEffect(() => {
      if (!active() || store.activeEditorGroupId() !== props.group.id || !bar()) return;
      const action = hostedClose();
      if (!action) return;
      const unbind = store.bindEditorCloseTarget(action.id, action.context);
      if (unbind) onCleanup(unbind);
    });
    return (
      <div
        class="workbench-editor-tab"
        role="presentation"
        data-tab-id={tab().id}
        classList={{ pinned: tab().pinned, preview: tab().preview, "is-active": active(), "is-selected": selected() }}
        onContextMenu={(event) => {
          event.preventDefault();
          event.stopPropagation();
          tabMenu(tab(), { x: event.clientX, y: event.clientY }, hostedClose());
        }}
        onAuxClick={(event) => {
          if (event.button !== 1) return;
          event.preventDefault();
          close(tab(), hostedClose(), "click");
        }}
      >
        <button
          type="button"
          class="workbench-editor-tab-label"
          id={tabId(props.panelId, tab().id)}
          role="tab"
          aria-selected={selected()}
          aria-current={active() ? "true" : undefined}
          aria-controls={props.panelId}
          aria-label={title()}
          aria-description={description()}
          aria-haspopup="menu"
          aria-keyshortcuts={canClose() ? "Shift+F10 Delete" : "Shift+F10"}
          tabIndex={active() ? 0 : -1}
          title={title()}
          onKeyDown={(event) => navigate(event, tab(), hostedClose())}
          onPointerDown={(event) => controls.beginDrag(event, props.group.id, tab().id)}
          onClick={(event) => {
            if (!controls.allowsClick(event)) return;
            const modifier = event.ctrlKey || event.metaKey;
            select(tab(), event.shiftKey ? modifier ? "addRange" : "range" : modifier ? "toggle" : "replace");
          }}
          onDblClick={(event) => {
            if (!tab().preview || !controls.allowsClick(event)) return;
            store.keepEditorTab(props.group.id, tab().id);
            controls.focusEditor();
          }}
        >
          <Show when={tab().pinned} fallback={tab().icon && <WorkbenchIcon name={tab().icon!} />}>
            <WorkbenchIcon name="push_pin" />
          </Show>
          <Show when={caption()} fallback={<IconLabel text={label()} />}>
            {(text) => <span class="workbench-editor-caption">{text()}</span>}
          </Show>
          <Show when={dirty()}>
            <span class="workbench-editor-modified" aria-hidden="true">*</span>
          </Show>
        </button>
        <Show when={tab().closable !== false || hostedClose()}>
          <ToolButton
            class="workbench-editor-tab-close"
            tabIndex={-1}
            aria-label={closeTitle()}
            aria-description={batch() ? t("Keeps pinned and fixed tabs and protects unsaved work") : hostedClose()?.disabledReason}
            hint={batch() ? closeTitle() : toolHint(closeTitle(), hostedClose()?.shortcut, hostedClose()?.disabledReason)}
            disabled={!canClose()}
            onClick={() => close(tab(), hostedClose(), "click")}
          >
            <WorkbenchIcon name="close" />
          </ToolButton>
        </Show>
      </div>
    );
  }

  function renderToolbar(bar: EditorToolbarModel) {
    return (
      <Show when={store.activeEditorGroupId() === props.group.id} fallback={
        <div class="workbench-editor-tool-row">
          <span class="workbench-editor-inactive" title={t("Select this editor to use its tools")}>
            {t("Select this editor to use its tools")}
          </span>
        </div>
      }>
        <EditorToolbarRow
          bar={bar}
          store={store}
          view={props.view}
          groupActions={groupActions}
          locked={props.group.locked}
        />
      </Show>
    );
  }

  const strip = (
    <header class="workbench-editor-tabs" classList={{
      "separate-pins": separate(),
      "document-tabs": !!props.toolbar && !props.compact,
      "under-toolbar": store.editorToolbar() && !props.toolbar,
      "quiet-actions": store.editorToolbar() && !!tabs().length && !props.group.locked &&
        !store.maximizedEditorGroupId() && !menu(),
    }}>
      <Show when={tabs().length}>
        <div
          class="workbench-editor-tab-strip"
          role="tablist"
          aria-label={t("Editor tabs")}
          aria-description={t("Shift extends a range. Control or Command with arrow keys moves focus; Space with the same modifier toggles selection.")}
          aria-multiselectable="true"
          data-pinned-sizing={sizing()}
        >
          <Show when={separate()}>
            {renderRow(() => tabs().filter((tab) => tab.pinned))}
          </Show>
          {renderRow(() => separate() ? tabs().filter((tab) => !tab.pinned) : tabs())}
        </div>
      </Show>
      <Show when={props.compact && props.toolbar} keyed>{renderToolbar}</Show>
      <Show when={!props.toolbar && !props.fixedEditor}>
        <div class="workbench-editor-actions">
          <Show when={tabs().length > 1}>
            <ToolButton
              class="workbench-icon-button"
              aria-label={t("Show Editors in Group")}
              onClick={() => store.quickOpen(props.group.id)}
            >
              <WorkbenchIcon name="expand_more" />
            </ToolButton>
          </Show>
          <ToolButton
            class="workbench-icon-button"
            aria-label={t("Show Open Editors")}
            onClick={() => store.quickOpen()}
          >
            <WorkbenchIcon name="search" />
          </ToolButton>
          <Show when={!splitRight || splitRight()?.status.visible}>
            <ToolButton
              class="workbench-icon-button"
              aria-label={t(splitRight?.()?.definition.title ?? message("Split Editor Right"))}
              aria-keyshortcuts={splitRight?.()?.definition.shortcut?.replace("Ctrl+", "Control+")}
              disabled={splitRight?.()?.status.enabled === false}
              onClick={() => store.splitEditorGroup("horizontal", props.group.id)}
            >
              <WorkbenchIcon name="splitscreen" />
            </ToolButton>
          </Show>
          <ToolButton
            class="workbench-icon-button"
            aria-label={t("More Editor Actions")}
            aria-haspopup="menu"
            aria-expanded={!!menu()?.groupActions}
            hint={lockHint()}
            onClick={(event) => setMenu({
              group: props.group,
              label: t("Editor Group"),
              items: groupActions(),
              location: { anchor: event.currentTarget },
              locale: language(),
              groupActions: true,
            })}
          >
            <WorkbenchIcon name={props.group.locked ? "lock" : "more_horiz"} />
          </ToolButton>
        </div>
      </Show>
      <Show when={menu()} keyed>
        {(current) => (
          <ContextMenu
            {...current.location}
            label={current.label}
            items={current.items}
            close={() => setMenu(undefined)}
            invokeAction={(id) => current.items.find((item) => item.id === id)?.run("menu")}
          />
        )}
      </Show>
    </header>
  );
  return <>
    {strip}
    <Show when={!props.compact && props.toolbar} keyed>{renderToolbar}</Show>
  </>;
}
