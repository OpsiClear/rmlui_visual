import { batch } from "solid-js";
import type {
  ActivityBarPosition,
  ContainerContribution,
  ViewArea,
  ViewContribution,
} from "../types.ts";
import { ViewLayout } from "../viewLayout.ts";
import {
  agentViewId,
  type AreaControl,
  DEFAULT_LAYOUT_WIDTH,
  type DockArea,
  type LayoutListener,
  type LayoutState,
  type SavedChrome,
  type SideBarArea,
  type SignalCreator,
  type WorkbenchLayoutContributions,
  type WorkbenchSnapshot,
  type WorkbenchStoreOptions,
} from "./storeTypes.ts";

export interface LayoutSliceHooks {
  blocked: () => boolean;
  onContextChanged: () => void;
  onRefocusView: (id: string) => void;
  clearHostTitles: () => void;
  onReplaceLayout: (layout: ViewLayout) => void;
  onResetEditors: () => void;
}

export type LayoutSlice = ReturnType<typeof createLayoutSlice>;

export function createLayoutSlice(
  signal: SignalCreator,
  options: WorkbenchStoreOptions,
  hooks: LayoutSliceHooks,
) {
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
    hooks.onContextChanged();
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
      layout: value,
      key: layoutKey!,
      remembered,
      zen: zenSnapshot(),
      focus: focusedView(),
    });
    return token;
  }

  function restoreLayoutState(token: WorkbenchSnapshot): void {
    const state = snapshots.get(token);
    if (!state) throw new Error("Layout snapshot belongs to another workbench");
    const changed = layout !== state.layout;
    const refocus = state.focus &&
      (changed || state.focus !== focusedView() || zenMode() !== !!state.zen);
    batch(() => {
      layout = retained = state.layout;
      remembered = state.remembered;
      setZenSnapshot(state.zen);
      setFocusedView(state.focus);
      if (changed) publishLayout(state.key);
    });
    if (refocus) hooks.onRefocusView(state.focus);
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
        if (
          layout.activityBarPosition() !== activityBarPosition ||
          layout.collapsed("PrimarySideBar") === expanded.PrimarySideBar ||
          layout.collapsed("SecondarySideBar") === expanded.SecondarySideBar ||
          layout.collapsed("Panel") === expanded.Panel
        ) {
          mutateLayout((current) => {
            current.setActivityBarPosition(activityBarPosition);
            current.setCollapsed("PrimarySideBar", !expanded.PrimarySideBar);
            current.setCollapsed("SecondarySideBar", !expanded.SecondarySideBar);
            current.setCollapsed("Panel", !expanded.Panel);
          });
        }
      });
    }
    hooks.onContextChanged();
    return next;
  }

  function replaceLayout(next: ViewLayout): void {
    layout = next.clone();
    hooks.clearHostTitles();
    retained = undefined;
    hooks.onReplaceLayout(layout);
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
      hooks.onResetEditors();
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
    hooks.clearHostTitles();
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
      const enabled = !zenMode() && !hooks.blocked() &&
        readLayout().hasViews(area) &&
        (control?.available() ?? true);
      return { enabled, checked: areaOpen(area) };
    }
    const enabled = control?.available() ?? true;
    return {
      enabled,
      checked: enabled && !zenMode() &&
        (control?.visible() ?? !areaCollapsed(area)),
    };
  }

  function presentArea(area: ViewArea) {
    if (area === "Editor" || area === "Floating" || docksLocked()) return;
    // An embedded host's explicit reveal takes precedence over saved collapse.
    setZenSnapshot(undefined);
    areaControls()[area]?.onToggle?.(true);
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
        mutateLayout((current) => current.setCollapsed(area, collapsed));
      }
    });
  }

  function revealContainer(area: ViewArea, id: string): boolean {
    if (docksLocked()) return false;
    return mutateLayout((current) => {
      if (current.containerArea(id) !== area || !current.revealContainer(id)) {
        return false;
      }
      presentArea(area);
      return true;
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

  function setPanelMaximized(maximized: boolean, reveal = false) {
    if (docksLocked()) return;
    // A View command may reveal a closed panel. Publish its selection and extent in one host update.
    mutateLayout((current) => {
      if (reveal) {
        const target = current.areaToggleContainer("Panel");
        if (!target) return false;
        if (current.preferredView(target)) current.setCollapsed("Panel", false);
        else if (!current.revealContainer(target)) return false;
        presentArea("Panel");
      }
      current.setExtent("Panel", { ...current.extent("Panel"), maximized });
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
    mutateLayout((current) =>
      current.setExtent(area, {
        ...current.extent(area),
        fraction: width / availableWidth,
      })
    );
  }

  function resizePanel(size: number, available = 1): void {
    if (
      !Number.isFinite(size) || !Number.isFinite(available) || available <= 0
    ) return;
    mutateLayout((current) =>
      current.setExtent("Panel", {
        ...current.extent("Panel"),
        fraction: size / available,
      })
    );
  }

  function setActivityBarPosition(position: ActivityBarPosition) {
    if (docksLocked() || layout.activityBarPosition() === position) return;
    mutateLayout((current) => current.setActivityBarPosition(position));
  }

  function setViewTitle(id: string, title: string): boolean {
    if (!layout.hasView(id) || layout.viewTitle(id) === title) return false;
    if (layout === retained) detachLayout();
    if (!layout.setViewTitle(id, title)) return false;
    if (hostLayout !== layout) hostLayout?.setViewTitle(id, title);
    bumpLayoutVersion((version) => version + 1);
    return true;
  }

  function updateAgentAvailability(
    available: boolean,
    removeSuppliedView: boolean,
  ): void {
    if (layout === retained) detachLayout();
    if (hostLayout?.container(agentViewId) === agentViewId) {
      hostLayout.setContainerAvailable(agentViewId, available);
    }
    if (removeSuppliedView) {
      layout.removeContainer(agentViewId);
    } else if (layout.container(agentViewId) === agentViewId) {
      layout.setContainerAvailable(agentViewId, available);
    } else return;
    // Availability is local to this connection, not a user layout edit.
    layoutKey = undefined;
    bumpLayoutVersion((version) => version + 1);
  }

  return {
    layoutVersion,
    readLayout,
    rawLayout: () => layout,
    sourceLayout: () => hostLayout ?? layout,
    isHostLayout: () => layout === hostLayout,
    mutateLayout,
    onLayoutChange,
    focusedView,
    setFocusedView,
    zenSnapshot,
    zenMode,
    setZenMode,
    docksLocked,
    rememberedActivityBar: () => remembered,
    setAreaControls,
    areaCollapsed,
    areaOpen,
    areaToggleStatus,
    setAreaCollapsed,
    toggleArea,
    presentArea,
    revealContainer,
    setPanelMaximized,
    sideBarWidth,
    resizeSideBar,
    resizePanel,
    setActivityBarPosition,
    setViewTitle,
    updateAgentAvailability,
    layoutStateKey,
    snapshotLayoutState,
    restoreLayoutState,
    replaceLayout,
    resetLayout,
    configureLayout,
  };
}
