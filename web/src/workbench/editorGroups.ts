import { message } from "./locale.ts";
import type {
  BreadcrumbItem,
  EditorGroupLeaf,
  EditorSplitNode,
  EditorTabItem,
  SplitOrientation,
} from "./types.ts";
import {
  type EditorSelectionMode,
  retainEditorSelection,
  selectEditorTab,
  withEditorSelection,
} from "./editorTabSelection.ts";

export interface EditorGroupsState {
  root: EditorSplitNode;
  activeGroupId: string;
  maximizedGroupId?: string;
}

export type EditorDirection = "left" | "right" | "up" | "down";

export interface EditorDrop {
  groupId: string;
  anchorId?: string;
  after?: boolean;
  edge?: EditorDirection;
}

export interface PrimaryViewportView {
  viewId: string;
  title: string;
  closable?: boolean;
}

const primaryViewport: EditorTabItem = {
  id: "viewer3d",
  title: message("3D Viewport"),
  icon: "view_in_ar",
  kind: "viewport3d",
  closable: false,
};

export function createInitialEditorGroups(initialPrimaryViewport = true): EditorGroupsState {
  return {
    root: {
      kind: "leaf",
      id: "group-0",
      tabs: initialPrimaryViewport ? [primaryViewport] : [],
      activeTabId: initialPrimaryViewport ? primaryViewport.id : null,
      breadcrumbs: [],
      showTabBar: false,
    },
    activeGroupId: "group-0",
  };
}

export function listEditorGroups(
  tree: EditorGroupsState | EditorSplitNode,
): EditorGroupLeaf[] {
  const leaves: EditorGroupLeaf[] = [];
  function visit(node: EditorSplitNode) {
    if (node.kind === "leaf") leaves.push(node);
    else {
      visit(node.first);
      visit(node.second);
    }
  }
  visit("root" in tree ? tree.root : tree);
  return leaves;
}

export function countEditorGroups(
  tree: EditorGroupsState | EditorSplitNode,
): number {
  return listEditorGroups(tree).length;
}

function updateNode(
  node: EditorSplitNode,
  id: string,
  update: (node: EditorSplitNode) => EditorSplitNode | null,
): EditorSplitNode | null {
  if (node.id === id) return update(node);
  if (node.kind === "leaf") return node;
  const first = updateNode(node.first, id, update);
  const second = updateNode(node.second, id, update);
  if (!first) return second;
  if (!second) return first;
  return first === node.first && second === node.second
    ? node
    : { ...node, first, second };
}

function updateGroup(
  state: EditorGroupsState,
  id: string,
  update: (group: EditorGroupLeaf) => EditorSplitNode | null,
): EditorGroupsState {
  const root = updateNode(
    state.root,
    id,
    (node) => node.kind === "leaf" ? update(node) : node,
  );
  if (!root || root === state.root) return state;
  const groups = listEditorGroups(root);
  const activeGroupId = groups.some((group) => group.id === state.activeGroupId)
    ? state.activeGroupId
    : (groups.find((group) => group.tabs.length) ?? groups[0]).id;
  return root.kind === "split" && activeGroupId === state.maximizedGroupId
    ? { ...state, root }
    : { root, activeGroupId };
}

export function setActiveEditorGroup(
  state: EditorGroupsState,
  groupId: string,
): EditorGroupsState {
  if (
    groupId === state.activeGroupId ||
    !listEditorGroups(state).some((group) => group.id === groupId)
  ) return state;
  // Navigating to a hidden group restores the original split tree.
  return { root: state.root, activeGroupId: groupId };
}

export function toggleMaximizedEditorGroup(
  state: EditorGroupsState,
  groupId: string,
): EditorGroupsState {
  if (state.root.kind === "leaf") return state;
  const next = setActiveEditorGroup(state, groupId);
  if (next.activeGroupId !== groupId) return state;
  return next.maximizedGroupId
    ? { root: next.root, activeGroupId: groupId }
    : { ...next, maximizedGroupId: groupId };
}

export function toggleEditorGroupLock(
  state: EditorGroupsState,
  groupId: string,
): EditorGroupsState {
  return updateGroup(state, groupId, (group) => ({
    ...group,
    locked: !group.locked,
  }));
}

function endOfPins(tabs: EditorTabItem[]) {
  const index = tabs.findIndex((tab) => !tab.pinned);
  return index < 0 ? tabs.length : index;
}

function permanent(tab: EditorTabItem): EditorTabItem {
  return tab.preview ? { ...tab, preview: false } : tab;
}

export function editorTabDirty(tab: EditorTabItem) {
  return !!(tab.dirty || tab.viewDirty);
}

function unprotected(tab: EditorTabItem) {
  return tab.closable !== false && !tab.pinned;
}

function canReplace(tab: EditorTabItem) {
  return unprotected(tab) && !editorTabDirty(tab) && !tab.split;
}

export function restoreEditorGroups(
  state: EditorGroupsState,
  enablePreview: boolean,
  previous?: readonly EditorGroupLeaf[],
): EditorGroupsState {
  function restore(node: EditorSplitNode): EditorSplitNode {
    if (node.kind === "split") {
      const first = restore(node.first);
      const second = restore(node.second);
      return first === node.first && second === node.second ? node : { ...node, first, second };
    }
    const prior = previous?.find((group) => group.id === node.id);
    let tabs = node.tabs;
    let hasPreview = false;
    for (let i = 0; i < tabs.length; i++) {
      const tab = tabs[i];
      if (!tab.preview) continue;
      if (enablePreview && !hasPreview && canReplace(tab) &&
        !prior?.tabs.some((old) => old.id === tab.id && !old.preview)) {
        hasPreview = true;
        continue;
      }
      if (tabs === node.tabs) tabs = tabs.slice();
      tabs[i] = permanent(tab);
    }
    const group = tabs === node.tabs ? node : { ...node, tabs };
    // A single selection is encoded by omitting the list. Only the Shift
    // anchor is local; never restore tabs an authoritative snapshot deselected.
    const selected = group.selectedTabIds;
    const previousIds = prior?.selectedTabIds;
    if (!selected || !previousIds || !prior?.selectionAnchorId || group.selectionAnchorId ||
      group.activeTabId !== prior.activeTabId || selected.length !== previousIds.length ||
      selected.some((id, index) => previousIds[index] !== id)) return group;
    return { ...group, selectionAnchorId: prior.selectionAnchorId };
  }
  const root = restore(state.root);
  return root === state.root ? state : { ...state, root };
}

function insertTab(group: EditorGroupLeaf, tab: EditorTabItem, position?: number): EditorGroupLeaf {
  const tabs = group.tabs.slice();
  const preview = tab.preview ? tabs.findIndex((item) => item.preview && canReplace(item)) : -1;
  if (preview >= 0) tabs[preview] = tab;
  else if (position !== undefined) {
    const boundary = endOfPins(tabs);
    tabs.splice(tab.pinned ? Math.min(position, boundary) : Math.max(position, boundary), 0, tab);
  } else if (tab.pinned) tabs.splice(endOfPins(tabs), 0, tab);
  else tabs.push(tab);
  return { ...withEditorSelection(group, tab.id), tabs };
}

export function openEditorTab(
  state: EditorGroupsState,
  tab: EditorTabItem,
  groupId?: string,
): EditorGroupsState {
  if (!tab.id) return state;
  if (!canReplace(tab)) tab = permanent(tab);
  const groups = listEditorGroups(state);
  for (const group of groups) {
    const previous = group.tabs.find(({ id }) => id === tab.id);
    if (!previous) continue;
    if (previous.preview && !tab.preview) {
      state = updateEditorTab(state, group.id, { ...tab, preview: false });
    }
    return activateEditorTab(state, group.id, tab.id);
  }
  let target = groupId ?? state.activeGroupId;
  if (groupId === undefined && groups.find((g) => g.id === target)?.locked) {
    const unlocked = groups.find((group) => !group.locked);
    if (!unlocked) return splitAt(state, target, "right", [tab]);
    target = unlocked.id;
  }
  return setActiveEditorGroup(
    updateGroup(state, target, (group) => insertTab(group, tab)),
    target,
  );
}

export function updateEditorTab(
  state: EditorGroupsState,
  groupId: string,
  tab: EditorTabItem,
): EditorGroupsState {
  return updateGroup(state, groupId, (group) => {
    const index = group.tabs.findIndex(({ id }) => id === tab.id);
    if (index < 0) return group;
    const previous = group.tabs[index];
    if ((Object.keys(tab) as (keyof EditorTabItem)[]).every((key) => tab[key] === previous[key])) {
      return group;
    }
    // Only opening a new editor creates a preview. A later metadata refresh
    // (including a save after an edit) must not make a kept document reusable.
    const updated = { ...previous, ...tab };
    if (updated.preview) updated.preview = false;
    const tabs = group.tabs.slice();
    if (!!updated.pinned !== !!previous.pinned) {
      tabs.splice(index, 1);
      tabs.splice(endOfPins(tabs), 0, updated);
      return retainEditorSelection({ ...group, tabs }, group);
    }
    tabs[index] = updated;
    return { ...group, tabs };
  });
}

export function keepEditorTab(state: EditorGroupsState, groupId: string, tabId: string) {
  return updateGroup(state, groupId, (group) => {
    const index = group.tabs.findIndex((tab) => tab.id === tabId && tab.preview);
    if (index < 0) return group;
    const tabs = group.tabs.slice();
    tabs[index] = permanent(tabs[index]);
    return { ...group, tabs };
  });
}

export function activateEditorTab(
  state: EditorGroupsState,
  groupId: string,
  tabId: string,
  mode: EditorSelectionMode = "replace",
): EditorGroupsState {
  const group = listEditorGroups(state).find(({ id }) => id === groupId);
  if (!group) return state;
  const selected = selectEditorTab(group, tabId, mode);
  if (selected === group && !group.tabs.some(({ id }) => id === tabId)) return state;
  const next = selected === group ? state : updateGroup(state, groupId, () => selected);
  return setActiveEditorGroup(next, groupId);
}

export function editorTabTargets(group: EditorGroupLeaf, tab: EditorTabItem): EditorTabItem[] {
  const selected = group.selectedTabIds;
  if (!selected?.includes(tab.id)) return [tab];
  if (selected.length === group.tabs.length) return group.tabs;
  const ids = new Set(selected);
  return group.tabs.filter((item) => ids.has(item.id));
}

function withoutTabs(group: EditorGroupLeaf, remove: (tab: EditorTabItem, index: number) => boolean): EditorGroupLeaf {
  let replacement = -1;
  let tabs: EditorTabItem[] | undefined;
  for (let index = 0; index < group.tabs.length; index++) {
    const tab = group.tabs[index];
    if (remove(tab, index)) {
      tabs ??= group.tabs.slice(0, index);
      if (tab.id === group.activeTabId) replacement = tabs.length;
    } else tabs?.push(tab);
  }
  if (!tabs) return group;
  const activeTabId = replacement < 0 ? group.activeTabId
    : tabs[Math.min(replacement, tabs.length - 1)]?.id ?? null;
  return retainEditorSelection({ ...group, tabs, activeTabId }, group);
}

function byPin(a: EditorTabItem, b: EditorTabItem) {
  return Number(!!b.pinned) - Number(!!a.pinned);
}

export function pinEditorTabs(state: EditorGroupsState, groupId: string, tabId: string, pinned: boolean) {
  return updateGroup(state, groupId, (group) => {
    const tab = group.tabs.find((tab) => tab.id === tabId);
    if (!tab) return group;
    const targets = editorTabTargets(group, tab);
    if (!targets.some((item) => !!item.pinned !== pinned)) return group;
    const selected = new Set(targets);
    const tabs = group.tabs.map((item) => {
      if (!selected.has(item) || !!item.pinned === pinned) return item;
      const next = { ...item, pinned };
      if (next.preview) next.preview = false;
      return next;
    });
    tabs.sort(byPin);
    return retainEditorSelection({ ...group, tabs }, group);
  });
}

export function setPrimaryViewportEnabled(
  state: EditorGroupsState,
  enabled: boolean,
  view?: PrimaryViewportView | null,
): EditorGroupsState {
  const groups = listEditorGroups(state);
  const current = groups.find((group) => group.tabs.some((tab) => tab.id === primaryViewport.id));
  if (enabled) {
    if (current && view === undefined) return state;
    const tab = current || view
      ? {
        ...primaryViewport, viewId: view?.viewId, title: view?.title ?? primaryViewport.title,
        closable: !!view?.closable, icon: view?.closable ? undefined : primaryViewport.icon,
      }
      : primaryViewport;
    if (current) return updateEditorTab(state, current.id, tab);
    return updateGroup(state, groups[0].id, (group) => {
      const tabs = group.tabs.slice();
      tabs.splice(endOfPins(tabs), 0, tab);
      return { ...group, tabs, activeTabId: group.activeTabId ?? primaryViewport.id };
    });
  }
  return current ? closeEditorTab(state, current.id, primaryViewport.id, "unregister") : state;
}

export function closeEditorTab(
  state: EditorGroupsState,
  groupId: string,
  tabId: string,
  reason: "user" | "unregister" = "user",
): EditorGroupsState {
  return updateGroup(state, groupId, (group) => {
    const next = withoutTabs(group, (tab) =>
      tab.id === tabId && (reason === "unregister" || tab.closable !== false)
    );
    return next === group || next.tabs.length || state.root.kind === "leaf" ? next : null;
  });
}

function bulkClosable(tab: EditorTabItem) {
  return unprotected(tab) && (tab.retained || !editorTabDirty(tab));
}

export function canCloseEditorGroup(group: EditorGroupLeaf) {
  return group.tabs.every(bulkClosable);
}

export function canCloseEditorSelection(group: EditorGroupLeaf, tab: EditorTabItem) {
  return group.selectedTabIds?.includes(tab.id)
    ? editorTabTargets(group, tab).some(bulkClosable)
    : tab.closable !== false;
}

export function closeEditorSelection(state: EditorGroupsState, groupId: string, tabId: string) {
  return updateGroup(state, groupId, (group) => {
    if (!group.selectedTabIds?.includes(tabId)) return group;
    const selected = new Set(group.selectedTabIds);
    const next = withoutTabs(group, (tab) => selected.has(tab.id) && bulkClosable(tab));
    return next.tabs.length || state.root.kind === "leaf" ? next : null;
  });
}

type CloseTabs = "closeOthers" | "closeRight" | "closeSaved" | "closeAll";

function closeTargets(group: EditorGroupLeaf, target: EditorTabItem, command: CloseTabs) {
  if (command === "closeAll") return bulkClosable;
  if (command === "closeSaved") return (tab: EditorTabItem) => unprotected(tab) && !editorTabDirty(tab);
  const selected = group.selectedTabIds?.includes(target.id) ? group.selectedTabIds : undefined;
  if (command === "closeRight") {
    const last = selected?.at(-1) ?? target.id;
    const boundary = group.tabs.findIndex((tab) => tab.id === last);
    return (tab: EditorTabItem, index: number) => index > boundary && bulkClosable(tab);
  }
  const keep = selected && new Set(selected);
  return (tab: EditorTabItem) => tab !== target && !keep?.has(tab.id) && bulkClosable(tab);
}

export function canCloseEditorTabs(group: EditorGroupLeaf, target: EditorTabItem, command: CloseTabs) {
  return group.tabs.some(closeTargets(group, target, command));
}

export function closeEditorTabs(
  state: EditorGroupsState,
  group: EditorGroupLeaf,
  target: EditorTabItem,
  command: CloseTabs,
): EditorGroupsState {
  const next = updateGroup(state, group.id, (current) => {
    if (current !== group) return current;
    const selected = (command === "closeOthers" || command === "closeRight") &&
      !group.selectedTabIds?.includes(target.id) ? withEditorSelection(group, target.id) : group;
    const remaining = withoutTabs(selected, closeTargets(group, target, command));
    if (remaining === selected) return group;
    return remaining.tabs.length || state.root.kind === "leaf" ? remaining : null;
  });
  return next === state ? state : setActiveEditorGroup(next, group.id);
}

export function closeEditorGroup(
  state: EditorGroupsState,
  groupId: string,
): EditorGroupsState {
  if (state.root.kind === "leaf") return state;
  const group = listEditorGroups(state).find(({ id }) => id === groupId);
  if (!group || !canCloseEditorGroup(group)) return state;
  return updateGroup(state, groupId, () => null);
}

function hasSplit(node: EditorSplitNode, id: string): boolean {
  return node.kind === "split" &&
    (node.id === id || hasSplit(node.first, id) || hasSplit(node.second, id));
}

interface ClosedSplit {
  id: string;
  orientation: SplitOrientation;
  ratio: number;
  before: boolean;
  sibling: string;
  locked?: boolean;
  breadcrumbs: BreadcrumbItem[];
}

export interface ClosedEditor {
  tab: EditorTabItem;
  groupId: string;
  position: number;
  split?: ClosedSplit;
}

// Keep only the lost edge, never the old tree (which may contain discarded drafts).
export function closedEditorSplit(node: EditorSplitNode, group: EditorGroupLeaf): ClosedSplit | undefined {
  if (node.kind === "leaf") return;
  const before = node.first === group;
  if (!before && node.second !== group) {
    return closedEditorSplit(node.first, group) ?? closedEditorSplit(node.second, group);
  }
  return {
    id: node.id, orientation: node.orientation, ratio: node.ratio, before,
    sibling: (before ? node.second : node.first).id, locked: group.locked, breadcrumbs: group.breadcrumbs,
  };
}

export function reopenEditorTab(state: EditorGroupsState, entry: ClosedEditor): EditorGroupsState {
  const { groupId, position, split } = entry;
  const tab = permanent(entry.tab);
  const next = updateGroup(state, groupId, (group) => insertTab(group, tab, position));
  if (next !== state) return setActiveEditorGroup(next, groupId);
  if (split && !hasSplit(state.root, split.id)) {
    const root = updateNode(state.root, split.sibling, (sibling) => {
      const leaf: EditorGroupLeaf = {
        kind: "leaf", id: groupId, tabs: [tab], activeTabId: tab.id,
        locked: split.locked, breadcrumbs: split.breadcrumbs,
      };
      return {
        kind: "split", id: split.id, ratio: split.ratio, orientation: split.orientation,
        first: split.before ? leaf : sibling, second: split.before ? sibling : leaf,
      };
    });
    if (root && root !== state.root) return { root, activeGroupId: groupId };
  }
  return openEditorTab(state, tab);
}

/** Reorient only the requested siblings, preserving live groups and their size shares. */
export function orientEditorGroups(
  state: EditorGroupsState,
  firstId: string,
  secondId: string,
  orientation: SplitOrientation,
): EditorGroupsState {
  function orient(node: EditorSplitNode): EditorSplitNode {
    if (node.kind === "leaf") return node;
    const { first, second } = node;
    if (first.id === firstId && second.id === secondId) {
      return node.orientation === orientation ? node : { ...node, orientation };
    }
    if (first.id === secondId && second.id === firstId) {
      return { ...node, orientation, first: second, second: first, ratio: 1 - node.ratio };
    }
    const left = orient(first);
    if (left !== first) return { ...node, first: left };
    const right = orient(second);
    return right === second ? node : { ...node, second: right };
  }
  const root = orient(state.root);
  return root === state.root ? state : { ...state, root };
}

export function splitEditorGroup(
  state: EditorGroupsState,
  groupId: string,
  orientation: SplitOrientation,
  moveTabId?: string,
): EditorGroupsState {
  const edge = orientation === "horizontal" ? "right" : "down";
  return moveTabId === undefined
    ? splitAt(state, groupId, edge)
    : moveEditorTab(state, groupId, moveTabId, { groupId, edge });
}

function splitAt(
  state: EditorGroupsState,
  groupId: string,
  edge: EditorDirection,
  moving: EditorTabItem[] = [],
  activeTabId = moving[0]?.id ?? null,
  anchor?: string,
): EditorGroupsState {
  const groups = listEditorGroups(state);
  if (!groups.some((group) => group.id === groupId)) return state;
  let number = 1;
  const ids = new Set(groups.map(({ id }) => id));
  while (
    ids.has("group-" + number) || hasSplit(state.root, "split-" + number)
  ) number++;
  const id = "group-" + number;
  const created = withEditorSelection({
    kind: "leaf",
    id,
    tabs: moving,
    activeTabId,
    breadcrumbs: [],
  }, activeTabId, moving.length > 1 ? moving.map((tab) => tab.id) : undefined, anchor);
  const before = edge === "left" || edge === "up";
  const next = updateGroup(state, groupId, (group) => ({
    kind: "split",
    id: "split-" + number,
    orientation: edge === "left" || edge === "right" ? "horizontal" : "vertical",
    ratio: 0.5,
    first: before ? created : group,
    second: before ? group : created,
  }));
  return setActiveEditorGroup(next, id);
}

export function canDropEditorTab(
  source: EditorGroupLeaf,
  tab: EditorTabItem,
  destination: EditorGroupLeaf,
  drop: EditorDrop,
): boolean {
  const same = source.id === destination.id;
  const selected = source.selectedTabIds?.includes(tab.id) ? source.selectedTabIds : undefined;
  if (drop.edge) return !same || source.tabs.length > (selected?.length ?? 1);
  if (drop.anchorId === undefined) return !same;
  const index = destination.tabs.findIndex((item) => item.id === drop.anchorId);
  if (index < 0 || !!destination.tabs[index].pinned !== !!tab.pinned) return false;
  if (!same) return true;
  const to = index + (drop.after ? 1 : 0);
  if (!selected) {
    const from = source.tabs.indexOf(tab);
    return from !== to && from + 1 !== to;
  }
  if (selected.includes(drop.anchorId)) return false;
  const first = source.tabs.findIndex((item) => item.id === selected[0]);
  const last = source.tabs.findIndex((item) => item.id === selected.at(-1));
  return last - first + 1 !== selected.length || (to !== first && to !== last + 1);
}

export function moveEditorTab(
  state: EditorGroupsState,
  sourceId: string,
  tabId: string,
  drop: EditorDrop,
): EditorGroupsState {
  const groups = listEditorGroups(state);
  const source = groups.find((group) => group.id === sourceId);
  const destination = groups.find((group) => group.id === drop.groupId);
  if (!source || !destination) return state;
  const tab = source.tabs.find((tab) => tab.id === tabId);
  if (!tab || !canDropEditorTab(source, tab, destination, drop)) return state;
  const moving = editorTabTargets(source, tab);
  const selected = new Set(moving);
  const active = moving.length > 1 ? source.activeTabId! : tabId;
  const anchor = moving.length > 1 ? source.selectionAnchorId : undefined;
  const same = source === destination && !drop.edge;
  const removed = same ? state : updateGroup(state, source.id, (group) =>
    group.tabs.length === moving.length ? null : withoutTabs(group, (item) => selected.has(item))
  );
  const kept = moving.some((item) => item.preview) ? moving.map(permanent) : moving;
  if (drop.edge) return splitAt(removed, destination.id, drop.edge, kept, active, anchor);
  const next = updateGroup(removed, destination.id, (group) => {
    const tabs = same ? group.tabs.filter((item) => !selected.has(item)) : group.tabs.slice();
    const at = drop.anchorId === undefined ? tabs.length
      : tabs.findIndex(({ id }) => id === drop.anchorId) + (drop.after ? 1 : 0);
    tabs.splice(at, 0, ...kept);
    if ((drop.anchorId === undefined && kept[0].pinned) ||
      !!kept[0].pinned !== !!kept.at(-1)?.pinned) tabs.sort(byPin);
    return withEditorSelection({ ...group, tabs }, active, moving.length > 1 ? source.selectedTabIds : undefined, anchor);
  });
  return setActiveEditorGroup(next, destination.id);
}

function shiftTabs(group: EditorGroupLeaf, tab: EditorTabItem, right: boolean, apply: boolean) {
  const selected = group.selectedTabIds?.includes(tab.id) ? new Set(group.selectedTabIds) : undefined;
  const moving = (item: EditorTabItem) => selected ? selected.has(item.id) : item === tab;
  const step = right ? 1 : -1;
  let tabs = group.tabs;
  for (let i = right ? tabs.length - 2 : 1; i >= 0 && i < tabs.length; i -= step) {
    const current = tabs[i];
    const neighbor = tabs[i + step];
    if (!moving(current) || moving(neighbor) || !!current.pinned !== !!neighbor.pinned) continue;
    if (!apply) return group;
    if (tabs === group.tabs) tabs = group.tabs.slice();
    tabs[i] = neighbor;
    tabs[i + step] = permanent(current);
  }
  if (tabs === group.tabs) return;
  const next = { ...group, tabs };
  return selected ? next : withEditorSelection(next, tab.id);
}

export function canShiftEditorTabs(group: EditorGroupLeaf, tab: EditorTabItem, right: boolean) {
  return !!shiftTabs(group, tab, right, false);
}

export function shiftEditorTabs(state: EditorGroupsState, groupId: string, tabId: string, right: boolean) {
  const next = updateGroup(state, groupId, (group) => {
    const tab = group.tabs.find((item) => item.id === tabId);
    return tab && shiftTabs(group, tab, right, true) || group;
  });
  return next === state ? state : setActiveEditorGroup(next, groupId);
}

export function resetEditorGroups(state: EditorGroupsState): EditorGroupsState {
  if (state.root.kind === "leaf" && !state.root.locked) return state;
  const leaves = listEditorGroups(state);
  const first = leaves[0];
  const selected = leaves.find((group) =>
    group.id === state.activeGroupId && group.activeTabId
  ) ?? leaves.find((group) => group.activeTabId) ?? first;
  // Joining groups must never discard a preview to make room for another.
  const tabs = leaves.flatMap((group) => group === selected ? group.tabs : group.tabs.map(permanent));
  tabs.sort(byPin);
  return {
    root: withEditorSelection({
      ...first,
      locked: false,
      tabs,
      activeTabId: selected.activeTabId,
      breadcrumbs: selected.breadcrumbs,
    }, selected.activeTabId, selected.selectedTabIds, selected.selectionAnchorId),
    activeGroupId: first.id,
  };
}

export function resizeEditorSplit(
  state: EditorGroupsState,
  splitId: string,
  ratio: number,
): EditorGroupsState {
  if (state.maximizedGroupId || !Number.isFinite(ratio)) return state;
  const clamped = Math.max(0.15, Math.min(0.85, ratio));
  const root = updateNode(
    state.root,
    splitId,
    (node) =>
      node.kind === "split" && node.ratio !== clamped
        ? { ...node, ratio: clamped }
        : node,
  )!;
  return root === state.root ? state : { ...state, root };
}

export function setGroupBreadcrumbs(
  state: EditorGroupsState,
  groupId: string,
  breadcrumbs: readonly BreadcrumbItem[],
): EditorGroupsState {
  return updateGroup(
    state,
    groupId,
    (group) => ({ ...group, breadcrumbs: [...breadcrumbs] }),
  );
}

export function shouldShowEditorTabBar(group: EditorGroupLeaf): boolean {
  return group.tabs.length > 1 || (group.tabs.length === 1 &&
    (group.showTabBar !== false || group.tabs[0].id !== primaryViewport.id ||
      !!group.tabs[0].viewId || !!group.tabs[0].pinned || !!group.locked));
}
