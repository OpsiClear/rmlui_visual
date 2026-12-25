import { VIEW_AREAS } from "../../protocol/generated/contracts.ts";
import type { ViewArea } from "../types.ts";
import {
  moveContainerInState,
  moveViewInState,
} from "./viewLayoutPlacement.ts";
import {
  ACTIVITY_POSITIONS,
  ALIGNMENTS,
  cloneLayoutState,
  containerAreaOf,
  containerOf,
  hostManagedOf,
  MAX_WEIGHT,
  MIN_WEIGHT,
  type MissingContainer,
  PANEL_POSITIONS,
  regionOf,
  resetLayoutState,
  type SavedContainer,
  setAreaCollapsedOf,
  setExtentOf,
  SIDEBAR_POSITIONS,
  type ViewLayoutState,
} from "./viewLayoutTypes.ts";

const encoder = new TextEncoder();
const decoder = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true });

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

export function serializeLayoutState(state: ViewLayoutState): string {
  const v4 = state.panel !== "Bottom" || state.alignment === "Left" ||
    state.alignment === "Right" ||
    state.activity !== "Side" || state.sidebar !== "Left";
  const stacks = v4 ||
    [...state.groups.values()].some((group) =>
      group.stacked || group.defaultStacked
    ) ||
    state.missingContainers.some((group) => group.stacked) ||
    [...state.entries.values(), ...state.missingViews].some((view) =>
      view.weight !== 1
    );
  const alignment = enumToken(ALIGNMENTS, state.alignment);
  const tokens: (string | number)[] = [];
  if (v4) {
    tokens.push(
      "rmlui-visual-layout/4",
      enumToken(PANEL_POSITIONS, state.panel),
      alignment,
      enumToken(ACTIVITY_POSITIONS, state.activity),
      enumToken(SIDEBAR_POSITIONS, state.sidebar),
    );
  } else if (stacks) tokens.push("rmlui-visual-layout/3", alignment);
  else if (alignment === "editor") {
    tokens.push("rmlui-visual-layout/2", alignment);
  } else tokens.push("rmlui-visual-layout/1");

  // Keep a relocated view's saved mount while its provider is missing,
  // even though its live presentation falls back to the home container.
  let dormant: Set<string> | undefined;
  for (const group of state.missingContainers) {
    if (state.groups.has(group.id)) continue;
    for (const [, id] of group.members) (dormant ??= new Set()).add(id);
  }
  const groups = new Map<ViewArea, SavedContainer[]>();
  for (const area of VIEW_AREAS) {
    const region = regionOf(state, area);
    tokens.push(
      +region.collapsed,
      writeFloat(region.extent.fraction),
      +region.extent.maximized,
      writeId(region.selected || region.missingSelection),
    );
    groups.set(
      area,
      region.containers.map((id) => {
        const group = state.groups.get(id)!;
        return {
          id,
          preferred: group.preferred,
          members: dormant
            ? group.members.filter((member) => !dormant.has(member))
            : [...group.members],
          stacked: group.stacked,
        };
      }),
    );
  }
  for (const missing of state.missingContainers) {
    const area = groups.get(containerAreaOf(state, missing.id) ?? missing.area)!;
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
      if (state.groups.has(missing.id) && state.entries.has(member)) continue;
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
    ...state.entries.values(),
    ...state.missingViews.filter(({ id }) => !state.entries.has(id)),
  ];
  tokens.push(views.length);
  for (const view of views) {
    tokens.push(writeId(view.id), +view.open, +view.collapsed);
    if (stacks) tokens.push(writeFloat(view.weight));
  }
  return tokens.join(" ");
}

function readSnapshot(state: ViewLayoutState, reader: SnapshotReader): void {
  const version = reader.token();
  const v4 = version === "rmlui-visual-layout/4";
  const stacks = v4 || version === "rmlui-visual-layout/3";
  if (v4) {
    state.panel = reader.enumValue(PANEL_POSITIONS);
    state.alignment = reader.enumValue(ALIGNMENTS);
    state.activity = reader.enumValue(ACTIVITY_POSITIONS);
    state.sidebar = reader.enumValue(SIDEBAR_POSITIONS);
  } else if (stacks) {
    state.alignment = reader.enumValue({
      full: "FullWidth",
      editor: "EditorWidth",
    });
  } else if (version === "rmlui-visual-layout/2") {
    state.alignment = reader.enumValue({ editor: "EditorWidth" });
  } else if (version !== "rmlui-visual-layout/1") {
    throw new SyntaxError("Unknown layout snapshot version");
  }

  const selections = VIEW_AREAS.map((area) => {
    setAreaCollapsedOf(state, area, reader.flag());
    setExtentOf(state, area, {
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
    const group = state.groups.get(id);
    if (group && moveContainerInState(state, id, area, positions[index])) {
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
      if (group && moveViewInState(state, member, id, position)) position++;
      else if (
        (!group && !hostManagedOf(state, member)) || !state.entries.has(member)
      ) {
        missing.members.push([j, member]);
      }
    }
    if (!group || missing.members.length) {
      state.missingContainers.push(missing);
    }
    if (group) {
      // Versions without stacks are only written while every container shows tabs.
      group.stacked = stacked;
      if (containerOf(state, preferred) === id) group.preferred = preferred;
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
    const view = state.entries.get(id);
    if (view) Object.assign(view, flags);
    else state.missingViews.push(flags);
  }
  if (!reader.done) throw new SyntaxError("Trailing layout snapshot data");
  for (const [index, area] of VIEW_AREAS.entries()) {
    const id = selections[index];
    if (containerAreaOf(state, id) === area) regionOf(state, area).selected = id;
    else if (!state.groups.has(id) && namedGroups.has(id)) {
      regionOf(state, area).missingSelection = id;
    }
  }
}

export function restoreLayoutState(
  state: ViewLayoutState,
  serialized: string,
): ViewLayoutState | undefined {
  const next = cloneLayoutState(state);
  resetLayoutState(next);
  try {
    readSnapshot(next, new SnapshotReader(serialized));
  } catch (error) {
    if (error instanceof SyntaxError || error instanceof TypeError) {
      return undefined;
    }
    throw error;
  }
  return next;
}
