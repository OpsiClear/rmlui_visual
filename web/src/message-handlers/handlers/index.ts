/**
 * Message Handlers
 *
 * Re-exports all message handlers for registration with the registry.
 */

// Static handlers
export { animationHandler } from "./animation.ts";
export { cameraHandler } from "./camera.ts";
export { guiHandler } from "./gui.ts";
export { sceneHandler } from "./scene.ts";
export { moduleHandler } from "./module.ts";
export { appHandler } from "./app.ts";
export { systemHandler } from "./system.ts";
export { proposeSharedState, sharedStateHandler } from "./shared-state.ts";
export { timelineHandler } from "./timeline.ts";

// Factory handlers
export { createFileTransferHandler } from "./file-transfer.ts";
