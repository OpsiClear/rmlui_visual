import { Component, createEffect, createSignal, For, Show } from "solid-js";
import { GuiVector2Message, GuiVector3Message } from "../WebsocketMessages.ts";
import { ViserInputComponent } from "./common.tsx";
import { formControlBase } from "./ComponentStyles.css.ts";
import { useIndexedNumberAdjustment } from "./hooks/useNumberAdjustment.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import {
  getVectorAdjustmentValue,
  parseVectorInputValue,
  syncVectorInputElements,
} from "./vectorInputSync.ts";

interface VectorInputProps {
  uuid: string;
  n: 2 | 3;
  value: number[];
  onChange: (value: number[]) => void;
  min: number[] | null;
  max: number[] | null;
  step: number;
  precision: number;
  disabled: boolean;
  label?: string;
}

/** Per-axis aria labels — first three positions mirror the typical
 * x / y / z labelling used in 3D engines. Used inline below. */
const AXIS_LABELS = ["X", "Y", "Z"] as const;

const VectorInput: Component<VectorInputProps> = (props) => {
  // Track the one input currently being edited so server syncs do not
  // overwrite partial numeric text like "-" or "1e".
  const [focusedIndex, setFocusedIndex] = createSignal(-1);
  const inputRefs: Array<HTMLInputElement | undefined> = [];

  createEffect(() => {
    syncVectorInputElements({
      focusedIndex: focusedIndex(),
      inputElements: inputRefs,
      propValues: props.value,
    });
  });

  const { handleKeyDown, handleWheel } = useIndexedNumberAdjustment({
    getValue: (index) =>
      getVectorAdjustmentValue({
        propValue: props.value[index] ?? 0,
        rawValue: inputRefs[index]?.value ?? String(props.value[index] ?? 0),
      }),
    setValue: (index, value) => {
      if (inputRefs[index]) {
        inputRefs[index]!.value = String(value);
      }

      const updated = [...props.value];
      updated[index] = value;
      props.onChange(updated);
    },
    step: props.step,
    getMin: (index) => props.min !== null ? props.min[index] : null,
    getMax: (index) => props.max !== null ? props.max[index] : null,
    precision: props.precision,
  });

  return (
    <div
      style={{
        display: "flex",
        "justify-content": "space-between",
        gap: "var(--viser-spacing-sm)",
      }}
    >
      <For each={Array.from({ length: props.n }, (_, i) => i)}>
        {(i) => (
          <input
            ref={(element) => {
              inputRefs[i] = element;
            }}
            type="number"
            class={formControlBase}
            id={i === 0 ? props.uuid : undefined}
            aria-label={props.label
              ? `${props.label} ${AXIS_LABELS[i] ?? `component ${i + 1}`}`
              : `${AXIS_LABELS[i] ?? `component ${i + 1}`}`}
            aria-disabled={props.disabled ? "true" : undefined}
            onInput={(e) => {
              const parsedValue = parseVectorInputValue(e.currentTarget.value);
              if (parsedValue === null) {
                return;
              }

              const updated = [...props.value];
              updated[i] = parsedValue;
              props.onChange(updated);
            }}
            onFocus={() => setFocusedIndex(i)}
            onBlur={() => setFocusedIndex(-1)}
            onWheel={(e) => handleWheel(e, i)}
            onKeyDown={(e) => handleKeyDown(e, i)}
            step={props.step}
            min={props.min === null ? undefined : props.min[i]}
            max={props.max === null ? undefined : props.max[i]}
            disabled={props.disabled}
            // Vector cells must be willing to shrink to zero (`width: 0` +
            // `flex-grow: 1`), and align numbers to the right so values of
            // varying widths still line up at the decimal point.
            style={{
              "flex-grow": 1,
              "flex-basis": "0",
              width: 0,
              "text-align": "right",
            }}
          />
        )}
      </For>
    </div>
  );
};

export const Vector2Component: Component<{ uuid: string }> = (props) => {
  // Use hooks for config and actions
  const { config, visible, disabled, label, hint, controlLayout, value } =
    useGuiConfig<GuiVector2Message>(props.uuid);
  const { setValue } = useGuiActions();

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <VectorInput
          uuid={props.uuid}
          n={2}
          value={(value() as number[]) ?? [0, 0]}
          onChange={(v: number[]) => setValue(props.uuid, v)}
          min={config()?.props?.min ?? null}
          max={config()?.props?.max ?? null}
          step={config()?.props?.step ?? 1}
          precision={config()?.props?.precision ?? 2}
          disabled={disabled()}
          label={label()}
        />
      </ViserInputComponent>
    </Show>
  );
};

export const Vector3Component: Component<{ uuid: string }> = (props) => {
  // Use hooks for config and actions
  const { config, visible, disabled, label, hint, controlLayout, value } =
    useGuiConfig<GuiVector3Message>(props.uuid);
  const { setValue } = useGuiActions();

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <VectorInput
          uuid={props.uuid}
          n={3}
          value={(value() as number[]) ?? [0, 0, 0]}
          onChange={(v: number[]) => setValue(props.uuid, v)}
          min={config()?.props?.min ?? null}
          max={config()?.props?.max ?? null}
          step={config()?.props?.step ?? 1}
          precision={config()?.props?.precision ?? 2}
          disabled={disabled()}
          label={label()}
        />
      </ViserInputComponent>
    </Show>
  );
};
