import {
  createEffect,
  createMemo,
  createRenderEffect,
  createSignal,
  createUniqueId,
  For,
  on,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { accessibleIconName } from "../../icons/iconNames.ts";
import { message, t } from "../locale.ts";
import { ToolButton, toolHint } from "../ui/HoverTooltip.tsx";
import type {
  ActionPresentation, CollectionEmptyAction, CollectionSnapshot, TableInteraction, TableQuery, TableSnapshot,
} from "../types.ts";
import "./workbenchViews.css";

const resizeHelp = message("Left/Right to resize, Home to reset");
const panHelp = message("Left/Right to scroll columns, Ctrl+Left/Right for the first or last column");
type Column = TableSnapshot["columns"][number];

function sameOrder(a: TableQuery, b: TableQuery) {
  return a.sortColumn === b.sortColumn && a.ascending === b.ascending &&
    a.filterText === b.filterText;
}

export interface TableViewProps {
  snapshot: TableSnapshot;
  connected?: boolean;
  scope?: string;
  companionPrimaryId?: string;
  label?: string;
  summary?: string;
  emptyState?: CollectionSnapshot["state"];
  emptyMessage?: string;
  emptyAction?: CollectionEmptyAction & { disabledReason?: string };
  actionsAt?: (slot: "sources" | "actions", item: string) => ActionPresentation[];
  onAction?: (id: string, item?: string) => void;
  interactTable: (interaction: TableInteraction) => void;
}

export function TableView(props: TableViewProps) {
  let viewport!: HTMLDivElement;
  let header!: HTMLDivElement;
  let body!: HTMLDivElement;
  let filterInput!: HTMLInputElement;
  const gridId = createUniqueId();
  const snapshot = createMemo<TableSnapshot>((previous) => {
    const next = props.snapshot;
    return previous?.viewId === next.viewId && previous.revision >= next.revision
      ? previous
      : next;
  });
  // The companion scope precedes its table update. Never tag the old page
  // with the new scope while the two messages are in flight.
  const scope = createMemo(on(snapshot, () => props.scope));
  const companionPrimary = createMemo(on(snapshot, () => props.companionPrimaryId));
  const stalePage = () => scope() !== props.scope;
  const staleTarget = () => stalePage() || companionPrimary() !== props.companionPrimaryId;
  const viewId = createMemo(() => snapshot().viewId);
  const primaryId = createMemo(() => snapshot().primaryId);
  const sources = createMemo(() => props.actionsAt?.("sources", primaryId()));
  const actions = createMemo(() => props.actionsAt?.("actions", primaryId()));
  const hasActions = () => !!(sources()?.length || actions()?.length);
  const [pendingQuery, setPendingQuery] = createSignal<{ query: TableQuery; atRevision: number }>();
  const query = () => pendingQuery()?.query ?? snapshot().query;
  const guidedEmpty = createMemo(() => {
    const { totalRows, totalUnfiltered, query } = snapshot();
    return !hasActions() && totalRows === 0 && totalUnfiltered === 0 && !query.filterText && !pendingQuery() &&
      !!(props.emptyMessage?.trim() || (props.onAction && props.emptyAction));
  });
  const [visibleWindow, setVisibleWindow] = createSignal({
    start: snapshot().query.offset,
    size: 12,
  });
  const [cursor, setCursor] = createSignal<number>();
  const [rowHeight, setRowHeight] = createSignal(0);
  const [bodyHeight, setBodyHeight] = createSignal(0);
  const [compact, setCompact] = createSignal(false);
  const [canPanLeft, setCanPanLeft] = createSignal(false);
  const [canPanRight, setCanPanRight] = createSignal(false);
  const clipped = () => !guidedEmpty() && (canPanLeft() || canPanRight());
  const [pending, setPending] = createSignal<
    { viewId: string; index: number; ctrl: boolean; shift: boolean }
  >();
  let requested: TableQuery | undefined;
  let previous = snapshot();
  let pageScope = scope();
  const start = () =>
    Math.min(visibleWindow().start, Math.max(0, snapshot().totalRows - 1));
  const end = () =>
    Math.min(snapshot().totalRows, start() + visibleWindow().size + 1);
  function coversWindow(page: TableSnapshot) {
    return start() >= page.query.offset &&
      end() <= page.query.offset + page.rows.length;
  }

  // Only a matching generation proves another viewport's page belongs to
  // the same data. Selection and other metadata still follow every broadcast.
  const page = createMemo<TableSnapshot>((loaded) => {
    const next = snapshot();
    if (
      loaded && loaded !== next && loaded.viewId === next.viewId && pageScope && pageScope === scope() &&
      sameOrder(loaded.query, next.query) &&
      loaded.totalRows === next.totalRows &&
      loaded.totalUnfiltered === next.totalUnfiltered &&
      coversWindow(loaded) && !coversWindow(next) &&
      loaded.columns.length === next.columns.length &&
      loaded.columns.every((col, i) => col.id === next.columns[i].id)
    ) return loaded;
    pageScope = scope();
    return next;
  });
  const pageSelection = createMemo(() =>
    page() === snapshot() ? undefined : new Set(snapshot().selectedIds)
  );
  const first = () => Math.min(end(), Math.max(start(), page().query.offset));
  const rows = createMemo(() => {
    const { rows, query: { offset } } = page();
    return rows.slice(Math.max(0, first() - offset), Math.max(0, end() - offset));
  });
  const rowIds = createMemo(() => rows().map((row) => row.id));
  const [widths, setWidths] = createSignal(new Map<string, number>(), { equals: false });
  const [focusedColumn, setFocusedColumn] = createSignal<string>();
  const width = (column: Column) => widths().get(column.id) ?? Math.max(1, column.widthDp);
  let restoreHeader: HTMLElement | undefined;
  const columnIds = createMemo<string[]>((previous) => {
    const { columns } = snapshot();
    if (
      previous?.length === columns.length &&
      columns.every((column, index) => column.id === previous[index])
    ) return previous;
    // Moving a keyed header with insertBefore can blur its button.
    const active = header?.ownerDocument.activeElement;
    restoreHeader = active && header.contains(active) ? active as HTMLElement : undefined;
    return columns.map((column) => column.id);
  });
  const source = createMemo(() => ({ viewId: viewId(), columns: columnIds(), scope: scope() }));
  const target = createMemo(() => ({ source: source(), item: primaryId() }));
  let previousColumns = columnIds();
  let restorePrimary = false;

  // Invalidate drafts before the paging effects can send them against a replacement source.
  createRenderEffect(on(source, (next, old) => {
    const changedTable = !old || old.viewId !== next.viewId || old.columns !== next.columns;
    // A companion can explicitly reopen the same target in a new presentation.
    // Ordinary selection and page broadcasts do not change the source.
    restorePrimary = !!next.scope && !!primaryId() &&
      (changedTable || primaryId() !== previous.primaryId || companionPrimary() === primaryId());
    if (!old) return;
    requested = undefined;
    setPendingQuery(undefined);
    setPending(undefined);
    setCursor(undefined);
    if (changedTable) {
      viewport.scrollLeft = 0;
      const { offset } = snapshot().query;
      setVisibleWindow((window) => window.start === offset ? window : { ...window, start: offset });
    }
  }));

  createEffect(() => {
    const ids = columnIds();
    const button = restoreHeader;
    restoreHeader = undefined;
    if (button && header.contains(button)) {
      button.focus({ preventScroll: true });
      revealColumn(button);
    }
    setFocusedColumn((id) => id !== undefined && ids.includes(id) ? id : undefined);
    setWidths((values) => {
      for (const id of values.keys()) if (!ids.includes(id)) values.delete(id);
      return values;
    });
  });
  const columns = createMemo(() =>
    snapshot().columns.map((column) => `calc(${width(column)}px * var(--workbench-zoom, 1))`)
      .join(" ")
  );
  const filtered = () => !!snapshot().query.filterText && snapshot().totalUnfiltered > 0;
  const detailedCount = () => filtered() || page().rows.length < snapshot().totalRows ||
    snapshot().selectedIds.length > 1 || !!props.label;
  const count = createMemo(() => {
    const { totalRows, totalUnfiltered, selectedIds } = snapshot();
    const loaded = page();
    const total = filtered() ? totalUnfiltered : totalRows;
    let text = filtered()
      ? total === 1 ? t("{shown} of 1 row", { shown: totalRows }) : t("{shown} of {total} rows", { shown: totalRows, total })
      : total === 1 ? t("1 row") : t("{total} rows", { total });
    if (loaded.rows.length && loaded.rows.length < totalRows) {
      const offset = loaded.query.offset;
      text += ` · ${t("Loaded {first}–{last}", { first: offset + 1, last: offset + loaded.rows.length })}`;
    }
    if (selectedIds.length && detailedCount()) {
      text += ` · ${t("{count} selected overall", { count: selectedIds.length })}`;
    }
    if (props.label) text += ` · ${props.label}`;
    return text;
  });
  const widthDescription = (column: Column) => t("{column} column width: {pixels} pixels", {
    column: column.label || column.id, pixels: Math.round(width(column)),
  });
  const widthAnnouncement = createMemo(() => {
    const id = focusedColumn();
    if (id === undefined) return;
    const column = snapshot().columns.find((item) => item.id === id);
    if (column) return widthDescription(column);
  });
  const loading = () => !!pendingQuery() || (snapshot().totalRows > 0 && !rows().length);
  const emptyMessage = () => {
    if (loading()) return props.connected === false ? t("Waiting for connection…") : t("Loading rows…");
    if (props.emptyState === "Error") return props.emptyMessage || t("Unable to load rows.");
    if (props.emptyState === "Loading") return props.emptyMessage || t("Loading rows…");
    if (snapshot().query.filterText) return t("No rows match this filter. Clear the filter to see all rows.");
    return props.emptyMessage || t("No results yet.");
  };
  const activeIndex = createMemo(() => {
    const index = pending()?.index ?? cursor();
    if (index !== undefined && index < snapshot().totalRows) return index;
    const { primaryId } = snapshot();
    const selected = page().rows.findIndex((row) => row.id === primaryId);
    return selected < 0 ? undefined : page().query.offset + selected;
  });
  const rowIdPrefix = `${gridId}-row-`;
  const activeId = () => {
    const index = activeIndex();
    return index !== undefined && index >= first() && index < first() + rows().length
      ? rowIdPrefix + index
      : undefined;
  };

  function visibleWidth() {
    return viewport.clientWidth - (body.offsetWidth - body.clientWidth);
  }

  function measureColumns() {
    const end = viewport.scrollWidth - viewport.clientWidth;
    const left = Math.round(viewport.scrollLeft);
    setCanPanLeft(end > 0 && left > 0);
    setCanPanRight(left < end);
  }

  // At high zoom the controls and the minimum grid can exceed the dock.
  // Bring the row window into view without scrolling the surrounding workbench.
  function revealGrid() {
    const pane = viewport.parentElement!;
    if (pane.scrollHeight > pane.clientHeight) pane.scrollTop = pane.scrollHeight - pane.clientHeight;
  }

  function panColumns(direction: -1 | 1, edge = false) {
    revealGrid();
    const end = Math.max(0, viewport.scrollWidth - viewport.clientWidth);
    // Keep an overlap even when a single column is wider than the pane.
    const step = Math.max(1, visibleWidth() - rowHeight());
    viewport.scrollLeft = edge
      ? direction < 0 ? 0 : end
      : Math.max(0, Math.min(end, viewport.scrollLeft + direction * step));
    measureColumns();
  }

  function scrollForRow(index: number, scroll: number) {
    const row = rowHeight();
    const top = index * row;
    const height = Math.max(row, bodyHeight());
    return top < scroll ? top : Math.max(scroll, top + row - height);
  }

  function measure() {
    if (guidedEmpty()) return;
    const row = header.clientHeight;
    if (!row) return;
    const width = visibleWidth();
    setCompact(width > 0 && width < 10 * row);
    measureColumns();
    const oldRow = rowHeight();
    if (oldRow && oldRow !== row) {
      viewport.scrollTop = viewport.scrollTop / oldRow * row;
    } else if (!oldRow && query().offset > 0 && viewport.scrollTop === 0) {
      viewport.scrollTop = query().offset * row;
    }
    const height = viewport.clientHeight - header.offsetHeight - (body.offsetHeight - body.clientHeight);
    setRowHeight(row);
    setBodyHeight(height);
    if (height > 0) {
      const start = Math.floor(viewport.scrollTop / row);
      const size = Math.max(1, Math.ceil(height / row));
      setVisibleWindow((old) =>
        old.start === start && old.size === size ? old : { start, size }
      );
    }
  }

  createEffect(on(guidedEmpty, (empty) => {
    if (empty) {
      viewport.scrollLeft = viewport.scrollTop = 0;
      setCanPanLeft(false);
      setCanPanRight(false);
    } else {
      measure();
    }
  }, { defer: true }));

  onMount(() => {
    measure();
    if (typeof ResizeObserver === "undefined") return;
    const observer = new ResizeObserver(() => {
      measure();
      const active = header.ownerDocument.activeElement;
      if (active && header.contains(active)) revealColumn(active as HTMLElement);
    });
    observer.observe(viewport);
    observer.observe(header);
    onCleanup(() => observer.disconnect());
  });

  function positionWindow() {
    const { viewId, totalRows, query: next } = snapshot();
    const newView = viewId !== previous.viewId;
    const newOrder = newView || previousColumns !== columnIds() || !sameOrder(next, previous.query);
    // A legacy host has one authoritative page. Follow disjoint publications
    // instead of fighting other clients, unless our own window is in flight.
    const publishedPage = snapshot() !== previous && !scope() && !requested && !pendingQuery() && !pending() &&
      snapshot().rows.length > 0 && (next.offset >= end() || next.offset + snapshot().rows.length <= start());
    if (snapshot() !== previous) {
      if (newView) setWidths(new Map());
      if (
        (snapshot().primaryId && snapshot().primaryId !== previous.primaryId) ||
        (cursor() ?? -1) >= totalRows
      ) {
        setCursor(undefined);
      }
      const edit = pendingQuery();
      if (edit && snapshot().revision > edit.atRevision && sameOrder(next, edit.query)) {
        requested = undefined;
        setPendingQuery(undefined);
      }
      previous = snapshot();
      previousColumns = columnIds();
    }
    const reset = newOrder || publishedPage;
    if (reset) {
      setCursor(undefined);
      setPending(undefined);
    }
    const row = rowHeight();
    const height = bodyHeight();
    if (!row || height <= 0) {
      if (reset) setVisibleWindow((window) => window.start === next.offset ? window : { ...window, start: next.offset });
      return;
    }
    const maxScroll = Math.max(0, totalRows * row - height);
    const primary = restorePrimary ? activeIndex() : undefined;
    restorePrimary = false;
    let scroll = Math.min(reset ? next.offset * row : viewport.scrollTop, maxScroll);
    if (primary !== undefined) {
      scroll = scrollForRow(primary, scroll);
      const focus = viewport.ownerDocument.activeElement;
      if (focus === viewport || !viewport.parentElement!.contains(focus)) revealGrid();
    }
    if (reset || scroll !== viewport.scrollTop) {
      viewport.scrollTop = scroll;
      measure();
    }
  }

  function send(interaction: TableInteraction) {
    const generation = scope();
    if (generation) interaction.scope = generation;
    props.interactTable(interaction);
  }

  createEffect(() => {
    // Resolve the new page's destination before deciding which rows to fetch.
    positionWindow();
    if (props.connected === false || stalePage()) {
      requested = undefined;
      return;
    }
    const { viewId, totalRows } = snapshot();
    let request = pendingQuery()?.query;
    if (!request) {
      if (!totalRows || coversWindow(page())) {
        requested = undefined;
        return;
      }
      const size = visibleWindow().size + 1;
      const offset = Math.max(0, start() - size);
      const limit = Math.max(size * 3, query().limit);
      if (
        requested?.offset === offset && requested.limit === limit &&
        sameOrder(requested, query())
      ) return;
      request = { ...query(), offset, limit };
    }
    if (request === requested) return;
    requested = request;
    send({ viewId, query: request });
  });
  createEffect(() => {
    const selection = pending();
    if (!selection) return;
    if (
      props.connected === false || stalePage() || selection.viewId !== snapshot().viewId ||
      selection.index >= snapshot().totalRows
    ) {
      setPending(undefined);
      return;
    }
    const rowId = page().rows[selection.index - page().query.offset]?.id;
    if (!rowId) return;
    setPending(undefined);
    setCursor(selection.index);
    send({
      viewId: selection.viewId,
      rowId,
      ctrl: selection.ctrl,
      shift: selection.shift,
    });
  });

  function changeQuery(update: Partial<TableQuery>) {
    if (stalePage()) return;
    const next = { ...query(), ...update, offset: 0 };
    if (sameOrder(next, query())) return;
    setPending(undefined);
    if (!requested && sameOrder(next, snapshot().query)) {
      setPendingQuery(undefined);
      return;
    }
    setPendingQuery({ query: next, atRevision: snapshot().revision });
  }

  function select(index: number, event: MouseEvent | KeyboardEvent) {
    if (props.connected === false || stalePage() || pendingQuery()) return;
    revealGrid();
    setPending({
      viewId: snapshot().viewId,
      index,
      ctrl: event.ctrlKey || event.metaKey,
      shift: event.shiftKey,
    });
  }

  function revealColumn(button: HTMLElement) {
    // Scroll only the horizontal axis; the sticky header may be many pages down.
    const cell = button.parentElement!;
    const left = cell.offsetLeft - body.clientLeft;
    const right = left + cell.offsetWidth;
    const visible = visibleWidth();
    if (left < viewport.scrollLeft) viewport.scrollLeft = left;
    else if (right > viewport.scrollLeft + visible) {
      viewport.scrollLeft = Math.min(left, right - visible);
    }
    measureColumns();
  }

  function resize(column: Column, delta: number) {
    setWidths((values) => {
      if (delta === 0) values.delete(column.id);
      else {
        const base = Math.max(1, column.widthDp);
        const next = Math.round(values.get(column.id) ?? base) + delta;
        values.set(column.id, Math.min(Math.max(4096, base), Math.max(Math.min(32, base), next)));
      }
      return values;
    });
  }

  function resizeKey(column: Column, event: KeyboardEvent & { currentTarget: HTMLButtonElement }) {
    if (event.defaultPrevented || event.isComposing || event.altKey) return;
    if (event.key !== "ArrowLeft" && event.key !== "ArrowRight" && event.key !== "Home") return;
    if (event.ctrlKey || event.metaKey) {
      if (event.key === "Home") return;
      event.preventDefault();
      event.stopPropagation();
      const cell = event.key === "ArrowLeft" ? header.firstElementChild : header.lastElementChild;
      cell?.querySelector("button")?.focus({ preventScroll: true });
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    const step = event.shiftKey ? 1 : 8;
    resize(column, event.key === "Home" ? 0 : event.key === "ArrowLeft" ? -step : step);
    revealColumn(event.currentTarget);
  }

  function navigate(event: KeyboardEvent) {
    if (event.target !== viewport || event.defaultPrevented || event.isComposing || event.altKey) return;
    if (event.key === "ArrowLeft" || event.key === "ArrowRight") {
      if (!clipped()) return;
      event.preventDefault();
      event.stopPropagation();
      panColumns(event.key === "ArrowLeft" ? -1 : 1, event.ctrlKey || event.metaKey);
      return;
    }
    const current = activeIndex();
    const last = snapshot().totalRows - 1;
    if (event.key === " ") {
      if (current === undefined || current < 0 || current > last) return;
      event.preventDefault();
      event.stopPropagation();
      select(current, {
        ctrlKey: true,
        metaKey: event.metaKey,
        shiftKey: event.shiftKey,
      } as KeyboardEvent);
      return;
    }
    let next: number;
    switch (event.key) {
      case "Home":
        next = 0;
        break;
      case "End":
        next = last;
        break;
      case "PageDown":
        next = (current ?? start()) + visibleWindow().size;
        break;
      case "PageUp":
        next = (current ?? start()) - visibleWindow().size;
        break;
      case "ArrowDown":
      case "ArrowUp":
        next = current === undefined
          ? start()
          : current + (event.key === "ArrowDown" ? 1 : -1);
        break;
      default:
        return;
    }
    event.preventDefault();
    event.stopPropagation();
    if (last < 0) return;
    next = Math.max(0, Math.min(last, next));
    const scroll = scrollForRow(next, viewport.scrollTop);
    if (scroll !== viewport.scrollTop) {
      viewport.scrollTop = scroll;
      measure();
    }
    if (event.ctrlKey || event.metaKey) {
      revealGrid();
      setCursor(next);
    } else {
      select(next, event);
    }
  }

  function returnFocus(control: HTMLElement) {
    if (control.contains(control.ownerDocument.activeElement)) viewport.focus({ preventScroll: true });
  }

  // The owning Show or For disposes its children before removing the focused DOM node.
  function returnFocusOnRemoval(control: HTMLElement) {
    onCleanup(() => returnFocus(control));
  }

  const guideAction = createMemo(() => {
    if (snapshot().totalRows || hasActions() || loading() || snapshot().query.filterText ||
      props.emptyState === "Loading" || !props.onAction) return;
    return props.emptyAction;
  });
  const guideId = createMemo(() => guideAction()?.id);
  const guideTarget = createMemo(() => {
    const id = guideId();
    return id ? { id, target: target() } : undefined;
  });

  let restoreSource: string | undefined;
  function actionButton(button: HTMLButtonElement, enabled: () => boolean, choice?: string) {
    if (choice) {
      const current = target();
      // A new target retires stale click handlers, not the user's focus on a source choice.
      onCleanup(() => {
        if (button.ownerDocument.activeElement !== button) return;
        if (target() !== current && sources()?.some((item) => item.definition.id === choice && item.status.enabled)) {
          restoreSource = choice;
        } else returnFocus(button);
      });
      if (restoreSource === choice) {
        restoreSource = undefined;
        onMount(() => button.focus({ preventScroll: true }));
      }
    } else returnFocusOnRemoval(button);
    createRenderEffect(() => {
      const disabled = props.connected === false || !props.onAction || !enabled() ||
        (staleTarget() && (!choice || button.ownerDocument.activeElement !== button));
      if (disabled) returnFocus(button);
      button.disabled = disabled;
    });
  }

  function actionButtons(list: typeof sources, item: string, choices: boolean) {
    const ids = createMemo(() => list()?.map((action) => action.definition.id));
    return (
      <For each={ids()}>
        {(id, index) => {
          const action = () => list()![index()];
          const title = () => t(action().definition.title);
          const reason = () => action().status.disabledReason && t(action().status.disabledReason!);
          return (
            <button
              ref={(button) => actionButton(button, () => action().status.enabled, choices ? id : undefined)}
              type="button"
              class="wb-table-action"
              data-workbench-focus-target
              aria-label={accessibleIconName(title(), id)}
              aria-pressed={choices ? action().status.checked : undefined}
              aria-disabled={choices && staleTarget() ? true : undefined}
              aria-description={reason()}
              title={reason()}
              onClick={(event) => {
                if (!staleTarget() && event.currentTarget.isConnected && !event.currentTarget.disabled) {
                  props.onAction?.(id, item);
                }
              }}
            >
              <IconLabel text={title()} />
            </button>
          );
        }}
      </For>
    );
  }

  function Toolbar() {
    const [composition, setComposition] = createSignal<string>();
    return (
      <div ref={returnFocusOnRemoval} class="wb-table-toolbar" classList={{ "wb-table-wrap": compact() || clipped() || detailedCount() }}>
        <div class="wb-table-search">
          <WorkbenchIcon name="filter_list" />
          <input
            ref={filterInput}
            class="wb-table-filter"
            aria-label={t("Filter rows")}
            aria-controls={gridId}
            placeholder={compact() ? t("Filter") : t("Filter rows")}
            readOnly={stalePage()}
            value={composition() ?? query().filterText}
            onCompositionStart={(event) => setComposition(event.currentTarget.value)}
            onCompositionEnd={(event) => {
              if (event.currentTarget !== filterInput || composition() === undefined) return;
              changeQuery({ filterText: event.currentTarget.value });
              setComposition(undefined);
            }}
            onInput={(event) => {
              const input = event.currentTarget;
              if (input !== filterInput || stalePage()) return;
              if (event.isComposing || composition() !== undefined) setComposition(input.value);
              else changeQuery({ filterText: input.value });
            }}
            onKeyDown={(event) => {
              if (event.key !== "Escape" || event.defaultPrevented || event.isComposing ||
                composition() !== undefined || stalePage() || !query().filterText) return;
              event.preventDefault();
              event.stopPropagation();
              changeQuery({ filterText: "" });
            }}
          />
          <Show when={query().filterText}>
            <ToolButton
              class="workbench-icon-button"
              aria-label={t("Clear filter")}
              hint={toolHint(t("Clear filter"), "Escape")}
              disabled={stalePage()}
              onClick={() => {
                changeQuery({ filterText: "" });
                filterInput.focus();
              }}
            >
              <WorkbenchIcon name="close" />
            </ToolButton>
          </Show>
        </div>
        <Show when={clipped()}>
          <div ref={returnFocusOnRemoval} class="wb-table-pan">
            <ToolButton
              class="workbench-icon-button"
              aria-label={t("Show previous columns")}
              aria-controls={gridId}
              hint={toolHint(t("Show previous columns"), "Left")}
              disabled={!canPanLeft()}
              onClick={() => {
                viewport.focus({ preventScroll: true });
                panColumns(-1);
              }}
            >
              <WorkbenchIcon name="chevron_left" />
            </ToolButton>
            <Show when={!compact()}><span>{t("Columns")}</span></Show>
            <ToolButton
              class="workbench-icon-button"
              aria-label={t("Show next columns")}
              aria-controls={gridId}
              hint={toolHint(t("Show next columns"), "Right")}
              disabled={!canPanRight()}
              onClick={() => {
                viewport.focus({ preventScroll: true });
                panColumns(1);
              }}
            >
              <WorkbenchIcon name="chevron_right" />
            </ToolButton>
          </div>
        </Show>
        <span class="wb-table-count" role="status" aria-live="polite" aria-atomic="true" title={count()}>
          {count()}
        </span>
      </div>
    );
  }

  return (
    <div class="wb-table" classList={{ "wb-table-guided": guidedEmpty() }}>
      <Show when={!guidedEmpty()}>
        <div class="wb-table-controls">
          <Show when={hasActions() && target()} keyed>
            {(current) => (
              <div class="wb-table-actions" role="group" aria-label={t("Table actions")}>
                {actionButtons(sources, current.item, true)}
                {actionButtons(actions, current.item, false)}
              </div>
            )}
          </Show>
          <Show when={!staleTarget() && props.summary?.trim()}>
            <div class="wb-table-summary" role="status" aria-atomic="true">{props.summary}</div>
          </Show>
          <Show when={source()} keyed>{(_source) => <Toolbar />}</Show>
        </div>
      </Show>
      <span class="workbench-activity-announcement" role="status" aria-live="polite" aria-atomic="true">
        {widthAnnouncement()}
      </span>
      <div
        ref={viewport}
        id={gridId}
        class="wb-table-viewport workbench-list"
        role="grid"
        tabIndex={0}
        style={{ "--wb-table-columns": columns() }}
        aria-label={guidedEmpty() && props.label || t("Table")}
        aria-describedby={guidedEmpty() ? `${gridId}-message` : undefined}
        aria-description={clipped() ? t(panHelp) : undefined}
        aria-keyshortcuts={clipped() ? "ArrowLeft ArrowRight Control+ArrowLeft Control+ArrowRight" : undefined}
        aria-activedescendant={activeId()}
        aria-rowcount={guidedEmpty() ? 0 : snapshot().totalRows + 1}
        aria-colcount={columnIds().length}
        aria-busy={stalePage() || loading() || props.emptyState === "Loading"}
        aria-multiselectable="true"
        onScroll={measure}
        onKeyDown={navigate}
      >
        <div
          ref={header}
          class="wb-table-line wb-table-header"
          hidden={guidedEmpty()}
          role="row"
          aria-rowindex={1}
        >
          <For each={guidedEmpty() ? undefined : columnIds()}>
            {(id, index) => {
              const col = () => snapshot().columns[index()];
              const sorted = () => query().sortColumn === id;
              return (
                <div
                  role="columnheader"
                  aria-sort={sorted()
                    ? (query().ascending ? "ascending" : "descending")
                    : undefined}
                >
                  <button
                    type="button"
                    ref={returnFocusOnRemoval}
                    class="wb-table-sort"
                    classList={{ "wb-table-numeric": col().numeric }}
                    title={`${widthDescription(col())}. ${col().sortable ? t("Sort") : t("Reset width")}. ${t(resizeHelp)}`}
                    aria-label={col().sortable ? col().label || id : t("Reset {column} width", { column: col().label || id })}
                    aria-description={t(resizeHelp)}
                    aria-keyshortcuts="ArrowLeft ArrowRight Home Control+ArrowLeft Control+ArrowRight"
                    onFocus={(event) => {
                      setFocusedColumn(id);
                      revealColumn(event.currentTarget);
                    }}
                    onBlur={() => setFocusedColumn(undefined)}
                    onKeyDown={(event) => resizeKey(col(), event)}
                    onClick={() => {
                      if (!col().sortable) return resize(col(), 0);
                      changeQuery({
                        sortColumn: id,
                        ascending: !sorted() || !query().ascending,
                      });
                    }}
                  >
                    <span class="wb-table-text">{col().label}</span>
                    <Show when={sorted()}>
                      <WorkbenchIcon
                        name={query().ascending ? "arrow_upward" : "arrow_downward"}
                        size="search"
                      />
                    </Show>
                  </button>
                </div>
              );
            }}
          </For>
        </div>
        <div ref={body} class="wb-table-body" role="rowgroup">
          <div
            aria-hidden="true"
            style={{ height: "calc(var(--size-row) * " + first() + ")" }}
          />
          <For each={rowIds()}>
            {(_rowId, i) => {
              const row = () => rows()[i()];
              const selected = createMemo(() =>
                pageSelection()?.has(row().id) ?? row().selected
              );
              const index = () => first() + i();
              return (
                <div
                  id={rowIdPrefix + index()}
                  class="wb-table-line wb-table-row"
                  classList={{
                    "wb-table-selected": selected(),
                    "wb-table-current": index() === activeIndex(),
                  }}
                  role="row"
                  aria-rowindex={index() + 2}
                  aria-selected={selected()}
                  onClick={(event) => {
                    if (!event.currentTarget.isConnected) return;
                    viewport.focus({ preventScroll: true });
                    select(index(), event);
                  }}
                >
                  <For each={columnIds()}>
                    {(_colId, j) => (
                      <div
                        role="gridcell"
                        classList={{
                          "wb-table-numeric": snapshot().columns[j()].numeric,
                        }}
                        title={row().cells[j()]?.text}
                      >
                        <span class="wb-table-text">{row().cells[j()]?.text}</span>
                        <Show when={j() === 0 && row().badge}>
                          <span class="workbench-collection-badge" title={row().badge}>
                            {row().badge}
                          </span>
                        </Show>
                      </div>
                    )}
                  </For>
                </div>
              );
            }}
          </For>
          <div
            aria-hidden="true"
            style={{
              height: "calc(var(--size-row) * " +
                Math.max(0, snapshot().totalRows - first() - rows().length) +
                ")",
            }}
          />
        </div>
      </div>
      <Show when={!rows().length}>
        <div class="workbench-view-empty wb-table-empty" classList={{ "workbench-view-empty--guide": guidedEmpty() }}>
          <span id={`${gridId}-message`} role={props.emptyState === "Error" ? "alert" : "status"}>{emptyMessage()}</span>
          <Show when={guideTarget()} keyed>
            {(current) => (
              <button
                ref={(button) => actionButton(button, () => guideAction()!.enabled)}
                type="button"
                class="workbench-view-action"
                title={guideAction()!.disabledReason}
                aria-description={guideAction()!.disabledReason}
                onClick={(event) => {
                  if (event.currentTarget.isConnected && !event.currentTarget.disabled) props.onAction?.(current.id);
                }}
              >
                <IconLabel text={guideAction()!.label} />
              </button>
            )}
          </Show>
        </div>
      </Show>
    </div>
  );
}
