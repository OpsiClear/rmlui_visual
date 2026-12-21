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
  /** Enter opens the row like a double click. Space still selects it. */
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
  if (snapshot.state === "Loading") return "Loading…";
  if (snapshot.state === "Error") return "Could not load items.";
  return "No items.";
}

export function mountCollection(
  container: HTMLElement,
  options: CollectionMountOptions = {},
): MountedCollection {
  const autoTree = Boolean(options.autoTree);
  const [snapshot, setSnapshot] = createSignal<CollectionSnapshot>(
    options.snapshot ?? emptySnapshot,
  );
  const [overrides, setOverrides] = createSignal<ReadonlyMap<string, boolean>>(
    new Map(),
  );
  const [selectionOverride, setSelectionOverride] = createSignal<
    { ids: ReadonlySet<string>; primaryId: string | undefined } | undefined
  >(undefined);
  const [focusedId, setFocusedId] = createSignal<string | undefined>(undefined);

  const branchIds = createMemo<ReadonlySet<string>>(() => {
    const snap = snapshot();
    const branches = new Set<string>();
    if (!snap.tree) return branches;
    if (autoTree) {
      const present = new Set(snap.rows.map((row) => row.id));
      for (const row of snap.rows) {
        if (row.parent && present.has(row.parent)) {
          branches.add(row.parent);
        }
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

    const byId = new Map<string, CollectionRow>();
    for (const row of snap.rows) byId.set(row.id, row);

    const collapseOverrides = overrides();
    const out: ResolvedRow[] = [];

    if (autoTree) {
      const children = new Map<string, CollectionRow[]>();
      const roots: CollectionRow[] = [];
      for (const row of snap.rows) {
        if (row.parent && byId.has(row.parent)) {
          let list = children.get(row.parent);
          if (!list) {
            list = [];
            children.set(row.parent, list);
          }
          list.push(row);
        } else {
          roots.push(row);
        }
      }
      const stack: { row: CollectionRow; depth: number }[] = [];
      for (let i = roots.length - 1; i >= 0; i--) {
        stack.push({ row: roots[i], depth: 0 });
      }
      while (stack.length > 0) {
        const current = stack.pop()!;
        const kids = children.get(current.row.id);
        const isBranch = Boolean(kids && kids.length > 0);
        const expanded = isBranch
          ? (collapseOverrides.get(current.row.id) ??
            current.row.expanded ??
            true)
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

    const hiddenCache = new Map<string, boolean>();
    const path = new Set<string>();
    for (const row of snap.rows) {
      let parentId = row.parent;
      let hidden = false;
      while (parentId && byId.has(parentId)) {
        const cached = hiddenCache.get(parentId);
        if (cached !== undefined) {
          hidden = cached;
          break;
        }
        if (path.has(parentId)) break;
        path.add(parentId);
        const parentRow = byId.get(parentId)!;
        if (parentRow.expanded === false) {
          hidden = true;
          break;
        }
        parentId = parentRow.parent;
      }
      for (const ancestorId of path) hiddenCache.set(ancestorId, hidden);
      path.clear();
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

  const tabStopId = createMemo<string | undefined>(() => {
    const rows = resolvedRows();
    if (rows.length === 0) return undefined;
    const current = focusedId();
    if (current && rows.some((entry) => entry.row.id === current)) {
      return current;
    }
    const sel = selectionState();
    if (sel.primaryId && rows.some((entry) => entry.row.id === sel.primaryId)) {
      return sel.primaryId;
    }
    const firstSelected = rows.find((entry) => sel.ids.has(entry.row.id));
    return firstSelected?.row.id ?? rows[0].row.id;
  });

  const rowElements = new Map<string, HTMLDivElement>();

  function toggleBranch(id: string): boolean {
    const snap = snapshot();
    if (!snap.tree || !branchIds().has(id)) return false;
    const row = snap.rows.find((item) => item.id === id);
    if (!row || row.disabledReason) return false;
    if (autoTree) {
      const current = overrides().get(id) ?? row.expanded ?? true;
      const next = new Map(overrides());
      next.set(id, !current);
      setOverrides(next);
    }
    options.onInteract?.({ action: "toggle", row });
    return true;
  }

  function CollectionHost() {
    let listEl: HTMLDivElement | undefined;
    let fitRaf = 0;
    let resizeObserver: ResizeObserver | undefined;

    function fitDetails() {
      if (!listEl || listEl.clientWidth <= 0) return;
      const details = listEl.querySelectorAll<HTMLElement>(
        ".workbench-collection-detail",
      );
      for (const el of details) {
        el.classList.remove("rvis-collection-detail-hidden");
      }
      for (const el of details) {
        // Hide an unusable fragment, not a complete short value such as "0".
        const width = el.clientWidth;
        if (
          width < 18 && el.scrollWidth > width &&
          !el.closest(".workbench-collection-row[data-row-layout]")
        ) {
          el.classList.add("rvis-collection-detail-hidden");
        }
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
        hadFocus: listEl?.contains(container.ownerDocument.activeElement),
      };
    });

    createEffect(() => {
      const { hadFocus } = display();
      scheduleFit();
      const doc = container.ownerDocument;
      if (
        hadFocus && doc.activeElement === doc.body && listEl?.isConnected &&
        !listEl.closest('[hidden], [inert], [aria-hidden="true"]')
      ) {
        listEl.querySelector<HTMLElement>('[tabindex="0"]')?.focus({
          preventScroll: true,
        });
      }
    });

    onCleanup(() => {
      if (fitRaf) cancelAnimationFrame(fitRaf);
      resizeObserver?.disconnect();
    });

    function bindList(el: HTMLDivElement) {
      listEl = el;
      resizeObserver?.disconnect();
      if (typeof ResizeObserver !== "undefined") {
        resizeObserver = new ResizeObserver(scheduleFit);
        resizeObserver.observe(el);
      }
      scheduleFit();
    }

    function handleKeyDown(event: KeyboardEvent, entry: ResolvedRow) {
      // Modified arrows belong to the workbench (notably Back and Forward).
      if (event.isComposing || event.altKey) return;
      const rows = resolvedRows();
      const index = rows.findIndex((item) => item.row.id === entry.row.id);
      if (index < 0) return;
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
          } else if (rows[index + 1]?.row.parent === entry.row.id) {
            target = rows[index + 1].row.id;
          }
          break;
        case "ArrowLeft":
          if (!snapshot().tree) return;
          if (entry.isBranch && entry.expanded === true) {
            toggleBranch(entry.row.id);
          } else {
            target = entry.row.parent;
          }
          break;
        case "Enter":
        case " ":
          if (!entry.row.disabledReason) {
            options.onInteract?.({
              action: event.key === "Enter" && options.rowActivation
                ? "activate"
                : "select",
              row: entry.row,
              additive: event.ctrlKey || event.metaKey,
              shift: event.shiftKey,
            });
          }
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
          when={snapshot().state === "Ready" && resolvedRows().length > 0}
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
                  options.rowAttributes?.(row(), isSelected()),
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
                        rowElements.delete(id);
                      });
                    }}
                    class={rowClass()}
                    data-row-layout={row().layout === "Inline" ? undefined : row().layout}
                    role={snapshot().tree ? "treeitem" : "option"}
                    aria-selected={isSelected()}
                    aria-disabled={row().disabledReason ? true : undefined}
                    aria-expanded={snapshot().tree ? entry().expanded : undefined}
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
                      if (row().disabledReason) return;
                      options.onInteract?.({
                        action: "select",
                        row: row(),
                        additive: event.ctrlKey || event.metaKey,
                        shift: event.shiftKey,
                      });
                    }}
                    onDblClick={(event) => {
                      const target = event.target as HTMLElement | null;
                      if (target?.closest(".workbench-collection-disclosure")) {
                        return;
                      }
                      if (row().disabledReason) return;
                      options.onInteract?.({
                        action: "activate",
                        row: row(),
                      });
                    }}
                  >
                    <Show when={snapshot().tree}>
                      <span
                        class="workbench-collection-disclosure"
                        aria-hidden="true"
                        style={{
                          "--collection-depth": Math.min(32, entry().depth),
                        }}
                        title={entry().expanded === undefined
                          ? undefined
                          : entry().expanded
                          ? "Collapse"
                          : "Expand"}
                        onClick={(event) => {
                          if (entry().expanded === undefined) return;
                          event.stopPropagation();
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
                          aria-label={`${row().title} progress`}
                          aria-valuenow={progress().total
                            ? progress().completed
                            : undefined}
                          aria-valuemax={progress().total || undefined}
                        >
                          <span
                            style={{
                              width: progress().total
                                ? `${Math.min(1, progress().completed / progress().total) * 100}%`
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
      // Pruning disclosure state against the old rows can temporarily hide
      // a focused child that is still visible in the incoming snapshot.
      batch(() => {
        setSnapshot(next);
        if (next.selectedIds !== undefined || next.primaryId !== undefined) {
          setSelectionOverride(undefined);
        }
        if (!autoTree || !next.tree) return;
        const current = overrides();
        if (!current.size) return;
        const branches = branchIds();
        let kept: Map<string, boolean> | undefined;
        for (const id of current.keys()) {
          if (branches.has(id)) continue;
          kept ??= new Map(current);
          kept.delete(id);
        }
        if (kept) setOverrides(kept);
      });
    },
    setSelection(ids: readonly string[], primaryId?: string) {
      setSelectionOverride({
        ids: new Set(ids),
        primaryId: primaryId ?? ids.at(-1),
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
    items().filter((item) => item.alignment === "left" && !item.hidden),
  );
  const rightItems = createMemo(() =>
    items().filter((item) => item.alignment === "right" && !item.hidden),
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
