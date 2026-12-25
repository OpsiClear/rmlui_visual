/// <reference path="../vite-env.d.ts" />
/**
 * StudioApp - Main SolidJS application shell for the rmlui_visual Layer 1 web viewer.
 */

import "../component-styles.css";

import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  ErrorBoundary,
  type JSX,
  lazy,
  onCleanup,
  onMount,
  Show,
  Suspense,
} from "solid-js";

import {
  getDefaultServerFromUrl,
  getInitialViewerUrlState,
  reportUiConfigDiagnostics,
} from "./viewerBootState.ts";
import { ViewerRuntimeFallback } from "./ViewerRuntimeFallback.tsx";
import { StudioAccessibility } from "./StudioAccessibility.tsx";

import {
  applyUiConfigToRuntime,
  loadStandaloneUiConfig,
  resolveUiConfigTheme,
  type UiConfig,
} from "../protocol/config/index.ts";
import { createWorkbenchViewRenderer } from "./renderWorkbenchView.tsx";
import { ContextMenu, type ContextMenuItem } from "../workbench/views/ContextMenu.tsx";
import { DialogModal } from "../workbench/views/DialogModal.tsx";
import {
  bindLayer1Shortcuts,
  bindLayer1Workbench,
  createLayer1ViewInteractions,
} from "../protocol/index.ts";
import { createLayer1TimelineController } from "../modules/timeline/layer1TimelineController.ts";

import { ThemeProvider, useTheme } from "../theme/index.ts";
import { createViewerAppearanceStorageScope } from "../theme/appearanceScope.ts";

import { useViewer, ViewerProvider } from "../session/ViewerContext.tsx";
import { NotificationProvider } from "../session/stores/NotificationProvider.tsx";

import { WebsocketMessageProducer } from "./WebsocketBridge.tsx";

import LeftPanel from "./chrome/LeftPanel.tsx";
import RightPanel from "./chrome/RightPanel.tsx";
import { createTitleChrome, TopPanel } from "./chrome/TopPanel.tsx";
import { StatusPanel } from "./chrome/StatusPanel.tsx";
import { NotificationContainer } from "./chrome/NotificationContainer.tsx";

import { AppShell, useShellLayoutState } from "../workbench/layout/index.ts";
import { useLayoutCommands } from "../workbench/layout/layoutCommands.ts";
import { onEditorDocument } from "../workbench/editorDocuments.ts";
import { useWorkbenchAppearance } from "../workbench/workbenchAppearance.ts";
import { agentViewId } from "../workbench/workbenchStore.ts";
import { LogCategory, logger } from "../utils/logger.ts";
import {
  WorkbenchActivityBar,
  WorkbenchEditorArea,
  WorkbenchPanelArea,
  WorkbenchQuickPick,
} from "../workbench/components/index.ts";
import { activityContainerIds } from "../workbench/components/WorkbenchActivityBar.tsx";
import { listEditorGroups } from "../workbench/editorGroups.ts";

import "../App.css";
import "../index.css";
import { addMessages, t } from "../workbench/locale.ts";
import { appMessages } from "./generated/messages.ts";

addMessages(appMessages);

// A static import would fetch Three.js even for sessions with only 2D editors.
const LazyViewport3D = lazy(async () => {
  const viewport = await import("../modules/viewport/Viewer3DViewport.tsx");
  return { default: viewport.Viewer3DViewport };
});
const LazyCustomizeLayout = lazy(async () => {
  const mod = await import("../workbench/layout/CustomizeLayout.tsx");
  return { default: mod.CustomizeLayout };
});
const LazyWorkbenchSettings = lazy(async () => {
  const mod = await import("../workbench/WorkbenchSettings.tsx");
  return { default: mod.WorkbenchSettings };
});
const LazyDocumentGuiPanel = lazy(async () => {
  const mod = await import("../modules/inspector/DocumentGuiPanel.tsx");
  return { default: mod.DocumentGuiPanel };
});

function viewportFallback(error: unknown) {
  logger.error(
    LogCategory.HANDLER,
    "[Viewer] Unrecoverable viewport subtree error",
    error,
  );
  return <ViewerRuntimeFallback error={error} />;
}

export const Root: Component = () => {
  const initialViewerUrlState = getInitialViewerUrlState();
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
        appearanceStorageScope={initialViewerUrlState.appearanceStorageScope ?? JSON.stringify({
          path: globalThis.location.pathname,
          config: boot.configUrl?.split(/[?#]/, 1)[0] ?? null,
        })}
        defaultMode={initialViewerUrlState.fallbackMode}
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

  const workbench = viewer.workbenchStore;
  useWorkbenchAppearance(workbench);
  const layoutCommands = useLayoutCommands(workbench);
  const [customizeLoaded, setCustomizeLoaded] = createSignal(false);
  createEffect(() => {
    if (layoutCommands.customizing()) setCustomizeLoaded(true);
  });
  const preferences = workbench.preferences.values;
  const standalone = viewer.messageSource === "standalone";
  const initialTitle = document.title;
  const windowTitle = createMemo(() =>
    standalone || viewer.layer1SessionActive() ? workbench.windowTitle(initialTitle, !standalone) : initialTitle
  );
  createEffect(() => {
    document.title = windowTitle();
  });
  onCleanup(() => {
    document.title = initialTitle;
  });

  const liveInteractions = createLayer1ViewInteractions(
    workbench,
    viewer.documentStore,
    viewer.layer1State,
    viewer.layer1Sender,
    viewer.websocketConnected,
  );
  const activeDialog = createMemo(() => {
    const entry = workbench.dialog();
    return liveInteractions.enabled() && entry?.open ? entry : null;
  });
  workbench.setViewInteractions(liveInteractions);
  onCleanup(() => workbench.setViewInteractions(undefined));
  const renderView = createWorkbenchViewRenderer(
    workbench,
    standalone,
    liveInteractions,
    viewer.serverUrl,
  );
  const [contextMenu, setContextMenu] = createSignal<{
    x: number;
    y: number;
    ownerDocument: Document;
    items: ContextMenuItem[];
    primary: string | null;
    selection: readonly string[];
  } | null>(null);
  createEffect(() => {
    const menu = contextMenu();
    if (!menu) return;
    const current = viewer.documentStore.selectedObjectIds();
    if (
      menu.primary !== viewer.documentStore.selectedObjectId() ||
      menu.selection.length !== current.length ||
      menu.selection.some((id, index) => current[index] !== id) ||
      Boolean(activeDialog()) || workbench.quickPick()
    ) setContextMenu(null);
  });
  const openViewportContextMenu = (event: MouseEvent) => {
    const seen = new Set<string>();
    const items: ContextMenuItem[] = [];
    for (const surface of ["viewport.context", "editor.context"] as const) {
      for (const action of workbench.actionsAt(surface)) {
        if (seen.has(action.definition.id)) continue;
        seen.add(action.definition.id);
        items.push({
          id: action.definition.id,
          label: action.definition.title,
          enabled: action.status.enabled,
        });
      }
    }
    if (!items.length) return;
    event.preventDefault();
    setContextMenu({
      x: event.clientX,
      y: event.clientY,
      ownerDocument: (event.target as Node).ownerDocument ?? document,
      items,
      primary: viewer.documentStore.selectedObjectId(),
      selection: viewer.documentStore.selectedObjectIds(),
    });
  };
  onCleanup(bindLayer1Workbench(
    workbench,
    viewer.layer1State,
    viewer.layer1Sender,
    viewer.websocketConnected,
    viewer.documentStore,
  ));
  onCleanup(onEditorDocument(workbench, (doc) =>
    bindLayer1Shortcuts({
      workbenchStore: workbench,
      documentStore: viewer.documentStore,
      layer1State: viewer.layer1State,
      layer1Sender: viewer.layer1Sender,
      connected: viewer.websocketConnected,
      setGizmoMode: viewer.setLayer1GizmoMode,
    }, doc)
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

  const showPanel = createMemo(() => !!workbench.selectedContainer("Panel"));
  const primaryViews = createMemo(() => workbench.containersInArea("PrimarySideBar", true).length > 0);
  const hasFallbackControls = createMemo(() =>
    viewer.layer1SessionActive() && viewer.documentStore.roots().length > 0 &&
    !workbench.hasView("inspector.controls") &&
    !Object.keys(workbench.viewKinds()).some((id) => id.startsWith("inspector.controls:"))
  );
  const secondaryViews = createMemo(() =>
    workbench.containersInArea("SecondarySideBar", true).length > 0 || hasFallbackControls()
  );
  const hasSideRail = () => workbench.activityBarPosition() === "Side";
  // The side rail also hosts utilities. A horizontal strip without any
  // destinations should not take a row away from the editor.
  const hasWorkbenchActivity = createMemo(() => hasSideRail() ||
    (workbench.activityBarPosition() !== "Hidden" && activityContainerIds(workbench).length > 0)
  );

  const shellLayout = useShellLayoutState({
    store: workbench,
    messageSource: viewer.messageSource,
    primaryAvailable: primaryViews,
    secondaryAvailable: secondaryViews,
    hasFallbackControls,
    hasSideRail,
    showPanel,
  });

  createEffect(() => {
    const groupCount = listEditorGroups(workbench.editorGroups()).length;
    const zenMode = layoutCommands.zenMode();
    const next = {
      inZenMode: zenMode,
      centeredLayout: preferences().centeredLayout,
      sideBarVisible: !zenMode && shellLayout.primaryVisible(),
      auxiliaryBarVisible: !zenMode && shellLayout.secondaryVisible(),
      panelVisible: !zenMode && showPanel(),
      panelMaximized: workbench.panelExtent().maximized,
      panelPosition: workbench.panelPosition(),
      panelAlignment: workbench.panelAlignment(),
      activityBarPosition: workbench.activityBarPosition(),
      sideBarPosition: workbench.sideBarPosition(),
      activeViewlet: !zenMode && shellLayout.primaryVisible() ? workbench.selectedContainer("PrimarySideBar") : "",
      activeAuxiliary: !zenMode && shellLayout.secondaryVisible() ? workbench.selectedContainer("SecondarySideBar") : "",
      activePanel: zenMode ? "" : workbench.selectedContainer("Panel"),
      editorGroupCount: groupCount,
      multipleEditorGroups: groupCount > 1,
      editorHasDocument: viewer.documentStore.roots().length > 0,
      inQuickOpen: workbench.quickPick() !== null,
      modalOpen: Boolean(activeDialog()) || layoutCommands.customizing(),
    };
    // Settings publishes its own keys.
    workbench.setContextKeys((keys) => ({ ...keys, ...next }));
  });

  onCleanup(workbench.onActionInvoke((id) => {
    if (id === "studio.controls") {
      if (!workbench.revealView("inspector.controls")) {
        workbench.setAreaCollapsed("SecondarySideBar", false);
      }
    } else if (id === "studio.timeline") {
      workbench.revealView("timeline");
    } else if (id === `${agentViewId}.toggle`) {
      layoutCommands.exitZen();
      queueMicrotask(() => document.querySelector<HTMLTextAreaElement>(".wb-agent textarea")?.focus());
    }
  }));

  const title = createTitleChrome();
  const compact = createMemo(() => shellLayout.state().presentation.viewportMode === "mobile");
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
        class={workbench.editorToolbar() ? "app-shell--editor-toolbar" : undefined}
        zoom={preferences().zoom}
        centeredLayout={preferences().centeredLayout}
        zenMode={layoutCommands.zenMode()}
        onExitZen={layoutCommands.exitZen}
        leftPanelWidth={shellLayout.leftPanelWidth()}
        rightPanelWidth={shellLayout.rightPanelWidth()}
        sideBarSashPx={shellLayout.sideBarSashPx()}
        drawer={shellLayout.drawer()}
        onCloseDrawer={shellLayout.closeDrawer}
        toolbarPanelHeight="0px"
        statusBarHeight={showStatus() && preferences().statusBarVisible
          ? "var(--workbench-statusbar-height, var(--size-divided-row))"
          : "0px"}
        topBar={<TopPanel chrome={title} compact={compact()} />}
        showActivityBar={hasWorkbenchActivity()}
        activityBarPosition={workbench.activityBarPosition()}
        sideBarPosition={workbench.sideBarPosition()}
        activityBar={<WorkbenchActivityBar store={workbench} settingsAction="local.settings" />}
        panel={
          <Show when={showPanel()}>
            <WorkbenchPanelArea
              store={workbench}
              renderView={renderView}
              workAreaWidth={shellLayout.state().workAreaWidthPx}
            />
          </Show>
        }
        panelSize={showPanel() ? shellLayout.panelSize() : "0px"}
        panelPosition={workbench.panelPosition()}
        panelAlignment={workbench.panelAlignment()}
        panelMaximized={workbench.panelExtent().maximized}
        toolbarPanel={null}
        leftPanel={
          <Show when={shellLayout.primaryVisible()}>
            <LeftPanel
              expanded
              onToggle={() => workbench.toggleArea("PrimarySideBar")}
              title={t("Explorer")}
              minWidth={shellLayout.state().minLeftWidthPx}
              maxWidth={shellLayout.state().maxLeftWidthPx}
              width={shellLayout.state().presentation.leftPanelWidthPx}
              onReset={() => shellLayout.resizeLeftPanel(shellLayout.state().workAreaWidthPx * 0.25)}
              onResize={shellLayout.drawer() ? undefined : shellLayout.resizeLeftPanel}
              renderView={renderView}
            />
          </Show>
        }
        canvas={
          <>
            <title.Toolbar editor compact={compact()} />
            <WorkbenchEditorArea
              store={workbench}
              viewport={
                <ErrorBoundary fallback={viewportFallback}>
                  <Suspense fallback={<div class="workbench-view-empty" role="status">{t("Loading")}</div>}>
                    <LazyViewport3D />
                  </Suspense>
                </ErrorBoundary>
              }
              renderTab={(tab) => renderView(tab.viewId ?? tab.id)}
              onViewportContextMenu={openViewportContextMenu}
            />
          </>
        }
        rightPanel={
          <Show when={shellLayout.secondaryVisible()}>
            <RightPanel
              onToggle={() => workbench.toggleArea("SecondarySideBar")}
              minWidth={shellLayout.state().minRightWidthPx}
              maxWidth={shellLayout.state().maxRightWidthPx}
              width={shellLayout.state().presentation.rightPanelWidthPx}
              onReset={() => shellLayout.resizeRightPanel(shellLayout.state().workAreaWidthPx * 0.25)}
              onResize={shellLayout.drawer() ? undefined : shellLayout.resizeRightPanel}
              renderView={renderView}
              renderFallbackGui={hasFallbackControls() && workbench.selectedContainer("SecondarySideBar") !== agentViewId
                ? () => (
                  <Suspense fallback={<div class="workbench-view-empty" role="status">{t("Loading")}</div>}>
                    <LazyDocumentGuiPanel />
                  </Suspense>
                )
                : undefined}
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

      <Show when={customizeLoaded() || layoutCommands.customizing()}>
        <Suspense fallback={null}>
          <LazyCustomizeLayout
            store={workbench}
            open={layoutCommands.customizing()}
            onOpenChange={layoutCommands.setCustomizing}
          />
        </Suspense>
      </Show>
      <Suspense fallback={null}>
        <LazyWorkbenchSettings
          store={workbench}
          live={viewer.layer1SessionActive()}
          notifications
          workspaceSettings
        />
      </Suspense>
      <WorkbenchQuickPick store={workbench} />
      <Show when={activeDialog()}>
        {(dialog) => (
          <DialogModal
            dialog={dialog()}
            respondDialog={(response) => liveInteractions.respondDialog(response)}
          />
        )}
      </Show>
      <Show when={contextMenu()} keyed>
        {(menu) => (
          <ContextMenu
            x={menu.x}
            y={menu.y}
            ownerDocument={menu.ownerDocument}
            items={menu.items}
            invokeAction={(id) => workbench.invokeAction(id)}
            close={() => setContextMenu(null)}
          />
        )}
      </Show>
      <NotificationContainer />
      <StudioAccessibility />
    </>
  );
};

export default Root;
