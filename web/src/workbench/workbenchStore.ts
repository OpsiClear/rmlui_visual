import { batch, createSignal } from "solid-js";
import type {
  DialogState,
  JobsSnapshot,
  TableSnapshot,
  PendingViewport2DInvalidation,
  Viewport2DState,
  WorkbenchViewInteractions,
} from "./types.ts";
import { createEditorController } from "./editorController.ts";
import { message, t } from "./locale.ts";
import {
  type ActionAvailability,
  type ActionHandler,
  type ActionListener,
  createWorkbenchActions,
} from "./workbenchActions.ts";
import { createWorkbenchPreferences } from "./workbenchPreferences.ts";
import {
  createQuickInput,
  quickPickActions,
  quickPickModes,
  type QuickPickPrefix,
  type QuickPickSearch,
} from "./quickPickProviders.ts";
import type {
  ActionContext,
  ActionDefinition,
  ActionTrigger,
  ActivityBarPosition,
  ActivityDestination,
  CollectionSnapshot,
  ContainerContribution,
  EditorTabItem,
  PanelAlignment,
  PanelPosition,
  PropertyField,
  QuickPickMatchedItem,
  QuickPickPrompt,
  SideBarPosition,
  StatusBarItem,
  TitleBarConfig,
  ViewArea,
  ViewContribution,
} from "./types.ts";
import { ViewLayout } from "./viewLayout.ts";
import { createViewPickers } from "./viewPickers.ts";
import { isValidIconName, stripIcons } from "../icons/iconNames.ts";
import { PANEL_ALIGNMENTS } from "../protocol/generated/contracts.ts";
import { isHorizontalPanel } from "./layout/shellLayoutState.ts";

const movePanelTitles: Record<PanelPosition, string> = {
  Bottom: message("Move Panel Bottom"),
  Left: message("Move Panel Left"),
  Right: message("Move Panel Right"),
  Top: message("Move Panel Top"),
};
const alignPanelTitles: Record<PanelAlignment, string> = {
  FullWidth: message("Align Panel: Full Width"),
  EditorWidth: message("Align Panel: Editor Width"),
  Left: message("Align Panel: Left"),
  Right: message("Align Panel: Right"),
};

type SideBarArea = "PrimarySideBar" | "SecondarySideBar";
type DockArea = SideBarArea | "Panel";
interface AreaControl {
  available: () => boolean;
  visible: () => boolean;
  onToggle?: (open: boolean) => void;
}
type LayoutListener = (snapshot: string) => void;

export interface WorkbenchStoreOptions {
  initialPrimaryViewport?: boolean;
  // Embedded hosts can supply external panels or reveal them to leave Zen.
  // A self-contained workbench owns all dock availability and chrome guards.
  ownsDockLayout?: boolean;
  activityBarLabels?: boolean;
  reservedShortcuts?: ReadonlySet<string>;
  splitEditorActions?: Readonly<{ right: string; down: string }>;
  /** Actions to report when an activity icon is clicked, keyed by container. */
  activityActions?: Readonly<Record<string, string>>;
  onLayoutChange?: LayoutListener;
  onActionInvoke?: ActionListener;
}

interface SavedChrome {
  readonly activityBarPosition: ActivityBarPosition;
  readonly expanded: Readonly<Record<DockArea, boolean>>;
}

export interface WorkbenchSnapshot {
  readonly key: string;
}

interface LayoutState {
  layout: ViewLayout;
  key: string;
  zen?: SavedChrome;
  remembered: ActivityBarPosition;
  focus: string;
}

export interface WorkbenchLayoutContributions {
  views: readonly ViewContribution[];
  containers?: readonly ContainerContribution[];
}

export interface WorkbenchQuickPick {
  prompt: QuickPickSearch;
  query: string;
  results: QuickPickMatchedItem[];
  selectedIndex: number | null;
  prefix?: QuickPickPrefix;
  marked?: ReadonlySet<string>;
  error?: string;
}

const DEFAULT_LAYOUT_WIDTH = 1000;
export const agentViewId = "workbench.agent";
const agentToggleId = `${agentViewId}.toggle`;

export type WorkbenchStore = ReturnType<typeof createWorkbenchStore>;

export function createWorkbenchStore(
  options: WorkbenchStoreOptions = {},
  primitives: { createSignal: typeof createSignal } = { createSignal },
) {
  const signal = primitives.createSignal;
  const [viewInteractions, setViewInteractions] = signal<WorkbenchViewInteractions>();
  const [viewKinds, setViewKinds] = signal<Record<string, string>>({});
  const [viewBindings, setViewBindings] = signal<Record<string, string>>({});
  const [toolbarTools, setToolbarTools] = signal<
    Readonly<Record<string, readonly string[]>>
  >(Object.create(null));
  const [tables, setTables] = signal<Record<string, TableSnapshot>>({});
  const [jobs, setJobs] = signal<Record<string, JobsSnapshot>>({});
  const [dialog, setDialog] = signal<DialogState | null>(null);
  const [viewport2d, setRawViewport2d] = signal<Record<string, Viewport2DState>>({});
  const [viewport2dInvalidations, setRawViewport2dInvalidations] = signal<
    Record<string, Record<string, PendingViewport2DInvalidation>>
  >({});
  let invalidationSeq = 0;
  const invalidationHistory = new Map<
    string,
    Array<{ seq: number; layerId: string; entry: PendingViewport2DInvalidation }>
  >();
  const invalidationOverflow = new Map<
    string,
    { seq: number; layers: Map<string, number> }
  >();
  function setViewport2d(next: Parameters<typeof setRawViewport2d>[0]) {
    setRawViewport2d((current) => {
      const resolved = typeof next === "function" ? next(current) : next;
      for (const viewId of invalidationHistory.keys()) {
        if (!Object.hasOwn(resolved, viewId)) {
          invalidationHistory.delete(viewId);
          invalidationOverflow.delete(viewId);
        }
      }
      for (const [viewId, overflow] of invalidationOverflow) {
        if (!Object.hasOwn(resolved, viewId)) {
          invalidationOverflow.delete(viewId);
        } else {
          const activeLayers = resolved[viewId].layers;
          for (const layerId of overflow.layers.keys()) {
            if (!activeLayers.some((layer) => layer.id === layerId)) {
              overflow.layers.delete(layerId);
            }
          }
          if (!overflow.layers.size) invalidationOverflow.delete(viewId);
        }
      }
      return resolved;
    });
  }
  function recordViewport2dInvalidation(
    viewId: string,
    layerId: string,
    entry: PendingViewport2DInvalidation,
  ) {
    let entries = invalidationHistory.get(viewId);
    if (!entries) {
      entries = [];
      invalidationHistory.set(viewId, entries);
    }
    entries.push({ seq: ++invalidationSeq, layerId, entry });
    if (entries.length > 128) {
      const evicted = entries.shift();
      if (evicted) {
        let overflow = invalidationOverflow.get(viewId);
        if (!overflow) {
          overflow = { seq: evicted.seq, layers: new Map() };
          invalidationOverflow.set(viewId, overflow);
        }
        overflow.seq = Math.max(overflow.seq, evicted.seq);
        const prevRev = overflow.layers.get(evicted.layerId);
        if (prevRev === undefined || evicted.entry.revision > prevRev) {
          overflow.layers.set(evicted.layerId, evicted.entry.revision);
        }
      }
    }
  }
  function setViewport2dInvalidations(
    next: Parameters<typeof setRawViewport2dInvalidations>[0],
  ) {
    setRawViewport2dInvalidations(next);
  }
  function readViewport2dInvalidations(viewId: string, sinceSeq: number) {
    const overflow = invalidationOverflow.get(viewId);
    const entries = invalidationHistory.get(viewId);
    const merged: Record<string, PendingViewport2DInvalidation> = {};
    let latest = sinceSeq;
    if (overflow && sinceSeq < overflow.seq) {
      latest = Math.max(latest, overflow.seq);
      for (const [layerId, revision] of overflow.layers) {
        merged[layerId] = { revision, fullLayer: true, rects: [] };
      }
    }
    if (entries?.length) {
      const mutable = new Map<string, PendingViewport2DInvalidation["rects"][number][]>();
      for (const item of entries) {
        if (item.seq <= sinceSeq) continue;
        latest = Math.max(latest, item.seq);
        const prior = merged[item.layerId];
        if (!prior) {
          merged[item.layerId] = item.entry;
        } else if (item.entry.revision >= prior.revision) {
          const fullLayer = prior.fullLayer || item.entry.fullLayer;
          if (fullLayer) {
            merged[item.layerId] = {
              revision: item.entry.revision,
              fullLayer: true,
              rects: [],
            };
            mutable.delete(item.layerId);
          } else {
            let rects = mutable.get(item.layerId);
            if (!rects) {
              rects = prior.rects.slice();
              mutable.set(item.layerId, rects);
            }
            if (rects.length + item.entry.rects.length > 64) {
              merged[item.layerId] = {
                revision: item.entry.revision,
                fullLayer: true,
                rects: [],
              };
              mutable.delete(item.layerId);
            } else {
              for (const r of item.entry.rects) rects.push(r);
              merged[item.layerId] = {
                revision: item.entry.revision,
                fullLayer: false,
                rects,
              };
            }
          }
        }
      }
    }
    return { seq: latest, invalidations: merged };
  }
  function consumeViewport2dInvalidations(viewId: string) {
    let consumed: Record<string, PendingViewport2DInvalidation> = {};
    setRawViewport2dInvalidations((pending) => {
      if (!Object.hasOwn(pending, viewId)) return pending;
      consumed = pending[viewId];
      const next = { ...pending };
      delete next[viewId];
      return next;
    });
    return consumed;
  }
  let layout = new ViewLayout();
  let hostLayout: ViewLayout | undefined;
  let retained: ViewLayout | undefined;
  let layoutKey: string | undefined;
  const snapshots = new WeakMap<WorkbenchSnapshot, LayoutState>();
  const [layoutVersion, bumpLayoutVersion] = signal(0);
  const [focusedView, setFocusedView] = signal("");
  const [zenSnapshot, setZenSnapshot] = signal<SavedChrome>();
  const zenMode = () => zenSnapshot() !== undefined;
  const docksLocked = () => !!options.ownsDockLayout && zenMode();
  let remembered: ActivityBarPosition = "Side";
  const [areaControls, setAreaControls] = signal<
    Partial<Record<DockArea, AreaControl>>
  >({});
  const [agentAvailable, setAgentAvailable] = signal(false);
  let suppliedAgentAction = false;
  let suppliedAgentView = false;
  const [titleBarHeightDp, setTitleBarHeightDp] = signal(0);
  const [statusBarHeightDp, setStatusBarHeightDp] = signal(0);
  const [menuControls, setMenuControls] = signal(false);
  const [insetSidebars, setInsetSidebars] = signal(false);
  const [quickOpenCollection, setQuickOpenCollection] = signal("");
  const [editorToolbar, setEditorToolbar] = signal(false);
  const [productTitle, setProductTitle] = signal("");
  const [titleBar, setTitleBar] = signal<TitleBarConfig>({
    visible: true,
    appIcon: options.initialPrimaryViewport === false ? "" : "$(view_in_ar)",
    title: "",
    commandCenter: true,
    layoutControls: true,
    menus: [{ id: "view", title: message("View"), surface: "menubar.view" }],
  });
  const preferences = createWorkbenchPreferences({
    createSignal: signal,
    reservedShortcuts: options.reservedShortcuts,
  });
  const [statusBarItems, setStatusBarItems] = signal<readonly StatusBarItem[]>(
    [],
  );
  const [activityDestinations, setActivityDestinations] = signal<
    readonly ActivityDestination[]
  >([]);
  const [collections, setCollections] = signal<
    Readonly<Record<string, CollectionSnapshot>>
  >({});
  const [propertyPanels, setPropertyPanels] = signal<
    Readonly<Record<string, readonly PropertyField[]>>
  >({});
  const [logs, setLogs] = signal<Readonly<Record<string, readonly string[]>>>(
    {},
  );
  const sideBarWidths: Record<SideBarArea, number> = {
    PrimarySideBar: DEFAULT_LAYOUT_WIDTH,
    SecondarySideBar: DEFAULT_LAYOUT_WIDTH,
  };

  const layoutListeners = new Set<LayoutListener>();
  if (options.onLayoutChange) layoutListeners.add(options.onLayoutChange);

  function onLayoutChange(listener: LayoutListener): () => void {
    layoutListeners.add(listener);
    return () => layoutListeners.delete(listener);
  }

  function readLayout() {
    layoutVersion();
    return layout;
  }

  function publishLayout(key?: string): void {
    layoutKey = key;
    const position = layout.activityBarPosition();
    if (!zenMode() && position !== "Hidden") remembered = position;
    bumpLayoutVersion((version) => version + 1);
    actions.contextChanged();
    if (!layoutListeners.size) return;
    const snapshot = layout.serialize();
    for (const listener of [...layoutListeners]) listener(snapshot);
  }

  function detachLayout() {
    if (layout === hostLayout || layout === retained) {
      layout = layout.clone();
      retained = undefined;
    }
  }

  function mutateLayout<Result>(
    change: (layout: ViewLayout) => Result,
  ): Result {
    // Keep host defaults and retained layouts separate from subsequent edits.
    detachLayout();
    // A reveal updates both the saved selection and the responsive dock.
    // Expose those together, not a transient panel with the old selection.
    return batch(() => {
      const result = change(layout);
      if (result !== false) publishLayout();
      return result;
    });
  }

  // A session checkpoint retains the live provider and selection state, unlike
  // a portable layout. Reuse the stored value until the next write.
  function layoutStateKey(): string {
    const current = readLayout();
    layoutKey ??= current.stateKey();
    return layoutKey + JSON.stringify([remembered, zenSnapshot(), focusedView()]);
  }

  function snapshotLayoutState(): WorkbenchSnapshot {
    const token = Object.freeze({ key: layoutStateKey() });
    const value = layout === hostLayout ? layout.clone() : layout;
    if (value === layout) retained = value;
    snapshots.set(token, {
      layout: value, key: layoutKey!, remembered, zen: zenSnapshot(), focus: focusedView(),
    });
    return token;
  }

  function restoreLayoutState(token: WorkbenchSnapshot): void {
    const state = snapshots.get(token);
    if (!state) throw new Error("Layout snapshot belongs to another workbench");
    const changed = layout !== state.layout;
    const refocus = state.focus && (changed || state.focus !== focusedView() || zenMode() !== !!state.zen);
    batch(() => {
      layout = retained = state.layout;
      remembered = state.remembered;
      setZenSnapshot(state.zen);
      setFocusedView(state.focus);
      if (changed) publishLayout(state.key);
    });
    if (refocus) focusView(state.focus);
  }

  function setZenMode(value: boolean | ((active: boolean) => boolean)) {
    const saved = zenSnapshot();
    const next = typeof value === "function" ? value(!!saved) : value;
    if (next === !!saved) return next;
    if (!saved) {
      setZenSnapshot(Object.freeze({
        activityBarPosition: layout.activityBarPosition(),
        expanded: Object.freeze({
          PrimarySideBar: !layout.collapsed("PrimarySideBar"),
          SecondarySideBar: !layout.collapsed("SecondarySideBar"),
          Panel: !layout.collapsed("Panel"),
        }),
      }));
    } else {
      batch(() => {
        setZenSnapshot(undefined);
        const { expanded, activityBarPosition } = saved;
        if (layout.activityBarPosition() !== activityBarPosition ||
          layout.collapsed("PrimarySideBar") === expanded.PrimarySideBar ||
          layout.collapsed("SecondarySideBar") === expanded.SecondarySideBar ||
          layout.collapsed("Panel") === expanded.Panel) {
          mutateLayout((current) => {
            current.setActivityBarPosition(activityBarPosition);
            current.setCollapsed("PrimarySideBar", !expanded.PrimarySideBar);
            current.setCollapsed("SecondarySideBar", !expanded.SecondarySideBar);
            current.setCollapsed("Panel", !expanded.Panel);
          });
        }
      });
    }
    actions.contextChanged();
    return next;
  }

  function replaceLayout(next: ViewLayout): void {
    layout = next.clone();
    hostTitles.clear();
    retained = undefined;
    suppliedAgentView = false;
    if (layout.container(agentViewId) === agentViewId) {
      layout.setContainerAvailable(agentViewId, agentAvailable());
    }
    if (agentAvailable()) ensureAgentAction();
    hostLayout = layout;
    setFocusedView("");
    publishLayout();
  }

  function resetLayout(): void {
    if (hostLayout) layout = hostLayout;
    else {
      detachLayout();
      layout.reset();
    }
    retained = undefined;
    batch(() => {
      setZenSnapshot(undefined);
      remembered = "Side";
      editors.resetEditorLayout();
      publishLayout();
    });
  }

  function configureLayout(
    configuration:
      | WorkbenchLayoutContributions
      | ((layout: ViewLayout) => void),
  ): void;
  function configureLayout(
    views: readonly ViewContribution[],
    containers?: readonly ContainerContribution[],
  ): void;
  function configureLayout(
    configuration:
      | WorkbenchLayoutContributions
      | readonly ViewContribution[]
      | ((layout: ViewLayout) => void),
    containers?: readonly ContainerContribution[],
  ): void {
    if (typeof configuration === "function") {
      const next = layout.clone();
      configuration(next);
      return replaceLayout(next);
    }
    const snapshot = layout.serialize();
    const next = "views" in configuration
      ? new ViewLayout(configuration.views, configuration.containers)
      : new ViewLayout(configuration, containers);
    if (!next.restore(snapshot)) {
      throw new Error("Could not preserve the workbench layout");
    }
    layout = next;
    hostTitles.clear();
    hostLayout = retained = undefined;
    setFocusedView("");
    publishLayout();
  }

  function areaCollapsed(area: ViewArea): boolean {
    return readLayout().collapsed(area);
  }

  // A narrow shell can temporarily hide a requested region. Menus, shortcuts
  // and the title bar must all toggle the presentation the user can see.
  function areaOpen(area: DockArea): boolean {
    return !zenMode() && !!readLayout().selectedContainer(area) &&
      (areaControls()[area]?.visible() ?? true);
  }

  function areaToggleStatus(area: DockArea) {
    const control = areaControls()[area];
    if (options.ownsDockLayout) {
      const enabled = !zenMode() && !blocked() && readLayout().hasViews(area) &&
        (control?.available() ?? true);
      return { enabled, checked: areaOpen(area) };
    }
    const enabled = control?.available() ?? true;
    return {
      enabled,
      checked: enabled && !zenMode() && (control?.visible() ?? !areaCollapsed(area)),
    };
  }

  function setAreaCollapsed(area: ViewArea, collapsed: boolean): void {
    if (area === "Editor" || area === "Floating" || docksLocked()) return;
    batch(() => {
      if (!collapsed) presentArea(area);
      else {
        const control = areaControls()[area];
        if (control?.visible()) control.onToggle?.(false);
      }
      if (layout.collapsed(area) !== collapsed) {
        mutateLayout((layout) => layout.setCollapsed(area, collapsed));
      }
    });
  }

  function toggleArea(area: ViewArea): void {
    if (area === "Editor" || area === "Floating") return;
    const { checked, enabled } = areaToggleStatus(area);
    if (!enabled) return;
    if (!checked) {
      const target = layout.areaToggleContainer(area);
      if (target && !layout.preferredView(target)) {
        revealContainer(area, target);
        return;
      }
    }
    setAreaCollapsed(area, checked);
  }

  function presentArea(area: ViewArea) {
    if (area === "Editor" || area === "Floating" || docksLocked()) return;
    // An embedded host's explicit reveal takes precedence over saved collapse.
    setZenSnapshot(undefined);
    areaControls()[area]?.onToggle?.(true);
  }

  function setPanelMaximized(maximized: boolean, reveal = false) {
    if (docksLocked()) return;
    // A View command may reveal a closed panel. Publish its selection and extent in one host update.
    mutateLayout((layout) => {
      if (reveal) {
        const target = layout.areaToggleContainer("Panel");
        if (!target) return false;
        if (layout.preferredView(target)) layout.setCollapsed("Panel", false);
        else if (!layout.revealContainer(target)) return false;
        presentArea("Panel");
      }
      layout.setExtent("Panel", { ...layout.extent("Panel"), maximized });
    });
  }

  function revealContainer(area: ViewArea, id: string): boolean {
    if (docksLocked()) return false;
    return mutateLayout((layout) => {
      if (layout.containerArea(id) !== area || !layout.revealContainer(id)) return false;
      presentArea(area);
      return true;
    });
  }

  function sideBarWidth(area: SideBarArea, availableWidth?: number): number {
    return readLayout().extent(area).fraction *
      (availableWidth ?? sideBarWidths[area]);
  }

  function resizeSideBar(
    area: SideBarArea,
    width: number,
    availableWidth = sideBarWidths[area],
  ): void {
    if (
      !Number.isFinite(width) || !Number.isFinite(availableWidth) ||
      availableWidth <= 0
    ) return;
    sideBarWidths[area] = availableWidth;
    mutateLayout((layout) =>
      layout.setExtent(area, {
        ...layout.extent(area),
        fraction: width / availableWidth,
      })
    );
  }

  function resizePanel(size: number, available = 1): void {
    if (
      !Number.isFinite(size) || !Number.isFinite(available) || available <= 0
    ) return;
    mutateLayout((layout) =>
      layout.setExtent("Panel", {
        ...layout.extent("Panel"),
        fraction: size / available,
      })
    );
  }

  const actions = createWorkbenchActions({
    signal,
    shortcut: preferences.shortcut,
    onActionInvoke: options.onActionInvoke,
  });
  const { registerLocalAction } = actions.api;
  function documentTitle() {
    const title = actions.remoteContextKeys()["workbench.documentTitle"];
    return typeof title === "string" ? title : undefined;
  }
  const documentModified = () => actions.remoteContextKeys()["workbench.documentModified"] === true;
  const blocked = () => !!dialog()?.open;
  const quickInput = createQuickInput({
    signal,
    blocked,
    editors: (): QuickPickPrompt => editors.editorPrompt(),
    commands: actions.commandPrompt,
    providerItem: actions.providerItem,
  });

  function setSessionDialog<T extends DialogState | null>(
    next: T | ((previous: DialogState | null) => T),
  ): T {
    return batch(() => {
      // Claim the modal slot before dismissal callbacks can launch another picker.
      const value = setDialog<T>((previous) =>
        typeof next === "function" ? next(previous) : next
      );
      if (value?.open) quickInput.dismissQuickPick();
      return value;
    });
  }

  function viewArea(id: string) {
    const current = readLayout();
    return current.viewAvailable(id) ? current.area(id) : undefined;
  }

  function viewActive(id: string) {
    const current = readLayout();
    // Editor visibility follows the live tab tree, not the initial dock layout.
    // Each visible group has its own selected tab, even when it lacks focus.
    if (current.viewAvailable(id) && current.area(id) === "Editor") {
      const maximized = editors.maximizedEditorGroupId();
      return editors.editorLeaves().some((group) =>
        (!maximized || maximized === group.id) && group.tabs.some((tab) =>
          tab.id === group.activeTabId && (tab.viewId ?? tab.id) === id
        )
      );
    }
    if (!current.open(id)) return false;
    const area = current.area(id);
    const container = current.container(id);
    return current.selectedContainer(area) === container &&
      (current.stacked(container) || current.preferredView(container) === id) &&
      (area === "Editor" || area === "Floating" || areaToggleStatus(area).checked);
  }

  function viewShowing(id: string) {
    return viewActive(id) && !layout.viewCollapsed(id);
  }

  function toggleAgent() {
    const close = viewShowing(agentViewId);
    mutateLayout((layout) => {
      if (close) {
        layout.close(agentViewId);
        return;
      }
      // An SDK session may share an assistant without contributing any chrome.
      if (!layout.hasView(agentViewId)) {
        layout.addContainer(agentViewId, "SecondarySideBar", message("Assistant"));
        layout.addView({
          id: agentViewId, title: message("Assistant"), defaultArea: "SecondarySideBar", openByDefault: false,
        }, agentViewId);
        suppliedAgentView = true;
      }
      layout.reveal(agentViewId);
      presentArea(layout.area(agentViewId));
    });
  }

  function ensureAgentAction() {
    if (actions.hasAction(agentToggleId)) return;
    addAction({
      id: agentToggleId, title: message("Assistant"), category: message("View"), toolbar: { role: "toggle" },
      placements: [{ surface: "menubar.view", group: 5, order: 3 }],
    });
    suppliedAgentAction = true;
  }

  function enableAgent(available: boolean) {
    if (agentAvailable() === available) return;
    batch(() => {
      setAgentAvailable(available);
      if (available) ensureAgentAction();
      else if (suppliedAgentAction) removeAction(agentToggleId);
      if (layout === retained) detachLayout();
      if (hostLayout?.container(agentViewId) === agentViewId) {
        hostLayout.setContainerAvailable(agentViewId, available);
      }
      if (!available && suppliedAgentView) {
        suppliedAgentView = false;
        layout.removeContainer(agentViewId);
      } else if (layout.container(agentViewId) === agentViewId) {
        layout.setContainerAvailable(agentViewId, available);
      } else return;
      // Availability is local to this connection, not a user layout edit.
      layoutKey = undefined;
      bumpLayoutVersion((version) => version + 1);
    });
  }

  function addAction(
    definition: ActionDefinition,
    invoke?: ActionHandler,
    status?: ActionAvailability,
  ): void {
    const { id, placements } = definition;
    if (id !== agentToggleId) {
      // A host reveal can leave the saved selection unchanged. Request its live
      // dock here so a responsive drawer opens even without a new snapshot.
      const reveal = placements.some(({ surface }) => surface === "titlebar.layout");
      actions.registerAction(definition, "contributed", reveal ? (context) => {
        const area = viewArea(id);
        if (area) presentArea(area);
        invoke?.(context);
      } : invoke, status);
      return;
    }
    if (suppliedAgentAction) removeAction(agentToggleId);
    // Forward the resulting layout, not a second toggle on the native workbench.
    actions.registerAction(definition, "builtIn", toggleAgent, () => ({
      visible: agentAvailable(), enabled: !docksLocked(), checked: viewShowing(agentViewId),
    }));
  }

  function removeAction(id: string): boolean {
    if (id === agentToggleId) suppliedAgentAction = false;
    return actions.removeAction(id);
  }

  const workbenchAction = (
    id: string,
    title: string,
    invoke: ActionHandler,
    group: number,
    order: number,
    status?: ActionAvailability,
    toolbar?: ActionDefinition["toolbar"],
  ) =>
    actions.registerAction(
      {
        id: "workbench.action." + id,
        title,
        category: message("View"),
        toolbar,
        placements: [{ surface: "menubar.view", group, order }],
      },
      "builtIn",
      invoke,
      status,
    );

  workbenchAction(
    "showCommands",
    message("Command Palette"),
    (ctx) => quickInput.openQuickAccess(">", ctx),
    0,
    0,
    () => ({ enabled: !blocked() }),
  );
  workbenchAction(
    "toggleSidebarVisibility",
    message("Toggle Primary Side Bar"),
    () => toggleArea("PrimarySideBar"),
    1,
    0,
    () => areaToggleStatus("PrimarySideBar"),
    { role: "toggle" },
  );
  workbenchAction(
    "toggleAuxiliaryBar",
    message("Toggle Secondary Side Bar"),
    () => toggleArea("SecondarySideBar"),
    1,
    1,
    () => areaToggleStatus("SecondarySideBar"),
    { role: "toggle" },
  );
  workbenchAction(
    "togglePanel",
    message("Toggle Panel"),
    () => toggleArea("Panel"),
    1,
    2,
    () => areaToggleStatus("Panel"),
    { role: "toggle" },
  );
  function setActivityBarPosition(position: ActivityBarPosition) {
    if (docksLocked() || layout.activityBarPosition() === position) return;
    mutateLayout((current) => current.setActivityBarPosition(position));
  }

  workbenchAction(
    "toggleActivityBarVisibility",
    message("Toggle Activity Bar"),
    () => setActivityBarPosition(layout.activityBarPosition() === "Hidden" ? remembered : "Hidden"),
    1,
    3,
    () => ({ enabled: !docksLocked(), checked: readLayout().activityBarPosition() !== "Hidden" }),
    { role: "toggle" },
  );

  function panelChoice(checked: boolean, alignment = false) {
    const visible = !options.ownsDockLayout || (areaOpen("Panel") &&
      (!alignment || isHorizontalPanel(readLayout().panelPosition())));
    return { visible, enabled: visible && !blocked(), checked };
  }
  for (
    const [order, position] of (["Bottom", "Left", "Right", "Top"] as const).entries()
  ) {
    workbenchAction(
      "positionPanel" + position,
      movePanelTitles[position],
      () => mutateLayout((layout) => layout.setPanelPosition(position)),
      2,
      order,
      () => panelChoice(readLayout().panelPosition() === position),
      { role: "choice", group: "workbench.panel.position" },
    );
  }
  for (const [order, alignment] of PANEL_ALIGNMENTS.entries()) {
    registerLocalAction({
      id: "local.layout.align." + alignment,
      title: alignPanelTitles[alignment],
      category: message("View"),
      placements: options.ownsDockLayout ? [{ surface: "menubar.view", group: 2, order: order + 4 }] : [],
    }, () => mutateLayout((current) => current.setPanelAlignment(alignment)),
    () => panelChoice(readLayout().panelAlignment() === alignment, true));
  }
  const { splitEditorActions } = options;
  if (!splitEditorActions) {
    workbenchAction("splitEditorRight", message("Split Editor Right"), () => editors.splitEditorGroup("horizontal"), 3, 0);
    workbenchAction("splitEditorDown", message("Split Editor Down"), () => editors.splitEditorGroup("vertical"), 3, 1);
  }

  const viewFocus = new Map<string, (inside: boolean) => void>();
  function bindViewFocus(id: string, focus: (inside: boolean) => void) {
    viewFocus.set(id, focus);
    return () => {
      if (viewFocus.get(id) === focus) viewFocus.delete(id);
    };
  }

  function revealView(id: string, reopen = false) {
    if (docksLocked() || (reopen && blocked())) return false;
    const closed = !layout.viewAvailable(id);
    if (closed && !(reopen && layout.canReopenView(id))) return false;
    return mutateLayout((current) => {
      if (closed) current.setContainerAvailable(current.container(id), true);
      current.reveal(id);
      presentArea(current.area(id));
      return true;
    });
  }

  // A contributed title is interface text. One set while running names host content, such as a document.
  const hostTitles = new Set<string>();
  function setViewTitle(id: string, title: string): boolean {
    if (!layout.hasView(id) || layout.viewTitle(id) === title) return false;
    if (layout === retained) detachLayout();
    if (!layout.setViewTitle(id, title)) return false;
    if (hostLayout !== layout) hostLayout?.setViewTitle(id, title);
    hostTitles.add(id);
    bumpLayoutVersion((version) => version + 1);
    return true;
  }

  /** The view's title on screen. `viewTitle` stays in English. */
  function viewLabel(id: string): string {
    const title = readLayout().viewTitle(id);
    return hostTitles.has(id) ? title : t(title);
  }

  // A mount names its destination in pickers, but the pane it will reveal in the rail.
  function mountedView(id: string) {
    const current = readLayout();
    return current.isViewMount(id) ? current.viewToReveal(id) : undefined;
  }

  function containerTitle(id: string): string {
    const view = mountedView(id);
    return view ? readLayout().viewTitle(view) : readLayout().containerTitle(id);
  }

  function destinationLabel(id: string): string {
    const current = readLayout();
    const title = current.containerTitle(id);
    // A container created for one view borrows its ID and its title.
    return current.hasView(id) && title === current.viewTitle(id) ? viewLabel(id) : t(title);
  }

  /** The container's title on screen. `containerTitle` stays in English. */
  function containerLabel(id: string): string {
    const view = mountedView(id);
    return view ? viewLabel(view) : destinationLabel(id);
  }

  /** The tab's title on screen. Documents keep the name their host gave them. */
  function editorTabLabel(tab: EditorTabItem): string {
    const id = tab.viewId ?? tab.id;
    const current = readLayout();
    if (current.hasView(id) && current.viewTitle(id) === tab.title) return viewLabel(id);
    return tab.kind === "viewport3d" && !tab.viewId ? t(tab.title) : tab.title;
  }

  /** Focus the view itself, or the control `inside` it that the user goes on with. */
  function focusView(id: string, inside = false) {
    if (blocked() || !viewActive(id)) return;
    setFocusedView(id);
    viewFocus.get(id)?.(inside);
  }

  function viewTarget(context: ActionContext) {
    if (context.view !== undefined) return context.view;
    // The command palette owns keyboard focus while the user chooses an action.
    const id = focusedView();
    return viewActive(id) ? id : "";
  }

  function viewEnabled(id: string, assistantEnabled?: () => boolean) {
    return !docksLocked() && !readLayout().hostManaged(id) &&
      (id !== agentViewId || (assistantEnabled ?? actions.captureEnabled(agentToggleId))());
  }

  function canMoveView(id: string, container: string, anchorId?: string, after = false) {
    return !blocked() && viewEnabled(id) && readLayout().canPlaceView(id, container, anchorId, after);
  }

  function moveView(id: string, container: string, anchorId?: string, after = false) {
    if (blocked() || !viewEnabled(id)) return false;
    if (layout === hostLayout && !layout.canPlaceView(id, container, anchorId, after)) return false;
    const moved = mutateLayout((current) => {
      if (!current.placeView(id, container, anchorId, after)) return false;
      const area = current.area(id);
      if (current.selectedContainer(area) === container) presentArea(area);
      return true;
    });
    if (moved) focusView(id);
    return moved;
  }

  function canResetViewLocation(id: string) {
    return !blocked() && viewEnabled(id) && readLayout().canResetViewLocation(id);
  }

  function resetViewLocation(id: string) {
    if (!canResetViewLocation(id)) return false;
    mutateLayout((current) => {
      current.resetViewLocation(id);
      current.reveal(id);
      presentArea(current.area(id));
    });
    focusView(id);
    return true;
  }

  function canDockContainer(id: string, area: ViewArea) {
    return !blocked() && !zenMode() && readLayout().canDockContainer(id, area);
  }

  function dockContainer(id: string, area: ViewArea): boolean {
    if (!canDockContainer(id, area)) return false;
    const focused = focusedView();
    mutateLayout((current) => {
      current.moveContainer(id, area);
      current.setContainerAvailable(id, true);
      // Selection preserves collapsed sections. Reopen a member only if none
      // are open, respecting the provider's preferred view.
      if (!current.selectContainer(area, id)) current.revealContainer(id);
      presentArea(area);
    });
    if (focused && layout.container(focused) === id) focusView(focused);
    return true;
  }

  function canCloseContainer(id: string) {
    return !blocked() && !zenMode() && readLayout().canCloseContainer(id);
  }

  function closeContainer(id: string): boolean {
    if (!canCloseContainer(id)) return false;
    return mutateLayout((current) => {
      current.setContainerAvailable(id, false);
      if (focusedView() && !current.viewAvailable(focusedView())) setFocusedView("");
      return true;
    });
  }

  function canMoveContainer(id: string, area: ViewArea, anchorId?: string, after = false) {
    // An empty dock disables its visibility toggle, not placements into it.
    return !blocked() && !docksLocked() && readLayout().canPlaceContainer(id, area, anchorId, after);
  }

  function placeContainer(id: string, area: ViewArea, anchorId = "", after = false, reveal?: string) {
    if (blocked() || docksLocked() ||
      (layout === hostLayout && !layout.canPlaceContainer(id, area, anchorId, after))) return false;
    return mutateLayout((current) => {
      if (!current.placeContainer(id, area, anchorId, after)) return false;
      if (reveal) current.reveal(reveal);
      if (current.selectedContainer(area) === id) presentArea(area);
      return true;
    });
  }

  function canResetContainerLocation(id: string) {
    return !blocked() && !docksLocked() && readLayout().canResetContainerLocation(id);
  }

  function resetContainerLocation(id: string) {
    if (!canResetContainerLocation(id)) return false;
    return mutateLayout((current) => {
      if (!current.resetContainerLocation(id)) return false;
      const area = current.containerArea(id)!;
      if (current.selectContainer(area, id)) presentArea(area);
      return true;
    });
  }

  function setContainerStacked(id: string, stacked: boolean, preferredViewId?: string) {
    const area = layout.containerArea(id);
    if (!area || !canMoveContainer(id, area) || layout.stacked(id) === stacked) return false;
    const focused = focusedView();
    const preferred = preferredViewId ?? (layout.container(focused) === id && viewActive(focused) ? focused : "");
    if (preferred && (!layout.open(preferred) || layout.container(preferred) !== id)) return false;
    mutateLayout((current) => {
      current.setStacked(id, stacked);
      if (preferred) current.prefer(preferred);
    });
    if (preferred) focusView(preferred);
    return true;
  }

  function resizeStackPair(first: string, second: string, fraction: number) {
    if (blocked() || !Number.isFinite(fraction) || !viewShowing(first) || !viewShowing(second) ||
      layout.hostManaged(first) || layout.hostManaged(second) ||
      !layout.stacked(layout.container(first))) return false;
    const left = layout.stackWeight(first);
    const right = layout.stackWeight(second);
    if (fraction === left / (left + right)) return false;
    return mutateLayout((current) =>
      current.resizeStackPair(first, second, fraction) &&
      (current.stackWeight(first) !== left || current.stackWeight(second) !== right)
    );
  }

  const viewPickers = createViewPickers(readLayout, activityDestinations, collections, viewLabel, destinationLabel);
  function pickView(title: string, accept: (id: string) => void, include?: (id: string) => boolean) {
    if (blocked()) return false;
    // Open View can follow an existing view across edits. Placement commands
    // must not reinterpret a row after another layout has taken its place.
    const source = hostLayout ?? layout;
    const version = layoutVersion();
    const assistantEnabled = actions.captureEnabled(agentToggleId);
    const eligible = (id: string) => viewEnabled(id, assistantEnabled) && (!include || include(id));
    const items = viewPickers.items((area) => areaToggleStatus(area).enabled, eligible);
    if (!items.length && include) return false;
    quickInput.showQuickPick({
      get title() { return t(title); },
      get placeholder() { return t("Search views"); },
      presentation: "Search", items,
      get empty() { return items.length ? t("No matching views") : t("No views available"); },
      onAccept(id) {
        if (blocked() || source !== (hostLayout ?? layout) || (include && version !== layoutVersion()) ||
          !layout.viewAvailable(id) || !eligible(id)) return;
        const area = layout.area(id);
        if (area === "Editor" || area === "Floating" || !areaToggleStatus(area).enabled) return;
        accept(id);
      },
    });
    return true;
  }

  function canShowMoveView(id: string) {
    return !blocked() && viewEnabled(id) && viewPickers.canMove(id);
  }

  function showMoveView(id?: string): boolean {
    if (id === undefined) return pickView(message("Move View"), showMoveView, viewPickers.canMove);
    if (blocked() || !viewEnabled(id)) return false;
    const version = layoutVersion();
    const assistantEnabled = actions.captureEnabled(agentToggleId);
    const prompt = viewPickers.movePrompt(id, (move) => {
      if (version !== layoutVersion() || !viewEnabled(id, assistantEnabled)) return;
      if ("area" in move) {
        if (placeContainer(layout.container(id), move.area, "", false, id)) focusView(id);
      } else moveView(id, move.container, move.anchorId, move.after);
    });
    if (!prompt) return false;
    quickInput.showQuickPick(prompt);
    return true;
  }

  workbenchAction("resetLayout", message("Reset Layout"), resetLayout, 4, 0);

  const editors = createEditorController({
    signal,
    initialPrimaryViewport: options.initialPrimaryViewport,
    onSplitEditor: splitEditorActions ? (direction) => actions.api.invokeAction(splitEditorActions[direction]) : undefined,
    documentModified,
    viewKinds,
    preferences,
    showQuickPick: quickInput.showQuickPick,
    showQuickOpen: () => quickInput.openQuickAccess(),
    editorTabLabel,
    registerLocalAction,
    blocked,
  });
  editors.onEditorFocus(() => setFocusedView(""));

  function activeDocumentCaption() {
    const group = editors.activeEditorGroup();
    const tab = group.tabs.find((item) => item.id === group.activeTabId);
    if (!tab?.viewId) return;
    let title: string;
    let modified = editors.editorTabModified(tab);
    // Host tabs carry their own document names. A fixed canvas instead gets its
    // document from the bound viewport, not from the static view contribution.
    if (!tab.retained && tab.kind === "viewport2d") {
      const bindings = viewBindings();
      const target = Object.hasOwn(bindings, tab.viewId) ? bindings[tab.viewId] : tab.viewId;
      const states = viewport2d();
      const state = Object.hasOwn(states, target) ? states[target] : undefined;
      if (!state || state.emptyMessage) return;
      title = state.layers.find((layer) => layer.kind === "pyramid")?.label || stripIcons(tab.title);
      if (title === target) return;
      modified ||= !!state.modified;
    } else {
      title = stripIcons(tab.title);
    }
    if (!title || title === tab.id || title === tab.viewId) return;
    if (title === stripIcons(tab.title)) title = stripIcons(editorTabLabel(tab));
    return modified ? `• ${title}` : title;
  }

  function windowTitle(initialTitle: string, live: boolean) {
    const product = productTitle() || (!live && stripIcons(titleBar().title)) || initialTitle;
    const caption = documentTitle() ?? (live ? activeDocumentCaption() : undefined);
    return caption && product && caption !== product ? `${caption} — ${product}` : caption || product;
  }

  registerLocalAction({
    id: "local.openView", title: message("Open View..."), category: message("View"),
    placements: [{ surface: "menubar.view", group: 0, order: 2 }],
  }, () => pickView(message("Open View"), (id) => {
    if (revealView(id)) focusView(id);
  }), () => ({ enabled: !blocked() }));
  registerLocalAction({
    id: "local.moveView", title: message("Move View..."), category: message("View"),
    placements: [{ surface: "menubar.view", group: 0, order: 3 }],
  }, () => showMoveView(), () => ({ enabled: !blocked() && readLayout().availableViews().some(canShowMoveView) }));
  registerLocalAction({
    id: "local.moveFocusedView", title: message("Move Focused View..."), category: message("View"), placements: [],
  }, (ctx) => showMoveView(viewTarget(ctx)), (ctx) => ({ enabled: canShowMoveView(viewTarget(ctx)) }));
  registerLocalAction({
    id: "local.resetViewLocation", title: message("Reset Location"), category: message("View"),
    keywords: message("Reset View Location"), placements: [],
  }, (ctx) => {
    const id = viewTarget(ctx);
    if (id) resetViewLocation(id);
    else pickView(message("Reset Location"), resetViewLocation, canResetViewLocation);
  }, (ctx) => {
    const id = viewTarget(ctx);
    return { enabled: id ? canResetViewLocation(id) : !blocked() && readLayout().availableViews().some(canResetViewLocation) };
  });
  for (const [index, { prefix, title, shortcut }] of quickPickModes.entries()) {
    registerLocalAction({
      id: quickPickActions[prefix], title, shortcut, category: message("View"),
      placements: [{ surface: "menubar.view", group: 0, order: index + 2 }],
    }, (ctx) => quickInput.openQuickAccess(prefix, ctx), () => quickInput.quickPickStatus(prefix));
  }
  return {
    ...editors,
    splitEditorActions,
    activityActions: options.activityActions,
    preferences,
    layoutVersion,
    viewLayout: () => readLayout().clone(),
    panelPosition: () => readLayout().panelPosition(),
    setPanelPosition: (position: PanelPosition) =>
      mutateLayout((layout) => layout.setPanelPosition(position)),
    panelAlignment: () => readLayout().panelAlignment(),
    setPanelAlignment: (alignment: PanelAlignment) =>
      mutateLayout((layout) => layout.setPanelAlignment(alignment)),
    activityBarPosition: () => readLayout().activityBarPosition(),
    setActivityBarPosition,
    activityBarLabels: options.activityBarLabels ?? false,
    sideBarPosition: () => readLayout().sideBarPosition(),
    setSideBarPosition: (position: SideBarPosition) =>
      mutateLayout((layout) => layout.setSideBarPosition(position)),
    primarySideBarCollapsed: () => areaCollapsed("PrimarySideBar"),
    secondarySideBarCollapsed: () => areaCollapsed("SecondarySideBar"),
    panelCollapsed: () => areaCollapsed("Panel"),
    primarySideBarWidthPx: (availableWidth?: number) =>
      sideBarWidth("PrimarySideBar", availableWidth),
    secondarySideBarWidthPx: (availableWidth?: number) =>
      sideBarWidth("SecondarySideBar", availableWidth),
    panelExtent: () => readLayout().extent("Panel"),
    selectedContainer: (area: ViewArea) => readLayout().selectedContainer(area),
    areaToggleContainer: (area: DockArea) => readLayout().areaToggleContainer(area),
    containersInArea: (area: ViewArea, populatedOnly = false) =>
      readLayout().containers(area, populatedOnly),
    containerArea: (id: string) => readLayout().containerArea(id),
    containerAvailable: (id: string) => readLayout().containerAvailable(id),
    registeredContainers: () => readLayout().registeredContainers(),
    hasViews: (area: ViewArea) => readLayout().hasViews(area),
    containerTitle,
    containerLabel,
    canCloseContainer,
    closeContainer,
    canDockContainer,
    dockContainer,
    canMoveContainer,
    moveContainer: (id: string, area: ViewArea, anchorId?: string, after = false) =>
      placeContainer(id, area, anchorId, after),
    canResetContainerLocation,
    resetContainerLocation,
    hasView: (id: string) => readLayout().hasView(id),
    hostManaged: (id: string) => readLayout().hostManaged(id),
    viewArea,
    viewShowing,
    viewContainer: (id: string) => readLayout().container(id),
    viewDestinations: (id: string) => readLayout().viewDestinations(id),
    viewHomeIn: (id: string, area: ViewArea) => readLayout().homeIn(id, area),
    canMoveView,
    moveView,
    canResetViewLocation,
    resetViewLocation,
    canShowMoveView,
    showMoveView,
    viewsInContainer: (id: string, openOnly = false) => readLayout().views(id, openOnly),
    preferredView: (container: string) => readLayout().preferredView(container),
    viewTitle: (id: string) => readLayout().viewTitle(id),
    viewLabel,
    editorTabLabel,
    setViewTitle,
    viewCollapsed: (id: string) => readLayout().viewCollapsed(id),
    setViewCollapsed: (id: string, collapsed: boolean) => {
      if (blocked() || docksLocked() || !layout.viewAvailable(id) ||
        layout.hostManaged(id) || layout.viewCollapsed(id) === collapsed) return;
      mutateLayout((layout) => layout.setViewCollapsed(id, collapsed));
    },
    containerStacked: (id: string) => readLayout().stacked(id),
    setContainerStacked,
    stackWeight: (id: string) => readLayout().stackWeight(id),
    resizeStackPair,
    revealView,
    bindViewFocus,
    focusView,
    focusedView,
    setFocusedView,
    selectContainer: (area: ViewArea, id: string) =>
      !docksLocked() && mutateLayout((layout) => {
        if (!layout.selectContainer(area, id)) return false;
        presentArea(area);
        return true;
      }),
    revealContainer,
    setAreaControls,
    zenMode,
    setZenMode,
    zenSnapshot,
    areaOpen,
    areaToggleStatus,
    toggleArea,
    setAreaCollapsed,
    resizeSideBar,
    resizePanel,
    setPanelMaximized,
    layoutStateKey,
    snapshotLayoutState,
    restoreLayoutState,
    serializeLayout: () => readLayout().serialize(),
    restoreLayout: (snapshot: string) =>
      mutateLayout((layout) => layout.restore(snapshot)),
    configureLayout,
    replaceLayout,
    onLayoutChange,
    agentAvailable,
    enableAgent,
    titleBar,
    setTitleBar,
    setProductTitle: (title: string) => setProductTitle(stripIcons(title).trim()),
    windowTitle,
    documentTitle,
    documentModified,
    titleBarHeightDp,
    setTitleBarHeightDp,
    statusBarHeightDp,
    setStatusBarHeightDp,
    menuControls,
    setMenuControls,
    insetSidebars,
    setInsetSidebars,
    quickOpenCollection,
    setQuickOpenCollection,
    editorToolbar,
    setEditorToolbar,
    statusBarItems,
    setStatusBarItems,
    activityDestinations,
    setActivityDestinations,
    activityContainerIds: () => readLayout().containers("PrimarySideBar", true),
    activityIcon: (id: string) => {
      const icon = activityDestinations().find((item) => item.id === id)?.icon;
      return icon && isValidIconName(icon) ? icon : "view_sidebar";
    },
    collections,
    setCollections,
    viewKinds,
    setViewKinds,
    viewBindings,
    setViewBindings,
    toolbarTools,
    setToolbarTools,
    viewInteractions,
    setViewInteractions,
    tables,
    setTables,
    jobs,
    setJobs,
    dialog,
    setDialog: setSessionDialog,
    viewport2d,
    setViewport2d,
    viewport2dInvalidations,
    readViewport2dInvalidations,
    consumeViewport2dInvalidations,
    recordViewport2dInvalidation,
    setViewport2dInvalidations,
    propertyPanels,
    setPropertyPanels,
    logs,
    setLogs,
    ...quickInput,
    ...actions.api,
    // Programmatic split requests share the contributed command's status and handler,
    // without registering a second shortcut or command palette item.
    invokeAction: splitEditorActions
      ? (id: string, ctx?: ActionContext, trigger?: ActionTrigger) => actions.api.invokeAction(
        id === "workbench.action.splitEditorRight" ? splitEditorActions.right
          : id === "workbench.action.splitEditorDown" ? splitEditorActions.down : id,
        ctx,
        trigger,
      )
      : actions.api.invokeAction,
    addAction,
    removeAction,
  };
}
