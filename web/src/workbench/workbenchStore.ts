import { createSignal } from "solid-js";
import type {
  DialogState,
  JobsSnapshot,
  TableSnapshot,
  PendingViewport2DInvalidation,
  Viewport2DState,
  WorkbenchViewInteractions,
} from "./types.ts";
import {
  activateEditorTab,
  closeEditorTab,
  createInitialEditorGroups,
  listEditorGroups,
  openEditorTab,
  resizeEditorSplit,
  setActiveEditorGroup,
  setGroupBreadcrumbs,
  setPrimaryViewportEnabled,
  splitEditorGroup,
  updateEditorTab,
} from "./editorGroups.ts";
import {
  filterQuickPickItems,
  initialQuickPickSelection,
  moveQuickPickSelection,
} from "./quickPickModel.ts";
import type {
  ActionContext,
  ActionDefinition,
  ActionPresentation,
  ActionStatus,
  ActivityBarPosition,
  ActivityDestination,
  BreadcrumbItem,
  CollectionSnapshot,
  ContainerContribution,
  EditorTabItem,
  PanelAlignment,
  PanelPosition,
  PropertyField,
  QuickPickMatchedItem,
  QuickPickPrompt,
  SideBarPosition,
  SplitOrientation,
  StatusBarItem,
  TitleBarConfig,
  ViewArea,
  ViewContribution,
} from "./types.ts";
import { ViewLayout } from "./viewLayout.ts";
import { parseWhenClause } from "./whenClause.ts";

type SideBarArea = "PrimarySideBar" | "SecondarySideBar";
type LayoutListener = (snapshot: string) => void;
type ActionListener = (id: string, ctx: ActionContext) => void;
type ActionHandler = (ctx: ActionContext) => void;
type ActionAvailability = (ctx: ActionContext) => Partial<ActionStatus>;
type Predicate = NonNullable<ReturnType<typeof parseWhenClause>>;

interface ActionBinding {
  definition: ActionDefinition;
  invoke?: ActionHandler;
  status?: ActionAvailability;
  when: Predicate;
  enablement: Predicate;
}

export interface WorkbenchStoreOptions {
  onLayoutChange?: LayoutListener;
  onActionInvoke?: ActionListener;
}

export interface WorkbenchLayoutContributions {
  views: readonly ViewContribution[];
  containers?: readonly ContainerContribution[];
}

export interface WorkbenchQuickPick {
  prompt: QuickPickPrompt;
  query: string;
  results: QuickPickMatchedItem[];
  selectedIndex: number | null;
}

const DEFAULT_LAYOUT_WIDTH = 1000;

export type WorkbenchStore = ReturnType<typeof createWorkbenchStore>;

export function createWorkbenchStore(
  options: WorkbenchStoreOptions = {},
  primitives: { createSignal: typeof createSignal } = { createSignal },
) {
  const signal = primitives.createSignal;
  const [viewInteractions, setViewInteractions] = signal<WorkbenchViewInteractions>();
  const [viewKinds, setViewKinds] = signal<Record<string, string>>({});
  const [tables, setTables] = signal<Record<string, TableSnapshot>>({});
  const [jobs, setJobs] = signal<Record<string, JobsSnapshot>>({});
  const [dialog, setDialog] = signal<DialogState | null>(null);
  const [viewport2d, setViewport2d] = signal<Record<string, Viewport2DState>>({});
  const [viewport2dInvalidations, setViewport2dInvalidations] = signal<
    Record<string, Record<string, PendingViewport2DInvalidation>>
  >({});
  function consumeViewport2dInvalidations(viewId: string) {
    let consumed: Record<string, PendingViewport2DInvalidation> = {};
    setViewport2dInvalidations((pending) => {
      if (!Object.hasOwn(pending, viewId)) return pending;
      consumed = pending[viewId];
      const next = { ...pending };
      delete next[viewId];
      return next;
    });
    return consumed;
  }
  let layout = new ViewLayout();
  const [layoutVersion, bumpLayoutVersion] = signal(0);
  const [actionsVersion, bumpActionsVersion] = signal(0);
  const [titleBar, setTitleBar] = signal<TitleBarConfig>({
    visible: true,
    appIcon: "$(view_in_ar)",
    title: "",
    commandCenter: true,
    layoutControls: true,
    menus: [{ id: "view", title: "View", surface: "menubar.view" }],
  });
  const [groups, setGroups] = signal(createInitialEditorGroups());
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
  const [contextKeys, setContextKeys] = signal<
    Readonly<Record<string, unknown>>
  >({});
  const [quickPick, setQuickPick] = signal<WorkbenchQuickPick | null>(null);
  const sideBarWidths: Record<SideBarArea, number> = {
    PrimarySideBar: DEFAULT_LAYOUT_WIDTH,
    SecondarySideBar: DEFAULT_LAYOUT_WIDTH,
  };

  const actions = new Map<string, ActionBinding>();
  const layoutListeners = new Set<LayoutListener>();
  const actionListeners = new Set<ActionListener>();
  if (options.onLayoutChange) layoutListeners.add(options.onLayoutChange);
  if (options.onActionInvoke) actionListeners.add(options.onActionInvoke);

  function subscribe<T>(listeners: Set<T>, listener: T): () => void {
    listeners.add(listener);
    return () => listeners.delete(listener);
  }

  function readLayout() {
    layoutVersion();
    return layout;
  }

  function publishLayout(): void {
    bumpLayoutVersion((version) => version + 1);
    if (!layoutListeners.size) return;
    const snapshot = layout.serialize();
    for (const listener of [...layoutListeners]) listener(snapshot);
  }

  function mutateLayout<Result>(
    change: (layout: ViewLayout) => Result,
  ): Result {
    const result = change(layout);
    if (result !== false) publishLayout();
    return result;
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
      layout = next.clone();
    } else {
      const snapshot = layout.serialize();
      const next = "views" in configuration
        ? new ViewLayout(configuration.views, configuration.containers)
        : new ViewLayout(configuration, containers);
      if (!next.restore(snapshot)) {
        throw new Error("Could not preserve the workbench layout");
      }
      layout = next;
    }
    publishLayout();
  }

  function areaCollapsed(area: ViewArea): boolean {
    return readLayout().collapsed(area);
  }

  function setAreaCollapsed(area: ViewArea, collapsed: boolean): void {
    if (area === "Editor" || area === "Floating") return;
    mutateLayout((layout) => layout.setCollapsed(area, collapsed));
  }

  function toggleArea(area: ViewArea): void {
    setAreaCollapsed(area, !layout.collapsed(area));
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

  function showQuickPick(prompt: QuickPickPrompt): void {
    const results = filterQuickPickItems("", prompt.items, prompt.presentation);
    setQuickPick({
      prompt,
      query: "",
      results,
      selectedIndex: initialQuickPickSelection(results),
    });
  }

  function setQuickPickQuery(query: string): void {
    const current = quickPick();
    if (!current || current.query === query) return;
    const results = filterQuickPickItems(
      query,
      current.prompt.items,
      current.prompt.presentation,
    );
    setQuickPick({
      ...current,
      query,
      results,
      selectedIndex: initialQuickPickSelection(results),
    });
  }

  function navigateQuickPick(direction: 1 | -1): void {
    const current = quickPick();
    if (!current) return;
    const selectedIndex = moveQuickPickSelection(
      current.selectedIndex,
      direction,
      current.results,
    );
    setQuickPick({ ...current, selectedIndex });
  }

  function acceptQuickPick(index = quickPick()?.selectedIndex): boolean {
    const current = quickPick();
    const result = current?.results.find((result) => result.index === index);
    if (!current || !result || result.item.enabled === false) return false;
    setQuickPick(null);
    current.prompt.onAccept(result.item.id);
    return true;
  }

  function dismissQuickPick(): void {
    const current = quickPick();
    if (!current) return;
    setQuickPick(null);
    current.prompt.onDismiss?.();
  }

  function addAction(
    definition: ActionDefinition,
    invoke?: ActionHandler,
    status?: ActionAvailability,
  ): void {
    const { id, title, placements } = definition;
    if (!id || !title || actions.has(id)) {
      throw new Error("Invalid or duplicate action: " + id);
    }
    const surfaces = placements.map(({ surface }) => surface);
    if (surfaces.includes("") || new Set(surfaces).size !== surfaces.length) {
      throw new Error("Empty or duplicate action placement: " + id);
    }
    const when = parseWhenClause(definition.when ?? "");
    const enablement = parseWhenClause(definition.enablement ?? "");
    if (!when || !enablement) {
      throw new Error("Invalid action context expression: " + id);
    }
    actions.set(id, {
      definition: structuredClone(definition),
      invoke,
      status,
      when,
      enablement,
    });
    bumpActionsVersion((version) => version + 1);
  }

  function removeAction(id: string): boolean {
    if (!actions.delete(id)) return false;
    bumpActionsVersion((version) => version + 1);
    return true;
  }

  function describe(
    binding: ActionBinding,
    ctx: ActionContext,
    group = 0,
  ): ActionPresentation {
    const keys = contextKeys();
    const custom = binding.status?.(ctx);
    const visible = (custom?.visible ?? true) && binding.when(keys);
    const enabled = visible && (custom?.enabled ?? true) &&
      binding.enablement(keys);
    return {
      definition: structuredClone(binding.definition),
      status: {
        visible,
        enabled,
        checked: custom?.checked ?? false,
        disabledReason: custom?.disabledReason,
      },
      group,
    };
  }

  function describeAction(
    id: string,
    ctx: ActionContext = {},
  ): ActionPresentation | undefined {
    actionsVersion();
    const binding = actions.get(id);
    return binding && describe(binding, ctx);
  }

  function allActions(ctx: ActionContext = {}): ActionPresentation[] {
    actionsVersion();
    return [...actions.values()].map((binding) => describe(binding, ctx))
      .filter(({ status }) => status.visible);
  }

  function actionsAt(
    surface: string,
    ctx: ActionContext = {},
  ): ActionPresentation[] {
    actionsVersion();
    const placed = [...actions.values()].flatMap((binding) => {
      const placement = binding.definition.placements.find((placement) =>
        placement.surface === surface
      );
      return placement ? [{ binding, ...placement }] : [];
    });
    placed.sort((a, b) =>
      a.group - b.group || a.order - b.order || (
        a.binding.definition.id < b.binding.definition.id ? -1 : 1
      )
    );
    return placed.map(({ binding, group }) => describe(binding, ctx, group))
      .filter(({ status }) => status.visible);
  }

  function invokeAction(id: string, ctx: ActionContext = {}): boolean {
    const binding = actions.get(id);
    if (!binding) return false;
    const { visible, enabled } = describe(binding, ctx).status;
    if (!visible || !enabled || actions.get(id) !== binding) return false;
    binding.invoke?.(ctx);
    for (const listener of [...actionListeners]) listener(id, ctx);
    return true;
  }

  function split(
    orientation: SplitOrientation,
    groupId = groups().activeGroupId,
    moveTabId?: string,
  ): void {
    setGroups((state) =>
      splitEditorGroup(state, groupId, orientation, moveTabId)
    );
  }

  function showCommands(ctx: ActionContext): void {
    showQuickPick({
      placeholder: "Type a command",
      empty: "No matching commands",
      presentation: "Search",
      items: allActions(ctx).map(({ definition, status }) => ({
        id: definition.id,
        title: definition.title,
        category: definition.category,
        shortcut: definition.shortcut,
        keywords: definition.keywords,
        enabled: status.enabled,
        disabledReason: status.disabledReason,
        checked: status.checked,
      })),
      onAccept: (id) => invokeAction(id, ctx),
    });
  }

  const workbenchAction = (
    id: string,
    title: string,
    invoke: ActionHandler,
    group: number,
    order: number,
    status?: ActionAvailability,
  ) =>
    addAction(
      {
        id: "workbench.action." + id,
        title,
        category: "View",
        placements: [{ surface: "menubar.view", group, order }],
      },
      invoke,
      status,
    );

  workbenchAction("showCommands", "Command Palette", showCommands, 0, 0);
  workbenchAction(
    "toggleSidebarVisibility",
    "Toggle Primary Side Bar",
    () => toggleArea("PrimarySideBar"),
    1,
    0,
    () => ({ checked: !areaCollapsed("PrimarySideBar") }),
  );
  workbenchAction(
    "toggleAuxiliaryBar",
    "Toggle Secondary Side Bar",
    () => toggleArea("SecondarySideBar"),
    1,
    1,
    () => ({ checked: !areaCollapsed("SecondarySideBar") }),
  );
  workbenchAction(
    "togglePanel",
    "Toggle Panel",
    () => toggleArea("Panel"),
    1,
    2,
    () => ({ checked: !areaCollapsed("Panel") }),
  );
  workbenchAction(
    "toggleActivityBarVisibility",
    "Toggle Activity Bar",
    () =>
      mutateLayout((layout) =>
        layout.setActivityBarPosition(
          layout.activityBarPosition() === "Hidden" ? "Side" : "Hidden",
        )
      ),
    1,
    3,
    () => ({ checked: readLayout().activityBarPosition() !== "Hidden" }),
  );
  for (
    const [order, position] of (["Bottom", "Left", "Right"] as const).entries()
  ) {
    workbenchAction(
      "positionPanel" + position,
      "Move Panel " + position,
      () => mutateLayout((layout) => layout.setPanelPosition(position)),
      2,
      order,
      () => ({ checked: readLayout().panelPosition() === position }),
    );
  }
  workbenchAction(
    "splitEditorRight",
    "Split Editor Right",
    () => split("horizontal"),
    3,
    0,
  );
  workbenchAction(
    "splitEditorDown",
    "Split Editor Down",
    () => split("vertical"),
    3,
    1,
  );
  workbenchAction(
    "resetLayout",
    "Reset Layout",
    () => mutateLayout((layout) => layout.reset()),
    4,
    0,
  );

  const builtInActions = new Map(actions);
  return {
    layoutVersion,
    viewLayout: () => readLayout().clone(),
    panelPosition: () => readLayout().panelPosition(),
    setPanelPosition: (position: PanelPosition) =>
      mutateLayout((layout) => layout.setPanelPosition(position)),
    panelAlignment: () => readLayout().panelAlignment(),
    setPanelAlignment: (alignment: PanelAlignment) =>
      mutateLayout((layout) => layout.setPanelAlignment(alignment)),
    activityBarPosition: () => readLayout().activityBarPosition(),
    setActivityBarPosition: (position: ActivityBarPosition) =>
      mutateLayout((layout) => layout.setActivityBarPosition(position)),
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
    containersInArea: (area: ViewArea) => readLayout().containers(area),
    viewsInContainer: (id: string) => readLayout().views(id),
    viewCollapsed: (id: string) => readLayout().viewCollapsed(id),
    setViewCollapsed: (id: string, collapsed: boolean) =>
      mutateLayout((layout) => layout.setViewCollapsed(id, collapsed)),
    containerStacked: (id: string) => readLayout().stacked(id),
    revealView: (id: string) =>
      mutateLayout((layout) => {
        if (!layout.viewAvailable(id)) return false;
        layout.reveal(id);
        return true;
      }),
    selectContainer: (area: ViewArea, id: string) =>
      mutateLayout((layout) => layout.selectContainer(area, id)),
    revealContainer: (area: ViewArea, id: string) =>
      mutateLayout((layout) =>
        layout.containerArea(id) === area && !!layout.revealContainer(id)
      ),
    toggleArea,
    setAreaCollapsed,
    resizeSideBar,
    resizePanel,
    setPanelMaximized: (maximized: boolean) =>
      mutateLayout((layout) =>
        layout.setExtent("Panel", { ...layout.extent("Panel"), maximized })
      ),
    serializeLayout: () => readLayout().serialize(),
    restoreLayout: (snapshot: string) =>
      mutateLayout((layout) => layout.restore(snapshot)),
    configureLayout,
    replaceLayout: (next: ViewLayout) => {
      layout = next.clone();
      publishLayout();
    },
    onLayoutChange: (listener: LayoutListener) =>
      subscribe(layoutListeners, listener),
    titleBar,
    setTitleBar,
    editorGroups: () => groups().root,
    activeEditorGroupId: () => groups().activeGroupId,
    openEditorTab: (tab: EditorTabItem, groupId?: string) =>
      setGroups((state) => openEditorTab(state, tab, groupId)),
    updateEditorTab: (groupId: string, tab: EditorTabItem) =>
      setGroups((state) => updateEditorTab(state, groupId, tab)),
    closeEditorTab: (groupId: string, tabId: string) =>
      setGroups((state) => closeEditorTab(state, groupId, tabId)),
    primaryViewportEnabled: () => listEditorGroups(groups()).some((group) =>
      group.tabs.some((tab) => tab.id === "viewer3d")
    ),
    setPrimaryViewportEnabled: (enabled: boolean) =>
      setGroups((state) => setPrimaryViewportEnabled(state, enabled)),
    activateEditorTab: (groupId: string, tabId: string) =>
      setGroups((state) => activateEditorTab(state, groupId, tabId)),
    splitEditorGroup: split,
    resizeEditorSplit: (id: string, ratio: number) =>
      setGroups((state) => resizeEditorSplit(state, id, ratio)),
    setActiveEditorGroup: (id: string) =>
      setGroups((state) => setActiveEditorGroup(state, id)),
    setGroupBreadcrumbs: (id: string, items: readonly BreadcrumbItem[]) =>
      setGroups((state) => setGroupBreadcrumbs(state, id, items)),
    statusBarItems,
    setStatusBarItems,
    activityDestinations,
    setActivityDestinations,
    collections,
    setCollections,
    viewKinds,
    setViewKinds,
    viewInteractions,
    setViewInteractions,
    tables,
    setTables,
    jobs,
    setJobs,
    dialog,
    setDialog,
    viewport2d,
    setViewport2d,
    viewport2dInvalidations,
    consumeViewport2dInvalidations,
    setViewport2dInvalidations,
    propertyPanels,
    setPropertyPanels,
    logs,
    setLogs,
    contextKeys,
    setContextKeys,
    setContextKey: (key: string, value: unknown) =>
      setContextKeys((keys) => ({ ...keys, [key]: value })),
    quickPick,
    showQuickPick,
    setQuickPickQuery,
    navigateQuickPick,
    acceptQuickPick,
    dismissQuickPick,
    actionsVersion,
    addAction,
    removeAction,
    actionsAt,
    allActions,
    describeAction,
    invokeAction,
    isBuiltInAction: (id: string) =>
      builtInActions.has(id) &&
      builtInActions.get(id) === actions.get(id),
    onActionInvoke: (listener: ActionListener) =>
      subscribe(actionListeners, listener),
  };
}
