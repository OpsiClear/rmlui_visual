import { language, t } from "../workbench/locale.ts";
import type { CollectionRow, QuickPickItem } from "../workbench/types.ts";

export interface CollectionFacet {
  /** Unique within the collection, nonempty and without a colon. */
  id: string;
  /** English name, translated when shown. */
  label: string;
  key(index: number): string;
  /** Called only for the first occurrence of each key, including the empty key. */
  display(index: number): string;
}

export interface CollectionFacetGroup {
  readonly id: string;
  readonly label: string;
  readonly indices: readonly number[];
}

export interface CollectionFacets {
  /** Index the source once, clearing filters and grouping by the first facet. */
  reset(size: number, axes: readonly CollectionFacet[]): void;
  /** Groups in first-match order, containing absolute source indices. */
  groups(): readonly CollectionFacetGroup[];
  control(): CollectionRow;
  choices(): QuickPickItem[];
  /** Accept only a currently available picker choice. */
  apply(id: string): boolean;
  /** Remove all filters without changing the grouping. */
  clear(): void;
}

interface Value {
  id: string;
  label: string;
  count: number;
}

interface Axis {
  groupId: string;
  label: string;
  ordinals: Uint32Array;
  values: Value[];
  available: number;
  selected?: number;
}

function indexAxis(size: number, facet: CollectionFacet): Axis {
  const ordinals = new Uint32Array(size);
  const keys = new Map<string, number>();
  const values: Value[] = [];
  for (let i = 0; i < size; i++) {
    const key = facet.key(i);
    let ordinal = keys.get(key);
    if (ordinal === undefined) {
      ordinal = values.length;
      keys.set(key, ordinal);
      values.push({ id: `${facet.id}:${key}`, label: facet.display(i), count: 0 });
    }
    ordinals[i] = ordinal;
  }
  return { groupId: `facet:group:${facet.id}`, label: facet.label, ordinals, values, available: 0 };
}

function count(axis: Axis, index: number) {
  if (++axis.values[axis.ordinals[index]].count === 1) axis.available++;
}

function selectable(axis: Axis, ordinal: number) {
  return axis.selected === ordinal ||
    (axis.values[ordinal].count > 0 && (axis.selected !== undefined || axis.available > 1));
}

const filterPrefix = "facet:filter:";

/** Single choice per facet, intersected across facets. No source records or callbacks are retained. */
export function createCollectionFacets(): CollectionFacets {
  let axes: Axis[] = [];
  let grouping: Axis | undefined;
  let filters: Axis[] = [];
  let groups: CollectionFacetGroup[] = [];
  let items: QuickPickItem[] | undefined;
  let itemsLocale = "";
  let summary: Pick<CollectionRow, "detail" | "badge"> | undefined;

  function reset(size: number, facets: readonly CollectionFacet[]) {
    if (!Number.isSafeInteger(size) || size < 0 || size > 0xffffffff) {
      throw new RangeError("Invalid collection size");
    }
    if (size && !facets.length) throw new Error("Expected a collection facet");
    const ids = new Set<string>();
    for (const facet of facets) {
      if (!facet.id || facet.id.includes(":") || ids.has(facet.id)) {
        throw new Error(`Invalid collection facet ID: ${facet.id}`);
      }
      if (typeof facet.key !== "function" || typeof facet.display !== "function") {
        throw new TypeError(`Missing collection facet callback: ${facet.id}`);
      }
      ids.add(facet.id);
    }
    axes = facets.map((facet) => indexAxis(size, facet));
    grouping = axes[0];
    project(true);
  }

  function project(recount: boolean) {
    items = undefined;
    groups = [];
    if (recount) {
      filters = axes.filter((axis) => axis.selected !== undefined);
      for (const axis of axes) {
        axis.available = 0;
        for (const value of axis.values) value.count = 0;
      }
      summary = undefined;
    }
    if (!grouping) return;
    const members: number[][] = [];
    const total = grouping.ordinals.length;
    let matched = 0;
    records: for (let i = 0; i < total; i++) {
      // A row rejected by exactly one filter still counts toward alternatives on that axis.
      let rejected: Axis | undefined;
      for (const axis of filters) {
        if (axis.ordinals[i] === axis.selected) continue;
        if (!recount || rejected) continue records;
        rejected = axis;
      }
      if (rejected) {
        count(rejected, i);
        continue;
      }
      if (recount) for (const axis of axes) count(axis, i);
      const ordinal = grouping.ordinals[i];
      let indices = members[ordinal];
      if (!indices) {
        const { id, label } = grouping.values[ordinal];
        members[ordinal] = indices = [];
        groups.push({ id, label, indices });
      }
      indices.push(i);
      matched++;
    }
    if (recount && filters.length) {
      summary = {
        detail: filters.map((axis) => axis.values[axis.selected!].label).join(" · "),
        badge: `${matched}/${total}`,
      };
    }
  }

  function choices(): QuickPickItem[] {
    if (items && itemsLocale === language()) return items;
    itemsLocale = language();
    items = [];
    if (filters.length) {
      items.push({ id: "facet:clear", title: t("Clear filters"), category: "", detail: "", checked: false });
    }
    for (const axis of axes) {
      items.push({
        id: axis.groupId, title: t("Group by {facet}", { facet: t(axis.label) }), category: "", detail: "",
        checked: axis === grouping,
      });
    }
    for (const axis of axes) {
      const category = t("Filter by {facet}", { facet: t(axis.label) });
      for (let i = 0; i < axis.values.length; i++) {
        if (!selectable(axis, i)) continue;
        const { id, label, count } = axis.values[i];
        items.push({
          id: filterPrefix + id, title: label, category, checked: i === axis.selected,
          detail: count === 1 ? t("1 match") : t("{count} matches", { count }),
        });
      }
    }
    return items;
  }

  function clear() {
    if (!filters.length) return;
    for (const axis of filters) axis.selected = undefined;
    project(true);
  }

  function apply(id: string) {
    if (id === "facet:clear" && filters.length) {
      clear();
      return true;
    }
    if (id.startsWith(filterPrefix)) {
      const key = id.slice(filterPrefix.length);
      for (const axis of axes) {
        const ordinal = axis.values.findIndex((value) => value.id === key);
        if (ordinal < 0) continue;
        if (!selectable(axis, ordinal)) return false;
        axis.selected = axis.selected === ordinal ? undefined : ordinal;
        project(true);
        return true;
      }
      return false;
    }
    const axis = axes.find((axis) => axis.groupId === id);
    if (!axis) return false;
    if (axis !== grouping) {
      grouping = axis;
      project(false);
    }
    return true;
  }

  function control(): CollectionRow {
    return { id: "facet:control", title: t("Filter & group…"), depth: 0, layout: "Inline", ...summary };
  }

  return { reset, groups: () => groups, control, choices, apply, clear };
}
