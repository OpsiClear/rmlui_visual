import * as THREE from "three";
import type {
  SetCameraFarMessage,
  SetCameraFovMessage,
  SetCameraLookAtMessage,
  SetCameraNearMessage,
  SetCameraPositionMessage,
  SetCameraUpDirectionMessage,
} from "../WebsocketMessages.ts";
import { computeT_threeworld_world } from "../SolidWorldTransformUtils.ts";
import { LogCategory, logger } from "../utils/logger.ts";
import type { MessageHandlerContext } from "./types.ts";

type LegacyCameraRuntimeOwnerContext = Pick<
  MessageHandlerContext,
  "runtime" | "viewer"
>;

/**
 * Explicit owner for runtime-routed camera viewport mutations.
 *
 * Viewer3DApp owns camera sync state. These methods remain imperative because
 * server camera commands directly drive the live three.js camera/controls.
 */
export function createLegacyCameraRuntimeOwner(
  context: LegacyCameraRuntimeOwnerContext,
) {
  const { runtime, viewer } = context;
  const { viewport } = runtime;

  return {
    setLookAt(message: SetCameraLookAtMessage): void {
      const cameraControls = viewport.cameraControl;
      if (!cameraControls) {
        logger.warn(LogCategory.CAMERA, "Camera controls not initialized");
        return;
      }

      const T_threeworld_world = computeT_threeworld_world(viewer);
      const lookAt = message.look_at;
      const target = new THREE.Vector3(lookAt[0], lookAt[1], lookAt[2]);
      target.applyMatrix4(T_threeworld_world);
      cameraControls.setTarget(target.x, target.y, target.z, false);
    },

    setUpDirection(message: SetCameraUpDirectionMessage): void {
      const camera = viewport.camera;
      const cameraControls = viewport.cameraControl;
      if (!camera || !cameraControls) {
        logger.warn(LogCategory.CAMERA, "Camera or controls not initialized");
        return;
      }

      const T_threeworld_world = computeT_threeworld_world(viewer);
      const up = message.up_direction;
      const updir = new THREE.Vector3(up[0], up[1], up[2])
        .normalize()
        .applyQuaternion(
          new THREE.Quaternion().setFromRotationMatrix(T_threeworld_world),
        );
      camera.up.set(updir.x, updir.y, updir.z);

      const prevPosition = new THREE.Vector3();
      cameraControls.getPosition(prevPosition);
      cameraControls.updateCameraUp();

      // updateCameraUp() may move the camera; keep server-authored position.
      cameraControls.setPosition(
        prevPosition.x,
        prevPosition.y,
        prevPosition.z,
        false,
      );
    },

    setPosition(message: SetCameraPositionMessage): void {
      const cameraControls = viewport.cameraControl;
      if (!cameraControls) {
        logger.warn(LogCategory.CAMERA, "Camera controls not initialized");
        return;
      }

      const position = message.position;
      const positionCmd = new THREE.Vector3(
        position[0],
        position[1],
        position[2],
      );

      const T_threeworld_world = computeT_threeworld_world(viewer);
      positionCmd.applyMatrix4(T_threeworld_world);

      cameraControls.setPosition(positionCmd.x, positionCmd.y, positionCmd.z);
    },

    setFov(message: SetCameraFovMessage): void {
      const camera = viewport.camera;
      if (!camera) {
        logger.warn(LogCategory.CAMERA, "Camera not initialized");
        return;
      }

      const fov = message.fov;
      // tan(fov / 2) = 0.5 * film height / focal length.
      camera.setFocalLength(
        (0.5 * camera.getFilmHeight()) / Math.tan(fov / 2.0),
      );
    },

    setNear(message: SetCameraNearMessage): void {
      const camera = viewport.camera;
      if (!camera) {
        logger.warn(LogCategory.CAMERA, "Camera not initialized");
        return;
      }

      camera.near = message.near;
      camera.updateProjectionMatrix();
    },

    setFar(message: SetCameraFarMessage): void {
      const camera = viewport.camera;
      if (!camera) {
        logger.warn(LogCategory.CAMERA, "Camera not initialized");
        return;
      }

      camera.far = message.far;
      camera.updateProjectionMatrix();
    },
  };
}
