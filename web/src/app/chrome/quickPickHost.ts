import { createEffect, createMemo, on, onCleanup } from "solid-js";
import type { ViewerContextValue } from "../../session/ViewerContext.tsx";
import type { QuickPickCandidate } from "../../workbench/quickPickModel.ts";
import type { QuickPickProvider, QuickPickSearch } from "../../workbench/quickPickProviders.ts";
import type { CollectionSnapshot, QuickPickPrompt } from "../../workbench/types.ts";
import type { WorkbenchStore } from "../../workbench/workbenchStore.ts";
import { language, message, t } from "../../workbench/locale.ts";

// Quick pick text is shown as given, so translate these where a prompt returns them.
const stale = message("The search target changed. Reopen Quick Open to refresh results.");
const disconnected = message("Connect to the workspace to search.");
const noMatchesBySection: Record<string, string> = {
  "": message("No matching documents"),
  Documents: message("No matching documents"),
  Images: message("No matching images"),
};

function noSectionMatches(section: string) {
  if (Object.hasOwn(noMatchesBySection, section)) return t(noMatchesBySection[section]);
  // The host names its own sections. Only English lower-cases such a name inside a sentence.
  return t("No matching {section}", { section: language() === "en" ? section.toLowerCase() : section });
}

function sameCollection(snapshot: CollectionSnapshot, current?: CollectionSnapshot) {
  return current?.id === snapshot.id && current.scope === snapshot.scope &&
    (!!snapshot.scope || current.gallery?.title === snapshot.gallery?.title);
}

function galleryPrompt(
  viewer: ViewerContextValue,
  connected: () => boolean,
  view: string,
  snapshot: CollectionSnapshot,
  editors: QuickPickPrompt,
  recent: readonly string[],
): QuickPickSearch {
  const store = viewer.workbenchStore;
  const context = { view, scope: snapshot.scope };
  const capability = (kind: "multi" | "side" | "preview") => store.actionsAt(`quickOpen.${kind}.${view}`, context)[0];
  const multi = capability("multi"), side = capability("side");
  const gallery = snapshot.gallery!;
  const keywords = new Map(gallery.search);
  const ranks = new Map(recent.map((id, index) => [id, recent.length - index]));
  const linked = new Map<string, string>();
  for (const group of store.editorLeaves()) {
    for (const tab of group.tabs) {
      if (tab.source?.view === view) linked.set(tab.id, tab.source.item);
    }
  }
  if (linked.size) {
    const missing = new Set(linked.values());
    for (const row of snapshot.rows) {
      missing.delete(row.id);
      if (!missing.size) break;
    }
    for (const [tab, row] of linked) if (missing.has(row)) linked.delete(tab);
  }
  const visits = new Map<string, QuickPickCandidate>();
  const other: QuickPickCandidate[] = [];
  for (const item of editors.items) {
    const row = linked.get(item.id);
    if (row === undefined) {
      other.push({ ...item, id: `editor:${item.id}`, searchId: item.id, category: item.category || t("Open Editors") });
    } else if (!visits.has(row) || (visits.get(row)!.priority ?? 0) < (item.priority ?? 0)) {
      visits.set(row, item);
    }
  }
  const unavailable = !connected() ? t(disconnected) : snapshot.state === "Ready" ? undefined
    : snapshot.message || t("Documents are unavailable");
  const items: QuickPickCandidate[] = snapshot.rows.map((row) => {
    const visit = visits.get(row.id);
    const disabledReason = row.disabledReason || unavailable;
    return {
      id: `row:${row.id}`, searchId: row.id, title: `${row.title} (#${row.id})`,
      detail: row.detail || visit?.detail, keywords: keywords.get(row.id),
      priority: visit ? recent.length + editors.items.length + 1 + (visit.priority ?? 0) : ranks.get(row.id),
      checked: snapshot.primaryId === row.id, enabled: !disabledReason, disabledReason,
    };
  });
  items.push(...other);
  const rowId = (id: string) => id.slice(4);
  return {
    get title() { return editors.title; },
    get placeholder() { return gallery.filterHint || t("Search documents"); },
    get empty() { return snapshot.message || noSectionMatches(gallery.section); },
    presentation: "Search", items,
    canSelect: (id) => id.startsWith("row:"),
    validate(ids, operation) {
      if (operation === "open" && ids[0].startsWith("editor:")) return;
      if (!connected()) return t(disconnected);
      const current = store.collections()[view];
      if (store.quickOpenCollection() !== view || !current?.gallery || current.tree ||
        !sameCollection(snapshot, current) || current.state !== "Ready") return t(stale);
      if (operation !== "open") {
        const action = capability(operation);
        if (!action?.status.enabled || action.definition.id !== (operation === "side" ? side : multi)?.definition.id) {
          return t(action?.status.disabledReason || stale);
        }
      }
      const pending = new Set(ids.map(rowId));
      for (const row of current.rows) {
        if (pending.delete(row.id) && row.disabledReason) return row.disabledReason;
        if (!pending.size) return;
      }
      return t(stale);
    },
    onAccept: (id) => {
      if (id.startsWith("editor:")) return editors.onAccept(id.slice(7));
      const row = rowId(id);
      const visit = visits.get(row);
      if (visit && store.editorLeaves().some((group) => group.tabs.some((tab) =>
        tab.id === visit.id && tab.source?.view === view && tab.source.item === row
      ))) return editors.onAccept(visit.id);
      const preview = store.preferences.values().enablePreview ? capability("preview") : undefined;
      if (preview?.status.enabled) store.invokeAction(preview.definition.id, { ...context, item: row });
      else viewer.layer1Sender.interactCollection(view, row);
    },
    onAcceptMany: multi?.status.enabled ? (ids) => {
      store.invokeAction(multi.definition.id, { ...context, item: JSON.stringify(ids.map(rowId)) });
    } : undefined,
    onAcceptSide: side?.status.enabled ? (id) => {
      store.invokeAction(side.definition.id, { ...context, item: rowId(id) });
    } : undefined,
  };
}

// A queryable collection identifies both the document and the exact search
// that produced this page. Other browser clients can publish different pages.
function queryScope(scope?: string): [string, string] | undefined {
  if (!scope) return;
  try {
    const value = JSON.parse(scope);
    if (Array.isArray(value) && value.length === 2 && typeof value[0] === "string" && typeof value[1] === "string") {
      return [value[0], value[1]];
    }
  } catch (error) {
    if (!(error instanceof SyntaxError)) throw error;
  }
}

function workspaceViews(store: WorkbenchStore) {
  const items: QuickPickCandidate[] = [];
  for (const area of ["PrimarySideBar", "SecondarySideBar", "Panel"] as const) {
    for (const container of store.containersInArea(area, true)) {
      for (const id of store.viewsInContainer(container)) {
        items.push({
          id: JSON.stringify([null, id]), searchId: id,
          title: store.viewLabel(id), alias: store.viewTitle(id), category: t("Views"),
        });
      }
    }
  }
  return items;
}

function dataProvider(store: WorkbenchStore, connected: () => boolean, mode: "objects" | "workspace"): QuickPickProvider {
  const workspace = mode === "workspace";
  const views = createMemo(() => workspace ? workspaceViews(store) : []);
  const sources = createMemo(() => Object.entries(store.collections()).flatMap(([view, snapshot]) => {
    const context = { view, scope: snapshot.scope };
    const action = store.actionsAt(`quickOpen.${mode}.${view}`, context)[0];
    if (!action) return [];
    const query = store.actionsAt(`quickOpen.query.${view}`, context)[0];
    const scope = query && queryScope(snapshot.scope);
    const reason = !connected() ? disconnected : !action.status.enabled
      ? action.status.disabledReason || message("Search is unavailable")
      : query && (!query.status.enabled || !scope)
      ? query.status.disabledReason || message("Search is unavailable") : undefined;
    return [{ view, snapshot, action, query, scope, disabledReason: reason && t(reason) }];
  }));

  return {
    status() {
      const available = sources();
      const enabled = !!views().length || available.some((source) => !source.disabledReason);
      return {
        visible: !!views().length || !!available.length, enabled,
        disabledReason: enabled ? undefined : available[0]?.disabledReason,
      };
    },
    open() {
      const targets = sources().map((source) => ({
        ...source, requested: source.scope?.[1], pending: false,
        page: undefined as CollectionSnapshot | undefined,
        items: [] as QuickPickCandidate[],
      }));
      const documentId = store.activeEditorGroup().activeTabId;
      const local = views();
      const target = (id: string) => {
        const [view, item]: [string | null, string] = JSON.parse(id);
        return { view, item, source: targets.find((entry) => entry.view === view) };
      };
      const noMatches = () => workspace ? t("No matching workspace items") : t("No matching objects");
      return {
        presentation: "Search", items: [],
        get placeholder() { return workspace ? t("Search workspace") : t("Search objects in the active document"); },
        get empty() { return noMatches(); },
        resolve(text) {
          if (!workspace && store.activeEditorGroup().activeTabId !== documentId) return { items: [], empty: t(stale) };
          const groups: QuickPickCandidate[][] = [];
          let status: string | undefined;
          for (const entry of targets) {
            const { view, snapshot, query, scope } = entry;
            const live = sources().find((source) => source.view === view);
            if (!live || live.action.definition.id !== entry.action.definition.id ||
              query?.definition.id !== live.query?.definition.id ||
              (query ? !scope || live.scope?.[0] !== scope[0] : !sameCollection(snapshot, live.snapshot))) {
              status = t(stale);
              continue;
            }
            const current = live.snapshot;
            if (query) {
              if (!live.disabledReason && entry.requested !== text) {
                entry.requested = text;
                entry.pending = store.invokeAction(query.definition.id, { view, scope: current.scope, item: text });
              }
              if (live.scope?.[1] !== text) {
                status = live.disabledReason || (entry.pending
                  ? t("Searching…") : t("These results were replaced. Edit the query to search again."));
                continue;
              }
              entry.pending = false;
            }
            status ||= live.disabledReason || current.message;
            if (entry.page !== current || entry.disabledReason !== live.disabledReason) {
              entry.page = current;
              entry.disabledReason = live.disabledReason;
              const keywords = current.gallery?.search.length ? new Map(current.gallery.search) : undefined;
              entry.items = current.rows.map((row) => {
                const disabledReason = live.disabledReason || row.disabledReason;
                return {
                  id: JSON.stringify([view, row.id]), searchId: row.id,
                  title: row.title, detail: row.detail, category: current.label,
                  keywords: keywords?.get(row.id), checked: current.primaryId === row.id,
                  enabled: !disabledReason, disabledReason, prefiltered: !!query,
                };
              });
            }
            if (entry.items.length) groups.push(entry.items);
          }
          if (local.length) groups.push(local);
          return { items: groups.length === 1 ? groups[0] : groups.flat(), empty: status || noMatches() };
        },
        validate([id]) {
          const { view, item, source } = target(id);
          if (view === null) return store.hasView(item) ? undefined : t(stale);
          const live = sources().find((entry) => entry.view === view);
          if ((!workspace && store.activeEditorGroup().activeTabId !== documentId) ||
            !source || !live || live.action.definition.id !== source.action.definition.id ||
            source.query?.definition.id !== live.query?.definition.id ||
            (source.query ? !source.scope || live.scope?.[0] !== source.scope[0] || live.scope?.[1] !== source.requested
              : !sameCollection(source.snapshot, live.snapshot))) return t(stale);
          const row = live.snapshot.rows.find((row) => row.id === item);
          return row ? live.disabledReason || row.disabledReason : t(stale);
        },
        onAccept(id) {
          const { view, item, source } = target(id);
          if (view === null) store.revealView(item);
          else store.invokeAction(source!.action.definition.id, { view, scope: store.collections()[view].scope, item });
        },
      };
    },
  };
}

const coordinate = "[+-]?(?:\\d+(?:\\.\\d*)?|\\.\\d+)";
const locationPattern = new RegExp(`^(${coordinate})(?:\\s*,\\s*|\\s+)(${coordinate})$`);

function locationProvider(viewer: ViewerContextValue, connected: () => boolean): QuickPickProvider {
  const store = viewer.workbenchStore;
  function active() {
    const group = store.activeEditorGroup();
    const tab = group.tabs.find((tab) => tab.id === group.activeTabId);
    if (tab?.kind !== "viewport2d") return;
    const view = tab.viewId ?? tab.id;
    const action = store.actionsAt(`quickOpen.location.${view}`, { view })[0];
    if (!action) return;
    const states = store.viewport2d();
    const bindings = store.viewBindings();
    const id = Object.hasOwn(states, tab.id) ? tab.id : Object.hasOwn(bindings, view) ? bindings[view] : view;
    const state = Object.hasOwn(states, id) ? states[id] : undefined;
    const disabledReason = !connected() ? t(disconnected) : !action.status.enabled
      ? t(action.status.disabledReason || message("Location search is unavailable"))
      : !state || state.emptyMessage ? state?.emptyMessage || t("Waiting for the active document") : undefined;
    return { id, disabledReason, layer: state?.layers.find((layer) => layer.kind === "pyramid") };
  }
  return {
    status() {
      const target = active();
      return { visible: !!target, enabled: !target?.disabledReason, disabledReason: target?.disabledReason };
    },
    open() {
      const target = active()!;
      const layer = target.layer;
      return {
        presentation: "Search", items: [],
        get placeholder() { return t("Go to Location"); },
        get empty() { return t("Enter coordinates as x, y or x y"); },
        resolve(text) {
          const pair = locationPattern.exec(text.trim());
          if (!pair) return { items: [] };
          const x = Number(pair[1]), y = Number(pair[2]);
          if (!Number.isFinite(x) || !Number.isFinite(y)) return { items: [] };
          if (layer && (x < 0 || y < 0 || x >= layer.width * layer.pixelSize || y >= layer.height * layer.pixelSize)) {
            return { items: [], empty: t("Location is outside the document") };
          }
          return { items: [{ id: `${x},${y}`, title: t("Go to {x}, {y}", { x, y }), prefiltered: true }] };
        },
        validate() {
          const live = active();
          if (live?.id !== target.id || live.layer?.id !== layer?.id || live.layer?.revision !== layer?.revision) return t(stale);
          return live.disabledReason;
        },
        onAccept(id) {
          const [centerX, centerY] = id.split(",").map(Number);
          const { camera, cameraEpoch } = store.viewport2d()[target.id];
          viewer.layer1Sender.sendViewport2DCommand({
            viewId: target.id, command: "setCamera", camera: { ...camera, centerX, centerY },
            ...(cameraEpoch !== undefined && { cameraEpoch }),
          });
        },
      };
    },
  };
}

export function useQuickPickHost(viewer: ViewerContextValue) {
  const store = viewer.workbenchStore;
  const connected = createMemo(() => viewer.websocketConnected() && viewer.layer1SessionActive());
  const gallery = createMemo(() => {
    const id = store.quickOpenCollection();
    const snapshot = id && store.collections()[id];
    if (snapshot && snapshot.gallery && !snapshot.tree) return snapshot;
  });
  const galleryTitle = createMemo(() => {
    const snapshot = gallery();
    if (snapshot) {
      return store.titleBar().title || snapshot.gallery!.filterHint || snapshot.label || message("Quick Open");
    }
  });
  const recent: string[] = [];
  createEffect(on([gallery, store.quickOpenCollection], ([current, view], previous) => {
    if (!current || !previous?.[0] || view !== previous[1] || !sameCollection(previous[0], current)) recent.length = 0;
    const id = current?.primaryId;
    if (!id || recent[0] === id) return;
    const index = recent.indexOf(id);
    if (index !== -1) recent.splice(index, 1);
    recent.unshift(id);
    if (recent.length > 100) recent.pop();
  }));
  onCleanup(store.registerQuickPickProvider("", {
    status: () => ({ visible: !!gallery() }),
    open: (editors) => galleryPrompt(viewer, connected, store.quickOpenCollection(), gallery()!, editors(), recent),
  }));
  onCleanup(store.registerQuickPickProvider("@", dataProvider(store, connected, "objects")));
  onCleanup(store.registerQuickPickProvider("#", dataProvider(store, connected, "workspace")));
  onCleanup(store.registerQuickPickProvider(":", locationProvider(viewer, connected)));
  createEffect(on([store.collections, store.actionsVersion, connected], () => {
    const prefix = store.quickPick()?.prefix;
    if (prefix === "@" || prefix === "#") store.refreshQuickPick();
  }, { defer: true }));
  createEffect(() => {
    const title = galleryTitle();
    if (!title) return;
    onCleanup(store.registerLocalAction({
      id: "local.gallery.open", title, category: message("File"),
      placements: [{ surface: "menubar.file", group: 0, order: 0 }],
    }, (ctx) => store.openQuickAccess("", ctx, t(title)), () => ({
      enabled: connected() && !store.dialog()?.open, disabledReason: connected() ? undefined : disconnected,
    })));
  });
}
