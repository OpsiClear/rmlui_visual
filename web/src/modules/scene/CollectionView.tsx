import { createMemo, createSignal, For, onCleanup, Show } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { CollectionSnapshot } from "../../workbench/types.ts";

export type CollectionInteraction =
  | { type: "select"; id: string; additive?: boolean }
  | { type: "expand"; id: string; expanded: boolean }
  | { type: "action"; id: string };

export function CollectionView(props: {
  collection: CollectionSnapshot;
  standalone?: boolean;
  selectedRow?: string | null;
  selectedRows?: ReadonlySet<string>;
  onInteract?: (interaction: CollectionInteraction) => void;
}) {
  const [selection, setSelection] = createSignal<ReadonlySet<string>>(
    new Set(),
  );
  const [focused, setFocused] = createSignal<string>();
  const selected = (id: string) =>
    props.selectedRows !== undefined
      ? props.selectedRows.has(id)
      : props.selectedRow === undefined
      ? selection().has(id)
      : props.selectedRow === id;
  const [expansion, setExpansion] = createSignal<ReadonlyMap<string, boolean>>(
    new Map(),
  );
  const elements = new Map<string, HTMLDivElement>();
  const byId = createMemo(() =>
    new Map(props.collection.rows.map((row) => [row.id, row]))
  );
  const expanded = (id: string) =>
    props.standalone
      ? expansion().get(id) ?? byId().get(id)?.expanded
      : byId().get(id)?.expanded;
  const visible = createMemo(() => {
    if (!props.collection.tree) {
      return props.collection.rows.map((row) => row.id);
    }
    return props.collection.rows.filter((row) => {
      const seen = new Set([row.id]);
      let parent = row.parent;
      while (parent && !seen.has(parent)) {
        if (expanded(parent) === false) return false;
        seen.add(parent);
        parent = byId().get(parent)?.parent;
      }
      return true;
    }).map((row) => row.id);
  });
  const tabStop = () => {
    const id = focused();
    return id !== undefined && visible().includes(id) ? id : visible()[0];
  };

  function select(id: string, additive: boolean) {
    setSelection((current) => {
      if (!props.collection.multiple || !additive) return new Set([id]);
      const next = new Set(current);
      if (!next.delete(id)) next.add(id);
      return next;
    });
    props.onInteract?.({
      type: "select",
      id,
      ...(additive ? { additive: true } : {}),
    });
  }

  function disclose(id: string, next: boolean) {
    if (props.standalone) {
      setExpansion((current) => new Map(current).set(id, next));
    }
    props.onInteract?.({ type: "expand", id, expanded: next });
  }

  function navigate(event: KeyboardEvent, id: string) {
    const rows = visible();
    const index = rows.indexOf(id);
    let target: string | undefined;
    switch (event.key) {
      case "ArrowUp":
        target = rows[index - 1];
        break;
      case "ArrowDown":
        target = rows[index + 1];
        break;
      case "Home":
        target = rows[0];
        break;
      case "End":
        target = rows.at(-1);
        break;
      case "ArrowRight":
        if (!props.collection.tree) return;
        if (expanded(id) === false) disclose(id, true);
        else if (byId().get(rows[index + 1])?.parent === id) {
          target = rows[index + 1];
        }
        break;
      case "ArrowLeft":
        if (!props.collection.tree) return;
        if (expanded(id) === true) disclose(id, false);
        else target = byId().get(id)?.parent;
        break;
      case "Enter":
      case " ":
        select(
          id,
          event.ctrlKey || event.metaKey ||
            (event.key === " " && !!props.collection.multiple),
        );
        break;
      default:
        return;
    }
    event.preventDefault();
    if (target !== undefined) elements.get(target)?.focus();
  }

  const message = () =>
    props.collection.message || (
      props.collection.state === "Loading"
        ? "Loading…"
        : props.collection.state === "Error"
        ? "Could not load items."
        : "No items."
    );
  const hasReadyRows = () =>
    props.collection.state === "Ready" && visible().length > 0;

  return (
    <Show
      when={hasReadyRows()}
      fallback={
        <div class="workbench-view-empty">
          <span role={props.collection.state === "Error" ? "alert" : "status"}>
            {message()}
          </span>
          <Show when={props.collection.emptyAction}>
            {(action) => (
              <button
                type="button"
                class="workbench-view-action"
                disabled={!action().enabled}
                onClick={() =>
                  props.onInteract?.({ type: "action", id: action().id })}
              >
                <IconLabel text={action().label} />
              </button>
            )}
          </Show>
        </div>
      }
    >
      <div
        class="workbench-list"
        role={props.collection.tree ? "tree" : "listbox"}
        aria-label={props.collection.label}
        aria-multiselectable={props.collection.multiple || undefined}
      >
        <For each={visible()}>
          {(id) => {
            const row = () => byId().get(id)!;
            onCleanup(() => elements.delete(id));
            return (
              <div
                ref={(element) => {
                  elements.set(id, element);
                }}
                class="workbench-list-row workbench-collection-row"
                classList={{ selected: selected(id) }}
                role={props.collection.tree ? "treeitem" : "option"}
                aria-selected={selected(id)}
                aria-expanded={props.collection.tree ? expanded(id) : undefined}
                aria-level={props.collection.tree ? row().depth + 1 : undefined}
                tabIndex={tabStop() === id ? 0 : -1}
                onFocus={() => setFocused(id)}
                onKeyDown={(event) => navigate(event, id)}
                onClick={(event) => {
                  event.currentTarget.focus();
                  select(id, event.ctrlKey || event.metaKey);
                }}
              >
                <span
                  class="workbench-collection-indent"
                  style={{
                    width: `calc(var(--space-indent) * ${row().depth})`,
                  }}
                />
                <span
                  class="workbench-collection-disclosure"
                  aria-hidden="true"
                  onClick={(event) => {
                    const current = expanded(id);
                    if (current === undefined) return;
                    event.stopPropagation();
                    elements.get(id)?.focus();
                    disclose(id, !current);
                  }}
                >
                  <Show when={expanded(id) !== undefined}>
                    <WorkbenchIcon
                      name={expanded(id) ? "expand_more" : "chevron_right"}
                    />
                  </Show>
                </span>
                <Show when={row().color}>
                  {(color) => (
                    <span
                      class="workbench-collection-swatch"
                      style={{ "background-color": color() }}
                    />
                  )}
                </Show>
                <span class="workbench-collection-title">
                  <IconLabel text={row().title} />
                </span>
                <Show when={row().detail}>
                  <span class="workbench-collection-detail">
                    {row().detail}
                  </span>
                </Show>
                <Show when={row().badge}>
                  <span class="workbench-collection-badge">{row().badge}</span>
                </Show>
                <Show when={row().progress}>
                  {(progress) => (
                    <progress
                      class="workbench-collection-progress"
                      aria-label={row().title + " progress"}
                      value={progress().total > 0
                        ? progress().completed
                        : undefined}
                      max={progress().total || 1}
                    />
                  )}
                </Show>
              </div>
            );
          }}
        </For>
      </div>
    </Show>
  );
}
