import type {
  BreadcrumbItem,
  EditorGroupLeaf,
  EditorSplitNode,
  EditorTabItem,
  SplitOrientation,
} from "./types.ts";

export interface EditorGroupsState {
  root: EditorSplitNode;
  activeGroupId: string;
}

const primaryViewport: EditorTabItem = {
  id: "viewer3d",
  title: "3D Viewport",
  icon: "view_in_ar",
  kind: "viewport3d",
  closable: false,
};

export function createInitialEditorGroups(): EditorGroupsState {
  return {
    root: {
      kind: "leaf",
      id: "group-0",
      tabs: [primaryViewport],
      activeTabId: "viewer3d",
      breadcrumbs: [],
      showTabBar: false,
    },
    activeGroupId: "group-0",
  };
}

export function listEditorGroups(
  tree: EditorGroupsState | EditorSplitNode,
): EditorGroupLeaf[] {
  const node = "root" in tree ? tree.root : tree;
  return node.kind === "leaf"
    ? [node]
    : [...listEditorGroups(node.first), ...listEditorGroups(node.second)];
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
  return { root, activeGroupId };
}

export function setActiveEditorGroup(
  state: EditorGroupsState,
  groupId: string,
): EditorGroupsState {
  if (
    groupId === state.activeGroupId ||
    !listEditorGroups(state).some((group) => group.id === groupId)
  ) return state;
  return { ...state, activeGroupId: groupId };
}

export function openEditorTab(
  state: EditorGroupsState,
  tab: EditorTabItem,
  groupId = state.activeGroupId,
): EditorGroupsState {
  if (!tab.id) return state;
  const existing = listEditorGroups(state).find((group) =>
    group.tabs.some(({ id }) => id === tab.id)
  );
  if (existing) return activateEditorTab(state, existing.id, tab.id);
  return setActiveEditorGroup(
    updateGroup(state, groupId, (group) => ({
      ...group,
      tabs: [...group.tabs, tab],
      activeTabId: tab.id,
    })),
    groupId,
  );
}

export function updateEditorTab(
  state: EditorGroupsState,
  groupId: string,
  tab: EditorTabItem,
): EditorGroupsState {
  return updateGroup(state, groupId, (group) => ({
    ...group,
    tabs: group.tabs.map((item) =>
      item.id === tab.id ? { ...item, ...tab } : item
    ),
  }));
}

export function activateEditorTab(
  state: EditorGroupsState,
  groupId: string,
  tabId: string,
): EditorGroupsState {
  const group = listEditorGroups(state).find(({ id }) => id === groupId);
  if (!group?.tabs.some(({ id }) => id === tabId)) return state;
  const next = group.activeTabId === tabId ? state : updateGroup(
    state,
    groupId,
    (group) => ({ ...group, activeTabId: tabId }),
  );
  return setActiveEditorGroup(next, groupId);
}

function withoutTab(group: EditorGroupLeaf, index: number): EditorGroupLeaf {
  const tabs = group.tabs.filter((_, position) => position !== index);
  return {
    ...group,
    tabs,
    activeTabId: group.activeTabId === group.tabs[index].id
      ? tabs[Math.min(index, tabs.length - 1)]?.id ?? null
      : group.activeTabId,
  };
}

export function setPrimaryViewportEnabled(state: EditorGroupsState, enabled: boolean): EditorGroupsState {
  const groups = listEditorGroups(state);
  const current = groups.find((group) => group.tabs.some((tab) => tab.id === primaryViewport.id));
  if (enabled) {
    if (current) return state;
    return updateGroup(state, groups[0].id, (group) => ({
      ...group,
      tabs: [primaryViewport, ...group.tabs],
      activeTabId: group.activeTabId ?? primaryViewport.id,
    }));
  }
  if (!current) return state;
  const index = current.tabs.findIndex((tab) => tab.id === primaryViewport.id);
  return updateGroup(state, current.id, (group) => withoutTab(group, index));
}

export function closeEditorTab(
  state: EditorGroupsState,
  groupId: string,
  tabId: string,
): EditorGroupsState {
  return updateGroup(state, groupId, (group) => {
    const index = group.tabs.findIndex(({ id }) => id === tabId);
    if (index < 0 || group.tabs[index].closable === false) return group;
    const next = withoutTab(group, index);
    return next.tabs.length || state.root.kind === "leaf" ? next : null;
  });
}

export function splitEditorGroup(
  state: EditorGroupsState,
  groupId: string,
  orientation: SplitOrientation,
  moveTabId?: string,
): EditorGroupsState {
  const groups = listEditorGroups(state);
  const source = groups.find(({ id }) => id === groupId);
  if (!source) return state;
  const index = source.tabs.findIndex(({ id }) => id === moveTabId);
  if (
    moveTabId !== undefined && (index < 0 || source.tabs.length < 2 ||
      source.tabs[index].closable === false)
  ) return state;
  let number = 1;
  const ids = new Set(groups.map(({ id }) => id));
  function hasSplit(node: EditorSplitNode, id: string): boolean {
    return node.kind === "split" &&
      (node.id === id || hasSplit(node.first, id) || hasSplit(node.second, id));
  }
  while (
    ids.has("group-" + number) || hasSplit(state.root, "split-" + number)
  ) number++;
  const id = "group-" + number;
  const moving = index < 0 ? undefined : source.tabs[index];
  const next = updateGroup(state, groupId, (group) => ({
    kind: "split",
    id: "split-" + number,
    orientation,
    ratio: 0.5,
    first: moving ? withoutTab(group, index) : group,
    second: {
      kind: "leaf",
      id,
      tabs: moving ? [moving] : [],
      activeTabId: moving?.id ?? null,
      breadcrumbs: [],
    },
  }));
  return setActiveEditorGroup(next, id);
}

export function resizeEditorSplit(
  state: EditorGroupsState,
  splitId: string,
  ratio: number,
): EditorGroupsState {
  if (!Number.isFinite(ratio)) return state;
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
  return group.tabs.length > 1 || (group.showTabBar ?? group.tabs.length > 0);
}
