/**
 * ToolbarContainer - A container for toolbar items (icon buttons, separators, dropdowns).
 *
 * Renders children (toolbar items) in a flexbox layout with VS Code styling.
 */

import { Component, createMemo, For, Show, useContext } from "solid-js";
import { Dynamic } from "solid-js/web";
import { GuiToolbarContainerMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { useControlPanelState } from "../apps/hooks/index.ts";
import {
  getComponent,
  getFolderComponent,
} from "../solid-control-panel/ComponentRegistry.ts";
import { useGuiConfig } from "./hooks/index.ts";

const ToolbarContainer: Component<{ uuid: string }> = (props) => {
  const context = useContext(GuiComponentContext)!;
  const appState = useControlPanelState();

  // Use hook for typed, fine-grained config access
  const { config, visible } = useGuiConfig<GuiToolbarContainerMessage>(
    props.uuid,
  );

  const orientation = createMemo(() =>
    config()?.props?.orientation ?? "horizontal"
  );

  // Get children sorted by order
  const sortedChildren = createMemo(() => {
    const state = appState();
    if (!state) return [];

    const childrenSet = state.guiUuidSetFromContainerUuid[props.uuid];
    if (!childrenSet) return [];

    const children = Object.keys(childrenSet);
    return children
      .map((uuid) => {
        const childConfig = state.guiConfigFromUuid[uuid];
        return { uuid, order: childConfig?.props?.order ?? 0 };
      })
      .sort((a, b) => a.order - b.order)
      .map((item) => item.uuid);
  });

  // Inside toolbar panel, render without background/border for uniform look
  const isInToolbarPanel = context.insideToolbarPanel === true;

  return (
    <Show when={visible()}>
      <div
        style={{
          display: "flex",
          "flex-direction": orientation() === "horizontal" ? "row" : "column",
          "align-items": "center",
          gap: "2px",
          padding: isInToolbarPanel ? "0" : "4px 6px",
          "background-color": isInToolbarPanel
            ? "transparent"
            : "var(--vscode-toolbar-hoverBackground)",
          "border-radius": isInToolbarPanel ? "0" : "4px",
          border: isInToolbarPanel
            ? "none"
            : "1px solid var(--vscode-editorWidget-border)",
        }}
      >
        <For each={sortedChildren()}>
          {(childUuid, index) => {
            const state = appState();
            if (!state) return null;

            const childConfig = state.guiConfigFromUuid[childUuid];
            if (!childConfig) return null;

            const Component = childConfig.type === "GuiFolderMessage"
              ? getFolderComponent()
              : getComponent(childConfig.type);

            if (!Component) return null;

            // Get next GUI UUID for folder rendering
            const nextGuiUuid = createMemo(() => {
              const sorted = sortedChildren();
              const nextIndex = index() + 1;
              return nextIndex < sorted.length ? sorted[nextIndex] : null;
            });

            return (
              <GuiComponentContext.Provider
                value={{
                  ...context,
                  folderDepth: context.folderDepth,
                  orientation: orientation(),
                }}
              >
                <Dynamic
                  component={Component}
                  uuid={childUuid}
                  nextGuiUuid={nextGuiUuid()}
                />
              </GuiComponentContext.Provider>
            );
          }}
        </For>
      </div>
    </Show>
  );
};

export default ToolbarContainer;
