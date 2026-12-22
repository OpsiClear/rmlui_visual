import {
  batch,
  createEffect,
  createMemo,
  createSignal,
  For,
  onCleanup,
  Show,
} from "solid-js";
import { render } from "solid-js/web";
import { accessibleIconName, stripIcons } from "../icons/iconNames.ts";
import { IconLabel, WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { activate_row } from "../theme/generated/workbenchPolicy.ts";
import { t } from "../workbench/locale.ts";
import type {
  CollectionRow,
  CollectionSnapshot,
  StatusBarItem,
} from "../workbench/types.ts";
import "./collection.css";

export interface CollectionRowAttributes {
  className?: string;
  dataset?: Readonly<Record<string, string | undefined>>;
  title?: string;
}

export interface CollectionInteractionEvent {
  action: "select" | "toggle" | "activate";
  row: CollectionRow;
  additive?: boolean;
  shift?: boolean;
}

export interface CollectionMountOptions {
  snapshot?: CollectionSnapshot;
  /** Derive parent/child ordering, depths, and branch disclosure client-side. */
  autoTree?: boolean;
  /** Default activation policy for snapshots without rowActivation.
   * When enabled, Enter and double click open; Space and click still select.
   */
  rowActivation?: boolean;
  rowAttributes?: (
    row: CollectionRow,
    selected: boolean,
  ) => CollectionRowAttributes | undefined;
  onInteract?: (event: CollectionInteractionEvent) => void;
}

export interface MountedCollection {
  update(snapshot: CollectionSnapshot): void;
  setSelection(ids: readonly string[], primaryId?: string): void;
  toggle(id: string): boolean;
  dispose(): void;
}

export interface StatusBarEntry extends StatusBarItem {
  elementId?: string;
  disabled?: boolean;
  hidden?: boolean;
}

export interface StatusBarMountOptions {
  items?: readonly StatusBarEntry[];
  onAction?: (item: StatusBarEntry) => void;
}

export interface MountedStatusBar {
  update(items: readonly StatusBarEntry[]): void;
  dispose(): void;
}

interface ResolvedRow {
  row: CollectionRow;
  depth: number;
  expanded: boolean | undefined;
  isBranch: boolean;
}

const emptySnapshot: CollectionSnapshot = {
  id: "collection",
  label: "",
  state: "Empty",
  rows: [],
};

function defaultMessage(snapshot: CollectionSnapshot): string {
  if (snapshot.message) return snapshot.message;
  if (snapshot.state === "Loading") return t("Loading…");
  if (snapshot.state === "Error") return t("Could not load items.");
  return t("No items.");
}

function indexCollection(snapshot: CollectionSnapshot, autoTree: boolean) {
  const byId = new Map<string, CollectionRow>();
  const children = snapshot.tree && autoTree
    ? new Map<string, CollectionRow[]>()
    : undefined;
  let parentsFirst = true;
  for (const row of snapshot.rows) {
    if (!row.id || byId.has(row.id)) {
      throw new Error("Collection row IDs must be nonempty and unique");
    }
    if (snapshot.tree && parentsFirst && row.parent && !byId.has(row.parent)) {
      parentsFirst = false;
    }
    byId.set(row.id, row);
    if (children) {
      const parent = row.parent ?? "";
      const siblings = children.get(parent);
      if (siblings) siblings.push(row);
      else children.set(parent, [row]);
    }
  }

  // Validate before projection: a cycle has no root, and collapsed branches
  // need not be visited at all. Parent-first rows cannot contain a cycle.
  if (!parentsFirst) {
    const visited = new Map<string, string>();
    for (const row of snapshot.rows) {
      let id = row.parent;
      while (id) {
        const start = visited.get(id);
        if (start === row.id) {
          throw new Error("Collection hierarchy contains a cycle");
        }
        if (start) break;
        const parent = byId.get(id);
        if (!parent) throw new Error("Collection parent is missing");
        visited.set(id, row.id);
        id = parent.parent;
      }
    }
  }
  return { snapshot, byId, children };
}

export function mountCollection(
  container: HTMLElement,
  options: CollectionMountOptions = {},
): MountedCollection {
  const autoTree = Boolean(options.autoTree);
  const [indexed, setIndexed] = createSignal(
    indexCollection(options.snapshot ?? emptySnapshot, autoTree),
  );
  const snapshot = () => indexed().snapshot;
  const byId = () => indexed().byId;
  const rowActivation = (snap: CollectionSnapshot) =>
    snap.rowActivation ?? options.rowActivation ?? false;
  const [overrides, setOverrides] = createSignal<ReadonlyMap<string, boolean>>(
    new Map(),
  );
  const [selectionOverride, setSelectionOverride] = createSignal<
    { ids: ReadonlySet<string>; primaryId: string | undefined } | undefined
  >(undefined);
  const [focusedId, setFocusedId] = createSignal<string | undefined>(undefined);

  const branchIds = createMemo(() => {
    const { snapshot: snap, children } = indexed();
    if (children) return children;
    const branches = new Set<string>();
    if (!snap.tree) return branches;
    if (snap.filtering) {
      for (const row of snap.rows) {
        if (row.parent) branches.add(row.parent);
      }
    } else {
      for (const row of snap.rows) {
        if (row.expanded !== undefined) branches.add(row.id);
      }
    }
    return branches;
  });

  const resolvedRows = createMemo<ResolvedRow[]>(() => {
    const snap = snapshot();
    if (snap.state !== "Ready" || snap.rows.length === 0) return [];
    if (!snap.tree) {
      return snap.rows.map((row) => ({
        row,
        depth: row.depth ?? 0,
        expanded: undefined,
        isBranch: false,
      }));
    }

    const out: ResolvedRow[] = [];
    const children = indexed().children;
    if (children) {
      const collapseOverrides = overrides();
      const roots = children.get("")!;
      const stack: { row: CollectionRow; depth: number }[] = [];
      for (let i = roots.length - 1; i >= 0; i--) {
        stack.push({ row: roots[i], depth: 0 });
      }
      while (stack.length > 0) {
        const current = stack.pop()!;
        const kids = children.get(current.row.id);
        const isBranch = Boolean(kids && kids.length > 0);
        const expanded = isBranch
          ? snap.filtering || (collapseOverrides.get(current.row.id) ??
            current.row.expanded ?? true)
          : undefined;
        out.push({
          row: current.row,
          depth: current.depth,
          expanded,
          isBranch,
        });
        if (isBranch && expanded && kids) {
          for (let i = kids.length - 1; i >= 0; i--) {
            stack.push({ row: kids[i], depth: current.depth + 1 });
          }
        }
      }
      return out;
    }

    if (snap.filtering) {
      const branches = branchIds();
      return snap.rows.map((row) => ({
        row,
        depth: row.depth ?? 0,
        expanded: branches.has(row.id) ? true : undefined,
        isBranch: branches.has(row.id),
      }));
    }

    const source = byId();
    const hiddenCache = new Map<string, boolean>();
    const path: string[] = [];
    for (const row of snap.rows) {
      let parentId = row.parent;
      let hidden = false;
      while (parentId) {
        const cached = hiddenCache.get(parentId);
        if (cached !== undefined) {
          hidden = cached;
          break;
        }
        path.push(parentId);
        const parentRow = source.get(parentId)!;
        if (parentRow.expanded === false) {
          hidden = true;
          break;
        }
        parentId = parentRow.parent;
      }
      for (const ancestorId of path) hiddenCache.set(ancestorId, hidden);
      path.length = 0;
      if (hidden) continue;
      out.push({
        row,
        depth: row.depth ?? 0,
        expanded: row.expanded,
        isBranch: row.expanded !== undefined,
      });
    }
    return out;
  });

  const selectionState = createMemo<{
    ids: ReadonlySet<string>;
    primaryId: string | undefined;
  }>(() => {
    const manual = selectionOverride();
    if (manual) return manual;
    const snap = snapshot();
    if (snap.selectedIds !== undefined) {
      return {
        ids: new Set(snap.selectedIds),
        primaryId: snap.primaryId ?? snap.selectedIds.at(-1),
      };
    }
    if (snap.primaryId) {
      return {
        ids: new Set([snap.primaryId]),
        primaryId: snap.primaryId,
      };
    }
    const rows = resolvedRows();
    if (!snap.multiple && rows.length > 0) {
      const firstId = rows[0].row.id;
      return { ids: new Set([firstId]), primaryId: firstId };
    }
    return { ids: new Set<string>(), primaryId: undefined };
  });

  const visibleIndex = createMemo(() => {
    const index = new Map<string, number>();
    resolvedRows().forEach(({ row }, i) => index.set(row.id, i));
    return index;
  });

  function visibleAncestor(id: string | undefined, source = byId()) {
    const visible = visibleIndex();
    for (let remaining = source.size; id && remaining >= 0; remaining--) {
      if (visible.has(id)) return id;
      id = source.get(id)?.parent;
    }
  }

  const tabStopId = createMemo<string | undefined>(() => {
    const rows = resolvedRows();
    if (rows.length === 0) return undefined;
    const current = visibleAncestor(focusedId());
    if (current) return current;
    const sel = selectionState();
    return visibleAncestor(sel.primaryId) ??
      rows.find((entry) => sel.ids.has(entry.row.id))?.row.id ?? rows[0].row.id;
  });

  const rowElements = new Map<string, HTMLDivElement>();
  let firstClick: string | undefined;

  function toggleBranch(id: string): boolean {
    const snap = snapshot();
    if (!snap.tree || snap.filtering || !branchIds().has(id)) return false;
    const row = byId().get(id);
    if (!row || row.disabledReason) return false;
    if (autoTree) {
      const initial = row.expanded ?? true;
      const next = new Map(overrides());
      if ((next.get(id) ?? initial) === initial) next.set(id, !initial);
      else next.delete(id);
      setOverrides(next);
    }
    options.onInteract?.({ action: "toggle", row });
    return true;
  }

  function CollectionHost() {
    let listEl: HTMLDivElement | undefined;
    let fitRaf = 0;
    // A title's width also changes when its row is selected or its text is
    // shaped. Hiding a detail never changes it, so a fit cannot loop.
    const resizeObserver = typeof ResizeObserver === "undefined"
      ? undefined
      : new ResizeObserver(scheduleFit);

    function fitDetails() {
      if (!listEl || listEl.clientWidth <= 0) return;
      const details = listEl.querySelectorAll<HTMLElement>(
        ".workbench-collection-detail",
      );
      for (const el of details) {
        el.classList.remove("rvis-collection-detail-hidden");
      }
      const narrow: { el: HTMLElement; width: number }[] = [];
      for (const el of details) {
        const width = el.getBoundingClientRect().width;
        if (
          width < 18 &&
          !el.closest(".workbench-collection-row[data-row-layout]")
        ) narrow.push({ el, width });
      }
      // Hide an unusable fragment, not a complete short value such as "0".
      // Compare with the unshrunk box: scrollWidth rounds away a sub-pixel cut
      // and can report the hidden browser glyphs instead of the shaped text.
      for (const { el } of narrow) el.style.flexShrink = "0";
      const fragments = narrow.filter(({ el, width }) =>
        el.getBoundingClientRect().width > width + 0.05
      );
      for (const { el } of narrow) el.style.flexShrink = "";
      for (const { el } of fragments) {
        el.classList.add("rvis-collection-detail-hidden");
      }
    }

    function scheduleFit() {
      if (fitRaf) cancelAnimationFrame(fitRaf);
      fitRaf = requestAnimationFrame(() => {
        fitRaf = 0;
        fitDetails();
      });
    }

    // Key the DOM by row ID, not the temporary objects produced by resolution.
    // Capture focus before reconciliation: moving or removing a row can blur it.
    const display = createMemo(() => {
      const rows = resolvedRows();
      return {
        rows,
        ids: rows.map(({ row }) => row.id),
        hadFocus: container.contains(container.ownerDocument.activeElement),
      };
    });

    createEffect(() => {
      const { hadFocus } = display();
      scheduleFit();
      const doc = container.ownerDocument;
      if (
        hadFocus &&
        (doc.activeElement === doc.body ||
          container.contains(doc.activeElement)) &&
        container.isConnected &&
        !container.closest('[hidden], [inert], [aria-hidden="true"]')
      ) {
        const target = container.querySelector<HTMLElement>('[tabindex="0"]');
        if (target !== doc.activeElement) target?.focus();
      }
    });

    onCleanup(() => {
      if (fitRaf) cancelAnimationFrame(fitRaf);
      resizeObserver?.disconnect();
    });

    function bindList(el: HTMLDivElement) {
      if (listEl) resizeObserver?.unobserve(listEl);
      listEl = el;
      resizeObserver?.observe(el);
      scheduleFit();
    }

    function choose(
      row: CollectionRow,
      doubleOrEnter: boolean,
      event: MouseEvent | KeyboardEvent,
    ) {
      if (row.disabledReason) return;
      options.onInteract?.({
        action: activate_row(rowActivation(snapshot()), doubleOrEnter)
          ? "activate"
          : "select",
        row,
        additive: event.ctrlKey || event.metaKey,
        shift: event.shiftKey,
      });
    }

    function handleKeyDown(event: KeyboardEvent, entry: ResolvedRow) {
      firstClick = undefined;
      // Modified arrows belong to the workbench (notably Back and Forward).
      if (event.isComposing || event.altKey) return;
      const rows = resolvedRows();
      const index = visibleIndex().get(entry.row.id);
      if (index === undefined) return;
      let target: string | undefined;
      switch (event.key) {
        case "ArrowUp":
          target = rows[index - 1]?.row.id;
          break;
        case "ArrowDown":
          target = rows[index + 1]?.row.id;
          break;
        case "Home":
          target = rows[0]?.row.id;
          break;
        case "End":
          target = rows.at(-1)?.row.id;
          break;
        case "ArrowRight":
          if (!snapshot().tree) return;
          if (entry.isBranch && entry.expanded === false) {
            toggleBranch(entry.row.id);
          } else if (entry.isBranch) {
            target = rows[index + 1]?.row.parent === entry.row.id
              ? rows[index + 1].row.id
              : rows.find(({ row }) => row.parent === entry.row.id)?.row.id;
          }
          break;
        case "ArrowLeft":
          if (!snapshot().tree) return;
          if (!entry.expanded || !toggleBranch(entry.row.id)) {
            target = entry.row.parent;
          }
          break;
        case "Enter":
        case " ":
          choose(entry.row, event.key === "Enter", event);
          break;
        default:
          return;
      }
      event.preventDefault();
      if (target !== undefined) rowElements.get(target)?.focus();
    }

    return (
      <div class="rvis-collection">
        <Show
          when={display().rows.length > 0}
          fallback={
            <div
              class="workbench-view-empty"
              role="region"
              aria-label={stripIcons(snapshot().label) || snapshot().id}
              aria-busy={snapshot().state === "Loading"}
            >
              <span
                role={snapshot().state === "Error" ? "alert" : "status"}
                tabIndex={0}
              >
                {defaultMessage(snapshot())}
              </span>
            </div>
          }
        >
          <div
            ref={bindList}
            class="workbench-list"
            role={snapshot().tree ? "tree" : "listbox"}
            aria-label={snapshot().label}
            aria-multiselectable={snapshot().multiple || undefined}
          >
            <For each={display().ids}>
              {(id, index) => {
                const entry = () => display().rows[index()];
                const row = () => entry().row;
                const isSelected = () => selectionState().ids.has(id);
                const attrs = createMemo(() =>
                  options.rowAttributes?.(row(), isSelected())
                );
                const rowClass = () => {
                  const extra = attrs()?.className;
                  return [
                    "workbench-list-row",
                    "workbench-collection-row",
                    isSelected() ? "selected" : "",
                    extra ?? "",
                  ]
                    .filter(Boolean)
                    .join(" ");
                };
                const disclosureTitle = () => {
                  const { expanded } = entry();
                  if (snapshot().filtering || expanded === undefined) return;
                  return expanded ? t("Collapse") : t("Expand");
                };
                const titleText = () =>
                  attrs()?.title ?? row().disabledReason ?? undefined;
                let appliedDatasetKeys: string[] = [];

                return (
                  <div
                    ref={(el) => {
                      rowElements.set(id, el);
                      createEffect(() => {
                        const next = attrs()?.dataset;
                        for (const key of appliedDatasetKeys) {
                          if (!next || next[key] === undefined) {
                            delete el.dataset[key];
                          }
                        }
                        const nextKeys: string[] = [];
                        if (next) {
                          for (const [key, value] of Object.entries(next)) {
                            if (value !== undefined) {
                              el.dataset[key] = value;
                              nextKeys.push(key);
                            }
                          }
                        }
                        appliedDatasetKeys = nextKeys;
                      });
                      onCleanup(() => {
                        if (firstClick === id) firstClick = undefined;
                        rowElements.delete(id);
                      });
                    }}
                    class={rowClass()}
                    style={{
                      "--collection-depth": Math.min(32, entry().depth),
                    }}
                    data-row-layout={row().layout === "Inline"
                      ? undefined
                      : row().layout}
                    role={snapshot().tree ? "treeitem" : "option"}
                    aria-selected={isSelected()}
                    aria-disabled={row().disabledReason ? true : undefined}
                    aria-expanded={snapshot().tree
                      ? entry().expanded
                      : undefined}
                    aria-level={snapshot().tree ? entry().depth + 1 : undefined}
                    aria-posinset={snapshot().tree ? undefined : index() + 1}
                    aria-setsize={snapshot().tree
                      ? undefined
                      : resolvedRows().length}
                    title={titleText()}
                    tabIndex={tabStopId() === id ? 0 : -1}
                    onFocus={() => setFocusedId(id)}
                    onKeyDown={(event) => handleKeyDown(event, entry())}
                    onClick={(event) => {
                      event.currentTarget.focus();
                      // Dispatch on the second click, not again on dblclick.
                      // Its target may have changed after a provider refresh.
                      const double = event.detail === 2 && firstClick === id;
                      const item = row();
                      firstClick = event.detail === 1 && !item.disabledReason
                        ? id
                        : undefined;
                      choose(item, double, event);
                    }}
                  >
                    <Show when={snapshot().tree}>
                      <span
                        class="workbench-collection-disclosure"
                        aria-hidden="true"
                        title={disclosureTitle()}
                        onClick={(event) => {
                          if (entry().expanded === undefined) return;
                          event.stopPropagation();
                          firstClick = undefined;
                          rowElements.get(id)?.focus();
                          toggleBranch(id);
                        }}
                      >
                        <Show when={entry().expanded !== undefined}>
                          <WorkbenchIcon
                            name={entry().expanded
                              ? "expand_more"
                              : "chevron_right"}
                          />
                        </Show>
                      </span>
                    </Show>
                    <Show when={row().color}>
                      {(color) => (
                        <span
                          class="workbench-collection-icon"
                          aria-hidden="true"
                        >
                          <span
                            class="workbench-collection-swatch"
                            style={{ "background-color": color() }}
                          />
                        </span>
                      )}
                    </Show>
                    <span class="workbench-collection-label">
                      <span
                        ref={(el) => {
                          resizeObserver?.observe(el);
                          onCleanup(() => resizeObserver?.unobserve(el));
                        }}
                        class="workbench-collection-title"
                        title={row().title}
                      >
                        <Show
                          when={row().title.includes("$(")}
                          fallback={row().title}
                        >
                          <IconLabel text={row().title} />
                        </Show>
                      </span>
                      <Show when={row().detail}>
                        <span
                          class="workbench-collection-detail"
                          title={row().detail}
                        >
                          {row().detail}
                        </span>
                      </Show>
                    </span>
                    <Show when={row().badge}>
                      <span
                        class="workbench-collection-badge"
                        title={row().badge}
                      >
                        {row().badge}
                      </span>
                    </Show>
                    <Show when={row().progress}>
                      {(progress) => (
                        <span
                          class="workbench-collection-progress"
                          role="progressbar"
                          aria-label={t("{name} progress", { name: row().title })}
                          aria-valuenow={progress().total
                            ? progress().completed
                            : undefined}
                          aria-valuemax={progress().total || undefined}
                        >
                          <span
                            style={{
                              width: progress().total
                                ? `${
                                  Math.min(
                                    1,
                                    progress().completed / progress().total,
                                  ) * 100
                                }%`
                                : undefined,
                            }}
                          />
                        </span>
                      )}
                    </Show>
                  </div>
                );
              }}
            </For>
          </div>
        </Show>
      </div>
    );
  }

  container.replaceChildren();
  const dispose = render(() => <CollectionHost />, container);

  return {
    update(next: CollectionSnapshot) {
      const incoming = indexCollection(next, autoTree);
      // Pruning disclosure state against the old rows can temporarily hide
      // a focused child that is still visible in the incoming snapshot.
      const previous = snapshot();
      const sameView = previous.id === next.id && previous.scope === next.scope;
      if (!sameView || rowActivation(previous) !== rowActivation(next)) {
        firstClick = undefined;
      }
      const oldRows = resolvedRows(), oldSource = byId();
      const cursor = focusedId(), oldPrimary = selectionState().primaryId;
      batch(() => {
        setIndexed(incoming);
        if (
          !sameView || next.selectedIds !== undefined ||
          next.primaryId !== undefined
        ) {
          setSelectionOverride(undefined);
        }
        const current = overrides();
        if (!sameView) {
          if (current.size) setOverrides(new Map());
          setFocusedId(undefined);
          return;
        }
        if (current.size && !next.filtering && next.state === "Ready") {
          const branches = branchIds();
          let kept: Map<string, boolean> | undefined;
          for (const id of current.keys()) {
            if (branches.has(id)) continue;
            kept ??= new Map(current);
            kept.delete(id);
          }
          if (kept) setOverrides(kept);
        }
        if (!cursor) return;
        if (
          oldPrimary !== selectionState().primaryId &&
          !container.contains(container.ownerDocument.activeElement)
        ) {
          setFocusedId(undefined);
          return;
        }
        if (!resolvedRows().length || visibleIndex().has(cursor)) return;
        // Providers may omit a collapsed subtree entirely. Follow its old
        // parent chain before looking for a surviving neighbour.
        let fallback = visibleAncestor(cursor) ??
          visibleAncestor(cursor, oldSource);
        if (!fallback) {
          const at = oldRows.findIndex(({ row }) => row.id === cursor);
          const visible = visibleIndex();
          for (
            let d = 1;
            at >= 0 && (at + d < oldRows.length || at >= d);
            d++
          ) {
            const after = oldRows[at + d]?.row.id,
              before = oldRows[at - d]?.row.id;
            if (after && visible.has(after)) {
              fallback = after;
              break;
            }
            if (before && visible.has(before)) {
              fallback = before;
              break;
            }
          }
        }
        setFocusedId(fallback);
      });
    },
    setSelection(ids: readonly string[], primaryId = ids.at(-1)) {
      batch(() => {
        if (
          primaryId !== selectionState().primaryId &&
          !container.contains(container.ownerDocument.activeElement)
        ) {
          setFocusedId(undefined);
        }
        setSelectionOverride({ ids: new Set(ids), primaryId });
      });
    },
    toggle: toggleBranch,
    dispose,
  };
}

export function mountStatusBar(
  container: HTMLElement,
  options: StatusBarMountOptions = {},
): MountedStatusBar {
  const [items, setItems] = createSignal<readonly StatusBarEntry[]>(
    options.items ?? [],
  );

  const leftItems = createMemo(() =>
    items().filter((item) => item.alignment === "left" && !item.hidden)
  );
  const rightItems = createMemo(() =>
    items().filter((item) => item.alignment === "right" && !item.hidden)
  );

  function renderItem(item: StatusBarEntry) {
    const label = accessibleIconName(item.text, item.tooltip) || item.id;
    return (
      <Show
        when={item.command}
        fallback={
          <span
            id={item.elementId}
            class="workbench-status-item"
            classList={{ warning: Boolean(item.warning) }}
            role="status"
            aria-label={label}
            title={item.tooltip}
          >
            <IconLabel text={item.text} />
          </span>
        }
      >
        <button
          type="button"
          id={item.elementId}
          class="workbench-status-item"
          classList={{ warning: Boolean(item.warning) }}
          aria-label={label}
          title={item.tooltip}
          disabled={item.disabled}
          onClick={() => options.onAction?.(item)}
        >
          <IconLabel text={item.text} />
        </button>
      </Show>
    );
  }

  container.replaceChildren();
  const dispose = render(
    () => (
      <div class="rvis-status-strip">
        <For each={leftItems()}>{renderItem}</For>
        <span class="workbench-status-spacer" aria-hidden="true" />
        <For each={rightItems()}>{renderItem}</For>
      </div>
    ),
    container,
  );

  return {
    update(next: readonly StatusBarEntry[]) {
      setItems(next);
    },
    dispose,
  };
}
