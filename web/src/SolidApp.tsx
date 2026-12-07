/// <reference path="./vite-env.d.ts" />
/**
 * SolidApp - Comprehensive SolidJS application for viser client
 *
 * Main SolidJS application shell for the viser client.
 */

// Component styles: Kobalte overrides, VS Code menu styles, form elements
import "./component-styles.css";
import HoverTooltip from "./solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "./solid-components/uiDebugLabel.ts";
import MiniAppModalHost from "./mini-apps/hosts/MiniAppModalHost.tsx";

import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  ErrorBoundary,
  type JSX,
  type JSXElement,
  onCleanup,
  onMount,
  Show,
} from "solid-js";

import { GlobalCodeEditor } from "./app/GlobalCodeEditor.tsx";
import { GlobalImageViewer } from "./app/GlobalImageViewer.tsx";
import {
  getDefaultServerFromUrl,
  getInitialViewerUrlState,
  reportUiConfigDiagnostics,
} from "./app/viewerBootState.ts";
import { ViewerRuntimeFallback } from "./app/ViewerRuntimeFallback.tsx";

import {
  applyUiConfigToRuntime,
  loadStandaloneUiConfig,
  resolveUiConfigTheme,
  type UiConfig,
} from "./config/index.ts";
import { createWorkbenchViewRenderer } from "./workbench/views/renderWorkbenchView.tsx";
import {
  bindLayer1Shortcuts,
  bindLayer1Workbench,
  createLayer1TimelineController,
  createLayer1ViewInteractions,
} from "./workbench/protocol/index.ts";

// Theme system
import { ThemeProvider, useTheme } from "./theme/index.ts";
import { createViewerAppearanceStorageScope } from "./theme/appearanceScope.ts";

// Context and stores
import {
  useMessageSender,
  useViewer,
  ViewerProvider,
} from "./context/ViewerContext.tsx";
import { NotificationProvider } from "./stores/NotificationProvider.tsx";

// WebSocket and message handling
import { WebsocketMessageProducer } from "./transport/SolidWebsocketInterface.tsx";
import { FrameSynchronizedMessageHandler } from "./transport/SolidMessageHandler.tsx";

// UI Components
import LeftPanel, {
  useLeftPanelActivityTitle,
} from "./solid-control-panel/LeftPanel.tsx";
import RightPanel from "./solid-control-panel/RightPanel.tsx";
import { TopPanel } from "./solid-control-panel/TopPanel.tsx";
import { ToolbarPanel } from "./solid-control-panel/ToolbarPanel.tsx";
import { StatusPanel } from "./solid-control-panel/StatusPanel.tsx";
import { NotificationContainer } from "./solid-components/NotificationContainer.tsx";
import { MacWindowWrapper } from "./MacWindowWrapper.tsx";

import {
  useControlPanelClientActions,
  useControlPanelClientState,
  useControlPanelServerState,
} from "./apps/hooks/index.ts";

// Layout system
import { AppShell, useShellLayoutState } from "./layout/index.ts";

// 3D Components
import { PlaybackFromFile } from "./solid-3d/FilePlayback.tsx";
import { createLiveTimelineController } from "./solid-3d/timeline/createLiveTimelineController.ts";
import ContextMenu from "./solid-3d/ContextMenu.tsx";
import { ViserModal } from "./solid-3d/Modal.tsx";
import { Viewer3DViewport } from "./solid-3d/Viewer3DViewport.tsx";

// Utilities
import { shouldRenderApp } from "./apps/utils.ts";
import { LogCategory, logger } from "./utils/logger.ts";

// Icons
import { WorkbenchIcon } from "./icons/WorkbenchIcon.tsx";
import {
  WorkbenchActivityBar,
  WorkbenchEditorArea,
  WorkbenchPanelArea,
  WorkbenchQuickPick,
} from "./workbench/components/index.ts";
import GeneratedGuiContainer from "./solid-control-panel/Generated.tsx";
import { ACTIVITY_BAR_WIDTH_PX } from "./layout/responsiveLayout.ts";

// Styles
import "./App.css.ts";
import "./index.css";

// ======= Main component tree =======

/**
 * Root application component - handles dummy window wrapper if needed.
 * Wraps everything in a single ThemeProvider for centralized style management.
 */
export const Root: Component = () => {
  const initialViewerUrlState = getInitialViewerUrlState();
  const searchParams = new URLSearchParams(globalThis.location.search);
  const dummyWindowParam = searchParams.get("dummyWindowDimensions");
  const dummyWindowTitle = searchParams.get("dummyWindowTitle") ??
    "localhost:8080";
  const initialThemeMode = initialViewerUrlState.embeddedDarkMode ?? "dark";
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

  // Inner content component (ViewerRoot wrapped in layout)
  const ViewerContent: Component = () => (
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
  );

  // Determine what to render inside the single ThemeProvider
  const renderContent = (): JSXElement => {
    // No dummy window - render content directly
    if (!dummyWindowParam) {
      return <ViewerContent />;
    }

    // Handle "fill" flag to make window full size
    if (dummyWindowParam === "fill") {
      return (
        <MacWindowWrapper
          title={dummyWindowTitle}
          width={globalThis.innerWidth}
          height={globalThis.innerHeight}
          fill
        >
          <ViewerContent />
        </MacWindowWrapper>
      );
    }

    // Parse custom dimensions
    const [width, height] = dummyWindowParam.split("x").map(Number);
    if (isNaN(width) || isNaN(height)) {
      return <ViewerContent />;
    }

    return (
      <MacWindowWrapper title={dummyWindowTitle} width={width} height={height}>
        <ViewerContent />
      </MacWindowWrapper>
    );
  };

  // Single ThemeProvider wrapping all content
  return (
    <Show when={!boot.standalone || standaloneConfig()}>
      <ThemeProvider
        defaultMode={initialThemeMode}
        appearanceStorageScope={initialViewerUrlState.appearanceStorageScope}
        persistAppearance={!boot.standalone}
        initialVSCodeTheme={standaloneTheme()?.themeJson}
        colorCustomizations={standaloneTheme()?.colorCustomizations}
      >
        {renderContent()}
      </ThemeProvider>
    </Show>
  );
};

/**
 * Main viewer context provider component.
 */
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
        <ViewerContents
          playbackPath={initial.playbackPath}
          config={props.config}
        >
          <Show when={initial.messageSource === "websocket"}>
            <WebsocketMessageProducer />
          </Show>
          <Show when={initial.messageSource === "file_playback"}>
            <PlaybackFromFile
              fileUrl={initial.playbackPath}
              embeddedData={initial.embeddedPlaybackData}
            />
          </Show>
        </ViewerContents>
      </NotificationProvider>
    </ViewerProvider>
  );
};

/**
 * Main content wrapper with theme and layout.
 *
 * Uses CSS Grid-based AppShell for robust, predictable panel layout.
 */
const ViewerContents: Component<{
  children?: JSX.Element;
  playbackPath: string | null;
  config?: UiConfig;
}> = (props) => {
  const viewer = useViewer();
  const sendMessage = useMessageSender();
  const theme = useTheme();
  const controlPanelServerState = useControlPanelServerState();
  const controlPanelClientState = useControlPanelClientState();
  const controlPanelClientActions = useControlPanelClientActions();
  const debug = useUiDebugLabel();
  const [contextMenu, setContextMenu] = createSignal({
    visible: false,
    x: 0,
    y: 0,
  });
  const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);

  // =========================================================================
  // Panel visibility and sizing from store
  // =========================================================================

  const rightPanelLayout = () =>
    controlPanelServerState()?.chrome.rightPanelLayout ?? "collapsible";
  const leftPanelVisibleFromStore = () =>
    controlPanelServerState()?.chrome.leftPanelVisible ?? true;

  // Left panel has content if activity bar has items OR left_panel container has items.
  const leftPanelHasContent = createMemo(() => {
    const state = controlPanelServerState();
    if (!state) return false;
    // Check activity bar
    const _abVersion = state.containerVersion["activity_bar"] ?? 0;
    const abSet = state.guiUuidSetFromContainerUuid["activity_bar"];
    if (abSet && Object.keys(abSet).length > 0) return true;
    // Check left_panel container
    const _lpVersion = state.containerVersion["left_panel"] ?? 0;
    const lpSet = state.guiUuidSetFromContainerUuid["left_panel"];
    if (lpSet && Object.keys(lpSet).length > 0) return true;
    // Check if any mini-apps target the left panel
    const leftApps = viewer.miniAppRegistry.getAppsForTarget("left-panel");
    if (leftApps.length > 0) return true;
    return false;
  });
  const rightPanelVisibleFromStore = () =>
    controlPanelServerState()?.chrome.rightPanelVisible ?? true;
  const leftPanelWidthString = () =>
    controlPanelServerState()?.chrome.leftPanelWidth ?? "large";
  const rightPanelWidthString = () =>
    controlPanelServerState()?.chrome.rightPanelWidth ?? "large";

  // =========================================================================
  // Panel expanded state
  // =========================================================================

  const workbench = viewer.workbenchStore;
  const standalone = viewer.messageSource === "standalone";
  const liveInteractions = createLayer1ViewInteractions(
    workbench,
    viewer.documentStore,
    viewer.layer1State,
    viewer.layer1Sender,
    viewer.websocketConnected,
  );
  const renderView = createWorkbenchViewRenderer(
    workbench,
    standalone,
    liveInteractions,
  );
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
    !workbench.panelCollapsed() &&
    viewer.messageSource !== "file_playback";
  const leftPanelTitle = useLeftPanelActivityTitle();
  const primaryViews = createMemo(() =>
    workbench.containersInArea("PrimarySideBar").length > 0
  );
  const secondaryViews = createMemo(() =>
    workbench.containersInArea("SecondarySideBar").length > 0
  );
  const hasViserActivity = createMemo(() => {
    const state = controlPanelServerState();
    if (
      !state || viewer.messageSource !== "websocket" ||
      !leftPanelVisibleFromStore()
    ) return false;
    // Read the container version so adding or removing Python items updates the rail.
    const _version = state.containerVersion["activity_bar"] ?? 0;
    const idSet = state.guiUuidSetFromContainerUuid["activity_bar"];
    return idSet !== undefined && Object.keys(idSet).length > 0;
  });
  const hasWorkbenchActivity = () =>
    workbench.activityDestinations().length > 0 || primaryViews() ||
    secondaryViews();
  const hasSideRail = () =>
    workbench.activityBarPosition() === "Side" &&
    (hasViserActivity() || hasWorkbenchActivity());
  const showViserLeft = () =>
    viewer.messageSource === "websocket" && leftPanelVisibleFromStore() &&
    leftPanelHasContent();
  const leftPanelExpanded = () =>
    !workbench.primarySideBarCollapsed() &&
    (!!workbench.selectedContainer("PrimarySideBar") ||
      (showViserLeft() &&
        (controlPanelClientState()?.leftPanelVisible ?? true)));
  const setLeftPanelExpanded = (visible: boolean) => {
    if (primaryViews() || (visible && workbench.primarySideBarCollapsed())) {
      workbench.setAreaCollapsed("PrimarySideBar", !visible);
    }
    controlPanelClientActions.setLeftPanelVisible(visible);
  };

  const shellLayout = useShellLayoutState({
    messageSource: () => viewer.messageSource,
    leftPanelVisibleFromTheme: () =>
      hasSideRail() ||
      (!workbench.primarySideBarCollapsed() &&
        (primaryViews() || showViserLeft())),
    leftPanelExpanded,
    setLeftPanelExpanded,
    leftPanelWidth: leftPanelWidthString,
    hasActivityBar: hasSideRail,
    rightPanelVisibleFromTheme: () =>
      !workbench.secondarySideBarCollapsed() && (secondaryViews() ||
        (viewer.messageSource === "websocket" && rightPanelVisibleFromStore())),
    rightPanelLayout,
    rightPanelWidth: rightPanelWidthString,
  });
  const showActivityBar = () => {
    const position = workbench.activityBarPosition();
    return viewer.messageSource !== "file_playback" && position !== "Hidden" &&
      (hasViserActivity() || hasWorkbenchActivity()) &&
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
    shouldRenderApp(
      viewer.appRegistry.getApp("core.status-bar"),
      viewer.websocketConnected(),
    );

  // Check if toolbar panel has items (for positioning the expand button)
  const hasToolbarPanelItems = createMemo(() => {
    const state = controlPanelServerState();
    if (!state) return false;
    // Track container version for reactivity
    const _version = state.containerVersion["toolbar_panel"] ?? 0;
    const idSet = state.guiUuidSetFromContainerUuid["toolbar_panel"];
    return idSet !== undefined && Object.keys(idSet).length > 0;
  });

  // =========================================================================
  // Theme sync
  // =========================================================================

  createEffect(() => {
    if (standalone || viewer.layer1SessionActive()) return;
    const vscodeThemeJson =
      controlPanelServerState()?.appearanceDefaults.vscodeThemeJson ?? null;
    theme.setServerDefaultVSCodeTheme(vscodeThemeJson);
  });

  createEffect(() => {
    const source = viewer.messageSource;
    if (source === "standalone") return;
    theme.setAppearanceStorageScope(
      createViewerAppearanceStorageScope({
        path: globalThis.location.pathname,
        messageSource: source,
        server: viewer.messageSource === "websocket"
          ? viewer.serverUrl()
          : null,
        playbackPath: props.playbackPath,
        defaultServer: getDefaultServerFromUrl(),
      }),
    );
  });

  // =========================================================================
  // Context menu
  // =========================================================================

  const handleContextMenu = (event: MouseEvent) => {
    event.preventDefault();
    setContextMenu({ visible: true, x: event.clientX, y: event.clientY });
  };

  const closeContextMenu = () => {
    setContextMenu({ ...contextMenu(), visible: false });
  };

  // =========================================================================
  // Canvas content (extracted for clarity)
  // =========================================================================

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
      <Viewer3DViewport>
        <FrameSynchronizedMessageHandler />
      </Viewer3DViewport>
    </ErrorBoundary>
  );

  const liveTimelineController = createLiveTimelineController({
    viewer,
    sendMessage,
    timelineRecordArmed,
    setTimelineRecordArmed,
  });

  const layer1TimelineController = createLayer1TimelineController({
    documentStore: viewer.documentStore,
    layer1State: viewer.layer1State,
    layer1Sender: viewer.layer1Sender,
    websocketConnected: viewer.websocketConnected,
  });

  const activeTimelineController = createMemo(() =>
    layer1TimelineController() ?? liveTimelineController()
  );

  if (viewer.messageSource === "websocket") {
    viewer.setTimelineOverlayControllerSource(activeTimelineController);
    onCleanup(() => viewer.setTimelineOverlayControllerSource(null));
  }

  // =========================================================================
  // Render
  // =========================================================================

  return (
    <>
      {props.children}

      {/* CSS Grid-based app layout */}
      <AppShell
        leftPanelWidth={leftPanelWidth()}
        rightPanelWidth={shellLayout.rightPanelWidth()}
        toolbarPanelHeight={viewer.messageSource === "websocket"
          ? "auto"
          : "0px"}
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
            >
              <Show when={hasViserActivity()}>
                <GeneratedGuiContainer
                  containerUuid="activity_bar"
                  orientation={workbench.activityBarPosition() === "Top"
                    ? "horizontal"
                    : "vertical"}
                  activityBar={{
                    isPanelVisible: shellLayout.leftPanelDocked,
                    setPanelVisible: (visible) => {
                      if (
                        visible &&
                        shellLayout.state().presentation.viewportMode ===
                          "mobile"
                      ) shellLayout.closeRightPanel();
                      setLeftPanelExpanded(visible);
                    },
                  }}
                />
              </Show>
            </WorkbenchActivityBar>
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
        toolbarPanel={
          <Show when={viewer.messageSource === "websocket"}>
            <ToolbarPanel />
          </Show>
        }
        leftPanel={
          <Show when={showLeftPanel()}>
            <LeftPanel
              expanded={shellLayout.leftPanelDocked()}
              onToggle={shellLayout.toggleLeftPanel}
              title={leftPanelTitle()}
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
            onViewportContextMenu={handleContextMenu}
          />
        }
        rightPanel={
          <Show when={shellLayout.showRightPanel()}>
            <RightPanel
              width={shellLayout.rightPanelBaseWidth()}
              onToggle={() => {
                if (secondaryViews()) workbench.toggleArea("SecondarySideBar");
                else shellLayout.toggleRightPanel();
              }}
              onResize={shellLayout.resizeRightPanel}
              renderView={renderView}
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

      {/* Expand button for collapsed right panel */}
      <Show when={shellLayout.showRightPanelExpandButton()}>
        <HoverTooltip text={debug.appendClientSuffix("Expand panel")} popup>
          <button
            type="button"
            onClick={shellLayout.openRightPanel}
            aria-label="Expand panel"
            class="workbench-icon-button"
            style={{
              position: "fixed",
              top: hasToolbarPanelItems()
                ? "calc(var(--size-header) + var(--viser-component-toolbarPanel-height) + var(--viser-spacing-sm))"
                : "calc(var(--size-header) + var(--viser-spacing-sm))",
              [workbench.sideBarPosition() === "Left" ? "right" : "left"]:
                "var(--space-3)",
              "z-index": "100",
            }}
          >
            <WorkbenchIcon name="dock_to_right" />
          </button>
        </HoverTooltip>
      </Show>

      {/* Context menu */}
      <ContextMenu
        visible={contextMenu().visible}
        x={contextMenu().x}
        y={contextMenu().y}
        onClose={closeContextMenu}
      />

      <WorkbenchQuickPick store={workbench} />

      {/* Notification container */}
      <NotificationContainer />

      {/* Modal container */}
      <ViserModal />

      {/* Mini-app modal host (Settings, Theme, Share) */}
      <MiniAppModalHost />

      {/* Global code editor dialog */}
      <GlobalCodeEditor />

      {/* Global image viewer panel */}
      <GlobalImageViewer />
    </>
  );
};

export default Root;
