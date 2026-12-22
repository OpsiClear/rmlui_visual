import { createMemo, createSignal, For, Index, type JSX, Match, Show, Switch, createEffect } from "solid-js";
import { accessibleIconName, parseIconLabel } from "../../icons/iconNames.ts";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { ActionPresentation, CollectionSnapshot, PropertyField } from "../../workbench/types.ts";
import { t } from "../../workbench/locale.ts";

export function InspectorAction(props: {
  action: ActionPresentation;
  primary?: boolean;
  onAction?: (id: string) => void;
}) {
  const label = createMemo(() => accessibleIconName(t(props.action.definition.title), props.action.definition.id));
  const disabledReason = createMemo(() =>
    props.action.status.disabledReason ? t(props.action.status.disabledReason) : undefined
  );
  const icon = createMemo(() => parseIconLabel(props.action.definition.title).find((part) => part.icon)?.icon);
  const pressed = () => {
    const { definition, status } = props.action;
    if (definition.toolbar?.role === "command") return undefined;
    return definition.toolbar ? status.checked : status.checked || undefined;
  };
  return (
    <button
      type="button"
      class="workbench-inspector-action"
      classList={{
        "workbench-icon-button": !!icon(),
        "workbench-view-action": !icon(),
        "workbench-view-action--secondary": !icon() && !props.primary,
        selected: !!icon() && pressed(),
      }}
      aria-label={label()}
      aria-pressed={pressed()}
      aria-description={disabledReason()}
      title={disabledReason() || label()}
      disabled={!props.action.status.enabled || !props.onAction}
      onClick={() => props.onAction?.(props.action.definition.id)}
    >
      <Show when={icon()} fallback={label()}>
        {(name) => <WorkbenchIcon name={name()} size="md" />}
      </Show>
    </button>
  );
}

export function InspectorChoice(props: { children: JSX.Element }) {
  return (
    <span class="workbench-inspector-choice">
      {props.children}
      <WorkbenchIcon name="expand_more" size="md" />
    </span>
  );
}

interface CollectionInspectorProps {
  collection: CollectionSnapshot;
  children: JSX.Element;
  idleAction?: JSX.Element;
  fields?: readonly PropertyField[];
  readOnly?: boolean;
  onFieldChange?: (id: string, value: unknown, draft: string) => void;
  actionsAt?: (surface: string) => ActionPresentation[];
  onAction?: (id: string) => void;
}

function CollectionFilter(props: Pick<CollectionInspectorProps, "readOnly" | "onFieldChange"> & {
  field: PropertyField;
  focusList: () => void;
}) {
  // A server projection can arrive while the next query is still being typed.
  const [editing, setEditing] = createSignal<string>();
  const disabled = () => props.readOnly || props.field.enabled === false;
  function update(value: string) {
    if (props.field.kind === "Text") setEditing(value);
    props.onFieldChange?.(props.field.id, value, value);
  }
  return (
    <Switch>
      <Match when={props.field.kind === "Choice"}>
        <label class="workbench-property-row">
          <span class="workbench-property-label"><IconLabel text={props.field.label} /></span>
          <InspectorChoice>
            <select
              class="workbench-property-select"
              aria-label={props.field.label}
              value={props.field.draft}
              disabled={disabled()}
              onChange={(event) => update(event.currentTarget.value)}
            >
              <For each={props.field.choices}>
                {(choice) => (
                  <option value={choice.value} selected={props.field.draft === choice.value}>
                    {choice.label}
                  </option>
                )}
              </For>
            </select>
          </InspectorChoice>
        </label>
      </Match>
      <Match when={props.field.kind === "Text"}>
        <input
          type="search"
          class="workbench-property-input"
          aria-label={props.field.label}
          placeholder={props.field.placeholder || props.field.label}
          title={props.field.placeholder || props.field.label}
          value={editing() ?? props.field.draft}
          disabled={disabled()}
          onInput={(event) => update(event.currentTarget.value)}
          onBlur={() => setEditing(undefined)}
          onKeyDown={(event) => {
            if (event.isComposing || event.altKey || event.ctrlKey || event.metaKey) return;
            if (event.key === "Escape" && event.currentTarget.value) update("");
            else if (event.key === "Enter" || event.key === "ArrowDown") props.focusList();
            else return;
            event.stopPropagation();
            event.preventDefault();
          }}
        />
      </Match>
    </Switch>
  );
}

export function CollectionInspector(props: CollectionInspectorProps) {
  let list!: HTMLDivElement;
  const selection = createMemo(() => !!(props.collection.primaryId || props.collection.selectedIds?.length));
  const sectionActions = createMemo(() => props.actionsAt?.("section"));
  const sectionTitle = createMemo(() => props.collection.gallery?.section || props.collection.label);
  createEffect((previous: string | undefined) => {
    const title = sectionTitle();
    if (previous !== undefined && previous !== title) {
      const tree = list.querySelector<HTMLElement>('[role="tree"]');
      if (tree) {
        tree.scrollTop = 0;
        tree.querySelector<HTMLElement>('[aria-selected="true"][tabindex="0"]')?.scrollIntoView({ block: "nearest" });
      }
    }
    return title;
  });
  // The empty key collects uncategorized commands under the collection's own name.
  const sections = createMemo(() => {
    const groups = new Map<string, ActionPresentation[]>();
    for (const action of props.actionsAt?.("sections") ?? []) {
      const { category } = action.definition;
      const key = category === props.collection.label ? "" : category ?? "";
      const group = groups.get(key);
      if (group) group.push(action);
      else groups.set(key, [action]);
    }
    return groups;
  });
  const buttons = (actions: () => ActionPresentation[] | undefined) => (
    <Index each={actions()}>
      {(action) => <InspectorAction action={action()} onAction={props.readOnly ? undefined : props.onAction} />}
    </Index>
  );
  function focusList() {
    list.querySelector<HTMLElement>('[tabindex="0"]')?.focus();
  }
  return (
    <div class="workbench-inspector workbench-collection-inspector">
      <Show when={props.collection.scope || props.collection.id} keyed>
        {(_scope) => (
          <Index each={props.fields}>
            {(field) => <CollectionFilter {...props} field={field()} focusList={focusList} />}
          </Index>
        )}
      </Show>
      <Show
        when={sectionActions()?.length}
        fallback={<h3 class="workbench-collection-heading">{sectionTitle()}</h3>}
      >
        <div class="workbench-inspector-heading">
          <h3 class="workbench-collection-heading" aria-live="polite">{sectionTitle()}</h3>
          {buttons(sectionActions)}
        </div>
      </Show>
      <div class="workbench-collection-inspector-list" ref={list}>{props.children}</div>
      <Show when={selection() || props.collection.gallery?.detailsTitle}>
        <div class="workbench-inspector-heading">
          <span role="status">{props.collection.gallery?.detailsTitle}</span>
          <Show when={selection()}>{buttons(() => props.actionsAt?.("selection"))}</Show>
        </div>
      </Show>
      <For each={props.collection.gallery?.details}>
        {([label, text]) => (
          <Show when={label} fallback={<div>{text}</div>}>
            <div class="workbench-property-row"><span class="workbench-property-label">{label}</span><span>{text}</span></div>
          </Show>
        )}
      </For>
      <Show when={selection()} fallback={props.idleAction}>
        <div class="workbench-inspector-commands">{buttons(() => props.actionsAt?.("details"))}</div>
      </Show>
      <For each={[...sections().keys()]}>
        {(category) => {
          const [open, setOpen] = createSignal(false);
          return (
            <details class="workbench-inspector-section" onToggle={(event) => setOpen(event.currentTarget.open)}>
              <summary>
                <WorkbenchIcon name={open() ? "expand_more" : "chevron_right"} />
                {category ? t(category) : props.collection.label}
              </summary>
              <div class="workbench-inspector-commands">{buttons(() => sections().get(category))}</div>
            </details>
          );
        }}
      </For>
    </div>
  );
}
