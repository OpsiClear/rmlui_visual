import type {
  ActivityBarPosition,
  ContainerContribution,
  ContainerPolicy,
  PanelAlignment,
  PanelPosition,
  PanelSize,
  SideBarPosition,
  ViewArea,
  ViewContribution,
} from "./types.ts";
import {
  canMoveViewInState,
  canPlaceContainerInState,
  canPlaceViewInState,
  canResetContainerLocationOf,
  canResetViewLocationOf,
  homeInArea,
  moveContainerInState,
  moveViewInState,
  placeContainerInState,
  placeViewInState,
  preferViewInState,
  resetContainerLocationOf,
  resetViewLocationOf,
  resizeStackPairInState,
  revealContainerOf,
  revealViewInState,
  selectContainerOf,
  setStackFractionsInState,
  viewDestinationsOf,
} from "./layout/viewLayoutPlacement.ts";
import {
  addContainerToState,
  addViewToState,
  areaToggleContainerOf,
  availableViewsOf,
  canCloseContainerOf,
  canDockContainerOf,
  canReopenViewOf,
  containersInArea,
  containerTitleOf,
  hasViewsInArea,
  initLayoutContributions,
  isViewMountOf,
  preferredContainerOf,
  preferredViewOf,
  selectedContainerOf,
  setViewTitleOf,
  viewsInContainer,
  viewTitleOf,
  viewToRevealOf,
} from "./layout/viewLayoutQueries.ts";
import {
  restoreLayoutState,
  serializeLayoutState,
} from "./layout/viewLayoutSnapshot.ts";
import {
  areaCollapsedOf,
  areaOf,
  cloneLayoutState,
  computeLayoutStateKey,
  containerAreaOf,
  containerAvailableOf,
  containerOf,
  createEmptyLayoutState,
  hostManagedOf,
  regionOf,
  resetLayoutState,
  setAreaCollapsedOf,
  setExtentOf,
  VIEW_AREAS,
  viewAvailableOf,
  type ViewLayoutState,
  viewOpenOf,
} from "./layout/viewLayoutTypes.ts";

export { VIEW_AREAS };

export class ViewLayout {
  private state: ViewLayoutState = createEmptyLayoutState();

  constructor(
    views: readonly ViewContribution[] = [],
    containers: readonly ContainerContribution[] = [],
  ) {
    if (views.length || containers.length) {
      initLayoutContributions(this.state, views, containers);
    }
  }

  addContainer(contribution: ContainerContribution): void;
  addContainer(
    id: string,
    area: ViewArea,
    title?: string,
    policy?: ContainerPolicy,
    stacked?: boolean,
  ): void;
  addContainer(
    contribution: ContainerContribution | string,
    area?: ViewArea,
    title = "",
    policy: ContainerPolicy = {},
    stacked = false,
  ): void {
    addContainerToState(this.state, contribution, area, title, policy, stacked);
  }

  addView(definition: ViewContribution, container: string): void {
    addViewToState(this.state, definition, container);
  }

  removeContainer(id: string): boolean {
    if (!this.state.groups.has(id)) return false;
    const snapshot = this.serialize();
    const next = cloneLayoutState(this.state);
    next.groups.delete(id);
    for (const [key, view] of next.entries) {
      if (view.home === id) next.entries.delete(key);
    }
    const restored = restoreLayoutState(next, snapshot);
    if (!restored) return false;
    this.state = restored;
    return true;
  }

  setContainerAvailable(id: string, available: boolean): boolean {
    const group = this.state.groups.get(id);
    if (!group) return false;
    group.available = available;
    return true;
  }

  containerAvailable(id: string): boolean {
    return containerAvailableOf(this.state, id);
  }

  registeredContainers() {
    return this.state.groups.keys();
  }

  canCloseContainer(id: string): boolean {
    return canCloseContainerOf(this.state, id);
  }

  canDockContainer(id: string, area: ViewArea): boolean {
    return canDockContainerOf(this.state, id, area);
  }

  canReopenView(id: string): boolean {
    return canReopenViewOf(this.state, id);
  }

  containerArea(id: string): ViewArea | undefined {
    return containerAreaOf(this.state, id);
  }

  isViewMount(id: string): boolean {
    return isViewMountOf(this.state, id);
  }

  hasView(id: string): boolean {
    return this.state.entries.has(id);
  }

  viewAvailable(id: string): boolean {
    return viewAvailableOf(this.state, id);
  }

  hostManaged(id: string): boolean {
    return hostManagedOf(this.state, id);
  }

  viewTitle(id: string): string {
    return viewTitleOf(this.state, id);
  }

  setViewTitle(id: string, title: string): boolean {
    return setViewTitleOf(this.state, id, title);
  }

  containerTitle(id: string): string {
    return containerTitleOf(this.state, id);
  }

  selectContainer(area: ViewArea, id: string): boolean {
    return selectContainerOf(this.state, area, id);
  }

  reset(): void {
    resetLayoutState(this.state);
  }

  area(id: string): ViewArea {
    return areaOf(this.state, id);
  }

  place(id: string, area: ViewArea): void {
    this.moveContainer(this.container(id), area);
  }

  moveContainer(id: string, area: ViewArea, position?: number): boolean {
    return moveContainerInState(this.state, id, area, position);
  }

  hasViews(area: ViewArea): boolean {
    return hasViewsInArea(this.state, area);
  }

  canPlaceContainer(
    id: string,
    area: ViewArea,
    anchorId?: string,
    after = false,
  ): boolean {
    return canPlaceContainerInState(this.state, id, area, anchorId, after);
  }

  placeContainer(
    id: string,
    area: ViewArea,
    anchorId = "",
    after = false,
  ): boolean {
    return placeContainerInState(this.state, id, area, anchorId, after);
  }

  canMoveView(id: string, container: string): boolean {
    return canMoveViewInState(this.state, id, container);
  }

  viewDestinations(id: string): string[] {
    return viewDestinationsOf(this.state, id);
  }

  homeIn(id: string, area: ViewArea): string {
    return homeInArea(this.state, id, area);
  }

  canPlaceView(
    id: string,
    container: string,
    anchorId = "",
    after = false,
  ): boolean {
    return canPlaceViewInState(this.state, id, container, anchorId, after);
  }

  placeView(
    id: string,
    container: string,
    anchorId = "",
    after = false,
  ): boolean {
    return placeViewInState(this.state, id, container, anchorId, after);
  }

  moveView(id: string, container: string, position = Infinity): boolean {
    return moveViewInState(this.state, id, container, position);
  }

  canResetContainerLocation(id: string): boolean {
    return canResetContainerLocationOf(this.state, id);
  }

  resetContainerLocation(id: string): boolean {
    return resetContainerLocationOf(this.state, id);
  }

  canResetViewLocation(id: string): boolean {
    return canResetViewLocationOf(this.state, id);
  }

  resetViewLocation(id: string): void {
    resetViewLocationOf(this.state, id);
  }

  container(id: string): string {
    return containerOf(this.state, id);
  }

  containers(area: ViewArea, populatedOnly = false): string[] {
    return containersInArea(this.state, area, populatedOnly);
  }

  views(container: string, openOnly = false): string[] {
    return viewsInContainer(this.state, container, openOnly);
  }

  availableViews(): string[] {
    return availableViewsOf(this.state);
  }

  preferredView(container: string): string {
    return preferredViewOf(this.state, container);
  }

  selectedContainer(area: ViewArea): string {
    return selectedContainerOf(this.state, area);
  }

  areaToggleContainer(area: ViewArea): string {
    return areaToggleContainerOf(this.state, area);
  }

  prefer(id: string): void {
    preferViewInState(this.state, id);
  }

  reveal(id: string): void {
    revealViewInState(this.state, id);
  }

  viewToReveal(id: string): string {
    return viewToRevealOf(this.state, id);
  }

  revealContainer(id: string): string {
    return revealContainerOf(this.state, id);
  }

  close(id: string): void {
    const view = this.state.entries.get(id);
    if (view) view.open = false;
  }

  open(id: string): boolean {
    return viewOpenOf(this.state, id);
  }

  visible(id: string): boolean {
    return viewOpenOf(this.state, id) &&
      !areaCollapsedOf(this.state, areaOf(this.state, id));
  }

  setViewCollapsed(id: string, collapsed: boolean): void {
    const view = this.state.entries.get(id);
    if (view) view.collapsed = collapsed;
  }

  viewCollapsed(id: string): boolean {
    return this.state.entries.get(id)?.collapsed ?? false;
  }

  setStacked(id: string, stacked: boolean): boolean {
    const group = this.state.groups.get(id);
    if (!group) return false;
    group.stacked = stacked;
    return true;
  }

  stacked(id: string): boolean {
    return this.state.groups.get(id)?.stacked ?? false;
  }

  stackWeight(id: string): number {
    return this.state.entries.get(id)?.weight ?? 1;
  }

  setStackFractions(fractions: Readonly<Record<string, number>>): void {
    setStackFractionsInState(this.state, fractions);
  }

  resizeStackPair(first: string, second: string, fraction: number): boolean {
    return resizeStackPairInState(this.state, first, second, fraction);
  }

  setCollapsed(area: ViewArea, collapsed: boolean): void {
    setAreaCollapsedOf(this.state, area, collapsed);
  }

  collapsed(area: ViewArea): boolean {
    return areaCollapsedOf(this.state, area);
  }

  preferred(area: ViewArea): string {
    return preferredViewOf(this.state, preferredContainerOf(this.state, area));
  }

  selected(area: ViewArea): string {
    return areaCollapsedOf(this.state, area) ? "" : this.preferred(area);
  }

  extent(area: ViewArea): PanelSize {
    return { ...regionOf(this.state, area).extent };
  }

  setExtent(area: ViewArea, size: PanelSize): void {
    setExtentOf(this.state, area, size);
  }

  panelAlignment(): PanelAlignment {
    return this.state.alignment;
  }
  setPanelAlignment(value: PanelAlignment): void {
    this.state.alignment = value;
  }
  panelPosition(): PanelPosition {
    return this.state.panel;
  }
  setPanelPosition(value: PanelPosition): void {
    this.state.panel = value;
  }
  activityBarPosition(): ActivityBarPosition {
    return this.state.activity;
  }
  setActivityBarPosition(value: ActivityBarPosition): void {
    this.state.activity = value;
  }
  sideBarPosition(): SideBarPosition {
    return this.state.sidebar;
  }
  setSideBarPosition(value: SideBarPosition): void {
    this.state.sidebar = value;
  }

  clone(): ViewLayout {
    const copy = new ViewLayout();
    copy.state = cloneLayoutState(this.state);
    return copy;
  }

  stateKey(): string {
    return computeLayoutStateKey(this.state);
  }

  serialize(): string {
    return serializeLayoutState(this.state);
  }

  restore(serialized: string): boolean {
    const restored = restoreLayoutState(this.state, serialized);
    if (!restored) return false;
    this.state = restored;
    return true;
  }
}
