import { LogCategory, logger } from "../utils/logger.ts";
import type { Message } from "../WebsocketMessages.ts";
import {
  getAppIdFromRoute,
  getRouteTarget,
  isAppRoute,
  shouldAllowLegacyFallback,
} from "./routing-table.ts";
import type {
  MessageHandlerContext,
  MessageHandlerRegistry,
  SceneTreeUpdate,
} from "./types.ts";

interface AppMessageRouter {
  routeMessage(msg: Message, appId?: string): boolean;
}

export interface DispatchViewerMessageOptions {
  message: Message;
  appRegistry: AppMessageRouter;
  registry: Pick<MessageHandlerRegistry, "getHandler">;
  handlerContext: MessageHandlerContext;
  useAppState?: boolean;
}

/**
 * Dispatch one viewer message through app-owned and handler-registry paths.
 *
 * Errors from handler-registry routes are logged and isolated so one bad
 * message does not abort the rest of the current frame's message processing.
 */
export function dispatchViewerMessage(
  options: DispatchViewerMessageOptions,
): SceneTreeUpdate | void {
  const {
    message,
    appRegistry,
    registry,
    handlerContext,
    useAppState = true,
  } = options;

  if (isAppRoute(message.type)) {
    const targetAppId = getAppIdFromRoute(getRouteTarget(message.type));
    const handled = appRegistry.routeMessage(message, targetAppId ?? undefined);
    if (handled && useAppState) {
      return;
    }
    const allowLegacyFallback = !useAppState ||
      shouldAllowLegacyFallback(message.type);
    if (!handled) {
      logger.warn(
        LogCategory.HANDLER,
        allowLegacyFallback
          ? `Message '${message.type}' routed to app but not handled, falling through to legacy`
          : `Message '${message.type}' routed to app but not handled; explicit app owner is authoritative so legacy fallback is skipped`,
      );
      if (!allowLegacyFallback) {
        return;
      }
    }
  }

  const handler = registry.getHandler(message.type);
  if (handler) {
    try {
      return handler.handle(message, handlerContext);
    } catch (error) {
      logger.error(
        LogCategory.HANDLER,
        `Error in handler-registry route for ${message.type}:`,
        error,
      );
      return;
    }
  }

  logger.warn(LogCategory.HANDLER, "Unhandled message type:", message.type);
}
