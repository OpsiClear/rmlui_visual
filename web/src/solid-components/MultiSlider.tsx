import { Component, Show } from "solid-js";
import { GuiMultiSliderMessage } from "../WebsocketMessages.ts";
import { ViserInputComponent } from "./common.tsx";
import { MultiSlider } from "./MultiSliderComponent.tsx";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";

const MultiSliderComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, hint, label, controlLayout } =
    useGuiConfig<GuiMultiSliderMessage>(props.uuid);
  const { setValue } = useGuiActions();

  const updateValue = (value: number[]) => {
    setValue(props.uuid, value);
  };

  const marks = () => {
    const c = config();
    if (!c) return [];
    if (c.props._marks === null) {
      return [
        {
          value: c.props.min,
          label: `${c.props.min.toFixed(6).replace(/\.?0+$/, "")}`,
        },
        {
          value: c.props.max,
          label: `${c.props.max.toFixed(6).replace(/\.?0+$/, "")}`,
        },
      ];
    }
    return c.props._marks;
  };

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <div style={{ "padding-left": "0.1em", "padding-right": "0.1em" }}>
          <MultiSlider
            id={props.uuid}
            class={undefined}
            min={config()?.props?.min ?? 0}
            max={config()?.props?.max ?? 1}
            step={config()?.props?.step ?? undefined}
            fixedEndpoints={config()?.props?.fixed_endpoints}
            precision={config()?.props?.precision}
            minRange={config()?.props?.min_range ?? undefined}
            marks={marks()}
            value={config()?.value ?? []}
            onChange={updateValue}
            disabled={disabled()}
          />
        </div>
      </ViserInputComponent>
    </Show>
  );
};

export default MultiSliderComponent;
