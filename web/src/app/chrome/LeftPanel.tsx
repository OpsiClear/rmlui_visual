import type { JSX } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { Panel, WorkbenchViewContainer } from "../../workbench/components/index.ts";
import { createAreaTabs, SideBarTabs } from "../../workbench/components/WorkbenchViewContainer.tsx";
import { t } from "../../workbench/locale.ts";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";
import { useViewer } from "../../session/ViewerContext.tsx";

export interface LeftPanelProps {
  expanded: boolean;
  title: string;
  onToggle?: () => void;
  showToggle?: boolean;
  onResize?: (widthPx: number) => void;
  onReset?: () => void;
  width?: number;
  minWidth?: number;
  maxWidth?: number;
  renderView?: (id: string) => JSX.Element;
}

export default function LeftPanel(props: LeftPanelProps) {
  const viewer = useViewer();
  const store = viewer.workbenchStore;
  const debug = useUiDebugLabel();

  const tabs = createAreaTabs(store, "PrimarySideBar", "title");
  const toggleLabel = () => props.expanded ? t("Close Primary Side Bar") : t("Expand Primary Side Bar");
  const edge = () => store.sideBarPosition() === "Left" ? "right" : "left";

  return (
    <Panel
      expanded={props.expanded}
      title={store.containerLabel(tabs.views.container()) || props.title}
      headerContent={<SideBarTabs tabs={tabs} onReset={props.onReset} />}
      onToggle={props.showToggle !== false ? props.onToggle : undefined}
      toggleLabel={toggleLabel()}
      toggleTooltip={debug.appendClientSuffix(toggleLabel())}
      collapseIcon={<WorkbenchIcon name="close" />}
      expandIcon={<WorkbenchIcon name={edge() === "right" ? "dock_to_left" : "dock_to_right"} />}
      hoverInfo={debug.appendClientSuffix(t("Primary Side Bar"))}
      resizeEdge={edge()}
      width={props.width}
      minWidth={props.minWidth}
      maxWidth={props.maxWidth}
      onReset={props.onReset}
      onResize={props.onResize}
    >
      <WorkbenchViewContainer tabs={tabs} renderView={props.renderView} />
    </Panel>
  );
}
