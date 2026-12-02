/**
 * ToolbarPanel - Full-width toolbar area below the top panel.
 *
 * This panel spans the full width of the viewport and sits directly
 * below the top panel menu bar. It's designed to look like a professional
 * application toolbar with proper borders and styling.
 */

import { type Component, createMemo, Show, useContext } from "solid-js";
import { useControlPanelServerState } from "../apps/hooks/index.ts";
import { useViewer } from "../context/ViewerContext.tsx";
import GeneratedGuiContainer from "./Generated.tsx";
import { TOOLBAR_PANEL } from "../solid-components/StyleConstants.ts";
import { GuiComponentContext } from "./GuiComponentContext.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";

/**
 * ToolbarPanel component.
 *
 * Renders GUI elements added via server.gui.toolbar_panel context.
 * Styled to match professional application toolbars.
 */
export const ToolbarPanel: Component = () => {
  const viewer = useViewer();
  const controlPanelState = useControlPanelServerState();
  const parentContext = useContext(GuiComponentContext);
  const debug = useUiDebugLabel();

  // Check if toolbar_panel container has any items
  const hasItems = createMemo(() => {
    const state = controlPanelState();
    if (!state) return false;
    // Track container version for reactivity
    // deno-lint-ignore no-unused-vars
    const _version = state.containerVersion["toolbar_panel"] ?? 0;
    const idSet = state.guiUuidSetFromContainerUuid["toolbar_panel"];
    return idSet !== undefined && Object.keys(idSet).length > 0;
  });

  return (
    <Show when={hasItems()}>
      <GuiComponentContext.Provider
        value={{
          ...parentContext,
          insideToolbarPanel: true,
        }}
      >
        <HoverTooltip text={debug.appendClientSuffix("Toolbar Panel")}>
          <div
            style={{
              display: "flex",
              "align-items": "center",
              "padding-left": "var(--viser-spacing-sm)",
              height: TOOLBAR_PANEL.height,
              "min-height": TOOLBAR_PANEL.height,
              width: "100%",
            }}
          >
            <GeneratedGuiContainer
              containerUuid="toolbar_panel"
              orientation="horizontal"
            />
          </div>
        </HoverTooltip>
      </GuiComponentContext.Provider>
    </Show>
  );
};

export default ToolbarPanel;
