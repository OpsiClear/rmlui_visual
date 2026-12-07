import {
  assertEquals,
  assertNotEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  getAppIdFromRoute,
  getRouteTarget,
  hasExplicitRoute,
  isAppRoute,
  MESSAGE_ROUTING_TABLE,
  shouldAllowLegacyFallback,
} from "./routing-table.ts";

Deno.test("routing table maps known messages to their explicit targets", () => {
  assertEquals(
    MESSAGE_ROUTING_TABLE.GuiUpdateMessage,
    "app:core.control-panel",
  );
  assertEquals(
    MESSAGE_ROUTING_TABLE.ImageViewerShowMessage,
    "app:image_viewer",
  );
  assertEquals(MESSAGE_ROUTING_TABLE.SetCameraPositionMessage, "app:viewer3d");
  assertEquals(MESSAGE_ROUTING_TABLE.SetCameraFovMessage, "app:viewer3d");
  assertEquals(MESSAGE_ROUTING_TABLE.SetCameraZoomMessage, "app:viewer3d");
  assertEquals(MESSAGE_ROUTING_TABLE.ViewportPostFxMessage, "app:viewer3d");
});

Deno.test("routing helpers handle app, runtime, and legacy targets", () => {
  assertEquals(getRouteTarget("GuiUpdateMessage"), "app:core.control-panel");
  assertEquals(getRouteTarget("ShareUrlUpdated"), "runtime");
  assertEquals(getRouteTarget("UnknownMessage"), "legacy");
  assertEquals(hasExplicitRoute("GuiUpdateMessage"), true);
  assertEquals(hasExplicitRoute("ShareUrlUpdated"), true);
  assertEquals(hasExplicitRoute("UnknownMessage"), false);
  assertEquals(isAppRoute("ImageViewerZoomMessage"), true);
  assertEquals(isAppRoute("SetCameraFarMessage"), true);
  assertEquals(isAppRoute("ShareUrlUpdated"), false);
  assertEquals(getAppIdFromRoute("app:image_viewer"), "image_viewer");
  assertEquals(getAppIdFromRoute("runtime"), null);
  assertEquals(getAppIdFromRoute("legacy"), null);
});

Deno.test("routing fallback policy keeps settled app routes authoritative", () => {
  assertEquals(shouldAllowLegacyFallback("SetCameraPositionMessage"), false);
  assertEquals(shouldAllowLegacyFallback("GuiFolderMessage"), false);
  assertEquals(shouldAllowLegacyFallback("ViewportPostFxMessage"), false);
  assertEquals(shouldAllowLegacyFallback("ImageViewerZoomMessage"), false);
  assertEquals(shouldAllowLegacyFallback("ShareUrlUpdated"), false);
});

// --- Coverage tests: all server→client message categories must have explicit routes ---

Deno.test("all GUI creation messages route to app:core.control-panel", () => {
  const guiCreationTypes = [
    "GuiFolderMessage",
    "GuiMarkdownMessage",
    "GuiHtmlMessage",
    "GuiProgressBarMessage",
    "GuiPlotlyMessage",
    "GuiUplotMessage",
    "GuiImageMessage",
    "GuiTabGroupMessage",
    "GuiButtonMessage",
    "GuiUploadButtonMessage",
    "GuiSliderMessage",
    "GuiMultiSliderMessage",
    "GuiNumberMessage",
    "GuiRgbMessage",
    "GuiRgbaMessage",
    "GuiCheckboxMessage",
    "GuiToggleButtonMessage",
    "GuiListMessage",
    "GuiTableMessage",
    "GuiVector2Message",
    "GuiVector3Message",
    "GuiTextMessage",
    "GuiDropdownMessage",
    "GuiButtonGroupMessage",
    "GuiMenuMessage",
    "GuiActivityBarItemMessage",
    "GuiRadioMessage",
    "GuiToolbarContainerMessage",
    "GuiToolbarIconButtonMessage",
    "GuiToolbarSeparatorMessage",
    "GuiToolbarDropdownMessage",
    "GuiDateMessage",
    "GuiTreeMessage",
    "GuiFileBrowserMessage",
    "GuiLabelMessage",
    "GuiLogMessage",
    "GuiSeparatorMessage",
    "GuiStatusMessage",
  ];

  for (const type of guiCreationTypes) {
    assertEquals(
      MESSAGE_ROUTING_TABLE[type],
      "app:core.control-panel",
      `GUI creation message ${type} should route to app:core.control-panel`,
    );
  }
});

Deno.test("toolbar button messages stay on the explicit runtime toolbar path", () => {
  assertEquals(getRouteTarget("GuiToolbarButtonMessage"), "runtime");
  assertEquals(getRouteTarget("GuiRemoveToolbarButtonMessage"), "runtime");
});

Deno.test("all camera messages have explicit routing entries", () => {
  const cameraTypes = [
    "SetCameraLookAtMessage",
    "SetCameraPositionMessage",
    "SetCameraUpDirectionMessage",
    "SetCameraFovMessage",
    "SetCameraZoomMessage",
    "SetCameraNearMessage",
    "SetCameraFarMessage",
    "SetCameraStateMessage",
    "CameraCallbackEnableMessage",
  ];

  for (const type of cameraTypes) {
    assertNotEquals(
      MESSAGE_ROUTING_TABLE[type],
      undefined,
      `Camera message ${type} missing from routing table`,
    );
  }
  assertEquals(getRouteTarget("ViewerCameraMessage"), "legacy");
});

Deno.test("GUI control messages route to control-panel app", () => {
  const guiControlTypes = [
    "GuiUpdateMessage",
    "GuiRemoveMessage",
    "GuiModalMessage",
    "GuiCloseModalMessage",
    "ThemeConfigurationMessage",
    "SetGuiPanelLabelMessage",
    "ResetGuiMessage",
  ];

  for (const type of guiControlTypes) {
    assertEquals(
      getRouteTarget(type),
      "app:core.control-panel",
      `${type} should route to app:core.control-panel`,
    );
  }
});

Deno.test("unknown message types default to legacy", () => {
  assertEquals(getRouteTarget("SomeUnknownFutureMessage"), "legacy");
});

Deno.test("all explicitly runtime-owned inbound messages have routing entries", () => {
  const explicitRuntimeTypes = [
    "GuiToolbarButtonMessage",
    "GuiRemoveToolbarButtonMessage",
    "FileEditorOpenMessage",
    "GuiLogUpdateMessage",
    "GuiLogClearMessage",
    "CreateSceneMessage",
    "RemoveSceneMessage",
    "SetActiveSceneMessage",
    "SceneNodeUpdateMessage",
    "RemoveSceneNodeMessage",
    "SetPositionMessage",
    "SetOrientationMessage",
    "SetPoseMessage",
    "SetSceneNodeVisibilityMessage",
    "SetSceneNodeClickableMessage",
    "SetSceneNodeHoverableMessage",
    "SetBoneOrientationMessage",
    "SetBonePositionMessage",
    "SetBonePosesMessage",
    "InstanceGizmoEnableMessage",
    "InstanceGizmoDisableMessage",
    "SceneNodeGizmoEnableMessage",
    "SceneNodeGizmoDisableMessage",
    "CameraFrustumMessage",
    "BatchedCameraFrustumsMessage",
    "GlbMessage",
    "FrameMessage",
    "BatchedAxesMessage",
    "GridMessage",
    "LabelMessage",
    "Gui3DMessage",
    "PointCloudMessage",
    "DirectionalLightMessage",
    "AmbientLightMessage",
    "HemisphereLightMessage",
    "PointLightMessage",
    "RectAreaLightMessage",
    "SpotLightMessage",
    "MeshMessage",
    "BoxMessage",
    "IcosphereMessage",
    "CylinderMessage",
    "SkinnedMeshMessage",
    "BatchedMeshesMessage",
    "BatchedGlbMessage",
    "TransformControlsMessage",
    "PivotControlsMessage",
    "ImageMessage",
    "LineSegmentsMessage",
    "CatmullRomSplineMessage",
    "CubicBezierSplineMessage",
    "GaussianSplatsMessage",
    "TimelineConfigMessage",
    "TimelinePlaybackStateMessage",
    "TimelineRemoveMessage",
    "AnimationRegistryMessage",
    "AnimationSequenceLibraryMessage",
    "AnimationDocumentMessage",
    "GetRenderRequestMessage",
    "ShareUrlUpdated",
    "NotificationMessage",
    "RemoveNotificationMessage",
    "RunJavascriptMessage",
    "ScenePointerEnableMessage",
    "KeyboardEnableMessage",
    "FileTransferStartDownload",
    "FileTransferPart",
    "FileTransferPartAck",
    "ModuleStateUpdateMessage",
    "ModuleRegisterMessage",
    "ModuleEnableMessage",
    "AppRegisterMessage",
    "AppEnableMessage",
    "AppConfigMessage",
    "SharedStateUpdateMessage",
    "CameraCallbackEnableMessage",
  ] as const;

  for (const type of explicitRuntimeTypes) {
    assertEquals(
      hasExplicitRoute(type),
      true,
      `Explicit runtime message ${type} missing from routing table`,
    );
    assertEquals(
      getRouteTarget(type),
      "runtime",
      `Explicit runtime message ${type} should route to runtime`,
    );
  }
});

Deno.test("shared state routes through an explicit runtime transport bridge", () => {
  assertEquals(hasExplicitRoute("SharedStateUpdateMessage"), true);
  assertEquals(getRouteTarget("SharedStateUpdateMessage"), "runtime");
  assertEquals(isAppRoute("SharedStateUpdateMessage"), false);
});

Deno.test("scene runtime messages remain explicitly runtime-routed through the bounded scene owner", () => {
  const sceneRuntimeTypes = [
    "CreateSceneMessage",
    "RemoveSceneMessage",
    "SetActiveSceneMessage",
    "SceneNodeUpdateMessage",
    "RemoveSceneNodeMessage",
    "SetPositionMessage",
    "SetOrientationMessage",
    "SetPoseMessage",
    "SetSceneNodeVisibilityMessage",
    "SetSceneNodeClickableMessage",
    "SetSceneNodeHoverableMessage",
    "SetBoneOrientationMessage",
    "SetBonePositionMessage",
    "SetBonePosesMessage",
    "InstanceGizmoEnableMessage",
    "InstanceGizmoDisableMessage",
    "SceneNodeGizmoEnableMessage",
    "SceneNodeGizmoDisableMessage",
    "CameraFrustumMessage",
    "BatchedCameraFrustumsMessage",
    "GlbMessage",
    "FrameMessage",
    "BatchedAxesMessage",
    "GridMessage",
    "LabelMessage",
    "Gui3DMessage",
    "PointCloudMessage",
    "DirectionalLightMessage",
    "AmbientLightMessage",
    "HemisphereLightMessage",
    "PointLightMessage",
    "RectAreaLightMessage",
    "SpotLightMessage",
    "MeshMessage",
    "BoxMessage",
    "IcosphereMessage",
    "CylinderMessage",
    "SkinnedMeshMessage",
    "BatchedMeshesMessage",
    "BatchedGlbMessage",
    "TransformControlsMessage",
    "PivotControlsMessage",
    "ImageMessage",
    "LineSegmentsMessage",
    "CatmullRomSplineMessage",
    "CubicBezierSplineMessage",
    "GaussianSplatsMessage",
  ] as const;

  for (const type of sceneRuntimeTypes) {
    assertEquals(hasExplicitRoute(type), true);
    assertEquals(getRouteTarget(type), "runtime");
    assertEquals(isAppRoute(type), false);
  }
});

Deno.test("system interaction/runtime messages remain explicitly runtime-routed through the bounded system owner", () => {
  const systemRuntimeTypes = [
    "ShareUrlUpdated",
    "NotificationMessage",
    "RemoveNotificationMessage",
    "RunJavascriptMessage",
    "GetRenderRequestMessage",
    "ScenePointerEnableMessage",
    "KeyboardEnableMessage",
  ] as const;

  for (const type of systemRuntimeTypes) {
    assertEquals(hasExplicitRoute(type), true);
    assertEquals(getRouteTarget(type), "runtime");
    assertEquals(isAppRoute(type), false);
  }
});
