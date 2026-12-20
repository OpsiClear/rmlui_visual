import {
  type ClosedEditor,
  closedEditorSplit,
  type EditorDirection,
  type EditorGroupsState,
  editorTabDirty,
} from "./editorGroups.ts";
import type { EditorGroupLeaf, EditorSplitNode } from "./types.ts";

interface GroupBounds {
  id: string;
  left: number;
  top: number;
  right: number;
  bottom: number;
}

// Use the split proportions, not DOM order: a nested row can border two columns.
export function editorGroupInDirection(
  state: EditorGroupsState,
  direction: EditorDirection,
): string | undefined {
  if (state.root.kind === "leaf") return;
  const bounds: GroupBounds[] = [];
  function layout(node: EditorSplitNode, left: number, top: number, right: number, bottom: number) {
    if (node.kind === "leaf") {
      bounds.push({ id: node.id, left, top, right, bottom });
    } else if (node.orientation === "horizontal") {
      const x = left + (right - left) * node.ratio;
      layout(node.first, left, top, x, bottom);
      layout(node.second, x, top, right, bottom);
    } else {
      const y = top + (bottom - top) * node.ratio;
      layout(node.first, left, top, right, y);
      layout(node.second, left, y, right, bottom);
    }
  }
  layout(state.root, 0, 0, 1, 1);
  const from = bounds.find((rect) => rect.id === state.activeGroupId)!;
  const horizontal = direction === "left" || direction === "right";
  const edge = direction === "up" ? "top" : direction === "down" ? "bottom" : direction;
  const opposite = edge === "left" ? "right" : edge === "right" ? "left"
    : edge === "top" ? "bottom" : "top";
  const start = horizontal ? "top" : "left";
  const end = horizontal ? "bottom" : "right";
  const center = (from[start] + from[end]) / 2;
  let nearest = Infinity;
  let neighbor: string | undefined;
  for (const rect of bounds) {
    if (rect[opposite] !== from[edge]) continue;
    if (rect[end] <= from[start] || rect[start] >= from[end]) continue;
    const distance = Math.max(0, rect[start] - center, center - rect[end]);
    if (distance < nearest) {
      nearest = distance;
      neighbor = rect.id;
    }
  }
  return neighbor;
}

export type VisitDirection = "back" | "forward";

export function createEditorHistory(initialId: string | null, groups?: readonly EditorGroupLeaf[]) {
  const stacks = { back: [] as string[], forward: [] as string[] };
  let recent = initialId ? [initialId] : [];
  let cycling: string | undefined;

  function promote(id: string) {
    const index = recent.indexOf(id);
    if (index === 0) return;
    if (index > 0) recent.splice(index, 1);
    recent.unshift(id);
  }

  function finishCycle() {
    if (cycling) promote(cycling);
    cycling = undefined;
  }

  function cycleTarget(active: string | null, reverse: boolean) {
    const index = active ? recent.indexOf(active) : -1;
    if (index < 0) return recent.at(reverse ? -1 : 0);
    if (recent.length > 1) return recent[(index + (reverse ? recent.length - 1 : 1)) % recent.length];
  }

  function record(
    before: string | null,
    after: string | null,
    reason?: VisitDirection | "close" | "preview" | "cycle",
    remaining?: readonly EditorGroupLeaf[],
  ) {
    if (reason !== "cycle" && before !== after) finishCycle();
    // Prune at close time, so reopening an ID cannot resurrect a stale visit.
    if (remaining) {
      const open = new Set<string>();
      for (const group of remaining) for (const tab of group.tabs) open.add(tab.id);
      const exists = (id: string) => open.has(id);
      stacks.back = stacks.back.filter(exists);
      stacks.forward = stacks.forward.filter(exists);
      if (before && !open.has(before)) before = null;
      recent = recent.filter((id) => open.delete(id));
      // A host can introduce several tabs at once, only one of them active.
      for (const id of open) recent.push(id);
    }
    if (before === after) return;
    if (reason === "forward" || reason === "back") stacks[reason].pop();
    else if (reason !== "close" && after) stacks.forward.length = 0;
    if (before) {
      const stack = reason === "back" ? stacks.forward : stacks.back;
      if (stack.at(-1) !== before) stack.push(before);
      if (stack.length > 100) stack.shift();
    }
    if (!after) return;
    for (const stack of [stacks.back, stacks.forward]) {
      while (stack.at(-1) === after) stack.pop();
    }
    if (reason === "cycle") cycling = after;
    else promote(after);
  }

  if (groups) record(initialId, initialId, "close", groups);
  return {
    record,
    target: (direction: VisitDirection) => stacks[direction].at(-1),
    cycleTarget,
    finishCycle,
    recent: () => recent,
  };
}

const closedLimit = 20;

export function createClosedEditorHistory(
  workspaceScope: () => string | undefined,
  viewKinds: () => Readonly<Record<string, string>>,
) {
  let entries: ClosedEditor[] = [];
  // The live scene outlasts the bounded list of recently closed tabs.
  let primary: ClosedEditor | undefined;
  let workspace = workspaceScope();
  let views = viewKinds();

  function sync() {
    const scope = workspaceScope();
    const registry = viewKinds();
    if (scope !== workspace || registry !== views) primary = undefined;
    if (scope !== workspace) entries.length = 0;
    else if (registry !== views && entries.length) {
      // Config replacement may reuse both a view ID and its kind for a new resource.
      entries = entries.filter(({ tab }) => !tab.viewId && !Object.hasOwn(views, tab.id) &&
        !Object.hasOwn(registry, tab.id));
    }
    workspace = scope;
    views = registry;
  }

  function remember(model: EditorGroupsState, group: EditorGroupLeaf, remaining?: EditorGroupLeaf) {
    sync();
    const split = remaining ? undefined : closedEditorSplit(model.root, group);
    let position = remaining?.tabs.length ?? 0;
    const batch: ClosedEditor[] = [];
    // Walk backwards for LIFO. A removed tab's slot counts only surviving tabs
    // on its left, so repeated reopens undo even a non-contiguous bulk close.
    for (let i = group.tabs.length - 1; i >= 0; i--) {
      const tab = group.tabs[i];
      if (tab === remaining?.tabs[position - 1]) {
        position--;
        continue;
      }
      const viewport = tab.id === "viewer3d";
      if (batch.length === closedLimit && !viewport) continue;
      if (tab.retained || editorTabDirty(tab) || tab.closable === false || (viewport && !tab.viewId)) continue;
      if (tab.viewId && (!Object.hasOwn(views, tab.viewId) || views[tab.viewId] !== tab.kind)) continue;
      const entry = { tab, groupId: group.id, position, split };
      if (viewport) primary = entry;
      if (batch.length < closedLimit) batch.push(entry);
    }
    if (!batch.length) return;
    entries.unshift(...batch);
    if (entries.length > closedLimit) entries.length = closedLimit;
  }

  function forget(id: string) {
    const wasPrimary = primary?.tab.id === id;
    if (wasPrimary) primary = undefined;
    const index = entries.findIndex(({ tab }) => tab.id === id);
    if (index < 0) return wasPrimary;
    entries.splice(index, 1);
    return true;
  }

  function latest() {
    sync();
    return entries[0];
  }

  function primaryViewport() {
    if (primary) sync();
    return primary;
  }

  return { remember, forget, latest, primaryViewport };
}
