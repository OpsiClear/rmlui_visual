/**
 * RightPanel - Right sidebar panel composed from the shared Panel primitive.
 */

import { type JSX, Show } from "solid-js";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { WorkbenchViewContainer } from "../workbench/components/index.ts";
import Panel from "./Panel.tsx";
import { DocumentGuiPanel } from "../workbench/views/DocumentGuiPanel.tsx";
import { useViewer } from "../context/ViewerContext.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";

export interface RightPanelProps {
  width?: string;
  expanded?: boolean;
  onToggle?: () => void;
  onResize?: (widthPx: number) => void;
  renderView?: (id: string) => JSX.Element;
}

export default function RightPanel(props: RightPanelProps) {
  const viewer = useViewer();
  const debug = useUiDebugLabel();
  const store = viewer.workbenchStore;
  const container = () => store.selectedContainer("SecondarySideBar");
  const edge = () => store.sideBarPosition() === "Left" ? "left" : "right";

  return (
    <Panel
      title={store.viewLayout().containerTitle(container()) || "Controls"}
      expanded={props.expanded ?? true}
      onToggle={props.onToggle}
      collapseIcon={<WorkbenchIcon name="dock_to_right" />}
      expandIcon={<WorkbenchIcon name="dock_to_right" />}
      hoverInfo={debug.appendClientSuffix("Right Panel")}
      resizeEdge={edge()}
      style={{
        ["border-" + edge()]:
          "var(--border-width) solid var(--vscode-sideBar-border)",
      }}
      onResize={props.onResize}
    >
      <WorkbenchViewContainer
        store={store}
        containerId={container()}
        renderView={props.renderView}
      />
      <Show when={viewer.layer1SessionActive()}>
        <DocumentGuiPanel />
      </Show>
    </Panel>
  );
}
