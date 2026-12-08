import { type JSX } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { Panel, WorkbenchViewContainer } from "../../workbench/components/index.ts";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";
import { useViewer } from "../../session/ViewerContext.tsx";

export interface LeftPanelProps {
  expanded: boolean;
  title: string;
  onToggle?: () => void;
  showToggle?: boolean;
  onResize?: (widthPx: number) => void;
  renderView?: (id: string) => JSX.Element;
}

export default function LeftPanel(props: LeftPanelProps) {
  const viewer = useViewer();
  const store = viewer.workbenchStore;
  const debug = useUiDebugLabel();

  const container = () => store.selectedContainer("PrimarySideBar");
  const edge = () => store.sideBarPosition() === "Left" ? "right" : "left";
  const panelTitle = () =>
    store.viewLayout().containerTitle(container()) || props.title;

  return (
    <Panel
      expanded={props.expanded}
      title={panelTitle()}
      onToggle={props.showToggle !== false ? props.onToggle : undefined}
      toggleTooltip={debug.appendClientSuffix(
        props.expanded ? "Collapse" : "Expand",
      )}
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
    </Panel>
  );
}
