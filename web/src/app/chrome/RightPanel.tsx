/**
 * RightPanel - Right sidebar panel composed from the shared Panel primitive.
 */

import { createMemo, type JSX, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { Panel, WorkbenchViewContainer } from "../../workbench/components/index.ts";
import { createAreaTabs, SideBarTabs } from "../../workbench/components/WorkbenchViewContainer.tsx";
import { t } from "../../workbench/locale.ts";
import { useViewer } from "../../session/ViewerContext.tsx";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";

export interface RightPanelProps {
  width?: number;
  minWidth?: number;
  maxWidth?: number;
  onReset?: () => void;
  expanded?: boolean;
  onToggle?: () => void;
  onResize?: (widthPx: number) => void;
  renderView?: (id: string) => JSX.Element;
  renderFallbackGui?: () => JSX.Element;
}

export default function RightPanel(props: RightPanelProps) {
  const viewer = useViewer();
  const debug = useUiDebugLabel();
  const store = viewer.workbenchStore;
  const tabs = createAreaTabs(store, "SecondarySideBar");
  const hasContainer = createMemo(() => !!tabs.views.container());
  const toggleLabel = () => props.expanded === false
    ? t("Expand Secondary Side Bar")
    : t("Close Secondary Side Bar");
  const edge = () => store.sideBarPosition() === "Left" ? "left" : "right";

  return (
    <Panel
      title={store.containerLabel(tabs.views.container()) || t("Controls")}
      headerContent={hasContainer()
        ? <SideBarTabs tabs={tabs} onReset={props.onReset} />
        : undefined}
      expanded={props.expanded ?? true}
      onToggle={props.onToggle}
      toggleLabel={toggleLabel()}
      toggleTooltip={debug.appendClientSuffix(toggleLabel())}
      collapseIcon={<WorkbenchIcon name="close" />}
      expandIcon={<WorkbenchIcon name={edge() === "left" ? "dock_to_right" : "dock_to_left"} />}
      hoverInfo={debug.appendClientSuffix(t("Secondary Side Bar"))}
      resizeEdge={edge()}
      width={props.width}
      minWidth={props.minWidth}
      maxWidth={props.maxWidth}
      onReset={props.onReset}
      onResize={props.onResize}
    >
      <WorkbenchViewContainer tabs={tabs} renderView={props.renderView} />
      <Show when={props.renderFallbackGui}>
        <div class="workbench-view-content">{props.renderFallbackGui?.()}</div>
      </Show>
    </Panel>
  );
}
