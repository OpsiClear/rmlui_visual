import { createMemo, For, Index, Match, Show, Switch } from "solid-js";
import { IconLabel, WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { PropertyField, PropertyKeyState } from "../../workbench/types.ts";

interface PropertyPanelProps {
  fields: readonly PropertyField[];
  readOnly?: boolean;
  timeUnit?: "frame" | "flicks";
  onFieldChange?: (id: string, value: unknown, draft: string) => void;
  onComponentChange?: (
    id: string,
    index: number,
    value: number | undefined,
    draft: string,
  ) => void;
  onKey?: (id: string, index?: number) => void;
}

function KeyButton(props: {
  state?: PropertyKeyState;
  label: string;
  disabled: boolean;
  onClick: () => void;
}) {
  const canKey = () => props.state !== undefined && props.state !== "None";
  return (
    <Show when={canKey()}>
      <button
        type="button"
        class="workbench-icon-button workbench-property-key"
        classList={{
          keyed: props.state === "Keyed",
          animated: props.state === "Animated",
        }}
        aria-label={"Key " + props.label}
        aria-pressed={props.state === "Keyed"}
        title={props.state}
        disabled={props.disabled}
        onClick={props.onClick}
      >
        <WorkbenchIcon name="diamond" />
      </button>
    </Show>
  );
}

function NumericInput(props: {
  label: string;
  draft: string;
  integer?: boolean;
  min?: number;
  max?: number;
  placeholder?: string;
  disabled: boolean;
  onChange: (value: number | undefined, draft: string) => void;
}) {
  return (
    <input
      class="workbench-property-input"
      type="number"
      aria-label={props.label}
      value={props.draft}
      min={props.min}
      max={props.max}
      placeholder={props.placeholder}
      step={props.integer ? 1 : "any"}
      disabled={props.disabled}
      onInput={(event) => {
        const input = event.currentTarget;
        props.onChange(
          input.validity.valid && input.value !== ""
            ? input.valueAsNumber
            : undefined,
          input.value,
        );
      }}
    />
  );
}

function FieldRow(props: PropertyPanelProps & { field: PropertyField }) {
  const field = () => props.field;
  const disabled = () => !!props.readOnly || field().enabled === false;
  const change = (value: unknown, draft: string) =>
    props.onFieldChange?.(field().id, value, draft);
  const color = () => {
    const pattern = /^#[0-9a-f]{6}(?:[0-9a-f]{2})?$/i;
    const { draft, value } = field();
    if (pattern.test(draft)) return draft;
    if (typeof value === "string" && pattern.test(value)) return value;
  };

  return (
    <div class="workbench-property-row">
      <span class="workbench-property-label">
        <IconLabel text={field().label} />
      </span>
      <div class="workbench-property-controls">
        <Switch>
          <Match when={field().kind === "Boolean"}>
            <input
              type="checkbox"
              class="workbench-property-checkbox"
              aria-label={field().label}
              checked={field().draft === "true" || field().draft === "1"}
              disabled={disabled()}
              onChange={(event) =>
                change(
                  event.currentTarget.checked,
                  String(event.currentTarget.checked),
                )}
            />
          </Match>
          <Match when={field().kind === "Choice"}>
            <select
              class="workbench-property-select"
              aria-label={field().label}
              disabled={disabled()}
              onChange={(event) =>
                change(event.currentTarget.value, event.currentTarget.value)}
            >
              <For each={field().choices ?? []}>
                {(choice) => (
                  <option
                    value={choice.value}
                    selected={choice.value === field().draft}
                  >
                    {choice.label}
                  </option>
                )}
              </For>
            </select>
          </Match>
          <Match when={field().kind === "Vector"}>
            <Index each={field().components ?? []}>
              {(component, index) => (
                <div class="workbench-property-component">
                  <span>{component().label}</span>
                  <NumericInput
                    label={field().label + " " + component().label}
                    draft={component().draft}
                    placeholder={component().placeholder}
                    min={field().min}
                    max={field().max}
                    disabled={disabled()}
                    onChange={(value, draft) =>
                      props.onComponentChange?.(
                        field().id,
                        index,
                        value,
                        draft,
                      )}
                  />
                  <KeyButton
                    state={component().key}
                    label={field().label + " " + component().label}
                    disabled={disabled()}
                    onClick={() => props.onKey?.(field().id, index)}
                  />
                </div>
              )}
            </Index>
          </Match>
          <Match
            when={field().kind === "Integer" || field().kind === "Real" ||
              field().kind === "Time"}
          >
            <NumericInput
              label={field().kind === "Time"
                ? field().label + " (" + (props.timeUnit ?? "frame") + ")"
                : field().label}
              draft={field().draft}
              placeholder={field().placeholder}
              min={field().min}
              max={field().max}
              integer={field().kind !== "Real"}
              disabled={disabled()}
              onChange={change}
            />
            <Show when={field().kind === "Time"}>
              <KeyButton
                state={field().key}
                label={field().label}
                disabled={disabled()}
                onClick={() => props.onKey?.(field().id)}
              />
            </Show>
          </Match>
          <Match when={field().kind === "Color" || field().kind === "Text"}>
            <Show when={field().kind === "Color"}>
              <span
                class="workbench-property-swatch"
                style={{ "background-color": color() }}
              />
            </Show>
            <input
              class="workbench-property-input"
              type="text"
              aria-label={field().label}
              placeholder={field().placeholder}
              value={field().draft}
              disabled={disabled()}
              onInput={(event) => {
                const draft = event.currentTarget.value;
                const value = field().kind === "Color"
                  ? (/^#[0-9a-f]{6}(?:[0-9a-f]{2})?$/i.test(draft)
                    ? draft.toLowerCase()
                    : undefined)
                  : draft;
                change(value, draft);
              }}
            />
            <Show when={field().kind === "Color"}>
              <KeyButton
                state={field().key}
                label={field().label}
                disabled={disabled()}
                onClick={() => props.onKey?.(field().id)}
              />
            </Show>
          </Match>
        </Switch>
      </div>
    </div>
  );
}

export function PropertyPanelView(props: PropertyPanelProps) {
  const byId = createMemo(() =>
    new Map(props.fields.map((field) => [field.id, field]))
  );
  const ids = createMemo(() => [...byId().keys()]);
  return (
    <div class="workbench-property-panel">
      <For
        each={ids()}
        fallback={<div class="workbench-view-empty">No properties.</div>}
      >
        {(id) => <FieldRow {...props} field={byId().get(id)!} />}
      </For>
    </div>
  );
}
