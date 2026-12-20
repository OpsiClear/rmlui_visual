import type { SplitOrientation } from "../workbench/types.ts";
import { record } from "./record.ts";

interface TabLayout {
  id: string;
  pinned: boolean;
  preview: boolean;
  selected: boolean;
  split: SplitOrientation | "";
}

interface DocumentTab extends TabLayout {
  title: string;
  sourceItem: string;
  modified: boolean;
  closable: boolean;
  readonly breadcrumbLabels?: Readonly<Record<string, string>>;
}

interface EditorLayout<T> {
  viewId: string;
  revision: number;
  grid: string;
  focused: number;
  maximized: boolean;
  groups: { active: string; locked: boolean; tabs: T[] }[];
}

export type EditorSessionUpdate = EditorLayout<TabLayout>;
export type EditorSessionSnapshot = EditorLayout<DocumentTab> & { sourceView: string };

export function isEditorLayout(value: unknown, snapshot: boolean): boolean {
  if (!record(value) || typeof value.viewId !== "string" || !value.viewId ||
    (snapshot && typeof value.sourceView !== "string") || typeof value.grid !== "string" ||
    typeof value.revision !== "number" || !Number.isSafeInteger(value.revision) || value.revision < 0 ||
    typeof value.maximized !== "boolean" || !Array.isArray(value.groups) || value.groups.length > 64 ||
    typeof value.focused !== "number" || !Number.isInteger(value.focused) || !value.groups[value.focused]) return false;
  const ids = new Set<string>();
  for (const group of value.groups) {
    if (!record(group) || typeof group.locked !== "boolean" || !Array.isArray(group.tabs)) return false;
    let unpinned = false, preview = false, active = false;
    for (const tab of group.tabs) {
      if (!record(tab) || typeof tab.id !== "string" || !tab.id || tab.id === "viewer3d" || ids.has(tab.id) ||
        typeof tab.pinned !== "boolean" || typeof tab.preview !== "boolean" || typeof tab.selected !== "boolean" ||
        (tab.split !== "" && tab.split !== "vertical" && tab.split !== "horizontal") ||
        (tab.pinned && unpinned) || (tab.preview && (preview || tab.pinned || tab.modified)) ||
        (snapshot && (typeof tab.title !== "string" || typeof tab.sourceItem !== "string" ||
          typeof tab.modified !== "boolean" || typeof tab.closable !== "boolean"))) return false;
      const labels = tab.breadcrumbLabels;
      if (labels !== undefined && (!snapshot || !record(labels) ||
        !Object.values(labels).every((label) => typeof label === "string"))) return false;
      ids.add(tab.id);
      unpinned ||= !tab.pinned;
      preview ||= tab.preview;
      active ||= tab.id === group.active;
    }
    if (group.tabs.length ? !active : group.active !== "") return false;
  }
  return true;
}
