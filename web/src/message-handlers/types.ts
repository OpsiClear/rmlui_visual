/**
 * Message Handler Types
 *
 * Defines interfaces for the pluggable message handler architecture.
 * Following the Strategy pattern for extensible message processing.
 */

import type { Accessor } from "solid-js";
import type { Message, SceneNodeMessage } from "../WebsocketMessages.ts";
import type {
  SceneNodeDomainStatePatch,
  SceneNodeLayeredPatch,
  SceneNodeProjectionStatePatch,
  SceneNodeRuntimeStatePatch,
} from "../apps/core/sceneModel.ts";
import type { GuiComponentMessage } from "../apps/core/controlPanelModel.ts";
import type {
  ViewerAnimationMutable,
  ViewerContextValue,
  ViewerInteractionMutable,
  ViewerTransportRuntimeMutable,
  ViewerViewportMutable,
} from "../context/ViewerContext.tsx";
import type { ViewerNotificationStoreLike } from "../context/viewerMutable.ts";
import type { SceneTreeActions } from "../stores/sceneTreeStore.ts";
import type { ToolbarActions } from "../stores/toolbarStore.ts";

// =============================================================================
// Scene Tree Update Types
// =============================================================================

/**
 * Represents an update to a scene node that should be batched.
 * Returned by handlers for SetPositionMessage, SetOrientationMessage, etc.
 */
export interface SceneTreeUpdate {
  targetNode: string;
  /** Scene this update targets. Empty string = default scene. */
  sceneId?: string;
  domain?: SceneNodeDomainStatePatch;
  projection?: SceneNodeProjectionStatePatch;
  runtime?: SceneNodeRuntimeStatePatch;
}

export type SceneTreeUpdateBatch = Record<string, SceneNodeLayeredPatch>;

export interface ControlPanelMessageActions {
  addGui: (config: GuiComponentMessage) => void;
  ensureGuiContainer: (containerUuid: string) => void;
  updateGuiProps: (uuid: string, updates: Record<string, unknown>) => void;
}

export interface MessageHandlerRuntime {
  viewport: ViewerViewportMutable;
  interaction: ViewerInteractionMutable;
  transport: ViewerTransportRuntimeMutable;
  animation: ViewerAnimationMutable;
}

export type MessageHandlerViewer =
  & Pick<
    ViewerContextValue,
    | "animationStore"
    | "appRegistry"
    | "editorStore"
    | "moduleRegistry"
    | "sceneManager"
    | "sceneTreeStore"
    | "sharedStateStore"
    | "timelineStore"
    | "toolbarStore"
    | "setCanvasCursor"
    | "setLogContentFromUuid"
    | "setShareUrl"
    | "setUploadsInProgress"
  >
  & {
    /**
     * Per-viewer notification surface, exposed to non-component callers
     * (message handlers). `null` while the `NotificationProvider` is
     * unmounted. Replaces the module-level `getNotificationStore`
     * singleton — see R2-W7.8.
     */
    notifications: ViewerNotificationStoreLike | null;
  };

// =============================================================================
// Handler Context
// =============================================================================

/**
 * Context provided to all message handlers.
 * Contains all the dependencies needed to process messages.
 */
export interface MessageHandlerContext {
  /** Narrow viewer subset for accessing stores and infrastructure signals */
  viewer: MessageHandlerViewer;

  /** Explicit viewer runtime slices used by handler-registry routes */
  runtime: MessageHandlerRuntime;

  /** Narrow transport callback for handlers that need to send messages */
  sendMessage: (message: Message) => void;

  /** Scene tree store actions */
  sceneTreeActions: SceneTreeActions;

  /** Control-panel server-state actions */
  controlPanelActions: ControlPanelMessageActions;

  /** Toolbar store actions */
  toolbarActions: ToolbarActions;

  /** Helper to add scene node with parent creation */
  addSceneNodeMakeParents: (message: SceneNodeMessage) => void;
}

// =============================================================================
// Message Handler Interface
// =============================================================================

/**
 * Interface for message handlers.
 *
 * Each handler is responsible for a specific category of messages
 * (e.g., camera, GUI, scene nodes). This follows the Single Responsibility
 * Principle - one handler per message category.
 *
 * @example
 * ```typescript
 * const cameraHandler: MessageHandler = {
 *   handles: ["SetCameraLookAtMessage", "SetCameraPositionMessage"],
 *   handle(message, context) {
 *     switch (message.type) {
 *       case "SetCameraLookAtMessage":
 *         // Handle camera look-at
 *         break;
 *     }
 *   }
 * };
 * ```
 */
export interface MessageHandler<T extends Message = Message> {
  /**
   * Array of message type strings this handler can process.
   * Used by the registry to route messages to the correct handler.
   */
  readonly handles: readonly string[];

  /**
   * Process a message.
   *
   * @param message - The message to process
   * @param context - Handler context with stores and utilities
   * @returns Optional SceneTreeUpdate for batched scene updates,
   *          or void/undefined for immediate processing
   */
  handle(message: T, context: MessageHandlerContext): SceneTreeUpdate | void;
}

// =============================================================================
// Handler Factory Types
// =============================================================================

/**
 * Factory function type for creating message handlers.
 * Useful for handlers that need initialization or closures.
 */
export type MessageHandlerFactory<T extends Message = Message> = (
  context: MessageHandlerContext,
) => MessageHandler<T>;

/**
 * Union type for handler registration - can be either a handler or factory.
 */
export type MessageHandlerOrFactory<T extends Message = Message> =
  | MessageHandler<T>
  | MessageHandlerFactory<T>;

// =============================================================================
// Registry Types
// =============================================================================

/**
 * Interface for the message handler registry.
 * Manages registration and lookup of message handlers.
 */
export interface MessageHandlerRegistry {
  /**
   * Register a handler for its declared message types.
   * @param handler - The handler to register
   */
  register(handler: MessageHandler): void;

  /**
   * Register a handler factory that will be initialized with context.
   * @param factory - Factory function that creates the handler
   */
  registerFactory(factory: MessageHandlerFactory): void;

  /**
   * Get the handler for a specific message type.
   * @param messageType - The message type string
   * @returns The handler or undefined if not found
   */
  getHandler(messageType: string): MessageHandler | undefined;

  /**
   * Check if a handler exists for a message type.
   * @param messageType - The message type string
   */
  hasHandler(messageType: string): boolean;

  /**
   * Get all registered message types.
   */
  getRegisteredTypes(): string[];

  /**
   * Initialize all factory-based handlers with context.
   * Should be called once when the context is available.
   * @param context - The handler context
   */
  initialize(context: MessageHandlerContext): void;
}

// =============================================================================
// Message Categories (for filtering/grouping)
// =============================================================================

/**
 * Message category for classification.
 * Used to determine processing priority and batching behavior.
 */
export type MessageCategory =
  | "gui" // GUI component messages - process immediately
  | "scene" // Scene node messages - may be batched
  | "camera" // Camera control messages
  | "environment" // Environment/lighting messages
  | "animation" // Bone/skeletal animation messages
  | "interaction" // Pointer/keyboard event config
  | "file-transfer" // File upload/download messages
  | "module" // Module system messages
  | "app" // App system messages
  | "system"; // System messages (render requests, etc.)

/**
 * Metadata about a message handler for introspection.
 */
export interface MessageHandlerMetadata {
  /** Human-readable name for the handler */
  name: string;
  /** Category of messages this handler processes */
  category: MessageCategory;
  /** Description of what this handler does */
  description?: string;
}

/**
 * Extended handler interface with metadata for debugging/introspection.
 */
export interface MessageHandlerWithMetadata<T extends Message = Message>
  extends MessageHandler<T> {
  readonly metadata: MessageHandlerMetadata;
}
