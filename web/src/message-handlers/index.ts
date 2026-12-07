/**
 * Message Handler Module
 *
 * Provides a pluggable message handling architecture for the viser client.
 * Follows the Strategy pattern for extensible message processing.
 *
 * @example
 * ```typescript
 * import {
 *   createMessageHandlerRegistry,
 *   createHandlerContext,
 *   registerAllHandlers,
 * } from "./message-handlers";
 *
 * // Create registry
 * const registry = createMessageHandlerRegistry();
 *
 * // Register all built-in handlers
 * registerAllHandlers(registry);
 *
 * // Initialize with context
 * const context = createHandlerContext(viewer, addSceneNodeMakeParents);
 * registry.initialize(context);
 *
 * // Use in message processing
 * const handler = registry.getHandler(message.type);
 * if (handler) {
 *   handler.handle(message, context);
 * }
 * ```
 */

// Types
export type {
  MessageCategory,
  MessageHandler,
  MessageHandlerContext,
  MessageHandlerFactory,
  MessageHandlerMetadata,
  MessageHandlerOrFactory,
  MessageHandlerRegistry,
  MessageHandlerRuntime,
  MessageHandlerViewer,
  MessageHandlerWithMetadata,
  SceneTreeUpdate,
} from "./types.ts";

// Registry
export {
  createHandler,
  createHandlerContext,
  createMessageHandlerRegistry,
} from "./registry.ts";
export { dispatchViewerMessage } from "./dispatch.ts";

// Handlers
export {
  animationHandler,
  appHandler,
  cameraHandler,
  createFileTransferHandler,
  guiHandler,
  moduleHandler,
  proposeSharedState,
  sceneHandler,
  sharedStateHandler,
  systemHandler,
} from "./handlers/index.ts";

// Routing table for fallback/runtime/app migration
export {
  getAppIdFromRoute,
  getRouteTarget,
  isAppRoute,
  MESSAGE_ROUTING_TABLE,
  type RouteTarget,
} from "./routing-table.ts";

// =============================================================================
// Convenience Functions
// =============================================================================

import type { MessageHandlerRegistry } from "./types.ts";
import {
  animationHandler,
  appHandler,
  cameraHandler,
  createFileTransferHandler,
  guiHandler,
  moduleHandler,
  sceneHandler,
  sharedStateHandler,
  systemHandler,
  timelineHandler,
} from "./handlers/index.ts";

/**
 * Register all built-in message handlers with a registry.
 *
 * This is a convenience function that registers all the standard
 * viser message handlers. Custom handlers can be registered
 * separately using registry.register() or registry.registerFactory().
 *
 * @param registry - The message handler registry
 */
export function registerAllHandlers(registry: MessageHandlerRegistry): void {
  // Register static handlers
  registry.register(animationHandler);
  registry.register(cameraHandler);
  registry.register(guiHandler);
  registry.register(sceneHandler);
  registry.register(moduleHandler);
  registry.register(appHandler);
  registry.register(systemHandler);
  registry.register(sharedStateHandler);
  registry.register(timelineHandler);

  // Register factory handlers
  registry.registerFactory(createFileTransferHandler);
}
