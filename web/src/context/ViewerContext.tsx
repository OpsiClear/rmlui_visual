/**
 * ViewerContext - Main context for the viser client
 *
 * This provides access to all stores and mutable state throughout the application.
 */

import {
  type Accessor,
  createComponent,
  createContext,
  createSignal,
  type ParentProps,
  type Setter,
  useContext,
} from "solid-js";

import {
  type AnimationEditorStore,
  type AnimationStore,
  createAnimationEditorStore,
  createAnimationStore,
  createDevSettingsStore,
  createEditorStore,
  createPreferencesStore,
  createSharedStateStore,
  createTimelineStore,
  type DevSettingsStore,
  type EditorStore,
  type PreferencesStore,
  type SceneTreeStore,
  type SharedStateStore,
  type TimelineStore,
} from "../stores/index.ts";
import {
  createSceneManager,
  type SceneManager,
} from "../stores/sceneManagerStore.ts";
import {
  createToolbarStore,
  type ToolbarStore,
} from "../stores/toolbarStore.ts";
import type { TimelineController } from "../solid-3d/timeline/index.ts";
import { createTimelineControllerBridge } from "../solid-3d/timeline/timelineControllerBridge.ts";
import {
  createModuleRegistry,
  type ModuleRegistry,
} from "../modules/registry.ts";
import { type AppRegistry, createAppRegistry } from "../apps/registry.ts";
import {
  createMiniAppRegistry,
  type MiniAppRegistry,
} from "../mini-apps/index.ts";
import {
  ControlPanelApp,
  StatusBarApp,
  Viewer3DApp,
} from "../apps/core/index.ts";
import { ImageViewerApp } from "../apps/imageViewer/index.ts";
import type { Message } from "../WebsocketMessages.ts";
import {
  createDocumentStore,
  createLayer1BridgeState,
  createLayer1Sender,
  type DocumentStore,
  type Layer1BridgeState,
  type Layer1Sender,
} from "../workbench/protocol/index.ts";
import {
  createWorkbenchStore,
  type WorkbenchStore,
} from "../workbench/index.ts";
import {
  createViewerMutable,
  createViewerSceneRuntime,
  type ViewerAnimationMutable,
  type ViewerInteractionMutable,
  type ViewerMessageSenderMutable,
  type ViewerMutable,
  type ViewerSceneGraphMutable,
  type ViewerSceneRuntime,
  type ViewerTransportMutable,
  type ViewerTransportRuntimeMutable,
  type ViewerViewportMutable,
} from "./viewerMutable.ts";

/**
 * Context value containing all stores and mutable state
 */
export interface ViewerContextValue {
  // Non-mutable state
  messageSource: "websocket" | "file_playback" | "standalone";

  // SolidJS stores
  sceneTreeStore: SceneTreeStore;
  sceneManager: SceneManager;
  sceneRuntime: ViewerSceneRuntime;
  devSettingsStore: DevSettingsStore;
  toolbarStore: ToolbarStore;
  editorStore: EditorStore;
  preferencesStore: PreferencesStore;
  animationStore: AnimationStore;
  animationEditorStore: AnimationEditorStore;
  timelineStore: TimelineStore;
  workbenchStore: WorkbenchStore;
  documentStore: DocumentStore;
  layer1State: Layer1BridgeState;
  layer1SessionActive: Accessor<boolean>;
  layer1Sender: Layer1Sender;
  layer1GizmoMode: Accessor<"translate" | "rotate" | "scale">;
  setLayer1GizmoMode: Setter<"translate" | "rotate" | "scale">;
  setLayer1Transport: (send: ((message: unknown) => void) | null) => void;

  // Module system
  moduleRegistry: ModuleRegistry;

  // App system
  appRegistry: AppRegistry;

  // Mini-app system
  miniAppRegistry: MiniAppRegistry;

  // Mutable state reference
  mutable: ViewerMutable;

  // Reactive canvas cursor (for SolidJS-compliant DOM updates)
  canvasCursor: Accessor<"auto" | "pointer">;
  setCanvasCursor: Setter<"auto" | "pointer">;

  // Infrastructure signals kept outside composed app state
  websocketConnected: Accessor<boolean>;
  setWebsocketConnected: Setter<boolean>;
  serverUrl: Accessor<string>;
  setServerUrl: Setter<string>;
  showOrbitOriginTool: Accessor<boolean>;
  setShowOrbitOriginTool: Setter<boolean>;
  shareUrl: Accessor<string | null>;
  setShareUrl: Setter<string | null>;
  uploadsInProgress: Accessor<
    Record<
      string,
      {
        notificationId: string;
        uploadedBytes: number;
        totalBytes: number;
        filename: string;
      }
    >
  >;
  setUploadsInProgress: Setter<
    Record<
      string,
      {
        notificationId: string;
        uploadedBytes: number;
        totalBytes: number;
        filename: string;
      }
    >
  >;
  logContentFromUuid: Accessor<Record<string, string[]>>;
  setLogContentFromUuid: Setter<Record<string, string[]>>;
  timelineOverlayController: Accessor<TimelineController | null>;
  setTimelineOverlayControllerSource: (
    source: Accessor<TimelineController | null> | null,
  ) => void;
  timelinePanelOpen: Accessor<boolean>;
  setTimelinePanelOpen: Setter<boolean>;
  sharedStateStore: SharedStateStore;
}

// Create the context with undefined default
const ViewerContext = createContext<ViewerContextValue>();

export function useWorkbenchStore(): WorkbenchStore {
  return useViewer().workbenchStore;
}

export function useDocumentStore(): DocumentStore {
  return useViewer().documentStore;
}

/**
 * Hook to access the viewer context.
 * Throws if used outside of ViewerProvider.
 */
export function useViewer(): ViewerContextValue {
  const ctx = useContext(ViewerContext);
  if (!ctx) {
    throw new Error("useViewer must be used within a ViewerProvider");
  }
  return ctx;
}

// =============================================================================
// Focused Hooks for Specific Concerns
// =============================================================================

/**
 * Get the module registry.
 * Use for registering and accessing modules.
 */
export function useModuleRegistry(): ModuleRegistry {
  const { moduleRegistry } = useViewer();
  return moduleRegistry;
}

/**
 * Get the app registry.
 * Use for registering and accessing apps.
 */
export function useAppRegistry(): AppRegistry {
  const { appRegistry } = useViewer();
  return appRegistry;
}

/**
 * Get the editor store.
 * Use for managing the code editor dialog.
 */
export function useEditorStore(): EditorStore {
  const { editorStore } = useViewer();
  return editorStore;
}

/**
 * Get the preferences store.
 * Use for persisting user UI preferences to localStorage.
 */
export function usePreferencesStore(): PreferencesStore {
  const { preferencesStore } = useViewer();
  return preferencesStore;
}

/**
 * Get the reactive shared state store.
 * Use for shared state authored by Python and synchronized through the viewer.
 */
export function useSharedStateStore(): SharedStateStore {
  const { sharedStateStore } = useViewer();
  return sharedStateStore;
}

/**
 * Get the message sender function.
 * Use in components that only need to send WebSocket messages.
 * This is the most focused hook - just the sendMessage function.
 */
export function useMessageSender(): (message: Message) => void {
  const sender = useViewerMessageSenderMutable();
  return (message) => {
    sender.sendMessage(message);
  };
}

export function useViewerMessageSenderMutable(): ViewerMessageSenderMutable {
  return useViewer().mutable.sender;
}

export function useViewerViewportMutable(): ViewerViewportMutable {
  return useViewer().mutable.viewport;
}

export function useViewerSceneGraphMutable(): ViewerSceneGraphMutable {
  return useViewer().mutable.sceneGraph;
}

export function useViewerInteractionMutable(): ViewerInteractionMutable {
  return useViewer().mutable.interaction;
}

export function useViewerTransportMutable(): ViewerTransportMutable {
  return useViewer().mutable.transport;
}

export function useViewerTransportRuntimeMutable(): ViewerTransportRuntimeMutable {
  return useViewer().mutable.transport;
}

export function useViewerAnimationMutable(): ViewerAnimationMutable {
  return useViewer().mutable.animation;
}

export function useViewerSceneRuntime(): ViewerSceneRuntime {
  return useViewer().sceneRuntime;
}

type ViewerMessageSenderMutableSource = {
  mutable: Pick<ViewerMutable, "sender">;
};

type ViewerRuntimeMutableSource = {
  mutable: Pick<
    ViewerMutable,
    "viewport" | "interaction" | "transport" | "animation"
  >;
};

export function readViewerMessageSenderMutable(
  viewer: ViewerMessageSenderMutableSource,
): ViewerMessageSenderMutable {
  return viewer.mutable.sender;
}

export interface ViewerRuntimeMutable {
  viewport: ViewerViewportMutable;
  interaction: ViewerInteractionMutable;
  transport: ViewerTransportRuntimeMutable;
  animation: ViewerAnimationMutable;
}

export function readViewerRuntimeMutable(
  viewer: ViewerRuntimeMutableSource,
): ViewerRuntimeMutable {
  const { mutable } = viewer;
  return {
    viewport: mutable.viewport,
    interaction: mutable.interaction,
    transport: mutable.transport,
    animation: mutable.animation,
  };
}

/**
 * Props for ViewerProvider
 */
export type ViewerProviderProps = ParentProps<{
  initialServer?: string;
  messageSource?: "websocket" | "file_playback" | "standalone";
}>;

/**
 * Provider component that creates and provides all stores
 */
export function ViewerProvider(props: ViewerProviderProps) {
  const server = props.initialServer ?? "ws://localhost:8080";
  const mutable = createViewerMutable();

  // Create all stores
  const sceneManager = createSceneManager();
  const sceneRuntime = createViewerSceneRuntime(sceneManager);
  // The default scene's store is the primary scene tree store.
  const defaultScene = sceneManager.getScene("");
  if (!defaultScene) {
    throw new Error("Scene manager must expose a default scene");
  }
  const sceneTreeStore = sceneRuntime.sceneTreeStore;
  // Wire the default scene's nodeRefFromName to mutable.
  mutable.sceneGraph.nodeRefFromName = defaultScene.nodeRefFromName;
  const devSettingsStore = createDevSettingsStore();
  const toolbarStore = createToolbarStore();
  const editorStore = createEditorStore();
  const preferencesStore = createPreferencesStore();
  const animationStore = createAnimationStore();
  const animationEditorStore = createAnimationEditorStore();
  const timelineStore = createTimelineStore();
  const sharedStateStore = createSharedStateStore();
  mutable.transport.sharedStates = sharedStateStore
    .state as typeof mutable.transport.sharedStates;

  // Create module registry
  const moduleRegistry = createModuleRegistry((message) => {
    mutable.sender.sendMessage(message as Message);
  });

  // Create app registry
  const appRegistry = createAppRegistry(
    (message) => {
      mutable.sender.sendMessage(message as Message);
    },
    moduleRegistry,
    {
      getSceneRuntime: () => sceneRuntime,
    },
  );

  // Register core apps
  // These are registered in dependency order (Viewer3D first, then ControlPanel which depends on it)
  appRegistry.register(Viewer3DApp);
  appRegistry.register(ControlPanelApp);
  appRegistry.register(StatusBarApp);

  // Register feature apps
  appRegistry.register(ImageViewerApp);

  // Create mini-app registry
  const miniAppRegistry = createMiniAppRegistry();

  // Create reactive canvas cursor signal
  const [canvasCursor, setCanvasCursor] = createSignal<"auto" | "pointer">(
    "auto",
  );

  // Infrastructure signals that are not part of the composed app model.
  const [websocketConnected, setWebsocketConnected] = createSignal(false);
  const [serverUrl, setServerUrl] = createSignal(server);
  const [showOrbitOriginTool, setShowOrbitOriginTool] = createSignal(false);
  const [shareUrl, setShareUrl] = createSignal<string | null>(null);
  const [uploadsInProgress, setUploadsInProgress] = createSignal<
    Record<
      string,
      {
        notificationId: string;
        uploadedBytes: number;
        totalBytes: number;
        filename: string;
      }
    >
  >({});
  const [logContentFromUuid, setLogContentFromUuid] = createSignal<
    Record<string, string[]>
  >({});
  const [
    timelineOverlayControllerSource,
    setTimelineOverlayControllerSourceRaw,
  ] = createSignal<
    Accessor<TimelineController | null> | null
  >(null);
  const timelineOverlayController = createTimelineControllerBridge(() => {
    const source = timelineOverlayControllerSource();
    return source ? source() : null;
  });
  const setTimelineOverlayControllerSource = (
    source: Accessor<TimelineController | null> | null,
  ) => {
    setTimelineOverlayControllerSourceRaw(() => source);
  };
  const [timelinePanelOpen, setTimelinePanelOpen] = createSignal(true);
  const [layer1GizmoMode, setLayer1GizmoMode] = createSignal<
    "translate" | "rotate" | "scale"
  >("translate");
  const workbenchStore = createWorkbenchStore();
  const documentStore = createDocumentStore();
  const layer1State = createLayer1BridgeState();
  let sendLayer1Message: ((message: unknown) => void) | null = null;
  const layer1Sender = createLayer1Sender((message) =>
    sendLayer1Message?.(message)
  );
  workbenchStore.setAreaCollapsed("Panel", true);
  if (props.messageSource === "file_playback") {
    workbenchStore.setTitleBar({
      visible: true,
      appIcon: "",
      title: "",
      commandCenter: false,
      layoutControls: false,
      menus: [],
    });
  }

  const value: ViewerContextValue = {
    messageSource: props.messageSource ?? "websocket",
    sceneTreeStore,
    sceneManager,
    sceneRuntime,
    devSettingsStore,
    toolbarStore,
    editorStore,
    preferencesStore,
    animationStore,
    animationEditorStore,
    timelineStore,
    workbenchStore,
    documentStore,
    layer1State,
    layer1SessionActive: layer1State.hasLayer1Session,
    layer1Sender,
    layer1GizmoMode,
    setLayer1GizmoMode,
    setLayer1Transport: (send) => {
      sendLayer1Message = send;
    },
    moduleRegistry,
    appRegistry,
    miniAppRegistry,
    mutable,
    canvasCursor,
    setCanvasCursor,
    websocketConnected,
    setWebsocketConnected,
    serverUrl,
    setServerUrl,
    showOrbitOriginTool,
    setShowOrbitOriginTool,
    shareUrl,
    setShareUrl,
    uploadsInProgress,
    setUploadsInProgress,
    logContentFromUuid,
    setLogContentFromUuid,
    timelineOverlayController,
    setTimelineOverlayControllerSource,
    timelinePanelOpen,
    setTimelinePanelOpen,
    sharedStateStore,
  };

  return createComponent(ViewerContext.Provider, {
    value,
    get children() {
      return props.children;
    },
  });
}

export { ViewerContext };
export type {
  ViewerAnimationMutable,
  ViewerInteractionMutable,
  ViewerMessageSenderMutable,
  ViewerMutable,
  ViewerSceneGraphMutable,
  ViewerSceneRuntime,
  ViewerTransportMutable,
  ViewerTransportRuntimeMutable,
  ViewerViewportMutable,
} from "./viewerMutable.ts";
