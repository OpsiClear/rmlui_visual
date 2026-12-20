import type { EditorGroupLeaf, EditorTabItem } from "./types.ts";

export type EditorSelectionMode = "replace" | "toggle" | "range" | "addRange" | "all";

// The active tab owns the surface and the tab stop. Additional selections target
// commands, and the anchor stays put while Shift extends or shrinks the range.
export function withEditorSelection(
  group: EditorGroupLeaf,
  activeTabId: string | null,
  selected?: readonly string[],
  anchor = activeTabId,
): EditorGroupLeaf {
  if (!selected || selected.length < 2) {
    if (group.activeTabId === activeTabId && !group.selectedTabIds) return group;
    const next = { ...group, activeTabId };
    delete next.selectedTabIds;
    delete next.selectionAnchorId;
    return next;
  }
  if (activeTabId === group.activeTabId && anchor === group.selectionAnchorId &&
    selected.length === group.selectedTabIds?.length &&
    selected.every((id, index) => id === group.selectedTabIds![index])) return group;
  return { ...group, activeTabId, selectedTabIds: selected, selectionAnchorId: anchor! };
}

export function selectEditorTab(group: EditorGroupLeaf, id: string, mode: EditorSelectionMode) {
  const { tabs, activeTabId, selectedTabIds } = group;
  const index = tabs.findIndex((tab) => tab.id === id);
  if (index < 0) return group;
  if (mode === "replace" || !activeTabId) return withEditorSelection(group, id);
  if (mode === "all") return withEditorSelection(group, activeTabId, tabs.map((tab) => tab.id));

  const ids = new Set(selectedTabIds ?? [activeTabId]);
  let active = id;
  let anchor = group.selectionAnchorId ?? activeTabId;
  if (mode === "toggle") {
    if (ids.has(id)) {
      if (ids.size === 1) return group;
      ids.delete(id);
      active = id === activeTabId
        ? (tabs.find((tab, i) => i > index && ids.has(tab.id)) ??
          tabs.findLast((tab) => ids.has(tab.id)))!.id
        : activeTabId;
    } else ids.add(id);
    anchor = active;
  } else {
    if (mode === "range") ids.clear();
    const start = tabs.findIndex((tab) => tab.id === anchor);
    for (let i = Math.min(start, index); i <= Math.max(start, index); i++) ids.add(tabs[i].id);
  }
  return withEditorSelection(group, active, orderedIds(tabs, ids), anchor);
}

function orderedIds(tabs: readonly EditorTabItem[], ids: ReadonlySet<string>) {
  const selected: string[] = [];
  for (const tab of tabs) if (ids.has(tab.id)) selected.push(tab.id);
  return selected;
}

/** Reconcile a reorder, removal or host acknowledgement without selecting unrelated tabs. */
export function retainEditorSelection(group: EditorGroupLeaf, previous: EditorGroupLeaf) {
  if (!previous.selectedTabIds) return group;
  const ids = orderedIds(group.tabs, new Set(previous.selectedTabIds));
  const active = ids.find((id) => id === previous.activeTabId) ?? ids[0] ?? group.activeTabId;
  const anchor = previous.selectionAnchorId && ids.includes(previous.selectionAnchorId)
    ? previous.selectionAnchorId : active;
  return withEditorSelection(group, active, ids, anchor);
}
