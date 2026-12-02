import { Component, Show } from "solid-js";
import { GuiHtmlMessage } from "../WebsocketMessages.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { useGuiConfig } from "./hooks/index.ts";

const HtmlComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible } = useGuiConfig<GuiHtmlMessage>(props.uuid);

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <div innerHTML={config()?.props?.content ?? ""} />
      </ViserDisplayComponent>
    </Show>
  );
};

export default HtmlComponent;
