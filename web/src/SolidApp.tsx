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
import { createStore, reconcile } from "solid-js/store";

import {
  applyUiConfigToRuntime,
  detectStandaloneBootConfig,
  loadStandaloneUiConfig,
  resolveUiConfigTheme,
  type UiConfig,
} from "./config/index.ts";
import { createWorkbenchViewRenderer } from "./workbench/views/renderWorkbenchView.tsx";
import {
  bindLayer1Workbench,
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
import { WebsocketMessageProducer } from "./SolidWebsocketInterface.tsx";
import { FrameSynchronizedMessageHandler } from "./SolidMessageHandler.tsx";

// UI Components
import LeftPanel, {
  useLeftPanelActivityTitle,
} from "./solid-control-panel/LeftPanel.tsx";
import RightPanel from "./solid-control-panel/RightPanel.tsx";
import { TopPanel } from "./solid-control-panel/TopPanel.tsx";
import { ToolbarPanel } from "./solid-control-panel/ToolbarPanel.tsx";
import { StatusPanel } from "./solid-control-panel/StatusPanel.tsx";
import { NotificationContainer } from "./solid-components/NotificationContainer.tsx";
import { CodeEditorDialog } from "./solid-components/CodeEditorDialog.tsx";
import { MacWindowWrapper } from "./MacWindowWrapper.tsx";

// Image Viewer App
import { ImageViewerFloatingPanel } from "./apps/imageViewer/ImageViewerFloatingPanel.tsx";
import type { ImageViewerComposition } from "./apps/imageViewer/index.ts";
import {
  useAppClientState,
  useAppServerState,
} from "./apps/hooks/useAppState.ts";
import { useComposedApp } from "./apps/hooks/useAppState.ts";
import {
  useControlPanelClientActions,
  useControlPanelClientState,
  useControlPanelServerState,
} from "./apps/hooks/index.ts";
import type {
  ImageViewerClientState,
  ImageViewerPanelState,
  ImageViewerServerState,
  ImageViewerSessionState,
} from "./apps/imageViewer/types.ts";
import {
  createInitialImageViewerSessionState,
  partitionImageViewerPanelStateUpdates,
} from "./apps/imageViewer/types.ts";

// Layout system
import { AppShell, useShellLayoutState } from "./layout/index.ts";

// 3D Components
import { PlaybackFromFile } from "./solid-3d/FilePlayback.tsx";
import { createLiveTimelineController } from "./solid-3d/timeline/createLiveTimelineController.ts";
import {
  getEmbeddedPlaybackData,
  getEmbeddedPlaybackDefaultMode,
} from "./utils/embeddedPlayback.ts";
import ContextMenu from "./solid-3d/ContextMenu.tsx";
import { ViserModal } from "./solid-3d/Modal.tsx";
import { Viewer3DViewport } from "./solid-3d/Viewer3DViewport.tsx";

// Utilities
import { searchParamKey } from "./SearchParamsUtils.tsx";
import { shouldRenderApp } from "./apps/utils.ts";
import { LogCategory, logger } from "./utils/logger.ts";
import type { Message } from "./WebsocketMessages.ts";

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

/**
 * Gets default WebSocket server URL based on current window location.
 */
const getDefaultServerFromUrl = (): string => {
  if (
    globalThis.location.protocol !== "http:" &&
    globalThis.location.protocol !== "https:"
  ) {
    return "ws://localhost:8080";
  }

  const locationUrl = new URL(globalThis.location.href);
  locationUrl.protocol = locationUrl.protocol === "https:" ? "wss:" : "ws:";
  locationUrl.search = "";
  locationUrl.hash = "";
  let server = locationUrl.toString();
  if (server.endsWith("/")) server = server.slice(0, -1);
  return server;
};

function getInitialViewerUrlState() {
  const searchParams = new URLSearchParams(globalThis.location.search);
  const playbackPath = searchParams.get("playbackPath");
  const embeddedPlaybackData = getEmbeddedPlaybackData();
  const embeddedDarkMode = getEmbeddedPlaybackDefaultMode();
  const servers = searchParams.getAll(searchParamKey);
  const initialServer = servers.length >= 1
    ? servers[0]
    : getDefaultServerFromUrl();
  const embeddedConfig = document.getElementById("rmlui-ui-config");
  const bootConfig = detectStandaloneBootConfig({
    search: globalThis.location.search,
    embeddedJsonText: embeddedConfig instanceof HTMLScriptElement &&
        embeddedConfig.type === "application/json"
      ? embeddedConfig.textContent
      : null,
    globalConfig:
      (globalThis as typeof globalThis & { __RMLUI_UI_CONFIG__?: unknown })
        .__RMLUI_UI_CONFIG__,
  });
  const messageSource = bootConfig.standalone
    ? "standalone" as const
    : playbackPath === null && embeddedPlaybackData === null
    ? "websocket" as const
    : "file_playback" as const;
  const effectivePlaybackPath = playbackPath ?? "__embedded__";

  return {
    initialServer,
    playbackPath,
    embeddedPlaybackData,
    embeddedDarkMode,
    messageSource,
    bootConfig,
    appearanceStorageScope: messageSource === "standalone"
      ? undefined
      : createViewerAppearanceStorageScope({
        path: globalThis.location.pathname,
        messageSource,
        server: initialServer,
        playbackPath: messageSource === "file_playback"
          ? effectivePlaybackPath
          : null,
        defaultServer: getDefaultServerFromUrl(),
      }),
  };
}

function reportUiConfigDiagnostics(diagnostics: readonly string[]) {
  for (const diagnostic of diagnostics) {
    logger.warn(LogCategory.HANDLER, "[UI config] " + diagnostic);
  }
}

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
 * Global code editor dialog component.
 *
 * Renders the Monaco editor dialog when a file is opened for editing.
 * Reads state from the editorStore and renders CodeEditorDialog.
 */
const GlobalCodeEditor: Component = () => {
  const viewer = useViewer();
  const sendMessage = useMessageSender();
  const { state, actions } = viewer.editorStore;

  const handleClose = (dirty: boolean) => {
    // Send close message to server
    if (state.componentUuid && state.filePath) {
      sendMessage({
        type: "FileEditorCloseMessage",
        uuid: state.componentUuid,
        file_path: state.filePath,
        dirty,
      });
    }
    actions.closeEditor();
  };

  const handleSave = (content: string) => {
    // Send save message to server
    if (state.componentUuid && state.filePath) {
      sendMessage({
        type: "FileEditorSaveMessage",
        uuid: state.componentUuid,
        file_path: state.filePath,
        content,
      });
    }
  };

  return (
    <CodeEditorDialog
      open={state.isOpen}
      filePath={state.filePath ?? ""}
      content={state.content}
      language={state.language}
      readonly={state.readonly}
      onClose={handleClose}
      onSave={handleSave}
    />
  );
};

/**
 * Global Image Viewer component.
 *
 * Renders the ImageViewerFloatingPanel when images are available.
 * The panel is centered, properly sized, and draggable.
 */
const GlobalImageViewer: Component = () => {
  const sendMessage = useMessageSender();
  const serverState = useAppServerState<ImageViewerServerState>("image_viewer");
  const preferencesState = useAppClientState<ImageViewerClientState>(
    "image_viewer",
  );
  const app = useComposedApp<ImageViewerComposition>("image_viewer");
  const [sessionState, setSessionState] = createStore<ImageViewerSessionState>(
    createInitialImageViewerSessionState(),
  );

  // Check if there are images to display
  const hasImages = createMemo(() => {
    const state = serverState();
    return state && Object.keys(state.images).length > 0;
  });

  // Track image count to auto-open when new images are added
  const imageCount = createMemo(() => {
    const state = serverState();
    return state ? Object.keys(state.images).length : 0;
  });

  const panelState = createMemo<ImageViewerPanelState | undefined>(() => {
    const preferences = preferencesState();
    if (!preferences) {
      return undefined;
    }
    return {
      ...preferences,
      ...sessionState,
    };
  });

  // State visibility toggle
  const [isOpen, setIsOpen] = createSignal(true);

  // Auto-open when new images are added (allows viewer.show() to reopen panel)
  createEffect(() => {
    const count = imageCount();
    if (count > 0) {
      setIsOpen(true);
    }
  });

  createEffect((previousViewerUuid: string | null | undefined) => {
    const nextViewerUuid = serverState()?.viewerUuid ?? null;
    if (
      previousViewerUuid !== undefined && nextViewerUuid !== previousViewerUuid
    ) {
      setSessionState(reconcile(createInitialImageViewerSessionState()));
    }
    return nextViewerUuid;
  });

  createEffect((previousHadImages = false) => {
    const nextHasImages = hasImages();
    if (previousHadImages && !nextHasImages) {
      setSessionState(reconcile(createInitialImageViewerSessionState()));
    }
    return nextHasImages;
  });

  createEffect((previousComparisonSignature: string | undefined) => {
    const state = serverState();
    const nextComparisonSignature = state
      ? [
        state.viewerUuid ?? "",
        state.comparisonMode,
        ...state.comparisonImageUuids,
      ].join("|")
      : "";
    if (
      previousComparisonSignature !== undefined &&
      nextComparisonSignature !== previousComparisonSignature
    ) {
      setSessionState("activeComparisonMode", null);
    }
    return nextComparisonSignature;
  });

  createEffect((previousZoomSignature: string | undefined) => {
    const state = serverState();
    const activeImageUuid = state?.activeImageUuid;
    const remoteZoom = activeImageUuid
      ? state?.zoomStateFromImageUuid[activeImageUuid]
      : undefined;
    const nextZoomSignature = activeImageUuid && remoteZoom
      ? [
        state?.viewerUuid ?? "",
        activeImageUuid,
        remoteZoom.zoomLevel,
        remoteZoom.panOffset.x,
        remoteZoom.panOffset.y,
      ].join("|")
      : "";

    if (
      previousZoomSignature !== undefined &&
      nextZoomSignature !== previousZoomSignature &&
      remoteZoom
    ) {
      setSessionState("zoomLevel", remoteZoom.zoomLevel);
      setSessionState("panOffset", remoteZoom.panOffset);
    }

    return nextZoomSignature;
  });

  // Handle panel state changes
  const handlePanelStateChange = (
    updates: Partial<ImageViewerPanelState>,
  ) => {
    const { clientUpdates, sessionUpdates } =
      partitionImageViewerPanelStateUpdates(updates);
    const appInstance = app();
    if (Object.keys(clientUpdates).length > 0 && appInstance?.clientState) {
      appInstance.clientState.update(clientUpdates);
    }
    if (Object.keys(sessionUpdates).length > 0) {
      setSessionState(sessionUpdates);
    }
  };

  // Send message to server
  const handleSendMessage = (message: Message) => {
    sendMessage(message);
  };

  // Handle close
  const handleClose = () => {
    setIsOpen(false);
  };

  return (
    <Show when={hasImages() && isOpen() && serverState() && panelState()}>
      <ImageViewerFloatingPanel
        serverState={serverState()!}
        panelState={panelState()!}
        onPanelStateChange={handlePanelStateChange}
        onSendMessage={handleSendMessage}
        onClose={handleClose}
      />
    </Show>
  );
};

const ViewerRuntimeFallback: Component<{ error: unknown }> = (props) => {
  const errorText = createMemo(() => {
    const error = props.error;
    if (error instanceof Error && error.message.length > 0) {
      return error.message;
    }
    return String(error);
  });

  return (
    <div
      style={{
        width: "100%",
        height: "100%",
        display: "flex",
        "align-items": "center",
        "justify-content": "center",
        padding: "var(--viser-spacing-lg)",
        background: "var(--vscode-editor-background)",
        color: "var(--vscode-editor-foreground)",
      }}
    >
      <div
        style={{
          width: "min(32rem, 100%)",
          padding: "var(--viser-spacing-md)",
          border: "1px solid var(--vscode-panel-border)",
          "border-radius": "var(--viser-radius-sm)",
          background: "var(--vscode-sideBar-background)",
          display: "flex",
          "flex-direction": "column",
          gap: "var(--viser-spacing-sm)",
          "box-shadow": "var(--viser-shadow-panel)",
        }}
      >
        <div
          style={{
            "font-size": "var(--viser-typography-fontSize-md)",
            "font-weight": 600,
          }}
        >
          Viewer runtime failed
        </div>
        <div
          style={{
            color: "var(--vscode-descriptionForeground)",
            "font-size": "var(--viser-typography-fontSize-sm)",
            "line-height": "1.4",
          }}
        >
          The client hit an unrecoverable viewport error. Reload the viewer to
          restore the session.
        </div>
        <code
          style={{
            display: "block",
            padding: "var(--viser-spacing-sm)",
            background: "var(--vscode-editor-background)",
            border: "1px solid var(--vscode-panel-border)",
            "border-radius": "var(--viser-radius-xs)",
            "font-size": "var(--viser-typography-fontSize-sm)",
            "white-space": "pre-wrap",
            "word-break": "break-word",
          }}
        >
          {errorText()}
        </code>
      </div>
    </div>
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
    // deno-lint-ignore no-unused-vars
    const _abVersion = state.containerVersion["activity_bar"] ?? 0;
    const abSet = state.guiUuidSetFromContainerUuid["activity_bar"];
    if (abSet && Object.keys(abSet).length > 0) return true;
    // Check left_panel container
    // deno-lint-ignore no-unused-vars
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
    // deno-lint-ignore no-unused-vars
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

  if (viewer.messageSource === "websocket") {
    viewer.setTimelineOverlayControllerSource(liveTimelineController);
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
