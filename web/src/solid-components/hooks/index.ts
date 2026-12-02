/**
 * Shared hooks for GUI components.
 *
 * These hooks reduce boilerplate across GUI components by providing
 * common patterns for accessing config, visibility, and values.
 */

export { type GuiConfigAccessors, useGuiConfig } from "./useGuiConfig.ts";
export { useGuiVisibility } from "./useGuiVisibility.ts";
export { useGuiActions } from "./useGuiActions.ts";
export { useGuiContainer } from "./useGuiContainer.ts";
