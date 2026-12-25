import { VIEW_AREAS } from "../../protocol/generated/contracts.ts";
import type {
  ActivityBarPosition,
  ContainerPolicy,
  PanelAlignment,
  PanelPosition,
  PanelSize,
  SideBarPosition,
  ViewArea,
  ViewContribution,
} from "../types.ts";

export { VIEW_AREAS };

export const PANEL_POSITIONS = {
  bottom: "Bottom",
  top: "Top",
  left: "Left",
  right: "Right",
} as const;
export const ALIGNMENTS = {
  full: "FullWidth",
  editor: "EditorWidth",
  left: "Left",
  right: "Right",
} as const;
export const ACTIVITY_POSITIONS = {
  side: "Side",
  top: "Top",
  bottom: "Bottom",
  hidden: "Hidden",
} as const;
export const SIDEBAR_POSITIONS = { left: "Left", right: "Right" } as const;
export const MIN_WEIGHT = 1 / 16;
export const MAX_WEIGHT = 1024;

export interface ViewFlags {
  id: string;
  open: boolean;
  collapsed: boolean;
  weight: number;
}

export interface View extends ViewFlags {
  definition: ViewContribution;
  home: string;
  homePosition: number;
  container: string;
}

export interface Container {
  id: string;
  home: ViewArea;
  area: ViewArea;
  title: string;
  policy: ContainerPolicy;
  loose: boolean;
  available: boolean;
  stacked: boolean;
  defaultStacked: boolean;
  nextHomePosition: number;
  members: string[];
  preferred: string;
}

export interface Region {
  containers: string[];
  extent: PanelSize;
  collapsed: boolean;
  selected: string;
  missingSelection: string;
}

export interface MissingContainer {
  id: string;
  preferred: string;
  area: ViewArea;
  position: number;
  members: [number, string][];
  stacked: boolean;
}

export interface SavedContainer {
  id: string;
  preferred: string;
  members: string[];
  stacked: boolean;
}

export interface ViewLayoutState {
  entries: Map<string, View>;
  groups: Map<string, Container>;
  regions: Map<ViewArea, Region>;
  alignment: PanelAlignment;
  panel: PanelPosition;
  activity: ActivityBarPosition;
  sidebar: SideBarPosition;
  missingContainers: MissingContainer[];
  missingViews: ViewFlags[];
}

export function clamp(value: number, low: number, high: number): number {
  return Math.min(high, Math.max(low, value));
}

export function sidebar(area: ViewArea): boolean {
  return area === "PrimarySideBar" || area === "SecondarySideBar";
}

export function collapsible(area: ViewArea): boolean {
  return sidebar(area) || area === "Panel";
}

export function allowsArea(group: Container, area: ViewArea): boolean {
  return ((!group.policy.fixedArea && !group.policy.hostManaged) ||
    area === group.home) &&
    (!group.policy.sidebarsOnly || sidebar(area));
}

export function defaultExtent(): PanelSize {
  return { fraction: 0.3, maximized: false };
}

export function freshRegions(): Map<ViewArea, Region> {
  return new Map(VIEW_AREAS.map((area) => [area, {
    containers: [],
    extent: defaultExtent(),
    collapsed: false,
    selected: "",
    missingSelection: "",
  }]));
}

export function createEmptyLayoutState(): ViewLayoutState {
  return {
    entries: new Map(),
    groups: new Map(),
    regions: freshRegions(),
    alignment: "FullWidth",
    panel: "Bottom",
    activity: "Side",
    sidebar: "Left",
    missingContainers: [],
    missingViews: [],
  };
}

export function regionOf(state: ViewLayoutState, area: ViewArea): Region {
  return state.regions.get(area)!;
}

export function containerAvailableOf(
  state: ViewLayoutState,
  id: string,
): boolean {
  return state.groups.get(id)?.available ?? false;
}

export function containerAreaOf(
  state: ViewLayoutState,
  id: string,
): ViewArea | undefined {
  return state.groups.get(id)?.area;
}

export function containerOf(state: ViewLayoutState, id: string): string {
  return state.entries.get(id)?.container ?? "";
}

export function areaOf(state: ViewLayoutState, id: string): ViewArea {
  const area = containerAreaOf(state, containerOf(state, id));
  if (!area) throw new RangeError("Unknown view: " + id);
  return area;
}

export function viewAvailableOf(state: ViewLayoutState, id: string): boolean {
  const view = state.entries.get(id);
  return !!view && containerAvailableOf(state, view.home) &&
    containerAvailableOf(state, view.container);
}

export function hostManagedOf(state: ViewLayoutState, id: string): boolean {
  const view = state.entries.get(id);
  return !!view && !!state.groups.get(view.home)?.policy.hostManaged;
}

export function viewOpenOf(state: ViewLayoutState, id: string): boolean {
  return !!state.entries.get(id)?.open && viewAvailableOf(state, id);
}

export function areaCollapsedOf(state: ViewLayoutState, area: ViewArea): boolean {
  return collapsible(area) && regionOf(state, area).collapsed;
}

export function setAreaCollapsedOf(
  state: ViewLayoutState,
  area: ViewArea,
  collapsed: boolean,
): void {
  if (collapsible(area)) regionOf(state, area).collapsed = collapsed;
}

export function setExtentOf(
  state: ViewLayoutState,
  area: ViewArea,
  size: PanelSize,
): void {
  if (!Number.isFinite(size.fraction)) return;
  regionOf(state, area).extent = {
    fraction: clamp(size.fraction, 0, 1),
    maximized: size.maximized,
  };
}

export function cloneLayoutState(state: ViewLayoutState): ViewLayoutState {
  // Definitions, policies and extents are replaced, never edited in place.
  const entries = new Map<string, View>();
  for (const [id, view] of state.entries) entries.set(id, { ...view });
  const groups = new Map<string, Container>();
  for (const [id, group] of state.groups) {
    groups.set(id, { ...group, members: group.members.slice() });
  }
  const regions = new Map<ViewArea, Region>();
  for (const [area, region] of state.regions) {
    regions.set(area, { ...region, containers: region.containers.slice() });
  }
  return {
    entries,
    groups,
    regions,
    alignment: state.alignment,
    panel: state.panel,
    activity: state.activity,
    sidebar: state.sidebar,
    missingContainers: state.missingContainers.map((group) => ({
      ...group,
      members: group.members.slice(),
    })),
    missingViews: state.missingViews.slice(),
  };
}

export function resetLayoutState(state: ViewLayoutState): void {
  state.regions = freshRegions();
  state.alignment = "FullWidth";
  state.panel = "Bottom";
  state.activity = "Side";
  state.sidebar = "Left";
  state.missingContainers = [];
  state.missingViews = [];
  for (const group of state.groups.values()) {
    group.area = group.home;
    group.preferred = "";
    group.members = [];
    group.stacked = group.defaultStacked;
    regionOf(state, group.area).containers.push(group.id);
  }
  for (const view of state.entries.values()) {
    view.container = view.home;
    view.open = view.definition.openByDefault ?? true;
    view.collapsed = false;
    view.weight = 1;
    state.groups.get(view.home)!.members.push(view.id);
  }
  for (const group of state.groups.values()) {
    group.members.sort((a, b) =>
      state.entries.get(a)!.homePosition - state.entries.get(b)!.homePosition
    );
  }
}

// Identity within a fixed registration set. Portable snapshots round sizes
// and deliberately omit availability and the live/dormant selection split.
export function computeLayoutStateKey(state: ViewLayoutState): string {
  return JSON.stringify([
    state.panel,
    state.alignment,
    state.activity,
    state.sidebar,
    Array.from(state.regions.values(), (area) => [
      area.collapsed,
      area.extent.fraction,
      area.extent.maximized,
      area.selected,
      area.missingSelection,
      area.containers,
    ]),
    Array.from(state.groups.values(), (group) => [
      group.id,
      group.available,
      group.stacked,
      group.preferred,
      group.members,
    ]),
    Array.from(state.entries.values(), (view) => [
      view.id,
      view.open,
      view.collapsed,
      view.weight,
    ]),
    state.missingContainers,
    state.missingViews,
  ]);
}
