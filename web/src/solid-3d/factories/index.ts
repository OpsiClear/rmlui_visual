/**
 * Scene node factory index.
 *
 * Re-exports all per-type factory functions and provides a dispatch
 * function for scene node message types.
 */
export {
  createBatchedCameraFrustums,
  createCameraFrustum,
} from "./cameraFactories.ts";
export {
  createPivotControls,
  createTransformControls,
} from "./gizmoFactories.ts";
export {
  createBatchedAxes,
  createBatchedGlb,
  createBatchedMeshes,
  createGaussianSplats,
  createSkinnedMesh,
} from "./batchFactories.ts";
export {
  createCatmullRomSpline,
  createCubicBezierSpline,
} from "./curveFactories.ts";
export {
  createFactoryViewerContext,
  type FactoryContext,
  type FactoryViewerContext,
  type ObjectFactoryResult,
  rgbToInt,
  tripletListFromFloat32Buffer,
} from "./factoryUtils.ts";

export {
  createFrame,
  createGrid,
  createGui3D,
  createImage,
  createLabel,
  createLineSegments,
  createPointCloud,
} from "./basicFactories.ts";

export {
  createAmbientLight,
  createDirectionalLight,
  createHemisphereLight,
  createPointLight,
  createRectAreaLight,
  createSpotLight,
} from "./lightFactories.ts";

export {
  createBox,
  createCylinder,
  createIcosphere,
  createMesh,
} from "./geometryFactories.ts";
export { createGlb } from "./glbFactories.ts";

import type { SceneNodeMessage } from "../../WebsocketMessages.ts";
import type { FactoryContext, ObjectFactoryResult } from "./factoryUtils.ts";
import {
  createBatchedAxes,
  createBatchedGlb,
  createBatchedMeshes,
  createGaussianSplats,
  createSkinnedMesh,
} from "./batchFactories.ts";
import {
  createFrame,
  createGrid,
  createGui3D,
  createImage,
  createLabel,
  createLineSegments,
  createPointCloud,
} from "./basicFactories.ts";
import {
  createBatchedCameraFrustums,
  createCameraFrustum,
} from "./cameraFactories.ts";
import {
  createPivotControls,
  createTransformControls,
} from "./gizmoFactories.ts";
import {
  createCatmullRomSpline,
  createCubicBezierSpline,
} from "./curveFactories.ts";
import {
  createAmbientLight,
  createDirectionalLight,
  createHemisphereLight,
  createPointLight,
  createRectAreaLight,
  createSpotLight,
} from "./lightFactories.ts";
import {
  createBox,
  createCylinder,
  createIcosphere,
  createMesh,
} from "./geometryFactories.ts";
import { createGlb } from "./glbFactories.ts";

/**
 * Try to create a factory result from the extracted factory functions.
 * Returns null if the message type is not handled by any extracted factory.
 */
export function tryExtractedFactory(
  message: SceneNodeMessage,
  context?: FactoryContext,
): ObjectFactoryResult | null {
  switch (message.type) {
    // Lights
    case "DirectionalLightMessage":
      return createDirectionalLight(message);
    case "AmbientLightMessage":
      return createAmbientLight(message);
    case "HemisphereLightMessage":
      return createHemisphereLight(message);
    case "PointLightMessage":
      return createPointLight(message);
    case "SpotLightMessage":
      return createSpotLight(message);
    case "RectAreaLightMessage":
      return createRectAreaLight(message);

    // Geometry
    case "CameraFrustumMessage":
      return createCameraFrustum(message);
    case "BatchedCameraFrustumsMessage":
      return context?.viewer
        ? createBatchedCameraFrustums(message, context)
        : null;
    case "TransformControlsMessage":
      return context?.viewer ? createTransformControls(message, context) : null;
    case "PivotControlsMessage":
      return context?.viewer ? createPivotControls(message, context) : null;
    case "FrameMessage":
      return createFrame(message);
    case "GridMessage":
      return createGrid(message);
    case "PointCloudMessage":
      return createPointCloud(message);
    case "LineSegmentsMessage":
      return createLineSegments(message);
    case "ImageMessage":
      return createImage(message);
    case "LabelMessage":
      return createLabel(message);
    case "Gui3DMessage":
      return createGui3D(message);
    case "BoxMessage":
      return createBox(message);
    case "IcosphereMessage":
      return createIcosphere(message);
    case "CylinderMessage":
      return createCylinder(message);
    case "MeshMessage":
      return createMesh(message);
    case "GlbMessage":
      return createGlb(message);
    case "BatchedAxesMessage":
      return createBatchedAxes(message);
    case "SkinnedMeshMessage":
      return createSkinnedMesh(message, context);
    case "BatchedMeshesMessage":
      return createBatchedMeshes(message, context);
    case "BatchedGlbMessage":
      return createBatchedGlb(message, context);
    case "CatmullRomSplineMessage":
      return createCatmullRomSpline(message);
    case "CubicBezierSplineMessage":
      return createCubicBezierSpline(message);
    case "GaussianSplatsMessage":
      return createGaussianSplats(message);

    default:
      {
        const exhaustiveCheck: never = message;
        return exhaustiveCheck;
      }
  }
}
