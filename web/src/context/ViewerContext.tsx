/**
 * ViewerContext - Main SolidJS context for the native Layer 1 web viewer.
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
  createDevSettingsStore,
  createPreferencesStore,
  type DevSettingsStore,
  type PreferencesStore,
} from "../stores/index.ts";
import type { TimelineController } from "../solid-3d/timeline/index.ts";
import { createTimelineControllerBridge } from "../solid-3d/timeline/timelineControllerBridge.ts";
import {
  createMiniAppRegistry,
  type MiniAppRegistry,
} from "../mini-apps/index.ts";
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
  type ViewerInteractionMutable,
  type ViewerMutable,
  type ViewerViewportMutable,
} from "./viewerMutable.ts";

export interface ViewerContextValue {
  messageSource: "websocket" | "standalone";
  devSettingsStore: DevSettingsStore;
  preferencesStore: PreferencesStore;
  workbenchStore: WorkbenchStore;
  documentStore: DocumentStore;
  layer1State: Layer1BridgeState;
  layer1SessionActive: Accessor<boolean>;
  layer1Sender: Layer1Sender;
  layer1GizmoMode: Accessor<"translate" | "rotate" | "scale">;
  setLayer1GizmoMode: Setter<"translate" | "rotate" | "scale">;
  setLayer1Transport: (send: ((message: unknown) => void) | null) => void;
  miniAppRegistry: MiniAppRegistry;
  mutable: ViewerMutable;
  canvasCursor: Accessor<"auto" | "pointer">;
  setCanvasCursor: Setter<"auto" | "pointer">;
  websocketConnected: Accessor<boolean>;
  setWebsocketConnected: Setter<boolean>;
  serverUrl: Accessor<string>;
  setServerUrl: Setter<string>;
  showOrbitOriginTool: Accessor<boolean>;
  setShowOrbitOriginTool: Setter<boolean>;
  showGrid: Accessor<boolean>;
  setShowGrid: Setter<boolean>;
  showAxes: Accessor<boolean>;
  setShowAxes: Setter<boolean>;
  timelineOverlayController: Accessor<TimelineController | null>;
  setTimelineOverlayControllerSource: (
    source: Accessor<TimelineController | null> | null,
  ) => void;
  timelinePanelOpen: Accessor<boolean>;
  setTimelinePanelOpen: Setter<boolean>;
}

const ViewerContext = createContext<ViewerContextValue>();

export function useWorkbenchStore(): WorkbenchStore {
  return useViewer().workbenchStore;
}

export function useDocumentStore(): DocumentStore {
  return useViewer().documentStore;
}

export function useViewer(): ViewerContextValue {
  const ctx = useContext(ViewerContext);
  if (!ctx) {
    throw new Error("useViewer must be used within a ViewerProvider");
  }
  return ctx;
}

export function usePreferencesStore(): PreferencesStore {
  return useViewer().preferencesStore;
}

export function useViewerViewportMutable(): ViewerViewportMutable {
  return useViewer().mutable.viewport;
}

export function useViewerInteractionMutable(): ViewerInteractionMutable {
  return useViewer().mutable.interaction;
}

export type ViewerProviderProps = ParentProps<{
  initialServer?: string;
  messageSource?: "websocket" | "standalone";
}>;

export function ViewerProvider(props: ViewerProviderProps) {
  const server = props.initialServer ?? "ws://localhost:8080";
  const mutable = createViewerMutable();

  const devSettingsStore = createDevSettingsStore();
  const preferencesStore = createPreferencesStore();
  const miniAppRegistry = createMiniAppRegistry();

  const [canvasCursor, setCanvasCursor] = createSignal<"auto" | "pointer">(
    "auto",
  );
  const [websocketConnected, setWebsocketConnected] = createSignal(false);
  const [serverUrl, setServerUrl] = createSignal(server);
  const [showOrbitOriginTool, setShowOrbitOriginTool] = createSignal(false);
  const [showGrid, setShowGrid] = createSignal(true);
  const [showAxes, setShowAxes] = createSignal(true);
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

  const value: ViewerContextValue = {
    messageSource: props.messageSource ?? "websocket",
    devSettingsStore,
    preferencesStore,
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
    showGrid,
    setShowGrid,
    showAxes,
    setShowAxes,
    timelineOverlayController,
    setTimelineOverlayControllerSource,
    timelinePanelOpen,
    setTimelinePanelOpen,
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
  ViewerInteractionMutable,
  ViewerMutable,
  ViewerViewportMutable,
} from "./viewerMutable.ts";
