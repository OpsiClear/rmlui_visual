/**
 * ToolbarSeparator - A visual divider between toolbar items.
 *
 * Renders as a vertical line for horizontal toolbars,
 * or a horizontal line for vertical toolbars.
 */

import { Component, createMemo, Show, useContext } from "solid-js";
import { GuiToolbarSeparatorMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { useGuiConfig } from "./hooks/index.ts";

const ToolbarSeparator: Component<{ uuid: string }> = (props) => {
  const context = useContext(GuiComponentContext)!;

  const { visible } = useGuiConfig<GuiToolbarSeparatorMessage>(props.uuid);

  const isHorizontal = createMemo(() => context.orientation === "horizontal");

  return (
    <Show when={visible()}>
      <div
        style={{
          width: isHorizontal()
            ? "1px"
            : "var(--viser-component-toolbar-separatorSize)",
          height: isHorizontal()
            ? "var(--viser-component-toolbar-separatorSize)"
            : "1px",
          "background-color": "var(--vscode-foreground)",
          margin: isHorizontal()
            ? `0 var(--viser-component-toolbar-separatorMargin)`
            : `var(--viser-component-toolbar-separatorMargin) 0`,
          "flex-shrink": 0,
          opacity: "0.5",
        }}
      />
    </Show>
  );
};

export default ToolbarSeparator;
