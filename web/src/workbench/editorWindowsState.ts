import { createSignal } from "solid-js";
import { type EditorGroupsState, listEditorGroups } from "./editorGroups.ts";
import type { EditorSplitNode, EditorTabItem, SplitOrientation } from "./types.ts";

export interface WindowBounds {
  left: number;
  top: number;
  width: number;
  height: number;
}

interface SavedGroup {
  tabs: string[];
  selected: string;
}

type SavedNode = SavedGroup | {
  orientation: SplitOrientation;
  ratio: number;
  first: SavedNode;
  second: SavedNode;
};

interface WindowRecord {
  root: SavedNode;
  active: string;
  bounds: WindowBounds;
  compact: boolean;
  copy: boolean;
}

export function windowLayout(tabs: EditorTabItem[], active: string): EditorGroupsState {
  return {
    root: { kind: "leaf", id: "group-0", tabs, activeTabId: active, breadcrumbs: [] },
    activeGroupId: "group-0",
  };
}

function snapshot(node: EditorSplitNode): SavedNode {
  if (node.kind === "leaf") {
    return { tabs: node.tabs.map((tab) => tab.id), selected: node.activeTabId! };
  }
  return {
    orientation: node.orientation,
    ratio: node.ratio,
    first: snapshot(node.first),
    second: snapshot(node.second),
  };
}

function validNode(node: SavedNode, seen: Set<string>, depth = 0): boolean {
  if (!node || typeof node !== "object" || depth > 64) return false;
  if ("tabs" in node) {
    if (!Array.isArray(node.tabs) || !node.tabs.includes(node.selected)) return false;
    for (const id of node.tabs) {
      if (typeof id !== "string" || !id || seen.has(id)) return false;
      seen.add(id);
    }
    return true;
  }
  return (node.orientation === "horizontal" || node.orientation === "vertical") &&
    Number.isFinite(node.ratio) && node.ratio >= 0.15 && node.ratio <= 0.85 &&
    validNode(node.first, seen, depth + 1) && validNode(node.second, seen, depth + 1);
}

function validRecord(record: WindowRecord) {
  if (!record?.bounds || typeof record.copy !== "boolean" || typeof record.compact !== "boolean") return false;
  const { left, top, width, height } = record.bounds;
  const seen = new Set<string>();
  return [left, top, width, height].every(Number.isFinite) && width > 0 && height > 0 &&
    validNode(record.root, seen) && seen.has(record.active);
}

// Restore only live documents from this session, never a persisted title, draft or renderer.
export function restoreWindow(record: WindowRecord, lookup: (id: string) => EditorTabItem | undefined) {
  let next = 0;
  let activeGroupId: string | undefined;
  function restore(node: SavedNode): EditorSplitNode | undefined {
    if ("tabs" in node) {
      const tabs: EditorTabItem[] = [];
      for (const id of node.tabs) {
        const tab = lookup(id);
        if (!tab) return;
        tabs.push(tab);
      }
      const id = "group-" + next++;
      if (record.active === node.selected) activeGroupId = id;
      return { kind: "leaf", id, tabs, activeTabId: node.selected, breadcrumbs: [] };
    }
    const first = restore(node.first);
    const second = first && restore(node.second);
    if (!first || !second) return;
    return { ...node, kind: "split", id: "split-" + next++, first, second };
  }
  const root = restore(record.root);
  if (root && activeGroupId) return { root, activeGroupId };
}

export interface WindowHistory {
  records: () => readonly WindowRecord[];
  remember: (layout: EditorGroupsState, bounds: WindowBounds, copy: boolean, compact: boolean) => void;
}

export function createWindowHistory(scope?: string): WindowHistory {
  const key = scope && `rmlui_visual.editor-windows.v1:${encodeURIComponent(scope)}`;
  let saved: WindowRecord[] = [];
  if (key) {
    try {
      const data = JSON.parse(localStorage.getItem(key) ?? "[]");
      if (Array.isArray(data)) saved = data.filter(validRecord);
    } catch (error) {
      if (!(error instanceof SyntaxError) && (error as DOMException).name !== "SecurityError") throw error;
    }
  }
  const [records, setRecords] = createSignal(saved);
  function remember(layout: EditorGroupsState, bounds: WindowBounds, copy: boolean, compact: boolean) {
    const active = listEditorGroups(layout).find((group) => group.id === layout.activeGroupId)?.activeTabId;
    if (!active) return;
    const record = { root: snapshot(layout.root), active, bounds, copy, compact };
    const next = [record, ...records().filter((item) => item.active !== active || item.copy !== copy)].slice(0, 12);
    setRecords(next);
    if (!key) return;
    try {
      localStorage.setItem(key, JSON.stringify(next));
    } catch (error) {
      // A private or full storage area still allows reopening in this session.
      if (!["QuotaExceededError", "SecurityError"].includes((error as DOMException).name)) throw error;
    }
  }
  return { records, remember };
}

export function measureWindow(view: Window): WindowBounds {
  return { left: view.screenX, top: view.screenY, width: view.innerWidth, height: view.innerHeight };
}

export function popupBounds(view: Window, saved?: WindowBounds, point?: MouseEvent): WindowBounds {
  const screen = view.screen as Screen & { availLeft?: number; availTop?: number };
  const availableWidth = screen.availWidth || view.outerWidth || view.innerWidth;
  const availableHeight = screen.availHeight || view.outerHeight || view.innerHeight;
  const width = Math.min(availableWidth, Math.max(320, Math.round(saved?.width ?? view.innerWidth * 0.75)));
  const height = Math.min(availableHeight, Math.max(240, Math.round(saved?.height ?? view.innerHeight * 0.75)));
  const x = screen.availLeft ?? 0;
  const y = screen.availTop ?? 0;
  // Dragging onto a different monitor is intentional. The browser enforces its work area.
  const left = point ? point.screenX - width / 2 : Math.max(x, Math.min(x + availableWidth - width,
    saved?.left ?? view.screenX + (view.innerWidth - width) / 2));
  const top = point ? point.screenY : Math.max(y, Math.min(y + availableHeight - height,
    saved?.top ?? view.screenY + (view.innerHeight - height) / 2));
  return { left: Math.round(left), top: Math.round(top), width, height };
}
