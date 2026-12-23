import { VIEW_AREAS } from "../protocol/generated/contracts.ts";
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

export { VIEW_AREAS };
const PANEL_POSITIONS = {
  bottom: "Bottom",
  top: "Top",
  left: "Left",
  right: "Right",
} as const;
const ALIGNMENTS = {
  full: "FullWidth",
  editor: "EditorWidth",
  left: "Left",
  right: "Right",
} as const;
const ACTIVITY_POSITIONS = {
  side: "Side",
  top: "Top",
  bottom: "Bottom",
  hidden: "Hidden",
} as const;
const SIDEBAR_POSITIONS = { left: "Left", right: "Right" } as const;
const MIN_WEIGHT = 1 / 16;
const MAX_WEIGHT = 1024;
const encoder = new TextEncoder();
const decoder = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true });

interface ViewFlags {
  id: string;
  open: boolean;
  collapsed: boolean;
  weight: number;
}

interface View extends ViewFlags {
  definition: ViewContribution;
  home: string;
  homePosition: number;
  container: string;
}

interface Container {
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

interface Region {
  containers: string[];
  extent: PanelSize;
  collapsed: boolean;
  selected: string;
  missingSelection: string;
}

interface MissingContainer {
  id: string;
  preferred: string;
  area: ViewArea;
  position: number;
  members: [number, string][];
  stacked: boolean;
}

interface SavedContainer {
  id: string;
  preferred: string;
  members: string[];
  stacked: boolean;
}

function clamp(value: number, low: number, high: number): number {
  return Math.min(high, Math.max(low, value));
}

function sidebar(area: ViewArea): boolean {
  return area === "PrimarySideBar" || area === "SecondarySideBar";
}

function collapsible(area: ViewArea): boolean {
  return sidebar(area) || area === "Panel";
}

function allowsArea(group: Container, area: ViewArea): boolean {
  return ((!group.policy.fixedArea && !group.policy.hostManaged) || area === group.home) &&
    (!group.policy.sidebarsOnly || sidebar(area));
}

function defaultExtent(): PanelSize {
  return { fraction: 0.3, maximized: false };
}

function freshRegions(): Map<ViewArea, Region> {
  return new Map(VIEW_AREAS.map((area) => [area, {
    containers: [],
    extent: defaultExtent(),
    collapsed: false,
    selected: "",
    missingSelection: "",
  }]));
}

function writeId(id: string): string {
  return Array.from(
    encoder.encode(id),
    (byte) => byte.toString(16).padStart(2, "0"),
  ).join("") || "-";
}

function writeFloat(value: number): number {
  // The native writer uses max_digits10 for its float fields.
  return Number(Math.fround(value).toPrecision(9));
}

function enumToken<T extends string>(
  tokens: Record<string, T>,
  value: T,
): string {
  return Object.keys(tokens).find((token) => tokens[token] === value)!;
}

class SnapshotReader {
  private position = 0;
  private tokens: string[];

  constructor(serialized: string) {
    this.tokens = serialized.match(/[^ \t\r\n\f\v]+/g) ?? [];
  }

  get done(): boolean {
    return this.position === this.tokens.length;
  }

  token(): string {
    if (this.done) throw new SyntaxError("Truncated layout snapshot");
    return this.tokens[this.position++];
  }

  count(): number {
    const token = this.token();
    const value = Number(token);
    if (!/^\+?\d+$/.test(token) || value > this.tokens.length) {
      throw new SyntaxError("Invalid layout count");
    }
    return value;
  }

  flag(): boolean {
    const token = this.token();
    if (/^\+?0+$/.test(token) || /^-0+$/.test(token)) return false;
    if (/^\+?0*1$/.test(token)) return true;
    throw new SyntaxError("Invalid layout flag");
  }

  number(min: number, max: number): number {
    const token = this.token();
    const value = Number(token);
    if (
      !/^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?$/i.test(token) ||
      !Number.isFinite(value) || Math.fround(value) < min ||
      Math.fround(value) > max
    ) {
      throw new SyntaxError("Invalid layout number");
    }
    return value;
  }

  id(): string {
    const token = this.token();
    if (token === "-") return "";
    if (!/^(?:[a-f0-9]{2})+$/.test(token)) {
      throw new SyntaxError("Invalid layout ID");
    }
    return decoder.decode(
      Uint8Array.from(token.match(/../g)!, (byte) => parseInt(byte, 16)),
    );
  }

  enumValue<T extends string>(tokens: Record<string, T>): T {
    const token = this.token();
    if (!Object.hasOwn(tokens, token)) {
      throw new SyntaxError("Invalid layout position");
    }
    return tokens[token];
  }
}

function uniqueId(id: string, seen: Set<string>): string {
  if (!id || seen.has(id)) throw new SyntaxError("Empty or repeated layout ID");
  seen.add(id);
  return id;
}

export class ViewLayout {
  private entries = new Map<string, View>();
  private groups = new Map<string, Container>();
  private regions = freshRegions();
  private alignment: PanelAlignment = "FullWidth";
  private panel: PanelPosition = "Bottom";
  private activity: ActivityBarPosition = "Side";
  private sidebar: SideBarPosition = "Left";
  private missingContainers: MissingContainer[] = [];
  private missingViews: ViewFlags[] = [];

  constructor(
    views: readonly ViewContribution[] = [],
    containers: readonly ContainerContribution[] = [],
  ) {
    const definitions = new Map<string, ViewContribution>();
    const homes = new Map<string, string>();
    for (const view of views) {
      if (!view.id || definitions.has(view.id)) {
        throw new Error("Empty or duplicate view ID: " + view.id);
      }
      definitions.set(view.id, view);
    }
    for (const group of containers) {
      this.addContainer(group);
      for (const id of group.views) {
        if (!definitions.has(id) || homes.has(id)) {
          throw new Error("Unknown or multiply assigned view: " + id);
        }
        homes.set(id, group.id);
        this.addView(definitions.get(id)!, group.id);
      }
    }
    for (const view of views) {
      if (homes.has(view.id)) continue;
      this.addContainer(view.id, view.defaultArea);
      this.groups.get(view.id)!.loose = true;
      this.addView(view, view.id);
    }
    // Native snapshots list view flags in contribution order.
    this.entries = new Map(views.map(({ id }) => [id, this.entries.get(id)!]));
  }

  private region(area: ViewArea): Region {
    return this.regions.get(area)!;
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
    const definition = typeof contribution === "string"
      ? { id: contribution, defaultArea: area!, title, policy, stacked }
      : contribution;
    const { id, defaultArea } = definition;
    if (
      !id || this.groups.has(id) || !this.regions.has(defaultArea) ||
      (definition.policy?.sidebarsOnly && !sidebar(defaultArea))
    ) {
      throw new Error("Invalid or duplicate view container: " + id);
    }
    this.groups.set(id, {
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
    this.region(defaultArea).containers.push(id);
  }

  addView(definition: ViewContribution, container: string): void {
    const group = this.groups.get(container);
    if (!definition.id || this.entries.has(definition.id) || !group) {
      throw new Error(
        "Invalid, duplicate or unassigned view: " + definition.id,
      );
    }
    this.entries.set(definition.id, {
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

  removeContainer(id: string): boolean {
    if (!this.groups.has(id)) return false;
    const snapshot = this.serialize();
    const next = this.clone();
    next.groups.delete(id);
    for (const [key, view] of next.entries) {
      if (view.home === id) next.entries.delete(key);
    }
    if (!next.restore(snapshot)) return false;
    Object.assign(this, next);
    return true;
  }

  setContainerAvailable(id: string, available: boolean): boolean {
    const group = this.groups.get(id);
    if (!group) return false;
    group.available = available;
    return true;
  }

  containerAvailable(id: string): boolean {
    return this.groups.get(id)?.available ?? false;
  }

  registeredContainers() {
    return this.groups.keys();
  }

  canCloseContainer(id: string): boolean {
    const group = this.groups.get(id);
    return !!group?.available && !group.policy.hostManaged;
  }

  // Unlike drag placement, a dock command can bring back a closed provider.
  // Test the proposed availability without temporarily changing live state.
  canDockContainer(id: string, area: ViewArea): boolean {
    const group = this.groups.get(id);
    if (!group || group.policy.hostManaged || !collapsible(area) ||
      !allowsArea(group, area) || (group.available && group.area === area)) {
      return false;
    }
    return group.members.some((member) => {
      const home = this.entries.get(member)!.home;
      return home === id || this.containerAvailable(home);
    });
  }

  canReopenView(id: string): boolean {
    const view = this.entries.get(id);
    return !!view && (view.home === view.container || this.containerAvailable(view.home)) &&
      this.canDockContainer(view.container, this.area(id));
  }

  containerArea(id: string): ViewArea | undefined {
    return this.groups.get(id)?.area;
  }

  isViewMount(id: string): boolean {
    const group = this.groups.get(id);
    return !!group?.policy.explicitMembers && group.nextHomePosition === 0;
  }

  hasView(id: string): boolean {
    return this.entries.has(id);
  }

  viewAvailable(id: string): boolean {
    const view = this.entries.get(id);
    return !!view && this.containerAvailable(view.home) &&
      this.containerAvailable(view.container);
  }

  hostManaged(id: string): boolean {
    const view = this.entries.get(id);
    return !!view && !!this.groups.get(view.home)?.policy.hostManaged;
  }

  viewTitle(id: string): string {
    const definition = this.entries.get(id)?.definition;
    return definition ? definition.title || id : "";
  }

  setViewTitle(id: string, title: string): boolean {
    const view = this.entries.get(id);
    if (!view || view.definition.title === title) return false;
    view.definition = { ...view.definition, title };
    return true;
  }

  containerTitle(id: string): string {
    const group = this.groups.get(id);
    return group ? group.title || (group.loose ? this.viewTitle(id) : id) : "";
  }

  selectContainer(area: ViewArea, id: string): boolean {
    if (this.containerArea(id) !== area || !this.preferredView(id)) {
      return false;
    }
    const region = this.region(area);
    region.missingSelection = "";
    region.selected = id;
    this.setCollapsed(area, false);
    return true;
  }

  reset(): void {
    this.regions = freshRegions();
    this.alignment = "FullWidth";
    this.panel = "Bottom";
    this.activity = "Side";
    this.sidebar = "Left";
    this.missingContainers = [];
    this.missingViews = [];
    for (const group of this.groups.values()) {
      group.area = group.home;
      group.preferred = "";
      group.members = [];
      group.stacked = group.defaultStacked;
      this.region(group.area).containers.push(group.id);
    }
    for (const view of this.entries.values()) {
      view.container = view.home;
      view.open = view.definition.openByDefault ?? true;
      view.collapsed = false;
      view.weight = 1;
      this.groups.get(view.home)!.members.push(view.id);
    }
    for (const group of this.groups.values()) {
      group.members.sort((a, b) =>
        this.entries.get(a)!.homePosition - this.entries.get(b)!.homePosition
      );
    }
  }

  area(id: string): ViewArea {
    const area = this.containerArea(this.container(id));
    if (!area) throw new RangeError("Unknown view: " + id);
    return area;
  }

  place(id: string, area: ViewArea): void {
    this.moveContainer(this.container(id), area);
  }

  moveContainer(id: string, area: ViewArea, position?: number): boolean {
    const group = this.groups.get(id);
    if (!group || !this.regions.has(area) || !allowsArea(group, area)) return false;
    if (group.area === area && position === undefined) return true;
    const source = this.region(group.area);
    const target = this.region(area);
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

  private populated(group: Container): boolean {
    if (!group.available) return false;
    for (const member of group.members) {
      if (group.policy.hostManaged ? this.open(member) : this.viewAvailable(member)) return true;
    }
    return false;
  }

  private firstPopulatedContainer(area: ViewArea) {
    return this.region(area).containers.find((id) => this.populated(this.groups.get(id)!));
  }

  hasViews(area: ViewArea): boolean {
    return this.firstPopulatedContainer(area) !== undefined;
  }

  // Resolve in saved order, but crossing only dormant siblings is not a visible drop.
  private insertionIndex(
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
      if (kind === "view" ? this.open(order[i]) : this.populated(this.groups.get(order[i])!)) return position;
    }
    return;
  }

  private containerPlacement(
    id: string,
    area: ViewArea,
    anchorId: string | undefined,
    after: boolean,
  ): number | undefined {
    const group = this.groups.get(id);
    if (!group?.available || group.policy.hostManaged || !collapsible(area) || !allowsArea(group, area)) return;
    if (anchorId) {
      const anchor = this.groups.get(anchorId);
      if (!anchor?.available || anchor.policy.hostManaged) return;
    }
    const order = this.region(area).containers;
    if (anchorId === undefined) return order.length;
    return this.insertionIndex("container", order, id, anchorId, after);
  }

  // Omit the anchor to query area eligibility; pass "" for an exact append.
  canPlaceContainer(id: string, area: ViewArea, anchorId?: string, after = false): boolean {
    return this.containerPlacement(id, area, anchorId, after) !== undefined;
  }

  placeContainer(id: string, area: ViewArea, anchorId = "", after = false): boolean {
    const position = this.containerPlacement(id, area, anchorId, after);
    if (position === undefined || !this.moveContainer(id, area, position)) return false;
    this.selectContainer(area, id);
    return true;
  }

  canMoveView(id: string, container: string): boolean {
    const view = this.entries.get(id);
    const target = this.groups.get(container);
    if (!view || !target || target.policy.hostManaged || this.hostManaged(id)) return false;
    if (container === view.container || container === view.home) return true;
    if (view.definition.fixedContainer || target.policy.privateViews) {
      return false;
    }
    const targets = view.definition.moveTargets;
    return targets?.length
      ? targets.includes(container)
      : !target.policy.explicitMembers &&
        !this.groups.get(view.home)!.policy.privateViews;
  }

  private acceptsView(view: View, target: Container): boolean {
    return target.available && collapsible(target.area) &&
      (target.area === this.containerArea(view.container) || !!view.definition.moveTargets?.length) &&
      this.canMoveView(view.id, target.id);
  }

  viewDestinations(id: string): string[] {
    const destinations: string[] = [];
    const view = this.entries.get(id);
    if (!view || !this.viewAvailable(id)) return destinations;
    const add = (container: string) => {
      const target = this.groups.get(container);
      if (target && container !== view.container && this.acceptsView(view, target)) {
        destinations.push(container);
      }
    };
    if (view.definition.moveTargets?.length) {
      add(view.home);
      for (const target of view.definition.moveTargets) {
        if (!destinations.includes(target)) add(target);
      }
    } else {
      for (const target of this.region(this.area(id)).containers) add(target);
    }
    return destinations;
  }

  homeIn(id: string, area: ViewArea): string {
    const view = this.entries.get(id);
    return view && !this.hostManaged(id) && this.viewAvailable(id) &&
        collapsible(area) && this.containerArea(view.home) === area
      ? view.home
      : "";
  }

  private viewPlacement(
    id: string,
    container: string,
    anchorId: string,
    after: boolean,
  ): number | undefined {
    const view = this.entries.get(id);
    const target = this.groups.get(container);
    if (!view || !target || !this.viewAvailable(id) || !this.acceptsView(view, target)) return;
    if (anchorId && !this.open(anchorId)) return;
    return this.insertionIndex("view", target.members, id, anchorId, after);
  }

  canPlaceView(id: string, container: string, anchorId = "", after = false): boolean {
    return this.viewPlacement(id, container, anchorId, after) !== undefined;
  }

  placeView(id: string, container: string, anchorId = "", after = false): boolean {
    const position = this.viewPlacement(id, container, anchorId, after);
    if (position === undefined) return false;
    const reorderStack = this.container(id) === container && this.stacked(container);
    if (!this.moveView(id, container, position)) return false;
    if (reorderStack) this.prefer(id);
    else this.reveal(id);
    return true;
  }

  moveView(id: string, container: string, position = Infinity): boolean {
    if (!this.canMoveView(id, container)) return false;
    const view = this.entries.get(id)!;
    const source = this.groups.get(view.container)!;
    const target = this.groups.get(container)!;
    source.members.splice(source.members.indexOf(id), 1);
    if (source !== target && source.preferred === id) source.preferred = "";
    target.members.splice(clamp(position, 0, target.members.length), 0, id);
    view.container = container;
    for (const missing of this.missingContainers) {
      const index = missing.members.findIndex(([, member]) => member === id);
      if (index >= 0) missing.members.splice(index, 1);
    }
    return true;
  }

  private containerHomePosition(group: Container): number {
    let position = 0;
    for (const sibling of this.groups.values()) {
      if (sibling === group) break;
      if (sibling.home === group.home && sibling.area === group.home) position++;
    }
    return position;
  }

  canResetContainerLocation(id: string): boolean {
    const group = this.groups.get(id);
    return !!group?.available && !group.policy.hostManaged && collapsible(group.home) &&
      (group.area !== group.home ||
        this.region(group.home).containers[this.containerHomePosition(group)] !== id);
  }

  resetContainerLocation(id: string): boolean {
    const group = this.groups.get(id);
    return !!group && this.moveContainer(id, group.home, this.containerHomePosition(group));
  }

  private viewHomePosition(view: View, home: Container): number {
    let position = 0;
    for (const id of home.members) {
      const other = this.entries.get(id)!;
      if (other.home === view.home && other.homePosition < view.homePosition) position++;
    }
    return position;
  }

  canResetViewLocation(id: string): boolean {
    const view = this.entries.get(id);
    if (!view || !this.viewAvailable(id) || this.hostManaged(id)) return false;
    const home = this.groups.get(view.home)!;
    const moved = home.id !== view.container;
    if (home.loose && home.members.length === (moved ? 0 : 1)) {
      return collapsible(home.home) && (moved || this.canResetContainerLocation(home.id));
    }
    return collapsible(home.area) && (moved || home.members[this.viewHomePosition(view, home)] !== id);
  }

  resetViewLocation(id: string): void {
    const view = this.entries.get(id);
    if (!view) return;
    const home = this.groups.get(view.home)!;
    if (!this.moveView(id, home.id, this.viewHomePosition(view, home))) return;
    if (home.loose && home.members.length === 1) this.resetContainerLocation(home.id);
  }

  container(id: string): string {
    return this.entries.get(id)?.container ?? "";
  }

  containers(area: ViewArea, populatedOnly = false): string[] {
    return this.region(area).containers.filter((id) => {
      const group = this.groups.get(id)!;
      return populatedOnly || group.policy.hostManaged ? this.populated(group) : group.available;
    });
  }

  views(container: string, openOnly = false): string[] {
    return this.groups.get(container)?.members.filter((id) =>
      openOnly ? this.open(id) : this.viewAvailable(id)
    ) ?? [];
  }

  availableViews(): string[] {
    const ids: string[] = [];
    for (const [id, view] of this.entries) {
      if (!this.groups.get(view.home)!.policy.hostManaged && this.viewAvailable(id)) ids.push(id);
    }
    return ids;
  }

  preferredView(container: string): string {
    const group = this.groups.get(container);
    if (!group?.available) return "";
    return this.open(group.preferred)
      ? group.preferred
      : group.members.find((id) => this.open(id)) ?? "";
  }

  private preferredContainer(area: ViewArea): string {
    const region = this.region(area);
    return this.preferredView(region.selected)
      ? region.selected
      : region.containers.find((id) => this.preferredView(id)) ?? "";
  }

  selectedContainer(area: ViewArea): string {
    return this.collapsed(area) ? "" : this.preferredContainer(area);
  }

  // Collapsing a dock keeps its selection. Only reopen a closed view if none are open.
  areaToggleContainer(area: ViewArea): string {
    return this.preferredContainer(area) || this.firstPopulatedContainer(area) || "";
  }

  prefer(id: string): void {
    if (!this.viewAvailable(id)) return;
    const group = this.groups.get(this.container(id))!;
    group.preferred = id;
    const region = this.region(group.area);
    region.selected = group.id;
    region.missingSelection = "";
  }

  reveal(id: string): void {
    if (!this.viewAvailable(id)) return;
    const view = this.entries.get(id)!;
    view.open = true;
    view.collapsed = false;
    this.setCollapsed(this.area(id), false);
    this.prefer(id);
  }

  viewToReveal(id: string): string {
    const group = this.groups.get(id);
    if (!group?.available) return "";
    const view = this.preferredView(id);
    if (view || group.policy.hostManaged) return view;
    if (this.viewAvailable(group.preferred)) return group.preferred;
    return group.members.find((member) => this.viewAvailable(member)) ?? "";
  }

  revealContainer(id: string): string {
    const view = this.viewToReveal(id);
    if (view) this.reveal(view);
    return view;
  }

  close(id: string): void {
    const view = this.entries.get(id);
    if (view) view.open = false;
  }

  open(id: string): boolean {
    return !!this.entries.get(id)?.open && this.viewAvailable(id);
  }

  visible(id: string): boolean {
    return this.open(id) && !this.collapsed(this.area(id));
  }

  setViewCollapsed(id: string, collapsed: boolean): void {
    const view = this.entries.get(id);
    if (view) view.collapsed = collapsed;
  }

  viewCollapsed(id: string): boolean {
    return this.entries.get(id)?.collapsed ?? false;
  }

  setStacked(id: string, stacked: boolean): boolean {
    const group = this.groups.get(id);
    if (!group) return false;
    group.stacked = stacked;
    return true;
  }

  stacked(id: string): boolean {
    return this.groups.get(id)?.stacked ?? false;
  }

  stackWeight(id: string): number {
    return this.entries.get(id)?.weight ?? 1;
  }

  setStackFractions(fractions: Readonly<Record<string, number>>): void {
    // Validate every affected stack before resizing any, including closed panes.
    const pending: { members: string[]; scale: number; fallback: number }[] = [];
    for (const { stacked, members } of this.groups.values()) {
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
      if (remaining && sum >= 1) throw new RangeError("No space for remaining stack members");
      pending.push({
        members,
        scale: remaining ? members.length : members.length / sum,
        fallback: remaining ? (1 - sum) / remaining : 0,
      });
    }
    for (const { members, scale, fallback } of pending) {
      for (const id of members) {
        const share = Object.hasOwn(fractions, id) ? fractions[id] : fallback;
        this.entries.get(id)!.weight = clamp(share * scale, MIN_WEIGHT, MAX_WEIGHT);
      }
    }
  }

  resizeStackPair(first: string, second: string, fraction: number): boolean {
    const a = this.entries.get(first);
    const b = this.entries.get(second);
    if (
      !a || !b || a === b || a.container !== b.container ||
      !Number.isFinite(fraction) || a.collapsed || !this.open(first)
    ) return false;
    const group = this.groups.get(a.container)!;
    if (!group.stacked || this.collapsed(group.area)) return false;
    let next = group.members.indexOf(first) + 1;
    for (; next < group.members.length; next++) {
      const id = group.members[next];
      if (this.open(id) && !this.viewCollapsed(id)) break;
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

  setCollapsed(area: ViewArea, collapsed: boolean): void {
    if (collapsible(area)) this.region(area).collapsed = collapsed;
  }

  collapsed(area: ViewArea): boolean {
    return collapsible(area) && this.region(area).collapsed;
  }

  preferred(area: ViewArea): string {
    return this.preferredView(this.preferredContainer(area));
  }

  selected(area: ViewArea): string {
    return this.collapsed(area) ? "" : this.preferred(area);
  }

  extent(area: ViewArea): PanelSize {
    return { ...this.region(area).extent };
  }

  setExtent(area: ViewArea, size: PanelSize): void {
    if (!Number.isFinite(size.fraction)) return;
    this.region(area).extent = {
      fraction: clamp(size.fraction, 0, 1),
      maximized: size.maximized,
    };
  }

  panelAlignment(): PanelAlignment {
    return this.alignment;
  }
  setPanelAlignment(value: PanelAlignment): void {
    this.alignment = value;
  }
  panelPosition(): PanelPosition {
    return this.panel;
  }
  setPanelPosition(value: PanelPosition): void {
    this.panel = value;
  }
  activityBarPosition(): ActivityBarPosition {
    return this.activity;
  }
  setActivityBarPosition(value: ActivityBarPosition): void {
    this.activity = value;
  }
  sideBarPosition(): SideBarPosition {
    return this.sidebar;
  }
  setSideBarPosition(value: SideBarPosition): void {
    this.sidebar = value;
  }

  clone(): ViewLayout {
    // Definitions, policies and extents are replaced, never edited in place.
    const copy = Object.assign(new ViewLayout(), this);
    copy.entries = new Map();
    for (const [id, view] of this.entries) copy.entries.set(id, { ...view });
    copy.groups = new Map();
    for (const [id, group] of this.groups) {
      copy.groups.set(id, { ...group, members: group.members.slice() });
    }
    copy.regions = new Map();
    for (const [area, region] of this.regions) {
      copy.regions.set(area, { ...region, containers: region.containers.slice() });
    }
    copy.missingContainers = this.missingContainers.map((group) => ({
      ...group, members: group.members.slice(),
    }));
    copy.missingViews = this.missingViews.slice();
    return copy;
  }

  // Identity within a fixed registration set. Portable snapshots round sizes
  // and deliberately omit availability and the live/dormant selection split.
  stateKey(): string {
    return JSON.stringify([
      this.panel, this.alignment, this.activity, this.sidebar,
      Array.from(this.regions.values(), (area) => [
        area.collapsed, area.extent.fraction, area.extent.maximized,
        area.selected, area.missingSelection, area.containers,
      ]),
      Array.from(this.groups.values(), (group) => [
        group.id, group.available, group.stacked, group.preferred, group.members,
      ]),
      Array.from(this.entries.values(), (view) => [
        view.id, view.open, view.collapsed, view.weight,
      ]),
      this.missingContainers, this.missingViews,
    ]);
  }

  serialize(): string {
    const v4 = this.panel !== "Bottom" || this.alignment === "Left" ||
      this.alignment === "Right" ||
      this.activity !== "Side" || this.sidebar !== "Left";
    const stacks = v4 ||
      [...this.groups.values()].some((group) =>
        group.stacked || group.defaultStacked
      ) ||
      this.missingContainers.some((group) => group.stacked) ||
      [...this.entries.values(), ...this.missingViews].some((view) =>
        view.weight !== 1
      );
    const alignment = enumToken(ALIGNMENTS, this.alignment);
    const tokens: (string | number)[] = [];
    if (v4) {
      tokens.push(
        "rmlui-visual-layout/4",
        enumToken(PANEL_POSITIONS, this.panel),
        alignment,
        enumToken(ACTIVITY_POSITIONS, this.activity),
        enumToken(SIDEBAR_POSITIONS, this.sidebar),
      );
    } else if (stacks) tokens.push("rmlui-visual-layout/3", alignment);
    else if (alignment === "editor") {
      tokens.push("rmlui-visual-layout/2", alignment);
    } else tokens.push("rmlui-visual-layout/1");

    // Keep a relocated view's saved mount while its provider is missing,
    // even though its live presentation falls back to the home container.
    let dormant: Set<string> | undefined;
    for (const group of this.missingContainers) {
      if (this.groups.has(group.id)) continue;
      for (const [, id] of group.members) (dormant ??= new Set()).add(id);
    }
    const groups = new Map<ViewArea, SavedContainer[]>();
    for (const area of VIEW_AREAS) {
      const region = this.region(area);
      tokens.push(
        +region.collapsed,
        writeFloat(region.extent.fraction),
        +region.extent.maximized,
        writeId(region.selected || region.missingSelection),
      );
      groups.set(
        area,
        region.containers.map((id) => {
          const group = this.groups.get(id)!;
          return {
            id,
            preferred: group.preferred,
            members: dormant ? group.members.filter((id) => !dormant.has(id)) : [...group.members],
            stacked: group.stacked,
          };
        }),
      );
    }
    for (const missing of this.missingContainers) {
      const area = groups.get(this.containerArea(missing.id) ?? missing.area)!;
      let group = area.find(({ id }) => id === missing.id);
      if (!group) {
        group = {
          id: missing.id,
          preferred: "",
          members: [],
          stacked: missing.stacked,
        };
        area.splice(missing.position, 0, group);
      }
      for (const [position, member] of missing.members) {
        if (this.groups.has(missing.id) && this.hasView(member)) continue;
        group.members.splice(position, 0, member);
        if (!group.preferred && missing.preferred === member) {
          group.preferred = member;
        }
      }
    }
    tokens.push(
      [...groups.values()].reduce((count, area) => count + area.length, 0),
    );
    for (const [index, area] of VIEW_AREAS.entries()) {
      for (const group of groups.get(area)!) {
        tokens.push(index, writeId(group.id), writeId(group.preferred));
        if (stacks) tokens.push(+group.stacked);
        tokens.push(group.members.length);
        for (const member of group.members) tokens.push(writeId(member));
      }
    }
    const views = [
      ...this.entries.values(),
      ...this.missingViews.filter(({ id }) => !this.hasView(id)),
    ];
    tokens.push(views.length);
    for (const view of views) {
      tokens.push(writeId(view.id), +view.open, +view.collapsed);
      if (stacks) tokens.push(writeFloat(view.weight));
    }
    return tokens.join(" ");
  }

  restore(serialized: string): boolean {
    const next = this.clone();
    next.reset();
    try {
      next.readSnapshot(new SnapshotReader(serialized));
    } catch (error) {
      if (error instanceof SyntaxError || error instanceof TypeError) {
        return false;
      }
      throw error;
    }
    Object.assign(this, next);
    return true;
  }

  private readSnapshot(reader: SnapshotReader): void {
    const version = reader.token();
    const v4 = version === "rmlui-visual-layout/4";
    const stacks = v4 || version === "rmlui-visual-layout/3";
    if (v4) {
      this.panel = reader.enumValue(PANEL_POSITIONS);
      this.alignment = reader.enumValue(ALIGNMENTS);
      this.activity = reader.enumValue(ACTIVITY_POSITIONS);
      this.sidebar = reader.enumValue(SIDEBAR_POSITIONS);
    } else if (stacks) {
      this.alignment = reader.enumValue({
        full: "FullWidth",
        editor: "EditorWidth",
      });
    } else if (version === "rmlui-visual-layout/2") {
      this.alignment = reader.enumValue({ editor: "EditorWidth" });
    } else if (version !== "rmlui-visual-layout/1") {
      throw new SyntaxError("Unknown layout snapshot version");
    }

    const selections = VIEW_AREAS.map((area) => {
      this.setCollapsed(area, reader.flag());
      this.setExtent(area, {
        fraction: reader.number(0, 1),
        maximized: reader.flag(),
      });
      return reader.id();
    });

    const positions = VIEW_AREAS.map(() => 0);
    const savedPositions = VIEW_AREAS.map(() => 0);
    const namedGroups = new Set<string>();
    const assignedViews = new Set<string>();
    const groupCount = reader.count();
    for (let i = 0; i < groupCount; i++) {
      const index = reader.count();
      const area = VIEW_AREAS[index];
      if (!area) throw new SyntaxError("Invalid layout area");
      const id = uniqueId(reader.id(), namedGroups);
      const preferred = reader.id();
      const stacked = stacks && reader.flag();
      const count = reader.count();
      const group = this.groups.get(id);
      if (group && this.moveContainer(id, area, positions[index])) {
        positions[index]++;
      }
      const missing: MissingContainer = {
        id,
        preferred,
        area,
        position: savedPositions[index]++,
        stacked,
        members: [],
      };
      let position = 0;
      for (let j = 0; j < count; j++) {
        const member = uniqueId(reader.id(), assignedViews);
        if (group && this.moveView(member, id, position)) position++;
        else if ((!group && !this.hostManaged(member)) || !this.hasView(member)) missing.members.push([j, member]);
      }
      if (!group || missing.members.length) {
        this.missingContainers.push(missing);
      }
      if (group) {
        // Versions without stacks are only written while every container shows tabs.
        group.stacked = stacked;
        if (this.container(preferred) === id) group.preferred = preferred;
      }
    }

    const namedViews = new Set<string>();
    const viewCount = reader.count();
    for (let i = 0; i < viewCount; i++) {
      const id = uniqueId(reader.id(), namedViews);
      const flags = {
        id,
        open: reader.flag(),
        collapsed: reader.flag(),
        weight: stacks ? reader.number(MIN_WEIGHT, MAX_WEIGHT) : 1,
      };
      const view = this.entries.get(id);
      if (view) Object.assign(view, flags);
      else this.missingViews.push(flags);
    }
    if (!reader.done) throw new SyntaxError("Trailing layout snapshot data");
    for (const [index, area] of VIEW_AREAS.entries()) {
      const id = selections[index];
      if (this.containerArea(id) === area) this.region(area).selected = id;
      else if (!this.groups.has(id) && namedGroups.has(id)) {
        this.region(area).missingSelection = id;
      }
    }
  }
}
