import {
  createEffect,
  createMemo,
  createSignal,
  For,
  onCleanup,
  onMount,
} from "solid-js";
import type { TableInteraction, TableQuery, TableSnapshot } from "../types.ts";
import "./workbenchViews.css";

export function TableView(props: {
  snapshot: TableSnapshot;
  interactTable: (interaction: TableInteraction) => void;
}) {
  let viewport!: HTMLDivElement;
  let header!: HTMLDivElement;
  const [visibleWindow, setVisibleWindow] = createSignal({
    start: 0,
    size: 12,
  });
  const [filter, setFilter] = createSignal(props.snapshot.query.filterText);
  const [cursor, setCursor] = createSignal<number>();
  const [rowHeight, setRowHeight] = createSignal(0);
  const [pending, setPending] = createSignal<
    { viewId: string; index: number; ctrl: boolean; shift: boolean }
  >();
  let requested = "";
  let filterView = props.snapshot.viewId;
  let filterRevision = props.snapshot.revision;
  let pendingFilter: string | undefined;
  const query = () => props.snapshot.query;
  const start = () =>
    Math.min(visibleWindow().start, Math.max(0, props.snapshot.totalRows - 1));
  const end = () =>
    Math.min(props.snapshot.totalRows, start() + visibleWindow().size + 1);
  const first = () => Math.max(start(), query().offset);
  const rows = createMemo(() =>
    props.snapshot.rows.slice(
      Math.max(0, first() - query().offset),
      Math.max(0, end() - query().offset),
    )
  );
  const columns = () =>
    props.snapshot.columns.map((col) => Math.max(1, col.widthDp) + "px").join(
      " ",
    );

  function measure() {
    const row = header.offsetHeight;
    if (!row) return;
    setRowHeight(row);
    setVisibleWindow({
      start: Math.floor(viewport.scrollTop / row),
      size: Math.max(1, Math.ceil((viewport.clientHeight - row) / row)),
    });
  }

  onMount(() => {
    viewport.scrollTop = query().offset * header.offsetHeight;
    measure();
    if (typeof ResizeObserver === "undefined") return;
    const observer = new ResizeObserver(measure);
    observer.observe(viewport);
    observer.observe(header);
    onCleanup(() => observer.disconnect());
  });

  createEffect(() => {
    const { viewId, revision, query: { filterText } } = props.snapshot;
    if (viewId === filterView && revision < filterRevision) return;
    filterRevision = revision;
    if (viewId !== filterView || filterText === pendingFilter) {
      filterView = viewId;
      pendingFilter = undefined;
    }
    if (pendingFilter === undefined) setFilter(filterText);
  });
  createEffect(() => {
    const snapshot = props.snapshot;
    if (
      start() >= query().offset &&
      end() <= query().offset + snapshot.rows.length
    ) {
      requested = "";
      return;
    }
    if (!snapshot.totalRows || pendingFilter !== undefined) return;
    const offset = Math.max(0, start() - visibleWindow().size);
    const limit = Math.max(visibleWindow().size * 3, query().limit);
    const key = JSON.stringify([
      snapshot.viewId,
      query().sortColumn,
      query().ascending,
      query().filterText,
      offset,
      limit,
    ]);
    if (key === requested) return;
    requested = key;
    props.interactTable({
      viewId: snapshot.viewId,
      query: { ...query(), offset, limit },
    });
  });
  createEffect(() => {
    const selection = pending();
    if (!selection) return;
    if (
      selection.viewId !== props.snapshot.viewId ||
      selection.index >= props.snapshot.totalRows
    ) {
      setPending(undefined);
      return;
    }
    const rowId = props.snapshot.rows[selection.index - query().offset]?.id;
    if (!rowId) return;
    setPending(undefined);
    setCursor(selection.index);
    props.interactTable({
      viewId: selection.viewId,
      rowId,
      ctrl: selection.ctrl,
      shift: selection.shift,
    });
  });

  function changeQuery(update: Partial<TableQuery>) {
    viewport.scrollTop = 0;
    measure();
    setCursor(undefined);
    setPending(undefined);
    props.interactTable({
      viewId: props.snapshot.viewId,
      query: { ...query(), filterText: pendingFilter ?? query().filterText, ...update, offset: 0 },
    });
  }

  function select(index: number, event: MouseEvent | KeyboardEvent) {
    const rowId = props.snapshot.rows[index - query().offset]?.id;
    if (!rowId) return;
    setCursor(index);
    props.interactTable({
      viewId: props.snapshot.viewId,
      rowId,
      ctrl: event.ctrlKey || event.metaKey,
      shift: event.shiftKey,
    });
  }

  function navigate(event: KeyboardEvent) {
    if (
      event.target !== viewport ||
      (event.key !== "ArrowDown" && event.key !== "ArrowUp")
    ) return;
    event.preventDefault();
    if (!props.snapshot.totalRows) return;
    const selected = props.snapshot.rows.findIndex((row) =>
      row.id === props.snapshot.primaryId
    );
    const current = pending()?.index ?? cursor() ??
      (selected < 0 ? undefined : query().offset + selected);
    const next = current === undefined ? start() : Math.max(
      0,
      Math.min(
        props.snapshot.totalRows - 1,
        current + (event.key === "ArrowDown" ? 1 : -1),
      ),
    );
    if (next < start() || next >= end() - 1) {
      viewport.scrollTop =
        Math.max(0, next - (next >= end() - 1 ? visibleWindow().size - 1 : 0)) *
        rowHeight();
      measure();
    }
    setPending({
      viewId: props.snapshot.viewId,
      index: next,
      ctrl: event.ctrlKey || event.metaKey,
      shift: event.shiftKey,
    });
  }

  return (
    <div class="wb-table">
      <input
        aria-label="Filter rows"
        placeholder="Filter rows"
        value={filter()}
        onInput={(event) => {
          pendingFilter = event.currentTarget.value;
          setFilter(pendingFilter);
          changeQuery({ filterText: pendingFilter });
        }}
      />
      <div
        ref={viewport}
        class="wb-table-viewport"
        role="grid"
        tabIndex={0}
        aria-rowcount={props.snapshot.totalRows + 1}
        aria-multiselectable="true"
        onScroll={measure}
        onKeyDown={navigate}
      >
        <div
          ref={header}
          class="wb-table-line wb-table-header"
          role="row"
          style={{ "grid-template-columns": columns() }}
        >
          <For each={props.snapshot.columns.map((column) => column.id)}>
            {(id, index) => {
              const col = () => props.snapshot.columns[index()];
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
                    disabled={!col().sortable}
                    onClick={() =>
                      changeQuery({
                        sortColumn: id,
                        ascending: !sorted() || !query().ascending,
                      })}
                  >
                    {col().label}
                    {sorted() ? (query().ascending ? " ▲" : " ▼") : ""}
                  </button>
                </div>
              );
            }}
          </For>
        </div>
        <div
          aria-hidden="true"
          style={{ height: "calc(var(--size-row) * " + first() + ")" }}
        />
        <For each={rows()}>
          {(row, i) => (
            <div
              class="wb-table-line wb-table-row"
              classList={{ "wb-table-selected": row.selected }}
              style={{ "grid-template-columns": columns() }}
              role="row"
              aria-rowindex={first() + i() + 2}
              aria-selected={row.selected}
              onClick={(event) => {
                viewport.focus({ preventScroll: true });
                setPending(undefined);
                select(first() + i(), event);
              }}
            >
              <For each={props.snapshot.columns}>
                {(col, j) => (
                  <div
                    role="gridcell"
                    classList={{ "wb-table-numeric": col.numeric }}
                  >
                    {row.cells[j()]?.text}
                    {j() === 0 && row.badge ? " " + row.badge : ""}
                  </div>
                )}
              </For>
            </div>
          )}
        </For>
        <div
          aria-hidden="true"
          style={{
            height: "calc(var(--size-row) * " +
              Math.max(0, props.snapshot.totalRows - first() - rows().length) +
              ")",
          }}
        />
      </div>
    </div>
  );
}
