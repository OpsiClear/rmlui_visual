import { batch, createSignal } from "solid-js";
import { isValidIconName, stripIcons } from "../icons/iconNames.ts";
import { createEditorController } from "./editorController.ts";
import { message } from "./locale.ts";
import { createQuickInput } from "./quickPickProviders.ts";
import { createLayoutSlice } from "./store/layoutSlice.ts";
import {
  agentViewId,
  type DockArea,
  type EditorController,
  type WorkbenchLayoutContributions,
  type WorkbenchQuickPick,
  type WorkbenchSnapshot,
  type WorkbenchStoreOptions,
} from "./store/storeTypes.ts";
import { createViewOperations } from "./store/viewOperations.ts";
import { createViewport2dState } from "./store/viewport2dState.ts";
import { createWorkbenchActionBindings } from "./store/workbenchActionBindings.ts";
import type {
  ActionContext,
  ActionTrigger,
  ActivityDestination,
  CollectionSnapshot,
  DialogState,
  JobsSnapshot,
  PanelAlignment,
  PanelPosition,
  PropertyField,
  QuickPickPrompt,
  SideBarPosition,
  StatusBarItem,
  TableSnapshot,
  TitleBarConfig,
  ViewArea,
  WorkbenchViewInteractions,
} from "./types.ts";
import { createWorkbenchActions } from "./workbenchActions.ts";
import { createWorkbenchPreferences } from "./workbenchPreferences.ts";

export {
  agentViewId,
  type WorkbenchLayoutContributions,
  type WorkbenchQuickPick,
  type WorkbenchSnapshot,
  type WorkbenchStoreOptions,
};

export type WorkbenchStore = ReturnType<typeof createWorkbenchStore>;

export function createWorkbenchStore(
  options: WorkbenchStoreOptions = {},
  primitives: { createSignal: typeof createSignal } = { createSignal },
) {
  const signal = primitives.createSignal;
  const [viewInteractions, setViewInteractions] = signal<
    WorkbenchViewInteractions
  >();
  const [viewKinds, setViewKinds] = signal<Record<string, string>>({});
  const [viewBindings, setViewBindings] = signal<Record<string, string>>({});
  const [toolbarTools, setToolbarTools] = signal<
    Readonly<Record<string, readonly string[]>>
  >(Object.create(null));
  const [tables, setTables] = signal<Record<string, TableSnapshot>>({});
  const [jobs, setJobs] = signal<Record<string, JobsSnapshot>>({});
  const [dialog, setDialog] = signal<DialogState | null>(null);
  const viewport2dState = createViewport2dState(signal);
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

  const blocked = () => !!dialog()?.open;
  const editorRef: { current?: EditorController } = {};
  const getEditors = () => editorRef.current!;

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
  const documentModified = () =>
    actions.remoteContextKeys()["workbench.documentModified"] === true;

  const quickInput = createQuickInput({
    signal,
    blocked,
    editors: (): QuickPickPrompt => getEditors().editorPrompt(),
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

  const layoutSlice = createLayoutSlice(signal, options, {
    blocked,
    onContextChanged: () => actions.contextChanged(),
    onRefocusView: (id) => viewOps.focusView(id),
    clearHostTitles: () => viewOps.clearHostTitles(),
    onReplaceLayout: (layout) => actionBindings.onReplaceLayout(layout),
    onResetEditors: () => getEditors().resetEditorLayout(),
  });
  const { readLayout, rawLayout, mutateLayout, presentArea, docksLocked } =
    layoutSlice;

  const viewOps = createViewOperations({
    layoutSlice,
    blocked,
    captureEnabled: actions.captureEnabled,
    quickInput,
    editors: getEditors,
    activityDestinations,
    collections,
  });

  const actionBindings = createWorkbenchActionBindings({
    signal,
    options,
    actions,
    quickInput,
    blocked,
    layoutSlice,
    viewOps,
    editors: getEditors,
  });
  actionBindings.registerCoreActions();

  const { splitEditorActions } = options;
  const editors = createEditorController({
    signal,
    initialPrimaryViewport: options.initialPrimaryViewport,
    onSplitEditor: splitEditorActions
      ? (direction) => actions.api.invokeAction(splitEditorActions[direction])
      : undefined,
    documentModified,
    viewKinds,
    preferences,
    showQuickPick: quickInput.showQuickPick,
    showQuickOpen: () => quickInput.openQuickAccess(),
    editorTabLabel: viewOps.editorTabLabel,
    registerLocalAction,
    blocked,
  });
  editors.onEditorFocus(() => layoutSlice.setFocusedView(""));
  editorRef.current = editors;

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
      const target = Object.hasOwn(bindings, tab.viewId)
        ? bindings[tab.viewId]
        : tab.viewId;
      const states = viewport2dState.viewport2d();
      const state = Object.hasOwn(states, target) ? states[target] : undefined;
      if (!state || state.emptyMessage) return;
      title = state.layers.find((layer) => layer.kind === "pyramid")?.label ||
        stripIcons(tab.title);
      if (title === target) return;
      modified ||= !!state.modified;
    } else {
      title = stripIcons(tab.title);
    }
    if (!title || title === tab.id || title === tab.viewId) return;
    if (title === stripIcons(tab.title)) {
      title = stripIcons(viewOps.editorTabLabel(tab));
    }
    return modified ? `• ${title}` : title;
  }

  function windowTitle(initialTitle: string, live: boolean) {
    const product = productTitle() || (!live && stripIcons(titleBar().title)) ||
      initialTitle;
    const caption = documentTitle() ??
      (live ? activeDocumentCaption() : undefined);
    return caption && product && caption !== product
      ? `${caption} — ${product}`
      : caption || product;
  }

  actionBindings.registerPickerActions();

  return {
    ...editors,
    splitEditorActions,
    activityActions: options.activityActions,
    preferences,
    layoutVersion: layoutSlice.layoutVersion,
    viewLayout: () => readLayout().clone(),
    panelPosition: () => readLayout().panelPosition(),
    setPanelPosition: (position: PanelPosition) =>
      mutateLayout((layout) => layout.setPanelPosition(position)),
    panelAlignment: () => readLayout().panelAlignment(),
    setPanelAlignment: (alignment: PanelAlignment) =>
      mutateLayout((layout) => layout.setPanelAlignment(alignment)),
    activityBarPosition: () => readLayout().activityBarPosition(),
    setActivityBarPosition: layoutSlice.setActivityBarPosition,
    activityBarLabels: options.activityBarLabels ?? false,
    sideBarPosition: () => readLayout().sideBarPosition(),
    setSideBarPosition: (position: SideBarPosition) =>
      mutateLayout((layout) => layout.setSideBarPosition(position)),
    primarySideBarCollapsed: () => layoutSlice.areaCollapsed("PrimarySideBar"),
    secondarySideBarCollapsed: () =>
      layoutSlice.areaCollapsed("SecondarySideBar"),
    panelCollapsed: () => layoutSlice.areaCollapsed("Panel"),
    primarySideBarWidthPx: (availableWidth?: number) =>
      layoutSlice.sideBarWidth("PrimarySideBar", availableWidth),
    secondarySideBarWidthPx: (availableWidth?: number) =>
      layoutSlice.sideBarWidth("SecondarySideBar", availableWidth),
    panelExtent: () => readLayout().extent("Panel"),
    selectedContainer: (area: ViewArea) => readLayout().selectedContainer(area),
    areaToggleContainer: (area: DockArea) =>
      readLayout().areaToggleContainer(area),
    containersInArea: (area: ViewArea, populatedOnly = false) =>
      readLayout().containers(area, populatedOnly),
    containerArea: (id: string) => readLayout().containerArea(id),
    containerAvailable: (id: string) => readLayout().containerAvailable(id),
    registeredContainers: () => readLayout().registeredContainers(),
    hasViews: (area: ViewArea) => readLayout().hasViews(area),
    containerTitle: viewOps.containerTitle,
    containerLabel: viewOps.containerLabel,
    canCloseContainer: viewOps.canCloseContainer,
    closeContainer: viewOps.closeContainer,
    canDockContainer: viewOps.canDockContainer,
    dockContainer: viewOps.dockContainer,
    canMoveContainer: viewOps.canMoveContainer,
    moveContainer: (
      id: string,
      area: ViewArea,
      anchorId?: string,
      after = false,
    ) => viewOps.placeContainer(id, area, anchorId, after),
    canResetContainerLocation: viewOps.canResetContainerLocation,
    resetContainerLocation: viewOps.resetContainerLocation,
    hasView: (id: string) => readLayout().hasView(id),
    hostManaged: (id: string) => readLayout().hostManaged(id),
    viewArea: viewOps.viewArea,
    viewShowing: viewOps.viewShowing,
    viewContainer: (id: string) => readLayout().container(id),
    viewDestinations: (id: string) => readLayout().viewDestinations(id),
    viewHomeIn: (id: string, area: ViewArea) => readLayout().homeIn(id, area),
    canMoveView: viewOps.canMoveView,
    moveView: viewOps.moveView,
    canResetViewLocation: viewOps.canResetViewLocation,
    resetViewLocation: viewOps.resetViewLocation,
    canShowMoveView: viewOps.canShowMoveView,
    showMoveView: viewOps.showMoveView,
    viewsInContainer: (id: string, openOnly = false) =>
      readLayout().views(id, openOnly),
    preferredView: (container: string) => readLayout().preferredView(container),
    viewTitle: (id: string) => readLayout().viewTitle(id),
    viewLabel: viewOps.viewLabel,
    editorTabLabel: viewOps.editorTabLabel,
    setViewTitle: viewOps.setViewTitle,
    viewCollapsed: (id: string) => readLayout().viewCollapsed(id),
    setViewCollapsed: (id: string, collapsed: boolean) => {
      const layout = rawLayout();
      if (
        blocked() || docksLocked() || !layout.viewAvailable(id) ||
        layout.hostManaged(id) || layout.viewCollapsed(id) === collapsed
      ) return;
      mutateLayout((current) => current.setViewCollapsed(id, collapsed));
    },
    containerStacked: (id: string) => readLayout().stacked(id),
    setContainerStacked: viewOps.setContainerStacked,
    stackWeight: (id: string) => readLayout().stackWeight(id),
    resizeStackPair: viewOps.resizeStackPair,
    revealView: viewOps.revealView,
    bindViewFocus: viewOps.bindViewFocus,
    focusView: viewOps.focusView,
    focusedView: layoutSlice.focusedView,
    setFocusedView: layoutSlice.setFocusedView,
    selectContainer: (area: ViewArea, id: string) =>
      !docksLocked() && mutateLayout((layout) => {
        if (!layout.selectContainer(area, id)) return false;
        presentArea(area);
        return true;
      }),
    revealContainer: layoutSlice.revealContainer,
    setAreaControls: layoutSlice.setAreaControls,
    zenMode: layoutSlice.zenMode,
    setZenMode: layoutSlice.setZenMode,
    zenSnapshot: layoutSlice.zenSnapshot,
    areaOpen: layoutSlice.areaOpen,
    areaToggleStatus: layoutSlice.areaToggleStatus,
    toggleArea: layoutSlice.toggleArea,
    setAreaCollapsed: layoutSlice.setAreaCollapsed,
    resizeSideBar: layoutSlice.resizeSideBar,
    resizePanel: layoutSlice.resizePanel,
    setPanelMaximized: layoutSlice.setPanelMaximized,
    layoutStateKey: layoutSlice.layoutStateKey,
    snapshotLayoutState: layoutSlice.snapshotLayoutState,
    restoreLayoutState: layoutSlice.restoreLayoutState,
    serializeLayout: () => readLayout().serialize(),
    restoreLayout: (snapshot: string) =>
      mutateLayout((layout) => layout.restore(snapshot)),
    configureLayout: layoutSlice.configureLayout,
    replaceLayout: layoutSlice.replaceLayout,
    onLayoutChange: layoutSlice.onLayoutChange,
    agentAvailable: actionBindings.agentAvailable,
    enableAgent: actionBindings.enableAgent,
    titleBar,
    setTitleBar,
    setProductTitle: (title: string) =>
      setProductTitle(stripIcons(title).trim()),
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
    ...viewport2dState,
    propertyPanels,
    setPropertyPanels,
    logs,
    setLogs,
    ...quickInput,
    ...actions.api,
    // Programmatic split requests share the contributed command's status and handler,
    // without registering a second shortcut or command palette item.
    invokeAction: splitEditorActions
      ? (id: string, ctx?: ActionContext, trigger?: ActionTrigger) =>
        actions.api.invokeAction(
          id === "workbench.action.splitEditorRight"
            ? splitEditorActions.right
            : id === "workbench.action.splitEditorDown"
            ? splitEditorActions.down
            : id,
          ctx,
          trigger,
        )
      : actions.api.invokeAction,
    addAction: actionBindings.addAction,
    removeAction: actionBindings.removeAction,
  };
}
