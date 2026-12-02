/// <reference path="./vite-env.d.ts" />
/// <reference path="./types/await-lock.d.ts" />
/**
 * SolidApp - Comprehensive SolidJS application for viser client
 *
 * Main SolidJS application shell for the viser client.
 */

// Component styles: Kobalte overrides, VS Code menu styles, form elements
import "./component-styles.css";
import { toolbarButton } from "./solid-components/ComponentStyles.css.ts";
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
  Show,
} from "solid-js";
import { createStore, reconcile } from "solid-js/store";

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
import LeftPanel from "./solid-control-panel/LeftPanel.tsx";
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
import { LucideIcon } from "./utils/LucideIcon.tsx";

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
  const messageSource = playbackPath === null && embeddedPlaybackData === null
    ? "websocket" as const
    : "file_playback" as const;
  const effectivePlaybackPath = playbackPath ?? "__embedded__";

  return {
    initialServer,
    playbackPath,
    embeddedPlaybackData,
    embeddedDarkMode,
    messageSource,
    appearanceStorageScope: createViewerAppearanceStorageScope({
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
      <ViewerRoot />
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
    <ThemeProvider
      defaultMode={initialThemeMode}
      appearanceStorageScope={initialViewerUrlState.appearanceStorageScope}
    >
      {renderContent()}
    </ThemeProvider>
  );
};

/**
 * Main viewer context provider component.
 */
const ViewerRoot: Component = () => {
  const initialViewerUrlState = getInitialViewerUrlState();
  const { initialServer, playbackPath, messageSource, embeddedPlaybackData } =
    initialViewerUrlState;

  return (
    <ViewerProvider
      initialServer={initialServer}
      messageSource={messageSource}
    >
      <NotificationProvider>
        <ViewerContents>
          <Show when={messageSource === "websocket"}>
            <WebsocketMessageProducer />
          </Show>
          <Show when={messageSource === "file_playback"}>
            <PlaybackFromFile
              fileUrl={playbackPath}
              embeddedData={embeddedPlaybackData}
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
const ViewerContents: Component<{ children?: JSX.Element }> = (props) => {
  const initialViewerUrlState = getInitialViewerUrlState();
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

  // Left panel expansion is controlled by ControlPanelApp client state
  const leftPanelExpanded = () =>
    controlPanelClientState()?.leftPanelVisible ?? true;
  const setLeftPanelExpanded = (value: boolean) =>
    controlPanelClientActions.setLeftPanelVisible(value);

  // Check if activity bar has items
  const hasActivityBar = createMemo(() => {
    const state = controlPanelServerState();
    if (!state) return false;
    // Track container version for reactivity
    // deno-lint-ignore no-unused-vars
    const _version = state.containerVersion["activity_bar"] ?? 0;
    const idSet = state.guiUuidSetFromContainerUuid["activity_bar"];
    return idSet !== undefined && Object.keys(idSet).length > 0;
  });

  const shellLayout = useShellLayoutState({
    messageSource: () => viewer.messageSource,
    leftPanelVisibleFromTheme: () =>
      leftPanelVisibleFromStore() && leftPanelHasContent(),
    leftPanelExpanded,
    setLeftPanelExpanded,
    leftPanelWidth: leftPanelWidthString,
    hasActivityBar,
    rightPanelVisibleFromTheme: rightPanelVisibleFromStore,
    rightPanelLayout,
    rightPanelWidth: rightPanelWidthString,
  });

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
    const vscodeThemeJson =
      controlPanelServerState()?.appearanceDefaults.vscodeThemeJson ?? null;
    theme.setServerDefaultVSCodeTheme(vscodeThemeJson);
  });

  createEffect(() => {
    theme.setAppearanceStorageScope(
      createViewerAppearanceStorageScope({
        path: globalThis.location.pathname,
        messageSource: viewer.messageSource,
        server: viewer.messageSource === "websocket"
          ? viewer.serverUrl()
          : null,
        playbackPath: initialViewerUrlState.playbackPath,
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
        leftPanelWidth={shellLayout.leftPanelWidth()}
        rightPanelWidth={shellLayout.rightPanelWidth()}
        topBarHeight={viewer.messageSource === "websocket" ? "auto" : "0px"}
        toolbarPanelHeight={viewer.messageSource === "websocket"
          ? "auto"
          : "0px"}
        statusBarHeight={shouldRenderApp(
            viewer.appRegistry.getApp("core.status-bar"),
            viewer.websocketConnected(),
          )
          ? "auto"
          : "0px"}
        topBar={
          <Show when={viewer.messageSource === "websocket"}>
            <TopPanel />
          </Show>
        }
        toolbarPanel={
          <Show when={viewer.messageSource === "websocket"}>
            <ToolbarPanel />
          </Show>
        }
        leftPanel={
          <Show when={shellLayout.showLeftPanel()}>
            <LeftPanel
              expanded={shellLayout.leftPanelDocked()}
              onToggle={shellLayout.toggleLeftPanel}
              onResize={shellLayout.resizeLeftPanel}
            />
          </Show>
        }
        canvas={canvasContent}
        rightPanel={
          <Show when={shellLayout.showRightPanel()}>
            <RightPanel
              width={shellLayout.rightPanelBaseWidth()}
              onToggle={shellLayout.toggleRightPanel}
              onResize={shellLayout.resizeRightPanel}
            />
          </Show>
        }
        statusBar={
          <Show
            when={shouldRenderApp(
              viewer.appRegistry.getApp("core.status-bar"),
              viewer.websocketConnected(),
            )}
          >
            <StatusPanel />
          </Show>
        }
        onCanvasContextMenu={handleContextMenu}
        canvasBackground="var(--vscode-editor-background)"
      />

      {/* Expand button for collapsed right panel */}
      <Show when={shellLayout.showRightPanelExpandButton()}>
        <HoverTooltip text={debug.appendClientSuffix("Expand panel")} popup>
          <button
            type="button"
            onClick={shellLayout.openRightPanel}
            aria-label="Expand panel"
            class={toolbarButton}
            style={{
              position: "fixed",
              top: hasToolbarPanelItems()
                ? "calc(var(--viser-component-topPanel-height) + var(--viser-component-toolbarPanel-height) + var(--viser-spacing-sm))"
                : "calc(var(--viser-component-topPanel-height) + var(--viser-spacing-sm))",
              right: "var(--viser-spacing-sm)",
              "z-index": "100",
            }}
          >
            <div class="toolbar-button-icon">
              <LucideIcon name="panel-right-open" stroke-width={2} />
            </div>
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
