import type { EditorGroupsState } from "../workbench/editorGroups.ts";
import type { EditorGroupLeaf, EditorSplitNode, EditorTabItem } from "../workbench/types.ts";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";
import type { EditorSessionSnapshot, EditorSessionUpdate } from "./editorSession.ts";

const gridVersion = "rmlui-visual-grid/1";
const leafId = (index: number) => `group-${index}`;
const hexId = (index: number) => Array.from(String(index), (digit) => digit.charCodeAt(0).toString(16)).join("");

// Native Grid supports weighted n-ary splits. Project the remaining weight of
// each branch into the web's binary splits; keep the original grid for tab edits.
function decode(session: EditorSessionSnapshot, kind: EditorTabItem["kind"]): EditorGroupsState | undefined {
  const tokens = session.grid.trim().split(/\s+/);
  if (tokens[0] !== gridVersion) return;
  let at = 1, split = 0;
  const indices = new Map(session.groups.map((_, i) => [hexId(i), i]));
  function node(depth: number): EditorSplitNode | undefined {
    if (depth > 32) return;
    const tag = tokens[at++];
    if (tag === "L") {
      const key = tokens[at++];
      const index = indices.get(key);
      if (index === undefined) return;
      indices.delete(key);
      const group = session.groups[index];
      const selection: string[] = [];
      const tabs = group.tabs.map((tab): EditorTabItem => {
        if (tab.selected || group.active === tab.id) selection.push(tab.id);
        return {
          id: tab.id, title: tab.title.replaceAll("$(", "\\$("), viewId: session.viewId,
          kind, pinned: tab.pinned, preview: tab.preview, closable: tab.closable,
          dirty: tab.modified, retained: true, split: tab.split || undefined,
          breadcrumbLabels: tab.breadcrumbLabels,
          source: session.sourceView && tab.sourceItem ? { view: session.sourceView, item: tab.sourceItem } : undefined,
        };
      });
      return {
        kind: "leaf", id: leafId(index), tabs, activeTabId: group.active || null, locked: group.locked,
        breadcrumbs: [], selectedTabIds: selection.length > 1 ? selection : undefined,
      };
    }
    if (tag !== "B") return;
    const axis = tokens[at++], count = Number(tokens[at++]);
    if ((axis !== "H" && axis !== "V") || !Number.isInteger(count) || count < 2 || count > 64) return;
    const children: { node: EditorSplitNode; weight: number }[] = [];
    for (let index = 0; index < count; index++) {
      const weight = Number(tokens[at++]);
      if (!(weight > 0 && weight <= 10000)) return;
      const child = node(depth + 1);
      if (!child) return;
      children.push({ node: child, weight });
    }
    let { node: branch, weight } = children.pop()!;
    while (children.length) {
      const child = children.pop()!;
      weight += child.weight;
      branch = {
        kind: "split", id: `host-split-${++split}`, orientation: axis === "H" ? "horizontal" : "vertical",
        ratio: child.weight / weight, first: child.node, second: branch,
      };
    }
    return branch;
  }
  const root = node(0);
  if (!root || at !== tokens.length || indices.has(hexId(session.focused))) return;
  for (const index of indices.values()) if (session.groups[index].tabs.length) return;
  const activeGroupId = leafId(session.focused);
  return { root, activeGroupId, maximizedGroupId: session.maximized ? activeGroupId : undefined };
}

function sameGrid(left: EditorSplitNode, right: EditorSplitNode): boolean {
  if (left.kind === "leaf") return right.kind === "leaf" && left.id === right.id;
  return right.kind === "split" && left.orientation === right.orientation && left.ratio === right.ratio &&
    sameGrid(left.first, right.first) && sameGrid(left.second, right.second);
}

function indexOf(id: string) {
  return Number(id.slice("group-".length));
}

function encode(snapshot: EditorSessionSnapshot, original: EditorGroupsState, model: EditorGroupsState): EditorSessionUpdate {
  const groups: EditorSessionUpdate["groups"] = [];
  const originalGrid = sameGrid(original.root, model.root);
  function leaf(group: EditorGroupLeaf) {
    const index = indexOf(group.id);
    while (groups.length <= index) groups.push({ active: "", locked: false, tabs: [] });
    const selected = group.id === model.activeGroupId && group.selectedTabIds ? new Set(group.selectedTabIds) : undefined;
    groups[index] = {
      active: group.activeTabId ?? "", locked: !!group.locked,
      tabs: group.tabs.map((tab) => ({
        id: tab.id, pinned: !!tab.pinned, preview: !!tab.preview, split: tab.split ?? "",
        selected: group.id === model.activeGroupId && (group.activeTabId === tab.id || !!selected?.has(tab.id)),
      })),
    };
    return originalGrid ? "" : `L ${hexId(index)}`;
  }
  function write(node: EditorSplitNode): string {
    if (node.kind === "leaf") return leaf(node);
    const first = write(node.first), second = write(node.second);
    return originalGrid ? "" : `B ${node.orientation === "horizontal" ? "H" : "V"} 2 ${node.ratio} ${first} ${1 - node.ratio} ${second}`;
  }
  const grid = write(model.root);
  return {
    viewId: snapshot.viewId, revision: snapshot.revision, groups, focused: indexOf(model.activeGroupId),
    maximized: !!model.maximizedGroupId, grid: originalGrid ? snapshot.grid : `${gridVersion} ${grid}`,
  };
}

function sameTabs(request: EditorSessionUpdate, snapshot: EditorSessionSnapshot) {
  if (request.viewId !== snapshot.viewId || request.focused !== snapshot.focused) return false;
  for (let i = 0; i < Math.max(request.groups.length, snapshot.groups.length); i++) {
    const left = request.groups[i], right = snapshot.groups[i];
    if ((left?.active ?? "") !== (right?.active ?? "") || (left?.tabs.length ?? 0) !== (right?.tabs.length ?? 0) ||
      left?.tabs.some((tab, j) => tab.id !== right.tabs[j].id || tab.pinned !== right.tabs[j].pinned)) return false;
  }
  return true;
}

// A queued pin or move can put a tab in a different slot than the acknowledgement.
function refreshBreadcrumbs(root: EditorSplitNode, snapshot: EditorSessionSnapshot): EditorSplitNode {
  const labels = new Map<string, EditorTabItem["breadcrumbLabels"]>();
  for (const group of snapshot.groups) {
    for (const tab of group.tabs) {
      if (tab.breadcrumbLabels) labels.set(tab.id, tab.breadcrumbLabels);
    }
  }
  function refresh(node: EditorSplitNode): EditorSplitNode {
    if (node.kind === "split") {
      const first = refresh(node.first), second = refresh(node.second);
      return first === node.first && second === node.second ? node : { ...node, first, second };
    }
    let tabs = node.tabs;
    for (let i = 0; i < tabs.length; i++) {
      const tab = tabs[i], breadcrumbLabels = labels.get(tab.id);
      if (tab.breadcrumbLabels === breadcrumbLabels) continue;
      if (tabs === node.tabs) tabs = tabs.slice();
      tabs[i] = { ...tab, breadcrumbLabels };
    }
    return tabs === node.tabs ? node : { ...node, tabs };
  }
  return refresh(root);
}

export class EditorSessionRelay {
  private snapshot?: EditorSessionSnapshot;
  private model?: EditorGroupsState;
  private pending?: EditorSessionUpdate;
  private queued?: EditorGroupsState;
  private send?: (update: EditorSessionUpdate) => boolean;

  target(view: string, id?: string) {
    if (this.snapshot?.viewId === view) return id;
  }

  commandTarget(store: WorkbenchStore) {
    return this.snapshot ? store.activeEditorGroup().activeTabId ?? "" : undefined;
  }

  bind(store: WorkbenchStore, send: (update: EditorSessionUpdate) => boolean) {
    this.send = send;
    const unbind = store.onEditorSessionChange((model) => {
      if (this.pending) this.queued = model;
      else if (!this.request(model)) store.applyEditorSession(this.model);
    });
    return () => {
      unbind();
      this.send = undefined;
    };
  }

  private request(model: EditorGroupsState) {
    if (!this.snapshot || !this.model || !this.send) return false;
    const update = encode(this.snapshot, this.model, model);
    if (!this.send(update)) return false;
    this.pending = update;
    return true;
  }

  reset(store: WorkbenchStore) {
    this.snapshot = this.model = this.pending = this.queued = undefined;
    store.applyEditorSession(undefined);
  }

  disconnect(store: WorkbenchStore) {
    this.pending = this.queued = undefined;
    if (this.model) store.applyEditorSession(this.model);
  }

  apply(store: WorkbenchStore, snapshot: EditorSessionSnapshot) {
    if (this.snapshot && snapshot.revision < this.snapshot.revision) return;
    const kind = store.viewKinds()[snapshot.viewId];
    if (kind !== "viewport2d" && kind !== "table" && kind !== "jobs") return;
    const model = decode(snapshot, kind);
    if (!model) return;
    // A sash drag or rapid tab sequence can outpace a native frame. Coalesce
    // while the earlier change is pending; a conflicting host edit wins.
    const queued = this.pending && this.queued && snapshot.revision > this.pending.revision &&
      sameTabs(this.pending, snapshot) ? this.queued : undefined;
    this.snapshot = snapshot;
    this.model = model;
    this.pending = this.queued = undefined;
    if (queued && this.request(queued)) {
      const root = refreshBreadcrumbs(queued.root, snapshot);
      if (root !== queued.root) store.applyEditorSession({ ...queued, root });
    } else store.applyEditorSession(model);
  }
}
