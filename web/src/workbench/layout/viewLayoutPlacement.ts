import type { ViewArea } from "../types.ts";
import {
  populatedGroup,
  preferredViewOf,
  viewToRevealOf,
} from "./viewLayoutQueries.ts";
import {
  allowsArea,
  areaCollapsedOf,
  areaOf,
  clamp,
  collapsible,
  type Container,
  containerAreaOf,
  containerOf,
  hostManagedOf,
  MAX_WEIGHT,
  MIN_WEIGHT,
  regionOf,
  setAreaCollapsedOf,
  type View,
  viewAvailableOf,
  type ViewLayoutState,
  viewOpenOf,
} from "./viewLayoutTypes.ts";

export function selectContainerOf(
  state: ViewLayoutState,
  area: ViewArea,
  id: string,
): boolean {
  if (containerAreaOf(state, id) !== area || !preferredViewOf(state, id)) {
    return false;
  }
  const region = regionOf(state, area);
  region.missingSelection = "";
  region.selected = id;
  setAreaCollapsedOf(state, area, false);
  return true;
}

export function moveContainerInState(
  state: ViewLayoutState,
  id: string,
  area: ViewArea,
  position?: number,
): boolean {
  const group = state.groups.get(id);
  if (!group || !state.regions.has(area) || !allowsArea(group, area)) {
    return false;
  }
  if (group.area === area && position === undefined) return true;
  const source = regionOf(state, group.area);
  const target = regionOf(state, area);
  if (source !== target && source.selected === id) source.selected = "";
  source.containers.splice(source.containers.indexOf(id), 1);
  target.containers.splice(
    clamp(position ?? target.containers.length, 0, target.containers.length),
    0,
    id,
  );
  group.area = area;
  return true;
}

// Resolve in saved order, but crossing only dormant siblings is not a visible drop.
function insertionIndex(
  state: ViewLayoutState,
  kind: "container" | "view",
  order: readonly string[],
  id: string,
  anchorId: string,
  after: boolean,
): number | undefined {
  if (anchorId === id) return;
  let position = order.length;
  if (anchorId) {
    position = order.indexOf(anchorId);
    if (position < 0) return;
    if (after) position++;
  }
  const from = order.indexOf(id);
  if (from < 0) return position;
  if (from < position) position--;
  const first = from < position ? from + 1 : position;
  const end = from < position ? position + 1 : from;
  for (let i = first; i < end; i++) {
    if (
      kind === "view"
        ? viewOpenOf(state, order[i])
        : populatedGroup(state, state.groups.get(order[i])!)
    ) return position;
  }
  return;
}

function containerPlacement(
  state: ViewLayoutState,
  id: string,
  area: ViewArea,
  anchorId: string | undefined,
  after: boolean,
): number | undefined {
  const group = state.groups.get(id);
  if (
    !group?.available || group.policy.hostManaged || !collapsible(area) ||
    !allowsArea(group, area)
  ) return;
  if (anchorId) {
    const anchor = state.groups.get(anchorId);
    if (!anchor?.available || anchor.policy.hostManaged) return;
  }
  const order = regionOf(state, area).containers;
  if (anchorId === undefined) return order.length;
  return insertionIndex(state, "container", order, id, anchorId, after);
}

// Omit the anchor to query area eligibility; pass "" for an exact append.
export function canPlaceContainerInState(
  state: ViewLayoutState,
  id: string,
  area: ViewArea,
  anchorId?: string,
  after = false,
): boolean {
  return containerPlacement(state, id, area, anchorId, after) !== undefined;
}

export function placeContainerInState(
  state: ViewLayoutState,
  id: string,
  area: ViewArea,
  anchorId = "",
  after = false,
): boolean {
  const position = containerPlacement(state, id, area, anchorId, after);
  if (
    position === undefined || !moveContainerInState(state, id, area, position)
  ) {
    return false;
  }
  selectContainerOf(state, area, id);
  return true;
}

export function canMoveViewInState(
  state: ViewLayoutState,
  id: string,
  container: string,
): boolean {
  const view = state.entries.get(id);
  const target = state.groups.get(container);
  if (
    !view || !target || target.policy.hostManaged || hostManagedOf(state, id)
  ) return false;
  if (container === view.container || container === view.home) return true;
  if (view.definition.fixedContainer || target.policy.privateViews) {
    return false;
  }
  const targets = view.definition.moveTargets;
  return targets?.length
    ? targets.includes(container)
    : !target.policy.explicitMembers &&
      !state.groups.get(view.home)!.policy.privateViews;
}

function acceptsView(
  state: ViewLayoutState,
  view: View,
  target: Container,
): boolean {
  return target.available && collapsible(target.area) &&
    (target.area === containerAreaOf(state, view.container) ||
      !!view.definition.moveTargets?.length) &&
    canMoveViewInState(state, view.id, target.id);
}

export function viewDestinationsOf(
  state: ViewLayoutState,
  id: string,
): string[] {
  const destinations: string[] = [];
  const view = state.entries.get(id);
  if (!view || !viewAvailableOf(state, id)) return destinations;
  const add = (container: string) => {
    const target = state.groups.get(container);
    if (
      target && container !== view.container && acceptsView(state, view, target)
    ) {
      destinations.push(container);
    }
  };
  if (view.definition.moveTargets?.length) {
    add(view.home);
    for (const target of view.definition.moveTargets) {
      if (!destinations.includes(target)) add(target);
    }
  } else {
    for (const target of regionOf(state, areaOf(state, id)).containers) {
      add(target);
    }
  }
  return destinations;
}

export function homeInArea(
  state: ViewLayoutState,
  id: string,
  area: ViewArea,
): string {
  const view = state.entries.get(id);
  return view && !hostManagedOf(state, id) && viewAvailableOf(state, id) &&
      collapsible(area) && containerAreaOf(state, view.home) === area
    ? view.home
    : "";
}

function viewPlacement(
  state: ViewLayoutState,
  id: string,
  container: string,
  anchorId: string,
  after: boolean,
): number | undefined {
  const view = state.entries.get(id);
  const target = state.groups.get(container);
  if (
    !view || !target || !viewAvailableOf(state, id) ||
    !acceptsView(state, view, target)
  ) return;
  if (anchorId && !viewOpenOf(state, anchorId)) return;
  return insertionIndex(state, "view", target.members, id, anchorId, after);
}

export function canPlaceViewInState(
  state: ViewLayoutState,
  id: string,
  container: string,
  anchorId = "",
  after = false,
): boolean {
  return viewPlacement(state, id, container, anchorId, after) !== undefined;
}

export function moveViewInState(
  state: ViewLayoutState,
  id: string,
  container: string,
  position = Infinity,
): boolean {
  if (!canMoveViewInState(state, id, container)) return false;
  const view = state.entries.get(id)!;
  const source = state.groups.get(view.container)!;
  const target = state.groups.get(container)!;
  source.members.splice(source.members.indexOf(id), 1);
  if (source !== target && source.preferred === id) source.preferred = "";
  target.members.splice(clamp(position, 0, target.members.length), 0, id);
  view.container = container;
  for (const missing of state.missingContainers) {
    const index = missing.members.findIndex(([, member]) => member === id);
    if (index >= 0) missing.members.splice(index, 1);
  }
  return true;
}

export function preferViewInState(state: ViewLayoutState, id: string): void {
  if (!viewAvailableOf(state, id)) return;
  const group = state.groups.get(containerOf(state, id))!;
  group.preferred = id;
  const region = regionOf(state, group.area);
  region.selected = group.id;
  region.missingSelection = "";
}

export function revealViewInState(state: ViewLayoutState, id: string): void {
  if (!viewAvailableOf(state, id)) return;
  const view = state.entries.get(id)!;
  view.open = true;
  view.collapsed = false;
  setAreaCollapsedOf(state, areaOf(state, id), false);
  preferViewInState(state, id);
}

export function placeViewInState(
  state: ViewLayoutState,
  id: string,
  container: string,
  anchorId = "",
  after = false,
): boolean {
  const position = viewPlacement(state, id, container, anchorId, after);
  if (position === undefined) return false;
  const reorderStack = containerOf(state, id) === container &&
    (state.groups.get(container)?.stacked ?? false);
  if (!moveViewInState(state, id, container, position)) return false;
  if (reorderStack) preferViewInState(state, id);
  else revealViewInState(state, id);
  return true;
}

function containerHomePosition(
  state: ViewLayoutState,
  group: Container,
): number {
  let position = 0;
  for (const sibling of state.groups.values()) {
    if (sibling === group) break;
    if (sibling.home === group.home && sibling.area === group.home) position++;
  }
  return position;
}

export function canResetContainerLocationOf(
  state: ViewLayoutState,
  id: string,
): boolean {
  const group = state.groups.get(id);
  return !!group?.available && !group.policy.hostManaged &&
    collapsible(group.home) &&
    (group.area !== group.home ||
      regionOf(state, group.home).containers[
        containerHomePosition(state, group)
      ] !== id);
}

export function resetContainerLocationOf(
  state: ViewLayoutState,
  id: string,
): boolean {
  const group = state.groups.get(id);
  return !!group &&
    moveContainerInState(
      state,
      id,
      group.home,
      containerHomePosition(state, group),
    );
}

function viewHomePosition(
  state: ViewLayoutState,
  view: View,
  home: Container,
): number {
  let position = 0;
  for (const id of home.members) {
    const other = state.entries.get(id)!;
    if (other.home === view.home && other.homePosition < view.homePosition) {
      position++;
    }
  }
  return position;
}

export function canResetViewLocationOf(
  state: ViewLayoutState,
  id: string,
): boolean {
  const view = state.entries.get(id);
  if (!view || !viewAvailableOf(state, id) || hostManagedOf(state, id)) {
    return false;
  }
  const home = state.groups.get(view.home)!;
  const moved = home.id !== view.container;
  if (home.loose && home.members.length === (moved ? 0 : 1)) {
    return collapsible(home.home) &&
      (moved || canResetContainerLocationOf(state, home.id));
  }
  return collapsible(home.area) &&
    (moved || home.members[viewHomePosition(state, view, home)] !== id);
}

export function resetViewLocationOf(state: ViewLayoutState, id: string): void {
  const view = state.entries.get(id);
  if (!view) return;
  const home = state.groups.get(view.home)!;
  if (
    !moveViewInState(state, id, home.id, viewHomePosition(state, view, home))
  ) {
    return;
  }
  if (home.loose && home.members.length === 1) {
    resetContainerLocationOf(state, home.id);
  }
}

export function revealContainerOf(state: ViewLayoutState, id: string): string {
  const view = viewToRevealOf(state, id);
  if (view) revealViewInState(state, view);
  return view;
}

export function setStackFractionsInState(
  state: ViewLayoutState,
  fractions: Readonly<Record<string, number>>,
): void {
  // Validate every affected stack before resizing any, including closed panes.
  const pending: { members: string[]; scale: number; fallback: number }[] = [];
  for (const { stacked, members } of state.groups.values()) {
    if (!stacked || members.length < 2) continue;
    let remaining = members.length;
    let sum = 0;
    for (const id of members) {
      if (!Object.hasOwn(fractions, id)) continue;
      const value = fractions[id];
      if (!Number.isFinite(value) || value <= 0 || value > 1) {
        throw new RangeError("Invalid stack fraction for " + id);
      }
      sum += value;
      remaining--;
    }
    if (remaining === members.length) continue;
    if (remaining && sum >= 1) {
      throw new RangeError("No space for remaining stack members");
    }
    pending.push({
      members,
      scale: remaining ? members.length : members.length / sum,
      fallback: remaining ? (1 - sum) / remaining : 0,
    });
  }
  for (const { members, scale, fallback } of pending) {
    for (const id of members) {
      const share = Object.hasOwn(fractions, id) ? fractions[id] : fallback;
      state.entries.get(id)!.weight = clamp(
        share * scale,
        MIN_WEIGHT,
        MAX_WEIGHT,
      );
    }
  }
}

export function resizeStackPairInState(
  state: ViewLayoutState,
  first: string,
  second: string,
  fraction: number,
): boolean {
  const a = state.entries.get(first);
  const b = state.entries.get(second);
  if (
    !a || !b || a === b || a.container !== b.container ||
    !Number.isFinite(fraction) || a.collapsed || !viewOpenOf(state, first)
  ) return false;
  const group = state.groups.get(a.container)!;
  if (!group.stacked || areaCollapsedOf(state, group.area)) return false;
  let next = group.members.indexOf(first) + 1;
  for (; next < group.members.length; next++) {
    const id = group.members[next];
    if (viewOpenOf(state, id) && !(state.entries.get(id)?.collapsed ?? false)) {
      break;
    }
  }
  if (group.members[next] !== second) return false;
  const total = a.weight + b.weight;
  a.weight = clamp(
    total * clamp(fraction, 0, 1),
    Math.max(MIN_WEIGHT, total - MAX_WEIGHT),
    Math.min(MAX_WEIGHT, total - MIN_WEIGHT),
  );
  b.weight = total - a.weight;
  return true;
}
