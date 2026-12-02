/**
 * Message Handler Registry
 *
 * Central registry for message handlers. Manages registration,
 * initialization, and lookup of handlers by message type.
 *
 * Follows the Registry pattern for extensible message processing.
 */

import type {
  MessageHandler,
  MessageHandlerContext,
  MessageHandlerFactory,
  MessageHandlerRegistry,
  MessageHandlerViewer,
} from "./types.ts";
import { isComposedAppInstance } from "../apps/types.ts";
import type { ServerStateStore } from "../apps/state-types.ts";
import {
  addGuiComponent,
  type ControlPanelServerState,
  ensureGuiContainer,
  type GuiComponentMessage,
  updateGuiComponentProps,
} from "../apps/core/controlPanelModel.ts";
import {
  readViewerMessageSenderMutable,
  readViewerRuntimeMutable,
} from "../context/ViewerContext.tsx";
import type { ViewerMutable } from "../context/viewerMutable.ts";

type HandlerContextViewerSource =
  & Omit<MessageHandlerViewer, "notifications">
  & {
    mutable: Pick<
      ViewerMutable,
      | "sender"
      | "viewport"
      | "interaction"
      | "transport"
      | "animation"
      | "notifications"
    >;
  };

// Narrow viewer surface used by the control-panel mutation helpers — we
// only need the app registry here, so don't drag the rest of
// `MessageHandlerViewer` (especially the per-viewer notifications slot
// which is injected via a live getter, not a literal property) into the
// signature.
type ControlPanelMutationViewer = Pick<MessageHandlerViewer, "appRegistry">;

function getControlPanelServerStore(
  viewer: ControlPanelMutationViewer,
): ServerStateStore<ControlPanelServerState> | null {
  const controlPanelApp = viewer.appRegistry.getApp("core.control-panel");
  if (
    !controlPanelApp ||
    !isComposedAppInstance(controlPanelApp) ||
    !controlPanelApp.serverState
  ) {
    return null;
  }
  return controlPanelApp.serverState as ServerStateStore<
    ControlPanelServerState
  >;
}

function mutateControlPanelServerState(
  viewer: ControlPanelMutationViewer,
  mutator: (state: ControlPanelServerState) => void,
): void {
  const store = getControlPanelServerStore(viewer);
  store?.mutateLocal(mutator);
}

/**
 * Create a new message handler registry.
 *
 * The registry manages two types of handlers:
 * 1. Static handlers - Ready to use immediately
 * 2. Factory handlers - Need initialization with context
 *
 * @example
 * ```typescript
 * const registry = createMessageHandlerRegistry();
 *
 * // Register static handler
 * registry.register(cameraHandler);
 *
 * // Register factory handler
 * registry.registerFactory((ctx) => createFileTransferHandler(ctx));
 *
 * // Initialize factories when context is ready
 * registry.initialize(context);
 *
 * // Use handlers
 * const handler = registry.getHandler("SetCameraLookAtMessage");
 * handler?.handle(message, context);
 * ```
 */
export function createMessageHandlerRegistry(): MessageHandlerRegistry {
  // Map from message type string to handler
  const handlers = new Map<string, MessageHandler>();

  // Pending factories to be initialized
  const pendingFactories: MessageHandlerFactory[] = [];

  // Track initialization state
  let isInitialized = false;

  return {
    register(handler: MessageHandler): void {
      for (const messageType of handler.handles) {
        if (handlers.has(messageType)) {
          console.warn(
            `[MessageHandlerRegistry] Overwriting handler for message type: ${messageType}`,
          );
        }
        handlers.set(messageType, handler);
      }
    },

    registerFactory(factory: MessageHandlerFactory): void {
      if (isInitialized) {
        console.warn(
          "[MessageHandlerRegistry] Cannot register factory after initialization. " +
            "Consider registering before calling initialize().",
        );
        return;
      }
      pendingFactories.push(factory);
    },

    getHandler(messageType: string): MessageHandler | undefined {
      return handlers.get(messageType);
    },

    hasHandler(messageType: string): boolean {
      return handlers.has(messageType);
    },

    getRegisteredTypes(): string[] {
      return Array.from(handlers.keys());
    },

    initialize(context: MessageHandlerContext): void {
      if (isInitialized) {
        console.warn(
          "[MessageHandlerRegistry] Already initialized. Ignoring duplicate call.",
        );
        return;
      }

      // Initialize all pending factories
      for (const factory of pendingFactories) {
        const handler = factory(context);
        this.register(handler);
      }

      // Clear pending factories
      pendingFactories.length = 0;
      isInitialized = true;
    },
  };
}

/**
 * Create a handler context from a viewer context.
 * This is a helper to construct the context needed by handlers.
 */
export function createHandlerContext(
  viewer: HandlerContextViewerSource,
  addSceneNodeMakeParents: MessageHandlerContext["addSceneNodeMakeParents"],
): MessageHandlerContext {
  const runtime = readViewerRuntimeMutable(viewer);
  const sender = readViewerMessageSenderMutable(viewer);
  const notificationsSlot = viewer.mutable.notifications;
  const handlerViewer: MessageHandlerViewer = {
    animationStore: viewer.animationStore,
    appRegistry: viewer.appRegistry,
    editorStore: viewer.editorStore,
    moduleRegistry: viewer.moduleRegistry,
    sceneManager: viewer.sceneManager,
    sceneTreeStore: viewer.sceneTreeStore,
    sharedStateStore: viewer.sharedStateStore,
    timelineStore: viewer.timelineStore,
    toolbarStore: viewer.toolbarStore,
    setCanvasCursor: viewer.setCanvasCursor,
    setLogContentFromUuid: viewer.setLogContentFromUuid,
    setShareUrl: viewer.setShareUrl,
    setUploadsInProgress: viewer.setUploadsInProgress,
    // Live read so handlers see the per-viewer store as soon as the
    // `NotificationProvider` mounts (and `null` again on unmount).
    get notifications() {
      return notificationsSlot.store;
    },
  };
  return {
    viewer: handlerViewer,
    runtime,
    // Read the sender at call time so reconnect swaps stay live.
    sendMessage: (message) => sender.sendMessage(message),
    sceneTreeActions: viewer.sceneTreeStore.actions,
    controlPanelActions: {
      addGui: (config: GuiComponentMessage) => {
        mutateControlPanelServerState(viewer, (state) => {
          addGuiComponent(state, config);
        });
      },
      ensureGuiContainer: (containerUuid: string) => {
        mutateControlPanelServerState(viewer, (state) => {
          ensureGuiContainer(state, containerUuid);
        });
      },
      updateGuiProps: (uuid: string, updates: Record<string, unknown>) => {
        mutateControlPanelServerState(viewer, (state) => {
          updateGuiComponentProps(state, uuid, updates);
        });
      },
    },
    toolbarActions: viewer.toolbarStore.actions,
    addSceneNodeMakeParents,
  };
}

/**
 * Helper to create a simple message handler with type safety.
 *
 * @example
 * ```typescript
 * const handler = createHandler({
 *   handles: ["MyMessage"],
 *   handle(message, context) {
 *     // Process message
 *   }
 * });
 * ```
 */
export function createHandler(
  config: MessageHandler,
): MessageHandler {
  return config;
}
