/**
 * Utility functions for the app system.
 */

import type {
  AppInstance,
  ComposedAppInstance,
  ExecutionContext,
  UIDriver,
} from "./types.ts";
import { isComposedAppInstance } from "./types.ts";
import type { AnyAppInstance } from "./registry.ts";

/**
 * Get the execution context for any app instance.
 */
function getExecutionContext(app: AnyAppInstance): ExecutionContext {
  if (isComposedAppInstance(app)) {
    return app.execution;
  }
  return (app as AppInstance).definition.execution;
}

/**
 * Determine if an app should render based on its execution context.
 *
 * @param app The app instance to check (legacy or composed)
 * @param connected Whether the server is connected
 * @returns Whether the app should render
 */
export function shouldRenderApp(
  app: AnyAppInstance | undefined,
  connected: boolean,
): boolean {
  if (!app || !app.enabled) return false;

  const execution = getExecutionContext(app);

  switch (execution) {
    case "client":
      // Client apps always render
      return true;

    case "server":
      // Server apps only render when connected
      return connected;

    case "hybrid":
      // Hybrid apps always render (graceful degradation)
      return true;
  }
}

/**
 * Get the effective UI driver for an app.
 *
 * If the app doesn't specify a uiDriver, returns the default based on execution context:
 * - client execution -> "client" driver
 * - server execution -> "server" driver
 * - hybrid execution -> "sync" driver
 *
 * @param app The app instance
 * @returns The effective UI driver
 */
export function getEffectiveUIDriver(app: AnyAppInstance): UIDriver {
  // For legacy apps, check uiDriver
  if (!isComposedAppInstance(app)) {
    const legacyApp = app as AppInstance;
    if (legacyApp.definition.uiDriver) return legacyApp.definition.uiDriver;
    return getDefaultUIDriver(legacyApp.definition.execution);
  }

  // For composed apps, derive from composition
  const composed = app as ComposedAppInstance;
  return getDefaultUIDriver(composed.execution);
}

/**
 * Get the default UI driver for an execution context.
 */
function getDefaultUIDriver(execution: ExecutionContext): UIDriver {
  switch (execution) {
    case "client":
      return "client";
    case "server":
      return "server";
    case "hybrid":
      return "sync";
  }
}
