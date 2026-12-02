import { createEffect, createMemo, type JSX, Show } from "solid-js";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { WorkbenchViewContainer } from "../workbench/components/index.ts";
import Panel from "./Panel.tsx";
import GeneratedGuiContainer from "./Generated.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";
import { useViewer } from "../context/ViewerContext.tsx";
import { GuiActivityBarItemMessage } from "../WebsocketMessages.ts";
import {
  useControlPanelClientActions,
  useControlPanelClientState,
  useControlPanelServerState,
} from "../apps/hooks/index.ts";
import { resolveLeftPanelActiveContainerUuid } from "./leftPanelSelection.ts";

export interface LeftPanelProps {
  expanded: boolean;
  title: string;
  onToggle?: () => void;
  showToggle?: boolean;
  onResize?: (widthPx: number) => void;
  renderView?: (id: string) => JSX.Element;
}

export function useLeftPanelActivityTitle() {
  const clientState = useControlPanelClientState();
  const clientActions = useControlPanelClientActions();
  const serverState = useControlPanelServerState();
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

  return createMemo(() => {
    const configs = activityBarItemConfigs();
    const active = leftPanelActiveContainerUuid();
    const item = configs.find(
      (c) => c.props.linked_container_uuid === active,
    );
    return item?.props.hint || label() || "Files & Data";
  });
}

export default function LeftPanel(props: LeftPanelProps) {
  const viewer = useViewer();
  const store = viewer.workbenchStore;
  const clientState = useControlPanelClientState();
  const debug = useUiDebugLabel();
  const leftPanelActiveContainerUuid = () =>
    clientState()?.leftPanelActiveContainerUuid;

  const container = () => store.selectedContainer("PrimarySideBar");
  const edge = () => store.sideBarPosition() === "Left" ? "right" : "left";
  const panelTitle = () =>
    store.viewLayout().containerTitle(container()) || props.title;

  return (
    <Panel
      expanded={props.expanded}
      title={panelTitle()}
      onToggle={props.showToggle !== false ? props.onToggle : undefined}
      collapseIcon={<WorkbenchIcon name="dock_to_left" />}
      expandIcon={<WorkbenchIcon name="dock_to_left" />}
      hoverInfo={debug.appendClientSuffix("Left Panel")}
      resizeEdge={edge()}
      onResize={props.onResize}
      style={{
        ["border-" + edge()]:
          "var(--border-width) solid var(--vscode-sideBar-border)",
      }}
    >
      <WorkbenchViewContainer
        store={store}
        containerId={container()}
        renderView={props.renderView}
      />
      <Show when={viewer.messageSource === "websocket"}>
        <GeneratedGuiContainer
          containerUuid={leftPanelActiveContainerUuid() || "left_panel"}
        />
      </Show>
    </Panel>
  );
}
