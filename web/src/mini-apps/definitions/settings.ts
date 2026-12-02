/**
 * Settings mini-app — renders ServerControls in the right panel.
 */

import type { MiniAppDefinition } from "../types.ts";

/**
 * Create the Settings mini-app definition.
 * Takes the content component as a parameter to avoid circular imports
 * (ServerControls lives in solid-control-panel/).
 */
export function createSettingsMiniApp(
  icon: any,
  content: any,
  visible?: () => boolean,
): MiniAppDefinition {
  return {
    id: "core.settings",
    displayName: "Settings",
    icon,
    renderTarget: "right-panel",
    priority: 200,
    source: "client",
    visible,
    content: () => content,
  };
}
