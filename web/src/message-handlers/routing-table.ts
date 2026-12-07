/**
 * Message routing table for controlled migration from legacy fallback to
 * runtime/app ownership.
 *
 * During migration, each message type is explicitly assigned to either:
 * - "legacy" - unknown/backwards-compatible fallback through handler registry
 * - "runtime" - processed by an explicit viewer-owned runtime handler
 * - "app:{appId}" - processed by the named app's handlers
 *
 * This table is the SINGLE SOURCE OF TRUTH for message routing.
 *
 * Migration workflow:
 * 1. All messages start as "legacy"
 * 2. Move bounded viewer-owned infrastructure to "runtime"
 * 3. Migrate composed-app domains by changing to "app:xxx"
 * 4. Verify the new owner handles the message correctly
 */

export type RouteTarget = "legacy" | "runtime" | `app:${string}`;

// App-routed messages are authoritative by default. Keep this escape hatch so a
// future migration can temporarily opt specific routes back into legacy
// fallback if a staged rollout is truly needed.
const APP_ROUTES_WITH_LEGACY_FALLBACK = new Set<string>();

/**
 * Routing table: message type -> handler system.
 *
 * Messages not in this table fall through to handler-registry fallback for backwards
 * compatibility.
 */
export const MESSAGE_ROUTING_TABLE: Record<string, RouteTarget> = {
  // ===========================================================================
  // CAMERA MESSAGES
  // Handled by Viewer3DApp sync state and applied by CameraControls. Legacy
  // fallback viewport mutations are bounded by cameraRuntimeOwners.ts.
  // ===========================================================================
  SetCameraLookAtMessage: "app:viewer3d",
  SetCameraPositionMessage: "app:viewer3d",
  SetCameraUpDirectionMessage: "app:viewer3d",
  SetCameraFovMessage: "app:viewer3d",
  SetCameraZoomMessage: "app:viewer3d",
  SetCameraNearMessage: "app:viewer3d",
  SetCameraFarMessage: "app:viewer3d",
  CameraCallbackEnableMessage: "runtime",
  SetCameraStateMessage: "app:viewer3d",
  // Outbound client->server message; keep an explicit legacy fallback entry so
  // inbound dispatch does not claim viewer-runtime ownership.
  ViewerCameraMessage: "legacy",

  // ===========================================================================
  // GUI COMPONENT MESSAGES
  // All handled by ControlPanelApp via addGuiComponent.
  // ===========================================================================
  GuiFolderMessage: "app:core.control-panel",
  GuiMarkdownMessage: "app:core.control-panel",
  GuiHtmlMessage: "app:core.control-panel",
  GuiProgressBarMessage: "app:core.control-panel",
  GuiPlotlyMessage: "app:core.control-panel",
  GuiUplotMessage: "app:core.control-panel",
  GuiImageMessage: "app:core.control-panel",
  GuiTabGroupMessage: "app:core.control-panel",
  GuiButtonMessage: "app:core.control-panel",
  GuiUploadButtonMessage: "app:core.control-panel",
  GuiSliderMessage: "app:core.control-panel",
  GuiMultiSliderMessage: "app:core.control-panel",
  GuiNumberMessage: "app:core.control-panel",
  GuiRgbMessage: "app:core.control-panel",
  GuiRgbaMessage: "app:core.control-panel",
  GuiCheckboxMessage: "app:core.control-panel",
  GuiToggleButtonMessage: "app:core.control-panel",
  GuiListMessage: "app:core.control-panel",
  GuiTableMessage: "app:core.control-panel",
  GuiVector2Message: "app:core.control-panel",
  GuiVector3Message: "app:core.control-panel",
  GuiTextMessage: "app:core.control-panel",
  GuiDropdownMessage: "app:core.control-panel",
  GuiButtonGroupMessage: "app:core.control-panel",
  GuiMenuMessage: "app:core.control-panel",
  GuiActivityBarItemMessage: "app:core.control-panel",
  GuiRadioMessage: "app:core.control-panel",
  GuiToolbarContainerMessage: "app:core.control-panel",
  GuiToolbarIconButtonMessage: "app:core.control-panel",
  GuiToolbarSeparatorMessage: "app:core.control-panel",
  GuiToolbarDropdownMessage: "app:core.control-panel",
  GuiDateMessage: "app:core.control-panel",
  GuiTreeMessage: "app:core.control-panel",
  GuiFileBrowserMessage: "app:core.control-panel",
  GuiLabelMessage: "app:core.control-panel",
  GuiLogMessage: "app:core.control-panel",
  GuiSeparatorMessage: "app:core.control-panel",
  GuiToolbarButtonMessage: "runtime",
  GuiStatusMessage: "app:core.control-panel",

  // ===========================================================================
  // GUI CONTROL MESSAGES
  // Handled by ControlPanelApp as the authoritative owner of GUI structure and
  // shell chrome. ThemeConfigurationMessage also seeds server-provided default
  // appearance data, while persisted local appearance overrides live in the
  // ThemeProvider.
  // ===========================================================================
  GuiUpdateMessage: "app:core.control-panel",
  GuiRemoveMessage: "app:core.control-panel",
  // Special: viewer-level auxiliary GUI runtime owned by guiRuntimeOwners.ts,
  // not regular ControlPanelApp component-tree state.
  GuiRemoveToolbarButtonMessage: "runtime",
  GuiModalMessage: "app:core.control-panel",
  GuiCloseModalMessage: "app:core.control-panel",
  ThemeConfigurationMessage: "app:core.control-panel",
  SetGuiPanelLabelMessage: "app:core.control-panel",
  ResetGuiMessage: "app:core.control-panel",
  // Viewer-level auxiliary GUI runtime owned by guiRuntimeOwners.ts.
  FileEditorOpenMessage: "runtime",
  GuiLogUpdateMessage: "runtime",
  GuiLogClearMessage: "runtime",

  // ===========================================================================
  // ENVIRONMENT MESSAGES
  // Handled by Viewer3DApp server state
  // ===========================================================================
  EnvironmentMapMessage: "app:viewer3d",
  EnableLightsMessage: "app:viewer3d",
  SceneFogMessage: "app:viewer3d",
  BackgroundImageMessage: "app:viewer3d",
  ViewportPostFxMessage: "app:viewer3d",

  // ===========================================================================
  // SCENE MESSAGES
  // Intentionally runtime-routed. Scene messages coordinate viewer-level scene
  // infrastructure through the bounded legacy scene runtime owner rather than
  // a composed-app domain.
  // ===========================================================================
  CreateSceneMessage: "runtime",
  RemoveSceneMessage: "runtime",
  SetActiveSceneMessage: "runtime",
  SceneNodeUpdateMessage: "runtime",
  RemoveSceneNodeMessage: "runtime",
  SetPositionMessage: "runtime",
  SetOrientationMessage: "runtime",
  SetPoseMessage: "runtime",
  SetSceneNodeVisibilityMessage: "runtime",
  SetSceneNodeClickableMessage: "runtime",
  SetSceneNodeHoverableMessage: "runtime",
  SetBoneOrientationMessage: "runtime",
  SetBonePositionMessage: "runtime",
  SetBonePosesMessage: "runtime",
  InstanceGizmoEnableMessage: "runtime",
  InstanceGizmoDisableMessage: "runtime",
  SceneNodeGizmoEnableMessage: "runtime",
  SceneNodeGizmoDisableMessage: "runtime",
  CameraFrustumMessage: "runtime",
  BatchedCameraFrustumsMessage: "runtime",
  GlbMessage: "runtime",
  FrameMessage: "runtime",
  BatchedAxesMessage: "runtime",
  GridMessage: "runtime",
  LabelMessage: "runtime",
  Gui3DMessage: "runtime",
  PointCloudMessage: "runtime",
  DirectionalLightMessage: "runtime",
  AmbientLightMessage: "runtime",
  HemisphereLightMessage: "runtime",
  PointLightMessage: "runtime",
  RectAreaLightMessage: "runtime",
  SpotLightMessage: "runtime",
  MeshMessage: "runtime",
  BoxMessage: "runtime",
  IcosphereMessage: "runtime",
  CylinderMessage: "runtime",
  SkinnedMeshMessage: "runtime",
  BatchedMeshesMessage: "runtime",
  BatchedGlbMessage: "runtime",
  TransformControlsMessage: "runtime",
  PivotControlsMessage: "runtime",
  ImageMessage: "runtime",
  LineSegmentsMessage: "runtime",
  CatmullRomSplineMessage: "runtime",
  CubicBezierSplineMessage: "runtime",
  GaussianSplatsMessage: "runtime",

  // ===========================================================================
  // TIMELINE / ANIMATION SNAPSHOT MESSAGES
  // Routed through runtime handlers that mutate active
  // ViewerContext runtime stores rather than deprecated compatibility stores.
  // ===========================================================================
  TimelineConfigMessage: "runtime",
  TimelinePlaybackStateMessage: "runtime",
  TimelineRemoveMessage: "runtime",
  AnimationRegistryMessage: "runtime",
  AnimationSequenceLibraryMessage: "runtime",
  AnimationDocumentMessage: "runtime",

  // ===========================================================================
  // SYSTEM MESSAGES
  // Intentionally runtime-routed. These messages mutate viewer-level runtime
  // infrastructure through the bounded legacy system runtime owner rather than
  // a composed-app domain.
  // ===========================================================================
  ShareUrlUpdated: "runtime",
  NotificationMessage: "runtime",
  RemoveNotificationMessage: "runtime",
  RunJavascriptMessage: "runtime",
  GetRenderRequestMessage: "runtime",
  ScenePointerEnableMessage: "runtime",
  KeyboardEnableMessage: "runtime",

  // ===========================================================================
  // FILE TRANSFER / MODULE / APP MESSAGES
  // ===========================================================================
  FileTransferStartDownload: "runtime",
  FileTransferPart: "runtime",
  FileTransferPartAck: "runtime",
  ModuleStateUpdateMessage: "runtime",
  ModuleRegisterMessage: "runtime",
  ModuleEnableMessage: "runtime",
  AppRegisterMessage: "runtime",
  AppEnableMessage: "runtime",
  AppConfigMessage: "runtime",

  // ===========================================================================
  // SHARED STATE MESSAGES
  // Intentionally runtime-owned for now. Shared state is still viewer-level
  // infrastructure wired through ViewerContext and websocket lifecycle code,
  // not a bounded composed-app domain.
  // ===========================================================================
  SharedStateUpdateMessage: "runtime",

  // ===========================================================================
  // IMAGE VIEWER MESSAGES
  // Handled by ImageViewerApp
  // ===========================================================================
  ImageViewerShowMessage: "app:image_viewer",
  ImageViewerUpdateMessage: "app:image_viewer",
  ImageViewerRemoveMessage: "app:image_viewer",
  ImageViewerSetActiveMessage: "app:image_viewer",
  ImageViewerCompareMessage: "app:image_viewer",
  ImageViewerHistogramMessage: "app:image_viewer",
  ImageViewerConfigMessage: "app:image_viewer",
  ImageViewerZoomMessage: "app:image_viewer",
};

/**
 * Get the routing target for a message type.
 * Returns "legacy" for unknown message types (backwards compatible).
 */
export function getRouteTarget(messageType: string): RouteTarget {
  return MESSAGE_ROUTING_TABLE[messageType] ?? "legacy";
}

/**
 * Check whether a message type has an explicit routing-table entry.
 */
export function hasExplicitRoute(messageType: string): boolean {
  return MESSAGE_ROUTING_TABLE[messageType] !== undefined;
}

/**
 * Check if a message should be handled by apps.
 */
export function isAppRoute(messageType: string): boolean {
  const target = getRouteTarget(messageType);
  return target.startsWith("app:");
}

/**
 * Check whether an app-routed message should still fall through to legacy
 * handlers when the routed owner does not process it.
 */
export function shouldAllowLegacyFallback(messageType: string): boolean {
  if (!isAppRoute(messageType)) return false;
  return APP_ROUTES_WITH_LEGACY_FALLBACK.has(messageType);
}

/**
 * Get the app ID from a routing target.
 * Returns null if the target is not app-owned.
 */
export function getAppIdFromRoute(target: RouteTarget): string | null {
  if (target.startsWith("app:")) {
    return target.slice(4);
  }
  return null;
}
