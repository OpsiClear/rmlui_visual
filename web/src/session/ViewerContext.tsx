/**
 * ViewerContext - Main SolidJS context for the native Layer 1 web viewer.
 */

import {
  type Accessor,
  createComponent,
  createContext,
  createEffect,
  createMemo,
  createSignal,
  onCleanup,
  type ParentProps,
  type Setter,
  useContext,
} from "solid-js";

import {
  createDevSettingsStore,
  type DevSettingsStore,
} from "./stores/devSettingsStore.ts";
import {
  createPreferencesStore,
  type PreferencesStore,
} from "./stores/preferencesStore.ts";
import type { TimelineController } from "./timelineTypes.ts";
import { createTimelineControllerBridge } from "./timelineControllerBridge.ts";
import {
  type BlobCache,
  createBlobCache,
  createDocumentStore,
  createLayer1BridgeState,
  createLayer1Sender,
  type DocumentStore,
  type Layer1BridgeState,
  type Layer1Sender,
} from "../protocol/index.ts";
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

export type Layer1GizmoMode = "select" | "translate" | "rotate" | "scale";

export interface ViewerContextValue {
  messageSource: "websocket" | "standalone";
  devSettingsStore: DevSettingsStore;
  preferencesStore: PreferencesStore;
  workbenchStore: WorkbenchStore;
  documentStore: DocumentStore;
  layer1State: Layer1BridgeState;
  layer1SessionActive: Accessor<boolean>;
  layer1Sender: Layer1Sender;
  layer1GizmoMode: Accessor<Layer1GizmoMode>;
  setLayer1GizmoMode: Setter<Layer1GizmoMode>;
  boxSelectArmed: Accessor<boolean>;
  setBoxSelectArmed: Setter<boolean>;
  setLayer1Transport: (send: ((message: unknown) => boolean) | null) => void;
  mutable: ViewerMutable;
  canvasCursor: Accessor<"auto" | "pointer">;
  setCanvasCursor: Setter<"auto" | "pointer">;
  websocketConnected: Accessor<boolean>;
  setWebsocketConnected: Setter<boolean>;
  serverUrl: Accessor<string>;
  setServerUrl: Setter<string>;
  blobCache: Accessor<BlobCache | null>;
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

  const [canvasCursor, setCanvasCursor] = createSignal<"auto" | "pointer">(
    "auto",
  );
  const [websocketConnected, setWebsocketConnected] = createSignal(false);
  const [serverUrl, setServerUrl] = createSignal(server);
  const blobCache = createMemo<BlobCache | null>((prev) => {
    prev?.clear();
    const raw = serverUrl();
    if (!raw) return null;
    try {
      const url = new URL(
        raw,
        globalThis.location?.href ?? "http://localhost",
      );
      if (url.protocol === "ws:") url.protocol = "http:";
      else if (url.protocol === "wss:") url.protocol = "https:";
      const token = url.searchParams.get("token") ?? undefined;
      return createBlobCache({ baseUrl: url.origin, token });
    } catch {
      return null;
    }
  });
  onCleanup(() => {
    blobCache()?.clear();
  });
  const [showOrbitOriginTool, setShowOrbitOriginTool] = createSignal(false);
  const [showGrid, setShowGrid] = createSignal(false);
  const [showAxes, setShowAxes] = createSignal(false);
  const [boxSelectArmed, setBoxSelectArmed] = createSignal(false);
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
  const [layer1GizmoMode, setLayer1GizmoMode] = createSignal<Layer1GizmoMode>("select");
  const workbenchStore = createWorkbenchStore({ initialPrimaryViewport: false });
  const documentStore = createDocumentStore();
  const layer1State = createLayer1BridgeState();
  createEffect(() => {
    if (layer1State.hasLayer1Session()) return;
    setLayer1GizmoMode("select");
    setBoxSelectArmed(false);
  });
  let sendLayer1Message: ((message: unknown) => boolean) | null = null;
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
    boxSelectArmed,
    setBoxSelectArmed,
    setLayer1Transport: (send) => {
      sendLayer1Message = send;
    },
    mutable,
    canvasCursor,
    setCanvasCursor,
    websocketConnected,
    setWebsocketConnected,
    serverUrl,
    setServerUrl,
    blobCache,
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
