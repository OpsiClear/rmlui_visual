import type { createSignal } from "solid-js";
import { accessibleIconName } from "../icons/iconNames.ts";
import {
  activateEditorTab,
  canCloseEditorSelection,
  canCloseEditorTabs,
  canDropEditorTab,
  canShiftEditorTabs,
  closeEditorGroup,
  closeEditorSelection,
  closeEditorTab,
  closeEditorTabs,
  createInitialEditorGroups,
  type EditorDrop,
  type EditorGroupsState,
  editorTabDirty,
  editorTabTargets,
  keepEditorTab,
  listEditorGroups,
  moveEditorTab,
  openEditorTab,
  orientEditorGroups,
  pinEditorTabs,
  type PrimaryViewportView,
  reopenEditorTab,
  resetEditorGroups,
  resizeEditorSplit,
  restoreEditorGroups,
  setActiveEditorGroup,
  setGroupBreadcrumbs,
  setPrimaryViewportEnabled,
  shiftEditorTabs,
  splitEditorGroup,
  toggleEditorGroupLock,
  toggleMaximizedEditorGroup,
  updateEditorTab,
} from "./editorGroups.ts";
import {
  createClosedEditorHistory,
  createEditorHistory,
  editorGroupInDirection,
  type VisitDirection,
} from "./editorNavigation.ts";
import type { EditorSelectionMode } from "./editorTabSelection.ts";
import { frameworkSettings } from "./generated/settingsContract.ts";
import { message, t } from "./locale.ts";
import type { WorkbenchPreferences } from "./workbenchPreferences.ts";
import type {
  ActionContext,
  ActionDefinition,
  ActionStatus,
  BreadcrumbItem,
  EditorGroupLeaf,
  EditorTabItem,
  QuickPickPrompt,
  SplitOrientation,
} from "./types.ts";

const groupTitles = [
  message("Focus Editor Group 1"), message("Focus Editor Group 2"), message("Focus Editor Group 3"),
  message("Focus Editor Group 4"), message("Focus Editor Group 5"), message("Focus Editor Group 6"),
  message("Focus Editor Group 7"), message("Focus Editor Group 8"), message("Focus Editor Group 9"),
];
const directions = [
  { edge: "left", key: "Left", focus: message("Focus Editor Group Left"), split: message("Split Left") },
  { edge: "right", key: "Right", focus: message("Focus Editor Group Right"), split: message("Split Right") },
  { edge: "up", key: "Up", focus: message("Focus Editor Group Up"), split: message("Split Up") },
  { edge: "down", key: "Down", focus: message("Focus Editor Group Down"), split: message("Split Down") },
] as const;

interface EditorControllerOptions {
  signal: typeof createSignal;
  initialPrimaryViewport?: boolean;
  onSplitEditor?: (direction: "right" | "down") => void;
  documentModified: () => boolean;
  preferences: WorkbenchPreferences;
  viewKinds: () => Readonly<Record<string, string>>;
  showQuickPick: (prompt: QuickPickPrompt) => void;
  showQuickOpen: () => void;
  editorTabLabel: (tab: EditorTabItem) => string;
  registerLocalAction: (
    definition: ActionDefinition,
    invoke: (ctx: ActionContext) => void,
    status: (ctx: ActionContext) => Partial<ActionStatus>,
  ) => () => void;
  blocked: () => boolean;
}

export const tabShortcuts = {
  moveLeft: "Alt+Shift+ArrowLeft",
  moveRight: "Alt+Shift+ArrowRight",
  movePreviousGroup: "Alt+Shift+ArrowUp",
  moveNextGroup: "Alt+Shift+ArrowDown",
  keep: "Ctrl+Enter",
  togglePin: "Ctrl+Alt+P",
  close: "Ctrl+W",
  closeOthers: undefined,
  closeRight: undefined,
  closeSaved: undefined,
  closeAll: undefined,
};

function selection(model: EditorGroupsState, groups = listEditorGroups(model)) {
  const active = groups.find((group) => group.id === model.activeGroupId)!;
  return { model, groups, active };
}

export function createEditorController(options: EditorControllerOptions) {
  const initial = selection(createInitialEditorGroups(options.initialPrimaryViewport));
  const [read, set] = options.signal(initial);
  let history = createEditorHistory(read().active.activeTabId);
  const closed = createClosedEditorHistory(options.preferences.workspaceScope, options.viewKinds);
  const focusListeners = new Set<() => void>();
  const sessionListeners = new Set<(model: EditorGroupsState) => void>();
  const noGroups: readonly EditorGroupLeaf[] = [];
  let parked: { editors: typeof initial; history: typeof history } | undefined;
  let removeViewportAction: (() => void) | undefined;

  // Host snapshots are acknowledgements, not local edits. Park the original
  // surfaces and navigation stacks together while the host owns the workspace.
  function applyEditorSession(model: EditorGroupsState | undefined) {
    set((previous) => {
      if (!model) {
        if (!parked) return previous;
        const { editors, history: saved } = parked;
        parked = undefined;
        history = saved;
        return editors;
      }
      // A saved session can predate the host taking ownership of split commands.
      if (options.onSplitEditor && model.root.kind === "split") {
        for (const group of listEditorGroups(model)) {
          if (!group.tabs.length) model = closeEditorGroup(model, group.id);
        }
      }
      const next = selection(restoreEditorGroups(
        model, options.preferences.values().enablePreview, parked && previous.groups,
      ));
      if (!parked) {
        history.finishCycle();
        parked = { editors: previous, history };
        history = createEditorHistory(next.active.activeTabId, next.groups);
      } else {
        history.record(previous.active.activeTabId, next.active.activeTabId, "close", next.groups);
      }
      return next;
    });
  }

  function focusEditor() {
    for (const focus of focusListeners) focus();
  }

  function change(
    reducer: (state: EditorGroupsState) => EditorGroupsState,
    reason?: VisitDirection | "close" | "preview" | "resize" | "cycle",
    closedGroupId?: string,
  ) {
    let changed = false;
    const result = set((previous) => {
      const model = reducer(previous.model);
      if (model === previous.model) return previous;
      changed = true;
      if (reason === "resize") return { ...previous, model };
      const next = selection(model, model.root === previous.model.root ? previous.groups : undefined);
      if (!parked && closedGroupId) {
        const group = previous.groups.find(({ id }) => id === closedGroupId)!;
        closed.remember(previous.model, group, next.groups.find(({ id }) => id === closedGroupId));
      }
      history.record(
        previous.active.activeTabId,
        next.active.activeTabId,
        reason,
        reason === "close" || reason === "preview" ? next.groups : undefined,
      );
      return next;
    }).model;
    if (changed && parked) for (const notify of sessionListeners) notify(result);
    return result;
  }

  function unregister(tabId: string) {
    if (tabId === "viewer3d") {
      removeViewportAction?.();
      removeViewportAction = undefined;
    }
    // No open tab changed, but the recovery command and parked surface disappeared.
    if (closed.forget(tabId)) set((previous) => ({ ...previous }));
  }

  function closeTab(groupId: string, tabId: string, reason: "user" | "unregister" = "user") {
    if (reason === "unregister" && !parked) unregister(tabId);
    return change((state) => closeEditorTab(state, groupId, tabId, reason), "close",
      reason === "user" ? groupId : undefined);
  }

  function reopen(entry = closed.latest()) {
    closed.forget(entry.tab.id);
    change((state) => reopenEditorTab(state, entry));
    focusEditor();
  }

  function primaryViewportEnabled() {
    return read().groups.some((group) => group.tabs.some((tab) => tab.id === "viewer3d"));
  }

  function parkedPrimaryViewport() {
    read();
    return closed.primaryViewport()?.tab;
  }

  function configureViewport(enabled: boolean, view?: PrimaryViewportView | null) {
    // Document updates report availability. Only a new declaration can override a user's close.
    if (enabled && view === undefined && parkedPrimaryViewport()) return read().model;
    if (!enabled || view !== undefined) unregister("viewer3d");
    if (enabled && view?.closable) {
      const registry = options.viewKinds();
      removeViewportAction = options.registerLocalAction({
        id: "local.editor.showViewport",
        title: accessibleIconName(view.title, view.viewId),
        category: message("View"),
        keywords: message("Show 3D Viewport"),
        placements: [{ surface: "menubar.view", group: 5, order: 0 }],
      }, () => {
        const entry = closed.primaryViewport();
        if (entry) reopen(entry);
        else visit("viewer3d");
      }, () => ({
        visible: options.viewKinds() === registry && (primaryViewportEnabled() || !!parkedPrimaryViewport()) && !parked,
        enabled: !options.blocked(),
      }));
    }
    return change((state) => setPrimaryViewportEnabled(state, enabled, view), enabled ? undefined : "close");
  }

  function editorTabModified(tab: EditorTabItem) {
    // A modified scene belongs to the host, not to this tab's discardable draft.
    return editorTabDirty(tab) || (tab.id === "viewer3d" && options.documentModified());
  }

  function visit(id: string | undefined, direction?: VisitDirection | "cycle") {
    if (!id) return;
    const group = read().groups.find((group) => group.tabs.some((tab) => tab.id === id));
    if (!group) return;
    change((state) => activateEditorTab(state, group.id, id), direction);
    focusEditor();
  }

  function editorPrompt(groupId?: string): QuickPickPrompt {
    const { groups, active } = read();
    const ranks = groupId === undefined
      ? new Map(history.recent().map((id, index) => [id, -index]))
      : undefined;
    return {
      get title() { return groupId === undefined ? t("Quick Open") : t("Editors in Group"); },
      get placeholder() { return groupId === undefined ? t("Search open editors") : t("Search editors in group"); },
      get empty() { return t("No matching editors"); },
      presentation: "Search",
      items: groups.flatMap((group, index) => {
        if (groupId !== undefined && group.id !== groupId) return [];
        return group.tabs.map((tab) => {
          const modified = editorTabModified(tab);
          return {
            id: tab.id,
            title: accessibleIconName(options.editorTabLabel(tab), tab.id),
            get category() {
              return groupId === undefined && groups.length > 1 ? t("Group {number}", { number: index + 1 }) : undefined;
            },
            priority: ranks ? ranks.get(tab.id) ?? -ranks.size : undefined,
            get detail() {
              return tab.pinned && modified ? t("Pinned, modified") : tab.pinned ? t("Pinned")
                : modified ? t("Modified") : tab.preview ? t("Preview") : undefined;
            },
            checked: (groupId !== undefined || active.id === group.id) && tab.id === group.activeTabId,
          };
        });
      }),
      onAccept: (id) => visit(id),
    };
  }

  function quickOpen(groupId?: string) {
    if (groupId === undefined) options.showQuickOpen();
    else options.showQuickPick(editorPrompt(groupId));
  }

  function focusGroup(groupId: string | undefined) {
    if (!groupId) return;
    change((state) => setActiveEditorGroup(state, groupId));
    focusEditor();
  }

  function move(sourceId: string, tabId: string, drop: EditorDrop) {
    const result = change((state) => moveEditorTab(state, sourceId, tabId, drop));
    focusEditor();
    return result;
  }

  function split(orientation: SplitOrientation, groupId = read().active.id, moveTabId?: string) {
    if (options.onSplitEditor && moveTabId === undefined) {
      if (!options.blocked()) options.onSplitEditor(orientation === "horizontal" ? "right" : "down");
      return;
    }
    change((state) => splitEditorGroup(state, groupId, orientation, moveTabId));
    focusEditor();
  }

  function toggleMaximized(groupId: string) {
    change((state) => toggleMaximizedEditorGroup(state, groupId));
    focusEditor();
  }

  function action(
    name: string,
    title: string,
    invoke: (ctx: ActionContext) => void,
    available: () => boolean,
    shortcut?: string,
    checked?: () => boolean,
  ) {
    options.registerLocalAction({
      id: "local.editor." + name,
      title,
      category: message("Editor"),
      placements: [],
      shortcut,
    }, invoke, () => ({
      visible: available(),
      enabled: !options.blocked(),
      checked: checked?.(),
    }));
  }

  options.registerLocalAction({
    id: "local.quickOpen",
    title: message("Quick Open"),
    category: message("View"),
    keywords: message("Search Open Editors"),
    shortcut: "Ctrl+P",
    placements: [{ surface: "menubar.view", group: 0, order: 1 }],
  }, () => quickOpen(), () => ({ enabled: !options.blocked() }));

  action("showGroup", message("Show Editors in Group"), () => quickOpen(read().active.id),
    () => !!read().active.tabs.length);
  action("reopenClosed", message("Reopen Closed Editor"), () => reopen(), () => {
    read();
    return !parked && !!closed.latest();
  }, "Ctrl+Shift+T");
  for (const reverse of [false, true]) {
    action(reverse ? "switchRecentReverse" : "switchRecent",
      reverse ? message("Switch to Recently Used Editor (Reverse)") : message("Switch to Recently Used Editor"),
      (ctx) => {
        const cycling = ctx.scope === "local.editor.cycle";
        if (!cycling) history.finishCycle();
        visit(history.cycleTarget(read().active.activeTabId, reverse), cycling ? "cycle" : undefined);
      }, () => !!history.cycleTarget(read().active.activeTabId, reverse), reverse ? "Ctrl+Shift+Tab" : "Ctrl+Tab");
  }
  for (const direction of ["back", "forward"] as const) {
    const back = direction === "back";
    action(direction, back ? message("Go Back") : message("Go Forward"),
      () => visit(history.target(direction), direction),
      () => {
        read();
        return !!history.target(direction);
      }, back ? "Alt+ArrowLeft" : "Alt+ArrowRight");
  }
  for (const [index, title] of groupTitles.entries()) {
    const number = index + 1;
    action("focusGroup" + number, title,
      () => focusGroup(read().groups[number - 1]?.id),
      () => read().groups.length >= number, "Ctrl+" + number);
  }
  for (const { edge, key, focus } of directions) {
    const neighbor = () => editorGroupInDirection(read().model, edge);
    action("focus" + key, focus, () => focusGroup(neighbor()), () => !!neighbor(), "Ctrl+Alt+Arrow" + key);
  }
  action("toggleLock", message("Toggle Editor Group Lock"),
    () => change((state) => toggleEditorGroupLock(state, state.activeGroupId)),
    () => true, undefined, () => !!read().active.locked);
  action("toggleMaximized", message("Toggle Maximize Editor Group"),
    () => toggleMaximized(read().active.id), () => read().groups.length > 1,
    undefined, () => !!read().model.maximizedGroupId);

  const { preferences } = options;
  action("toggleDimInactive", message("Toggle Dimming of Inactive Editor Groups"), () => {
    preferences.setEffective("dimInactive", !preferences.values().dimInactive);
  }, () => true, undefined, () => preferences.values().dimInactive);
  action("togglePinnedRow", message("Toggle Separate Row for Pinned Tabs"), () => {
    preferences.setEffective("pinnedRow", !preferences.values().pinnedRow);
    focusEditor();
  }, () => true, undefined, () => preferences.values().pinnedRow);
  action("pinnedSizing", message("Change Pinned Tab Sizing"), () => {
    const sizes = frameworkSettings.pinnedSizing.choices;
    options.showQuickPick({
      get placeholder() { return t("Pinned Tab Sizing"); },
      presentation: "Menu",
      get empty() { return t("No tab sizes"); },
      items: sizes.map(({ value, label }) => ({
        id: value,
        title: t(label),
        checked: preferences.values().pinnedSizing === value,
      })),
      onAccept: (id) => {
        const size = sizes.find(({ value }) => value === id);
        if (size) preferences.setEffective("pinnedSizing", size.value);
      },
    });
  }, () => true);

  // A context menu targets its invoker, not necessarily the selected tab.
  type TabAction = (group: EditorGroupLeaf, tab: EditorTabItem) => void;
  function tabAction(
    name: string,
    title: string,
    run: TabAction,
    available: (group: EditorGroupLeaf, tab: EditorTabItem) => boolean,
    shortcut?: string,
  ) {
    function target(ctx: ActionContext) {
      const { active, groups } = read();
      const explicit = ctx.scope === "local.editor";
      const group = explicit ? groups.find((group) => group.id === ctx.view) : active;
      const tab = group?.tabs.find((tab) => tab.id === (explicit ? ctx.item : group.activeTabId));
      if (group && tab && available(group, tab)) return { group, tab };
    }
    options.registerLocalAction({
      id: "local.editor." + name,
      title,
      category: message("Editor"),
      placements: [],
      shortcut,
    }, (ctx) => {
      const selection = target(ctx);
      if (selection) run(selection.group, selection.tab);
    }, (ctx) => ({ visible: !!target(ctx), enabled: !options.blocked() }));
  }

  tabAction("keep", message("Keep Open"), (group, tab) => {
    change((state) => keepEditorTab(state, group.id, tab.id));
    focusEditor();
  }, (_, tab) => !!tab.preview, tabShortcuts.keep);
  tabAction("close", message("Close Tab"), (group, tab) => {
    if (group.selectedTabIds?.includes(tab.id)) {
      change((state) => closeEditorSelection(state, group.id, tab.id), "close", group.id);
      focusEditor();
      return;
    }
    if (!tab.retained && editorTabDirty(tab)) {
      const name = accessibleIconName(options.editorTabLabel(tab), tab.id);
      options.showQuickPick({
        get title() { return t("Close Tab"); },
        get placeholder() { return t("Discard unsaved changes to {name}?", { name }); },
        get empty() { return t("No choices"); },
        presentation: "Menu",
        items: [
          { id: "cancel", title: t("Cancel") },
          { id: "discard", title: t("Discard Changes"), detail: t("Close {name} without saving", { name }) },
        ],
        onAccept: (choice) => {
          // A prompt opened for an old document cannot discard a replacement with the same ID.
          if (choice === "discard" && read().groups.includes(group)) {
            change((state) => closeEditorTab(state, group.id, tab.id), "close");
          }
          focusEditor();
        },
        onDismiss: focusEditor,
      });
      return;
    }
    closeTab(group.id, tab.id);
    focusEditor();
  }, canCloseEditorSelection, tabShortcuts.close);
  for (const [command, title] of [
    ["closeOthers", message("Close Others")],
    ["closeRight", message("Close to the Right")],
    ["closeSaved", message("Close Saved")],
    ["closeAll", message("Close All")],
  ] as const) {
    tabAction(command, title, (group, tab) => {
      change((state) => closeEditorTabs(state, group, tab, command), "close", group.id);
      focusEditor();
    }, (group, tab) => canCloseEditorTabs(group, tab, command));
  }
  function pinTabs(group: EditorGroupLeaf, tab: EditorTabItem, pin: boolean) {
    change((state) => pinEditorTabs(state, group.id, tab.id, pin));
    focusEditor();
  }
  for (const pin of [true, false]) {
    tabAction(pin ? "pin" : "unpin", pin ? message("Pin Tab") : message("Unpin Tab"),
      (group, tab) => pinTabs(group, tab, pin),
      (group, tab) => editorTabTargets(group, tab).some((item) => !!item.pinned !== pin));
  }
  tabAction("togglePin", message("Toggle Tab Pin"), (group, tab) =>
    pinTabs(group, tab, editorTabTargets(group, tab).some((item) => !item.pinned)),
    () => true, tabShortcuts.togglePin);
  for (const right of [false, true]) {
    const name = right ? "moveRight" : "moveLeft";
    tabAction(name, right ? message("Move Tab Right") : message("Move Tab Left"), (group, tab) => {
      change((state) => shiftEditorTabs(state, group.id, tab.id, right));
      focusEditor();
    }, (group, tab) => canShiftEditorTabs(group, tab, right), tabShortcuts[name]);
  }
  const canSplit = (group: EditorGroupLeaf, tab: EditorTabItem) =>
    canDropEditorTab(group, tab, group, { groupId: group.id, edge: "right" });
  for (const next of [false, true]) {
    const name = next ? "moveNextGroup" : "movePreviousGroup";
    tabAction(name, next ? message("Move Tab to Next Group") : message("Move Tab to Previous Group"), (group, tab) => {
      const { groups } = read();
      if (groups.length === 1) {
        move(group.id, tab.id, { groupId: group.id, edge: next ? "right" : "left" });
        return;
      }
      const index = (groups.indexOf(group) + groups.length + (next ? 1 : -1)) % groups.length;
      move(group.id, tab.id, { groupId: groups[index].id });
    }, (group, tab) => read().groups.length > 1 || canSplit(group, tab), tabShortcuts[name]);
  }
  for (const { edge, key, split } of directions) {
    if (options.onSplitEditor && (edge === "right" || edge === "down")) continue;
    tabAction("split" + key, split,
      (group, tab) => move(group.id, tab.id, { groupId: group.id, edge }),
      canSplit);
  }

  return {
    editorGroups: () => read().model.root,
    editorLeaves: () => read().groups as readonly EditorGroupLeaf[],
    parkedEditorLeaves: () => {
      read();
      return parked?.editors.groups ?? noGroups;
    },
    applyEditorSession,
    onEditorSessionChange: (listener: (model: EditorGroupsState) => void) => {
      sessionListeners.add(listener);
      return () => sessionListeners.delete(listener);
    },
    activeEditorGroup: () => read().active,
    activeEditorGroupId: () => read().active.id,
    maximizedEditorGroupId: () => read().model.maximizedGroupId,
    toggleMaximizedEditorGroup: toggleMaximized,
    toggleEditorGroupLock: (id: string) => change((state) => toggleEditorGroupLock(state, id)),
    resetEditorLayout: () => change(resetEditorGroups),
    quickOpen,
    editorPrompt,
    finishEditorCycle: () => history.finishCycle(),
    onEditorFocus: (listener: () => void) => {
      focusListeners.add(listener);
      return () => focusListeners.delete(listener);
    },
    moveEditorTab: move,
    openEditorTab: (tab: EditorTabItem, groupId?: string) => {
      const preview = tab.preview && preferences.values().enablePreview;
      const item = tab.preview && !preview ? { ...tab, preview: false } : tab;
      return change((state) => {
        const next = openEditorTab(state, item, groupId);
        if (!parked && next !== state) closed.forget(tab.id);
        return next;
      }, preview ? "preview" : undefined);
    },
    keepEditorTab: (groupId: string, tabId: string) =>
      change((state) => keepEditorTab(state, groupId, tabId)),
    updateEditorTab: (groupId: string, tab: EditorTabItem) =>
      change((state) => updateEditorTab(state, groupId, tab)),
    closeEditorTab: closeTab,
    closeEditorGroup: (id: string) => change((state) => closeEditorGroup(state, id), "close", id),
    primaryViewportEnabled,
    setPrimaryViewportEnabled: configureViewport,
    parkedPrimaryViewport,
    editorTabModified,
    activateEditorTab: (groupId: string, tabId: string, mode?: EditorSelectionMode) =>
      change((state) => activateEditorTab(state, groupId, tabId, mode)),
    splitEditorGroup: split,
    orientEditorGroups: (first: string, second: string, orientation: SplitOrientation) =>
      change((state) => orientEditorGroups(state, first, second, orientation)),
    resizeEditorSplit: (id: string, ratio: number) =>
      change((state) => resizeEditorSplit(state, id, ratio), "resize"),
    setActiveEditorGroup: (id: string) => change((state) => setActiveEditorGroup(state, id)),
    setGroupBreadcrumbs: (id: string, items: readonly BreadcrumbItem[]) =>
      change((state) => setGroupBreadcrumbs(state, id, items)),
  };
}
