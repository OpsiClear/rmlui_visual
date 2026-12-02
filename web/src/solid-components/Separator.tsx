import { Component, Show } from "solid-js";
import type { GuiSeparatorMessage } from "../WebsocketMessages.ts";
import { useGuiConfig } from "./hooks/useGuiConfig.ts";
import { ViserDisplayComponent } from "./common.tsx";

/**
 * A visual separator/divider component.
 * Renders as a horizontal line to help organize GUI controls into logical groups.
 */
const SeparatorComponent: Component<{ uuid: string }> = (props) => {
  const { visible } = useGuiConfig<GuiSeparatorMessage>(props.uuid);

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <hr
          style={{
            border: "none",
            "border-top": "1px solid var(--vscode-panel-border)",
            margin: "0",
          }}
        />
      </ViserDisplayComponent>
    </Show>
  );
};

export default SeparatorComponent;
