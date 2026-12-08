/**
 * RightPanel - Right sidebar panel composed from the shared Panel primitive.
 *
 * Toolbar buttons come from two sources:
 * 1. Mini-app registry (client-defined: Settings, etc.)
 * 2. Toolbar store (server-created: Python add_toolbar_button)
 *
 * One button = one panel.  Click active button = fold the entire panel.
 */

import { createMemo, For, type JSX, onCleanup, onMount, Show } from "solid-js";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { WorkbenchViewContainer } from "../workbench/components/index.ts";
import Panel from "./Panel.tsx";
import { DocumentGuiPanel } from "../workbench/views/DocumentGuiPanel.tsx";
import GeneratedGuiContainer from "./Generated.tsx";
import { ToolbarButton } from "./ToolbarButton.tsx";
import { useViewer } from "../context/ViewerContext.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";
import { useControlPanelState } from "../apps/hooks/index.ts";

const ROOT_CONTAINER_ID = "root";

// ============================================================================
// Toolbar — merges mini-app buttons + server toolbar buttons
// ============================================================================

/** Unified button descriptor for the toolbar. */
interface ToolbarItem {
  id: string;
  icon: JSX.Element;
  iconName?: string;
  tooltip: string;
  visible: () => boolean;
  disabled: () => boolean;
  active: () => boolean;
  onClick: (e: MouseEvent) => void;
  priority: number;
  style?: JSX.CSSProperties;
}

function RightPanelToolbar(props: { onFold?: () => void }) {
  const viewer = useViewer();
  const { miniAppRegistry } = viewer;

  // Mini-app buttons (client-defined, e.g. Settings)
  const miniAppItems = createMemo((): ToolbarItem[] => {
    return miniAppRegistry.getAppsForTarget("right-panel").map((app) => ({
      id: app.id,
      icon: app.icon,
      tooltip: app.displayName,
      visible: app.visible ?? (() => true),
      disabled: app.disabled ?? (() => false),
      active: () => miniAppRegistry.isActive(app.id),
      onClick: () => {
        if (miniAppRegistry.isActive(app.id)) {
          miniAppRegistry.deactivate(app.id);
          props.onFold?.();
        } else {
          // Deactivate any active toolbar store panel too
          viewer.toolbarStore.actions.closePanel();
          miniAppRegistry.activate(app.id);
        }
      },
      priority: app.priority ?? 100,
    }));
  });

  // Server toolbar buttons (Python add_toolbar_button)
  const serverItems = createMemo((): ToolbarItem[] => {
    return viewer.toolbarStore.actions.getSortedButtons().map((button) => ({
      id: button.id,
      icon: button.icon,
      iconName: button.iconName,
      tooltip: button.tooltip,
      visible: button.visible ?? (() => true),
      disabled: button.disabled ?? (() => false),
      active: () => viewer.toolbarStore.state.activePanelId === button.id,
      onClick: (e: MouseEvent) => {
        const current = viewer.toolbarStore.state.activePanelId;
        if (current === button.id) {
          viewer.toolbarStore.actions.closePanel();
          props.onFold?.();
        } else {
          // Deactivate any active mini-app too
          const activeMiniApp = miniAppRegistry.getActiveForTarget(
            "right-panel",
          );
          if (activeMiniApp) miniAppRegistry.deactivate(activeMiniApp);
          viewer.toolbarStore.actions.openPanel(button.id);
        }
        button.onClick(e);
      },
      priority: button.priority ?? 100,
      style: button.style,
    }));
  });

  // Merge and sort
  const allItems = createMemo(() =>
    [...miniAppItems(), ...serverItems()].sort(
      (a, b) => a.priority - b.priority,
    )
  );

  return (
    <For each={allItems()}>
      {(item) => (
        <Show when={item.visible()}>
          <ToolbarButton
            icon={item.icon}
            iconName={item.iconName}
            tooltip={item.tooltip}
            widgetId={item.id}
            onClick={(e) => item.onClick(e)}
            disabled={item.disabled()}
            active={item.active()}
            style={item.style}
          />
        </Show>
      )}
    </For>
  );
}

// ============================================================================
// Panel Content
// ============================================================================

function PanelContentInner(props: { showGenerated: () => boolean }) {
  const viewer = useViewer();
  const { miniAppRegistry } = viewer;

  // Active mini-app for right panel
  const activeMiniAppId = () =>
    miniAppRegistry.getActiveForTarget("right-panel");
  const activeMiniApp = createMemo(() => {
    const id = activeMiniAppId();
    return id ? miniAppRegistry.get(id) : undefined;
  });

  // Active server toolbar panel
  const activeServerPanel = createMemo(() =>
    viewer.toolbarStore.actions.getActivePanel()
  );

  // Either a mini-app or a server panel is active, not both
  const hasActivePanel = () => !!activeMiniApp() || !!activeServerPanel();

  return (
    <>
      {/* Mini-app content */}
      <Show when={activeMiniApp()}>
        {(app) => {
          const App = app().content;
          return <App close={() => miniAppRegistry.deactivate(app().id)} />;
        }}
      </Show>

      {/* Server toolbar panel content */}
      <Show when={!activeMiniApp() && activeServerPanel()}>
        {(p) => (
          <>
            <Show when={p().panelContent}>{(content) => content()()}</Show>
            <Show when={!p().panelContent && p().linkedContainerUuid}>
              {(uuid) => <GeneratedGuiContainer containerUuid={uuid()} />}
            </Show>
          </>
        )}
      </Show>

      {/* Default: generated GUI */}
      <Show when={!hasActivePanel() && props.showGenerated()}>
        <GeneratedGuiContainer containerUuid={ROOT_CONTAINER_ID} />
      </Show>

      {/* Scene tree is now in the 3D viewer toolbar flyout */}
    </>
  );
}

// ============================================================================
// Right Panel
// ============================================================================

export interface RightPanelProps {
  width?: string;
  expanded?: boolean;
  onToggle?: () => void;
  onResize?: (widthPx: number) => void;
  renderView?: (id: string) => JSX.Element;
}

export default function RightPanel(props: RightPanelProps) {
  const viewer = useViewer();
  const state = useControlPanelState();
  const debug = useUiDebugLabel();

  const showGenerated = createMemo(() => {
    const s = state();
    if (!s) return false;
    const _version = s.containerVersion["root"] ?? 0;
    const rootSet = s.guiUuidSetFromContainerUuid["root"];
    return rootSet !== undefined && Object.keys(rootSet).length > 0;
  });

  // Register a "Controls" page for the right panel — shows the server-generated GUI.
  // This gives the right panel a default icon/tab for backward compatibility.
  onMount(() => {
    if (viewer.messageSource !== "websocket") return;
    const unregister = viewer.miniAppRegistry.register({
      id: "core.controls",
      displayName: "Controls",
      icon: <WorkbenchIcon name="tune" />,
      renderTarget: "right-panel",
      priority: 200,
      visible: () => showGenerated(),
      content: () => (
        <GeneratedGuiContainer containerUuid={ROOT_CONTAINER_ID} />
      ),
    });
    onCleanup(unregister);
  });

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
      toolbar={
        <Show when={viewer.messageSource === "websocket"}>
          <RightPanelToolbar onFold={props.onToggle} />
        </Show>
      }
    >
      <WorkbenchViewContainer
        store={store}
        containerId={container()}
        renderView={props.renderView}
      />
      <Show when={viewer.layer1SessionActive()}>
        <DocumentGuiPanel />
      </Show>
      <Show
        when={viewer.messageSource === "websocket" &&
          !viewer.layer1SessionActive()}
      >
        <PanelContentInner showGenerated={showGenerated} />
      </Show>
    </Panel>
  );
}
