import type {
  ContainerContribution,
  ContainerPolicy,
  ViewArea,
  ViewContribution,
} from "../types.ts";
import {
  allowsArea,
  areaCollapsedOf,
  areaOf,
  collapsible,
  type Container,
  containerAvailableOf,
  regionOf,
  sidebar,
  viewAvailableOf,
  type ViewLayoutState,
  viewOpenOf,
} from "./viewLayoutTypes.ts";

export function initLayoutContributions(
  state: ViewLayoutState,
  views: readonly ViewContribution[],
  containers: readonly ContainerContribution[],
): void {
  const definitions = new Map<string, ViewContribution>();
  const homes = new Map<string, string>();
  for (const view of views) {
    if (!view.id || definitions.has(view.id)) {
      throw new Error("Empty or duplicate view ID: " + view.id);
    }
    definitions.set(view.id, view);
  }
  for (const group of containers) {
    addContainerToState(state, group);
    for (const id of group.views) {
      if (!definitions.has(id) || homes.has(id)) {
        throw new Error("Unknown or multiply assigned view: " + id);
      }
      homes.set(id, group.id);
      addViewToState(state, definitions.get(id)!, group.id);
    }
  }
  for (const view of views) {
    if (homes.has(view.id)) continue;
    addContainerToState(state, view.id, view.defaultArea);
    state.groups.get(view.id)!.loose = true;
    addViewToState(state, view, view.id);
  }
  // Native snapshots list view flags in contribution order.
  state.entries = new Map(views.map(({ id }) => [id, state.entries.get(id)!]));
}

export function addContainerToState(
  state: ViewLayoutState,
  contribution: ContainerContribution | string,
  area?: ViewArea,
  title = "",
  policy: ContainerPolicy = {},
  stacked = false,
): void {
  const definition = typeof contribution === "string"
    ? { id: contribution, defaultArea: area!, title, policy, stacked }
    : contribution;
  const { id, defaultArea } = definition;
  if (
    !id || state.groups.has(id) || !state.regions.has(defaultArea) ||
    (definition.policy?.sidebarsOnly && !sidebar(defaultArea))
  ) {
    throw new Error("Invalid or duplicate view container: " + id);
  }
  state.groups.set(id, {
    id,
    home: defaultArea,
    area: defaultArea,
    title: definition.title ?? "",
    policy: { ...definition.policy },
    loose: false,
    available: true,
    stacked: definition.stacked ?? false,
    defaultStacked: definition.stacked ?? false,
    nextHomePosition: 0,
    members: [],
    preferred: "",
  });
  regionOf(state, defaultArea).containers.push(id);
}

export function addViewToState(
  state: ViewLayoutState,
  definition: ViewContribution,
  container: string,
): void {
  const group = state.groups.get(container);
  if (!definition.id || state.entries.has(definition.id) || !group) {
    throw new Error("Invalid, duplicate or unassigned view: " + definition.id);
  }
  state.entries.set(definition.id, {
    id: definition.id,
    definition: structuredClone(definition),
    home: container,
    container,
    homePosition: group.nextHomePosition++,
    open: definition.openByDefault ?? true,
    collapsed: false,
    weight: 1,
  });
  group.members.push(definition.id);
}

export function canCloseContainerOf(
  state: ViewLayoutState,
  id: string,
): boolean {
  const group = state.groups.get(id);
  return !!group?.available && !group.policy.hostManaged;
}

// Unlike drag placement, a dock command can bring back a closed provider.
// Test the proposed availability without temporarily changing live state.
export function canDockContainerOf(
  state: ViewLayoutState,
  id: string,
  area: ViewArea,
): boolean {
  const group = state.groups.get(id);
  if (
    !group || group.policy.hostManaged || !collapsible(area) ||
    !allowsArea(group, area) || (group.available && group.area === area)
  ) {
    return false;
  }
  return group.members.some((member) => {
    const home = state.entries.get(member)!.home;
    return home === id || containerAvailableOf(state, home);
  });
}

export function canReopenViewOf(state: ViewLayoutState, id: string): boolean {
  const view = state.entries.get(id);
  return !!view &&
    (view.home === view.container || containerAvailableOf(state, view.home)) &&
    canDockContainerOf(state, view.container, areaOf(state, id));
}

export function isViewMountOf(state: ViewLayoutState, id: string): boolean {
  const group = state.groups.get(id);
  return !!group?.policy.explicitMembers && group.nextHomePosition === 0;
}

export function viewTitleOf(state: ViewLayoutState, id: string): string {
  const definition = state.entries.get(id)?.definition;
  return definition ? definition.title || id : "";
}

export function setViewTitleOf(
  state: ViewLayoutState,
  id: string,
  title: string,
): boolean {
  const view = state.entries.get(id);
  if (!view || view.definition.title === title) return false;
  view.definition = { ...view.definition, title };
  return true;
}

export function containerTitleOf(state: ViewLayoutState, id: string): string {
  const group = state.groups.get(id);
  return group ? group.title || (group.loose ? viewTitleOf(state, id) : id) : "";
}

export function populatedGroup(
  state: ViewLayoutState,
  group: Container,
): boolean {
  if (!group.available) return false;
  for (const member of group.members) {
    if (
      group.policy.hostManaged
        ? viewOpenOf(state, member)
        : viewAvailableOf(state, member)
    ) return true;
  }
  return false;
}

export function firstPopulatedContainer(
  state: ViewLayoutState,
  area: ViewArea,
): string | undefined {
  return regionOf(state, area).containers.find((id) =>
    populatedGroup(state, state.groups.get(id)!)
  );
}

export function hasViewsInArea(
  state: ViewLayoutState,
  area: ViewArea,
): boolean {
  return firstPopulatedContainer(state, area) !== undefined;
}

export function preferredViewOf(
  state: ViewLayoutState,
  container: string,
): string {
  const group = state.groups.get(container);
  if (!group?.available) return "";
  return viewOpenOf(state, group.preferred)
    ? group.preferred
    : group.members.find((id) => viewOpenOf(state, id)) ?? "";
}

export function preferredContainerOf(
  state: ViewLayoutState,
  area: ViewArea,
): string {
  const region = regionOf(state, area);
  return preferredViewOf(state, region.selected)
    ? region.selected
    : region.containers.find((id) => preferredViewOf(state, id)) ?? "";
}

export function selectedContainerOf(
  state: ViewLayoutState,
  area: ViewArea,
): string {
  return areaCollapsedOf(state, area) ? "" : preferredContainerOf(state, area);
}

// Collapsing a dock keeps its selection. Only reopen a closed view if none are open.
export function areaToggleContainerOf(
  state: ViewLayoutState,
  area: ViewArea,
): string {
  return preferredContainerOf(state, area) ||
    firstPopulatedContainer(state, area) || "";
}

export function containersInArea(
  state: ViewLayoutState,
  area: ViewArea,
  populatedOnly = false,
): string[] {
  return regionOf(state, area).containers.filter((id) => {
    const group = state.groups.get(id)!;
    return populatedOnly || group.policy.hostManaged
      ? populatedGroup(state, group)
      : group.available;
  });
}

export function viewsInContainer(
  state: ViewLayoutState,
  container: string,
  openOnly = false,
): string[] {
  return state.groups.get(container)?.members.filter((id) =>
    openOnly ? viewOpenOf(state, id) : viewAvailableOf(state, id)
  ) ?? [];
}

export function availableViewsOf(state: ViewLayoutState): string[] {
  const ids: string[] = [];
  for (const [id, view] of state.entries) {
    if (
      !state.groups.get(view.home)!.policy.hostManaged &&
      viewAvailableOf(state, id)
    ) {
      ids.push(id);
    }
  }
  return ids;
}

export function viewToRevealOf(state: ViewLayoutState, id: string): string {
  const group = state.groups.get(id);
  if (!group?.available) return "";
  const view = preferredViewOf(state, id);
  if (view || group.policy.hostManaged) return view;
  if (viewAvailableOf(state, group.preferred)) return group.preferred;
  return group.members.find((member) => viewAvailableOf(state, member)) ?? "";
}
