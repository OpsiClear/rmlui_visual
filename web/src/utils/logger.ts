/**
 * Structured logging service for the viser client.
 *
 * Provides categorized logging with configurable log levels.
 * Can be connected to devSettingsStore for runtime configuration.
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

// =============================================================================
// Log Levels
// =============================================================================

export const LogLevel = {
  DEBUG: 0,
  INFO: 1,
  WARN: 2,
  ERROR: 3,
  NONE: 4,
} as const;

export type LogLevelType = typeof LogLevel[keyof typeof LogLevel];

// =============================================================================
// Logger Configuration
// =============================================================================

interface LoggerConfig {
  /** Minimum log level to output. Default: INFO in production, DEBUG in development */
  level: LogLevelType;
  /** Categories to enable. Empty array means all categories enabled */
  enabledCategories: LogCategoryType[];
  /** Whether to include timestamps in log output */
  includeTimestamps: boolean;
  /** Whether to include category prefix in log output */
  includeCategory: boolean;
}

const defaultConfig: LoggerConfig = {
  level: LogLevel.DEBUG, // Show all logs by default during development
  enabledCategories: [], // Empty = all enabled
  includeTimestamps: false,
  includeCategory: true,
};

// =============================================================================
// Logger Class
// =============================================================================

class Logger {
  private config: LoggerConfig = { ...defaultConfig };

  /**
   * Update logger configuration.
   */
  configure(config: Partial<LoggerConfig>): void {
    this.config = { ...this.config, ...config };
  }

  /**
   * Set the minimum log level.
   */
  setLevel(level: LogLevelType): void {
    this.config.level = level;
  }

  /**
   * Enable specific categories (empty array enables all).
   */
  setEnabledCategories(categories: LogCategoryType[]): void {
    this.config.enabledCategories = categories;
  }

  /**
   * Check if a log should be output based on level and category.
   */
  private shouldLog(level: LogLevelType, category: LogCategoryType): boolean {
    if (level < this.config.level) return false;
    if (this.config.enabledCategories.length === 0) return true;
    return this.config.enabledCategories.includes(category);
  }

  /**
   * Format the log prefix.
   */
  private formatPrefix(category: LogCategoryType): string {
    const parts: string[] = [];

    if (this.config.includeTimestamps) {
      parts.push(`[${new Date().toISOString()}]`);
    }

    if (this.config.includeCategory) {
      parts.push(`[${category}]`);
    }

    return parts.join(" ");
  }

  /**
   * Log a debug message.
   */
  debug(category: LogCategoryType, message: string, ...args: unknown[]): void {
    if (!this.shouldLog(LogLevel.DEBUG, category)) return;
    const prefix = this.formatPrefix(category);
    console.log(prefix, message, ...args);
  }

  /**
   * Log an info message.
   */
  info(category: LogCategoryType, message: string, ...args: unknown[]): void {
    if (!this.shouldLog(LogLevel.INFO, category)) return;
    const prefix = this.formatPrefix(category);
    console.info(prefix, message, ...args);
  }

  /**
   * Log a warning message.
   */
  warn(category: LogCategoryType, message: string, ...args: unknown[]): void {
    if (!this.shouldLog(LogLevel.WARN, category)) return;
    const prefix = this.formatPrefix(category);
    console.warn(prefix, message, ...args);
  }

  /**
   * Log an error message.
   */
  error(category: LogCategoryType, message: string, ...args: unknown[]): void {
    if (!this.shouldLog(LogLevel.ERROR, category)) return;
    const prefix = this.formatPrefix(category);
    console.error(prefix, message, ...args);
  }

  /**
   * Create a scoped logger for a specific category.
   * Useful for modules that log to a single category.
   */
  scoped(category: LogCategoryType): ScopedLogger {
    return new ScopedLogger(this, category);
  }
}

/**
 * Scoped logger bound to a specific category.
 */
class ScopedLogger {
  constructor(
    private parent: Logger,
    private category: LogCategoryType,
  ) {}

  debug(message: string, ...args: unknown[]): void {
    this.parent.debug(this.category, message, ...args);
  }

  info(message: string, ...args: unknown[]): void {
    this.parent.info(this.category, message, ...args);
  }

  warn(message: string, ...args: unknown[]): void {
    this.parent.warn(this.category, message, ...args);
  }

  error(message: string, ...args: unknown[]): void {
    this.parent.error(this.category, message, ...args);
  }
}

// =============================================================================
// Singleton Export
// =============================================================================

/**
 * Global logger instance.
 */
export const logger = new Logger();

/**
 * Create a scoped logger for a specific category.
 * Convenience function that uses the global logger.
 */
export function createScopedLogger(category: LogCategoryType): ScopedLogger {
  return logger.scoped(category);
}
