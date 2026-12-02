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

export const VIEW_AREAS = [
  "PrimarySideBar",
  "SecondarySideBar",
  "Panel",
  "Editor",
  "Floating",
] as const;
const PANEL_POSITIONS = {
  bottom: "Bottom",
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

function collapsible(area: ViewArea): boolean {
  return area !== "Editor" && area !== "Floating";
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
    if (!id || this.groups.has(id) || !this.regions.has(defaultArea)) {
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

  containerArea(id: string): ViewArea | undefined {
    return this.groups.get(id)?.area;
  }

  hasView(id: string): boolean {
    return this.entries.has(id);
  }

  viewAvailable(id: string): boolean {
    const view = this.entries.get(id);
    return !!view && this.containerAvailable(view.home) &&
      this.containerAvailable(view.container);
  }

  viewTitle(id: string): string {
    const definition = this.entries.get(id)?.definition;
    return definition ? definition.title || id : "";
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
    if (
      !group || !this.regions.has(area) ||
      (group.policy.fixedArea && area !== group.home)
    ) return false;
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

  canMoveView(id: string, container: string): boolean {
    const view = this.entries.get(id);
    const target = this.groups.get(container);
    if (!view || !target) return false;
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

  moveView(id: string, container: string, position = Infinity): boolean {
    if (!this.canMoveView(id, container)) return false;
    const view = this.entries.get(id)!;
    const source = this.groups.get(view.container)!;
    const target = this.groups.get(container)!;
    source.members.splice(source.members.indexOf(id), 1);
    if (source !== target && source.preferred === id) source.preferred = "";
    target.members.splice(clamp(position, 0, target.members.length), 0, id);
    view.container = container;
    return true;
  }

  resetViewLocation(id: string): void {
    const view = this.entries.get(id);
    if (!view) return;
    const home = this.groups.get(view.home)!;
    const before = home.members.filter((id) => {
      const other = this.entries.get(id)!;
      return other.home === view.home && other.homePosition < view.homePosition;
    }).length;
    this.moveView(id, home.id, before);
    if (home.loose && home.members.length === 1) {
      const keys = [...this.groups.keys()];
      const earlier = new Set(keys.slice(0, keys.indexOf(home.id)));
      const position = this.region(home.home).containers.filter((id) =>
        earlier.has(id) && this.groups.get(id)!.home === home.home
      ).length;
      this.moveContainer(home.id, home.home, position);
    }
  }

  container(id: string): string {
    return this.entries.get(id)?.container ?? "";
  }

  containers(area: ViewArea): string[] {
    return this.region(area).containers.filter((id) =>
      this.containerAvailable(id)
    );
  }

  views(container: string): string[] {
    return this.groups.get(container)?.members.filter((id) =>
      this.viewAvailable(id)
    ) ?? [];
  }

  availableViews(): string[] {
    return [...this.entries.keys()].filter((id) => this.viewAvailable(id));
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

  revealContainer(id: string): string {
    const group = this.groups.get(id);
    if (!group?.available) return "";
    const view = this.preferredView(id) ||
      (this.viewAvailable(group.preferred)
        ? group.preferred
        : group.members.find((member) => this.viewAvailable(member)) ?? "");
    this.reveal(view);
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

  resizeStackPair(first: string, second: string, fraction: number): boolean {
    const a = this.entries.get(first);
    const b = this.entries.get(second);
    if (
      !a || !b || a === b || a.container !== b.container ||
      !Number.isFinite(fraction)
    ) return false;
    const group = this.groups.get(a.container)!;
    if (!group.stacked || this.collapsed(group.area)) return false;
    const expanded = group.members.filter((id) =>
      this.open(id) && !this.viewCollapsed(id)
    );
    const index = expanded.indexOf(first);
    if (index < 0 || expanded[index + 1] !== second) return false;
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
    return Object.assign(new ViewLayout(), structuredClone({ ...this }));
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
            members: [...group.members],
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
        if (this.hasView(member)) continue;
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
        else if (!this.hasView(member)) missing.members.push([j, member]);
      }
      if (!group || missing.members.length) {
        this.missingContainers.push(missing);
      }
      if (group) {
        if (stacks) group.stacked = stacked;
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
