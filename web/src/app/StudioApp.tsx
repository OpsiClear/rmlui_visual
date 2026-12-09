/// <reference path="../vite-env.d.ts" />
/**
 * StudioApp - Main SolidJS application shell for the rmlui_visual Layer 1 web viewer.
 */

import "../component-styles.css";
import HoverTooltip from "../workbench/ui/HoverTooltip.tsx";
import { useUiDebugLabel } from "../session/uiDebugLabel.ts";

import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  ErrorBoundary,
  type JSX,
  onCleanup,
  onMount,
  Show,
} from "solid-js";

import {
  getDefaultServerFromUrl,
  getInitialViewerUrlState,
  reportUiConfigDiagnostics,
} from "./viewerBootState.ts";
import { ViewerRuntimeFallback } from "./ViewerRuntimeFallback.tsx";

import {
  applyUiConfigToRuntime,
  loadStandaloneUiConfig,
  resolveUiConfigTheme,
  type UiConfig,
} from "../protocol/config/index.ts";
import { createWorkbenchViewRenderer } from "./renderWorkbenchView.tsx";
import { DialogModal } from "../workbench/views/DialogModal.tsx";
import {
  bindLayer1Shortcuts,
  bindLayer1Workbench,
  createLayer1ViewInteractions,
} from "../protocol/index.ts";
import { createLayer1TimelineController } from "../modules/timeline/index.ts";

import { ThemeProvider, useTheme } from "../theme/index.ts";
import { createViewerAppearanceStorageScope } from "../theme/appearanceScope.ts";

import { useViewer, ViewerProvider } from "../session/ViewerContext.tsx";
import { NotificationProvider } from "../session/stores/index.ts";

import { WebsocketMessageProducer } from "./WebsocketBridge.tsx";

import LeftPanel from "./chrome/LeftPanel.tsx";
import RightPanel from "./chrome/RightPanel.tsx";
import { TopPanel } from "./chrome/TopPanel.tsx";
import { StatusPanel } from "./chrome/StatusPanel.tsx";
import { NotificationContainer } from "./chrome/NotificationContainer.tsx";

import { AppShell, useShellLayoutState } from "../workbench/layout/index.ts";
import { DocumentGuiPanel } from "../modules/inspector/DocumentGuiPanel.tsx";
import { Viewer3DViewport } from "../modules/viewport/Viewer3DViewport.tsx";
import { LogCategory, logger } from "../utils/logger.ts";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import {
  WorkbenchActivityBar,
  WorkbenchEditorArea,
  WorkbenchPanelArea,
  WorkbenchQuickPick,
} from "../workbench/components/index.ts";
import { ACTIVITY_BAR_WIDTH_PX } from "../workbench/layout/responsiveLayout.ts";

import "../App.css";
import "../index.css";

export const Root: Component = () => {
  const initialViewerUrlState = getInitialViewerUrlState();
  const initialThemeMode = "dark";
  const boot = initialViewerUrlState.bootConfig;
  const immediateConfig = boot.inlineConfig?.theme?.path
    ? undefined
    : boot.inlineConfig;
  const [standaloneConfig, setStandaloneConfig] = createSignal(immediateConfig);
  const standaloneTheme = createMemo(() => {
    const config = standaloneConfig();
    return config ? resolveUiConfigTheme(config.theme ?? {}) : undefined;
  });

  onMount(() => {
    if (!boot.standalone || immediateConfig) {
      reportUiConfigDiagnostics(boot.diagnostics);
      return;
    }
    const controller = new AbortController();
    onCleanup(() => controller.abort());
    void loadStandaloneUiConfig(boot, document.baseURI, controller.signal).then(
      (result) => {
        if (controller.signal.aborted) return;
        reportUiConfigDiagnostics(result.diagnostics);
        setStandaloneConfig(result.config);
      },
    );
  });

  return (
    <Show when={!boot.standalone || standaloneConfig()}>
      <ThemeProvider
        defaultMode={initialThemeMode}
        appearanceStorageScope={initialViewerUrlState.appearanceStorageScope}
        persistAppearance={!boot.standalone}
        initialVSCodeTheme={standaloneTheme()?.themeJson}
        colorCustomizations={standaloneTheme()?.colorCustomizations}
      >
        <div
          style={{
            width: "100%",
            height: "100%",
            position: "relative",
            display: "flex",
            "flex-direction": "column",
          }}
        >
          <ViewerRoot
            initialUrlState={initialViewerUrlState}
            config={standaloneConfig()}
          />
        </div>
      </ThemeProvider>
    </Show>
  );
};

const ViewerRoot: Component<{
  initialUrlState: ReturnType<typeof getInitialViewerUrlState>;
  config?: UiConfig;
}> = (props) => {
  const initial = props.initialUrlState;

  return (
    <ViewerProvider
      initialServer={initial.initialServer}
      messageSource={initial.messageSource}
    >
      <NotificationProvider>
        <ViewerContents config={props.config}>
          <Show when={initial.messageSource === "websocket"}>
            <WebsocketMessageProducer />
          </Show>
        </ViewerContents>
      </NotificationProvider>
    </ViewerProvider>
  );
};

const ViewerContents: Component<{
  children?: JSX.Element;
  config?: UiConfig;
}> = (props) => {
  const viewer = useViewer();
  const theme = useTheme();
  const debug = useUiDebugLabel();

  const workbench = viewer.workbenchStore;
  const standalone = viewer.messageSource === "standalone";
  const liveInteractions = createLayer1ViewInteractions(
    workbench,
    viewer.documentStore,
    viewer.layer1State,
    viewer.layer1Sender,
    viewer.websocketConnected,
  );
  workbench.setViewInteractions(liveInteractions);
  onCleanup(() => workbench.setViewInteractions(undefined));
  const renderView = createWorkbenchViewRenderer(
    workbench,
    standalone,
    liveInteractions,
    viewer.serverUrl,
  );
  const answeredDialogs = new Map<string, Set<number>>();
  onCleanup(bindLayer1Workbench(
    workbench,
    viewer.layer1State,
    viewer.layer1Sender,
    viewer.websocketConnected,
    viewer.documentStore,
  ));
  onCleanup(bindLayer1Shortcuts({
    workbenchStore: workbench,
    documentStore: viewer.documentStore,
    layer1State: viewer.layer1State,
    layer1Sender: viewer.layer1Sender,
    connected: viewer.websocketConnected,
    setGizmoMode: viewer.setLayer1GizmoMode,
  }));
  if (standalone && props.config) {
    const { diagnostics } = applyUiConfigToRuntime({
      config: props.config,
      workbenchStore: workbench,
      setServerDefaultVSCodeTheme: theme.setServerDefaultVSCodeTheme,
      setColorCustomizations: theme.setColorCustomizations,
    });
    reportUiConfigDiagnostics(diagnostics);
  }

  const showPanel = () =>
    workbench.containersInArea("Panel").length > 0 &&
    !workbench.panelCollapsed();
  const primaryViews = createMemo(() =>
    workbench.containersInArea("PrimarySideBar").length > 0
  );
  const secondaryViews = createMemo(() =>
    workbench.containersInArea("SecondarySideBar").length > 0 ||
    viewer.layer1SessionActive()
  );
  const hasWorkbenchActivity = () =>
    workbench.activityDestinations().length > 0 || primaryViews() ||
    secondaryViews();
  const hasSideRail = () =>
    workbench.activityBarPosition() === "Side" && hasWorkbenchActivity();

  let prevSecondaryCollapsed = workbench.secondarySideBarCollapsed();
  let prevSecondaryContainer = workbench.selectedContainer("SecondarySideBar");
  createEffect(() => {
    const collapsed = workbench.secondarySideBarCollapsed();
    const selected = workbench.selectedContainer("SecondarySideBar");
    if (collapsed) {
      shellLayout.closeRightPanel();
    } else if (
      prevSecondaryCollapsed ||
      (selected && selected !== prevSecondaryContainer)
    ) {
      shellLayout.openRightPanel();
    }
    prevSecondaryCollapsed = collapsed;
    prevSecondaryContainer = selected;
  });

  onCleanup(workbench.onActionInvoke((id) => {
    if (id === "studio.controls") {
      if (workbench.secondarySideBarCollapsed()) {
        workbench.setAreaCollapsed("SecondarySideBar", false);
      }
      shellLayout.openRightPanel();
    }
  }));

  const leftPanelExpanded = () =>
    !workbench.primarySideBarCollapsed() &&
    !!workbench.selectedContainer("PrimarySideBar");
  const setLeftPanelExpanded = (visible: boolean) => {
    if (primaryViews() || (visible && workbench.primarySideBarCollapsed())) {
      workbench.setAreaCollapsed("PrimarySideBar", !visible);
    }
  };

  const shellLayout = useShellLayoutState({
    messageSource: () => viewer.messageSource,
    leftPanelVisibleFromTheme: () =>
      hasSideRail() ||
      (!workbench.primarySideBarCollapsed() && primaryViews()),
    leftPanelExpanded,
    setLeftPanelExpanded,
    leftPanelWidth: () => "large",
    hasActivityBar: hasSideRail,
    rightPanelVisibleFromTheme: secondaryViews,
    rightPanelLayout: () => "collapsible",
    rightPanelWidth: () => "large",
  });

  const showActivityBar = () => {
    const position = workbench.activityBarPosition();
    return position !== "Hidden" &&
      hasWorkbenchActivity() &&
      (position === "Top" || shellLayout.showLeftPanel());
  };
  const showLeftPanel = () =>
    shellLayout.showLeftPanel() &&
    shellLayout.state().presentation.leftPanelMode !== "activity-bar";
  const leftPanelWidth = () => {
    if (!showLeftPanel()) return "0px";
    return hasSideRail()
      ? `max(0px, calc(${shellLayout.leftPanelWidth()} - var(--size-rail)))`
      : shellLayout.leftPanelWidth();
  };
  const resizeLeftPanel = (width: number) =>
    shellLayout.resizeLeftPanel(
      width + (hasSideRail() ? ACTIVITY_BAR_WIDTH_PX : 0),
    );
  const showStatus = () =>
    standalone || workbench.statusBarItems().length > 0 ||
    viewer.messageSource === "websocket";

  createEffect(() => {
    const source = viewer.messageSource;
    if (source === "standalone") return;
    theme.setAppearanceStorageScope(
      createViewerAppearanceStorageScope({
        path: globalThis.location.pathname,
        messageSource: source,
        server: viewer.serverUrl(),
        defaultServer: getDefaultServerFromUrl(),
      }),
    );
  });

  const canvasContent = (
    <ErrorBoundary
      fallback={(error) => {
        logger.error(
          LogCategory.HANDLER,
          "[Viewer] Unrecoverable viewport subtree error",
          error,
        );
        return <ViewerRuntimeFallback error={error} />;
      }}
    >
      <Show when={workbench.primaryViewportEnabled()}>
        <Viewer3DViewport />
      </Show>
    </ErrorBoundary>
  );

  const layer1TimelineController = createLayer1TimelineController({
    documentStore: viewer.documentStore,
    layer1State: viewer.layer1State,
    layer1Sender: viewer.layer1Sender,
    websocketConnected: viewer.websocketConnected,
  });

  if (viewer.messageSource === "websocket") {
    viewer.setTimelineOverlayControllerSource(layer1TimelineController);
    onCleanup(() => viewer.setTimelineOverlayControllerSource(null));
  }

  return (
    <>
      {props.children}

      <AppShell
        leftPanelWidth={leftPanelWidth()}
        rightPanelWidth={shellLayout.rightPanelWidth()}
        toolbarPanelHeight="0px"
        statusBarHeight={showStatus() ? "var(--size-row)" : "0px"}
        topBar={<TopPanel />}
        activityBarPosition={workbench.activityBarPosition()}
        sideBarPosition={workbench.sideBarPosition()}
        activityBar={
          <Show when={showActivityBar()}>
            <WorkbenchActivityBar
              store={workbench}
              onReveal={(area) => {
                if (area === "SecondarySideBar") shellLayout.openRightPanel();
                else if (
                  area === "PrimarySideBar" &&
                  shellLayout.state().presentation.viewportMode === "mobile"
                ) {
                  shellLayout.closeRightPanel();
                }
              }}
            />
          </Show>
        }
        panel={
          <Show when={showPanel()}>
            <WorkbenchPanelArea store={workbench} renderView={renderView} />
          </Show>
        }
        panelSize={showPanel()
          ? `${workbench.panelExtent().fraction * 100}%`
          : "0px"}
        panelPosition={workbench.panelPosition()}
        panelAlignment={workbench.panelAlignment()}
        panelMaximized={workbench.panelExtent().maximized}
        toolbarPanel={null}
        leftPanel={
          <Show when={showLeftPanel()}>
            <LeftPanel
              expanded={shellLayout.leftPanelDocked()}
              onToggle={shellLayout.toggleLeftPanel}
              title="Explorer"
              onResize={resizeLeftPanel}
              renderView={renderView}
            />
          </Show>
        }
        canvas={
          <WorkbenchEditorArea
            store={workbench}
            viewport={canvasContent}
            renderTab={(tab) => renderView(tab.viewId ?? tab.id)}
          />
        }
        rightPanel={
          <Show when={shellLayout.showRightPanel()}>
            <RightPanel
              width={shellLayout.rightPanelBaseWidth()}
              onToggle={() => {
                if (workbench.containersInArea("SecondarySideBar").length > 0) {
                  workbench.setAreaCollapsed("SecondarySideBar", true);
                }
                shellLayout.closeRightPanel();
              }}
              onResize={shellLayout.resizeRightPanel}
              renderView={renderView}
              renderFallbackGui={() => (
                <Show when={viewer.layer1SessionActive()}>
                  <DocumentGuiPanel />
                </Show>
              )}
            />
          </Show>
        }
        statusBar={
          <Show when={showStatus()}>
            <StatusPanel />
          </Show>
        }
        canvasBackground="var(--vscode-editor-background)"
      />

      <Show when={shellLayout.showRightPanelExpandButton()}>
        <HoverTooltip text={debug.appendClientSuffix("Expand panel")} popup>
          <button
            type="button"
            onClick={() => {
              if (workbench.secondarySideBarCollapsed()) {
                workbench.setAreaCollapsed("SecondarySideBar", false);
              }
              shellLayout.openRightPanel();
            }}
            aria-label="Expand panel"
            class="workbench-icon-button"
            style={{
              position: "fixed",
              top: "calc(var(--size-header) + var(--viser-spacing-sm))",
              [workbench.sideBarPosition() === "Left" ? "right" : "left"]:
                "var(--space-3)",
              "z-index": "100",
            }}
          >
            <WorkbenchIcon name="dock_to_right" />
          </button>
        </HoverTooltip>
      </Show>

      <WorkbenchQuickPick store={workbench} />
      <Show when={workbench.dialog()?.open && workbench.dialog()}>
        {(dialog) => <DialogModal
          dialog={dialog()}
          respondDialog={(response) => {
            const id = response.dialogId, revision = dialog().revision;
            const revisions = answeredDialogs.get(id) ?? new Set<number>();
            if (revisions.has(revision) || !liveInteractions.respondDialog(response)) return false;
            revisions.add(revision);
            answeredDialogs.set(id, revisions);
            return true;
          }}
        />}
      </Show>
      <NotificationContainer />
    </>
  );
};

export default Root;
