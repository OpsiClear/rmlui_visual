/**
 * RightPanel - Right sidebar panel composed from the shared Panel primitive.
 */

import { For, type JSX, Show } from "solid-js";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { Panel, WorkbenchViewContainer } from "../../workbench/components/index.ts";
import { useViewer } from "../../session/ViewerContext.tsx";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";

export interface RightPanelProps {
  width?: string;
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
  const containers = () => store.containersInArea("SecondarySideBar");
  const container = () => store.selectedContainer("SecondarySideBar");
  const hasControlsView = () => store.viewLayout().hasView("inspector.controls");
  const edge = () => store.sideBarPosition() === "Left" ? "left" : "right";

  return (
    <Panel
      title={store.viewLayout().containerTitle(container()) || "Controls"}
      expanded={props.expanded ?? true}
      onToggle={props.onToggle}
      toggleTooltip={debug.appendClientSuffix(
        (props.expanded ?? true) ? "Collapse" : "Expand",
      )}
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
      <Show when={containers().length > 1}>
        <div
          class="workbench-sidebar-header workbench-panel-tabs"
          role="tablist"
          aria-label="Secondary Side Bar"
        >
          <For each={containers()}>
            {(id) => (
              <button
                type="button"
                role="tab"
                class="workbench-panel-tab"
                aria-selected={container() === id}
                classList={{ active: container() === id }}
                onClick={() => store.revealContainer("SecondarySideBar", id)}
              >
                {store.viewLayout().containerTitle(id) || id}
              </button>
            )}
          </For>
        </div>
      </Show>
      <WorkbenchViewContainer
        store={store}
        containerId={container()}
        renderView={props.renderView}
      />
      <Show when={!hasControlsView() && Boolean(props.renderFallbackGui)}>
        {props.renderFallbackGui?.()}
      </Show>
    </Panel>
  );
}
