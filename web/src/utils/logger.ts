/**
 * Structured logging service for the workbench client.
 *
 * Provides categorized logging.
 *
 * Usage:
 * ```typescript
 * import { logger, LogCategory } from "./utils/logger.ts";
 *
 * logger.debug(LogCategory.SCENE, "Node created", { name: nodeName });
 * logger.info(LogCategory.WEBSOCKET, "Connected to server");
 * logger.warn(LogCategory.GUI, "Component not found", uuid);
 * logger.error(LogCategory.MESSAGE, "Failed to process", error);
 * ```
 */

// =============================================================================
// Log Categories
// =============================================================================

/**
 * Log categories for filtering and grouping.
 */
export const LogCategory = {
  MESSAGE: "Message",
  SCENE: "Scene",
  GUI: "GUI",
  CAMERA: "Camera",
  WEBSOCKET: "WebSocket",
  THREE: "Three.js",
  THEME: "Theme",
  STORE: "Store",
  HANDLER: "Handler",
  APP: "App",
  GENERAL: "General",
  FILE_TRANSFER: "FileTransfer",
} as const;

export type LogCategoryType = typeof LogCategory[keyof typeof LogCategory];

export const logger = {
  debug(category: LogCategoryType, message: string, ...args: unknown[]): void {
    console.log(`[${category}]`, message, ...args);
  },

  info(category: LogCategoryType, message: string, ...args: unknown[]): void {
    console.info(`[${category}]`, message, ...args);
  },

  warn(category: LogCategoryType, message: string, ...args: unknown[]): void {
    console.warn(`[${category}]`, message, ...args);
  },

  error(category: LogCategoryType, message: string, ...args: unknown[]): void {
    console.error(`[${category}]`, message, ...args);
  },
};
