/**
 * LeftPanel - Left sidebar panel composed from the shared Panel primitive.
 *
 * Adds activity bar support on top of the shared structure.
 */

import { createEffect, createMemo, Show } from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import Panel from "./Panel.tsx";
import GeneratedGuiContainer from "./Generated.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";
import { useViewer } from "../context/ViewerContext.tsx";
import { GuiActivityBarItemMessage } from "../WebsocketMessages.ts";
import {
  useControlPanelClientActions,
  useControlPanelClientState,
  useControlPanelServerState,
} from "../apps/hooks/index.ts";
import { resolveLeftPanelActiveContainerUuid } from "./leftPanelSelection.ts";
import { panel } from "../layout/AppLayout.css.ts";

// ============================================================================
// Activity Bar
// ============================================================================

function ActivityBar(props: { visible: boolean }) {
  const debug = useUiDebugLabel();
  return (
    <Show when={props.visible}>
      <HoverTooltip text={debug.appendClientSuffix("Activity Bar")}>
        <div
          class="activity-bar-container"
          style={{
            display: "flex",
            "flex-direction": "column",
            height: "100%",
            "flex-shrink": 0,
            "background-color":
              "var(--vscode-activityBar-background, var(--vscode-sideBar-background))",
          }}
        >
          <GeneratedGuiContainer containerUuid="activity_bar" />
        </div>
      </HoverTooltip>
    </Show>
  );
}

// ============================================================================
// Left Panel
// ============================================================================

export interface LeftPanelProps {
  expanded: boolean;
  onToggle?: () => void;
  showToggle?: boolean;
  onResize?: (widthPx: number) => void;
}

export default function LeftPanel(props: LeftPanelProps) {
  const viewer = useViewer();
  const clientState = useControlPanelClientState();
  const clientActions = useControlPanelClientActions();
  const serverState = useControlPanelServerState();
  const debug = useUiDebugLabel();

  const label = () => serverState()?.label ?? "";
  const leftPanelActiveContainerUuid = () =>
    clientState()?.leftPanelActiveContainerUuid ?? null;

  // Activity bar items
  const activityBarItemConfigs = createMemo(() => {
    const s = serverState();
    if (!s) return [];
    // deno-lint-ignore no-unused-vars
    const _version = s.containerVersion["activity_bar"] ?? 0;
    const idSet = s.guiUuidSetFromContainerUuid["activity_bar"];
    if (!idSet) return [];
    const configs = s.guiConfigFromUuid;
    return Object.keys(idSet)
      .map((uuid) => configs[uuid])
      .filter(
        (c): c is GuiActivityBarItemMessage =>
          c !== undefined && c.type === "GuiActivityBarItemMessage",
      )
      .sort((a, b) => (a.props.order || 0) - (b.props.order || 0));
  });

  const hasActivityBar = () => activityBarItemConfigs().length > 0;

  // Keep active tab aligned with activity-bar contents
  createEffect(() => {
    const next = resolveLeftPanelActiveContainerUuid({
      activeContainerUuid: leftPanelActiveContainerUuid(),
      linkedContainerUuids: activityBarItemConfigs().map(
        (c) => c.props.linked_container_uuid,
      ),
    });
    if (next !== leftPanelActiveContainerUuid()) {
      clientActions.setLeftPanelActiveContainerUuid(next);
    }
  });

  const title = createMemo(() => {
    const configs = activityBarItemConfigs();
    const active = leftPanelActiveContainerUuid();
    const item = configs.find(
      (c) => c.props.linked_container_uuid === active,
    );
    return item?.props.hint || label() || "Files & Data";
  });

  const showInnerPanel = () => props.expanded || !hasActivityBar();

  return (
    <div
      class={panel}
      style={{
        "flex-direction": "row",
        "background-color":
          "var(--vscode-activityBar-background, var(--vscode-sideBar-background))",
      }}
    >
      <ActivityBar visible={hasActivityBar()} />

      <Show when={showInnerPanel()}>
        <Panel
          expanded={props.expanded}
          title={title()}
          onToggle={props.showToggle !== false && !hasActivityBar()
            ? props.onToggle
            : undefined}
          collapseIcon={<LucideIcon name="panel-left-close" stroke-width={2} />}
          expandIcon={<LucideIcon name="panel-left-open" stroke-width={2} />}
          hoverInfo={debug.appendClientSuffix(`Left Panel: ${title()}`)}
          resizeEdge="right"
          onResize={props.onResize}
          style={{
            "border-right":
              "1px solid var(--vscode-sideBar-border, transparent)",
            "background-color": "var(--vscode-sideBar-background)",
          }}
        >
          <GeneratedGuiContainer
            containerUuid={leftPanelActiveContainerUuid() || "left_panel"}
          />
        </Panel>
      </Show>
    </div>
  );
}
