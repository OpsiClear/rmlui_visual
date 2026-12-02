/**
 * Scene Message Handler
 *
 * Handles all scene node-related messages:
 * - SceneNodeMessage (via isSceneNodeMessage) - creation
 * - SceneNodeUpdateMessage - property updates
 * - RemoveSceneNodeMessage - deletion
 * - SetPositionMessage - position updates (batched)
 * - SetOrientationMessage - orientation updates (batched)
 * - SetSceneNodeVisibilityMessage - visibility updates (batched)
 * - SetSceneNodeClickableMessage - clickability updates (batched)
 * - SetSceneNodeHoverableMessage - hoverability updates (batched)
 * - SetBoneOrientationMessage - skeletal animation
 * - SetBonePositionMessage - skeletal animation
 * - InstanceGizmoEnableMessage - enable per-instance gizmo
 * - InstanceGizmoDisableMessage - disable per-instance gizmo
 */

import type {
  MessageHandler,
  MessageHandlerContext,
  SceneTreeUpdate,
} from "../types.ts";
import type { Message } from "../../WebsocketMessages.ts";
import { isSceneNodeMessage } from "../../WebsocketMessages.ts";
import type {
  InstanceGizmoState,
  SceneNodeGizmo,
} from "../../apps/core/sceneModel.ts";
import { createLegacySceneRuntimeOwner } from "../legacyRuntimeOwners.ts";

/**
 * Message types handled by this handler.
 * Note: SceneNodeMessage types are handled via isSceneNodeMessage check.
 */
const SCENE_MESSAGE_TYPES = [
  // Scene lifecycle messages
  "CreateSceneMessage",
  "RemoveSceneMessage",
  "SetActiveSceneMessage",
  // Scene node update/control messages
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
  // Scene node creation messages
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

/**
 * Scene message handler.
 *
 * Processes scene node messages to update the 3D scene tree.
 * Some messages return SceneTreeUpdate for batched processing.
 */
export const sceneHandler: MessageHandler = {
  handles: SCENE_MESSAGE_TYPES,

  handle(
    message: Message,
    context: MessageHandlerContext,
  ): SceneTreeUpdate | void {
    const sceneOwner = createLegacySceneRuntimeOwner(context);

    switch (message.type) {
      // ----- Scene lifecycle messages -----
      case "CreateSceneMessage": {
        sceneOwner.createScene(message.scene_id, message.label);
        return;
      }

      case "RemoveSceneMessage": {
        sceneOwner.removeScene(message.scene_id);
        return;
      }

      case "SetActiveSceneMessage": {
        sceneOwner.setActiveScene(message.scene_id);
        return;
      }

      // ----- Scene node messages -----
      case "SceneNodeUpdateMessage": {
        sceneOwner.updateSceneNodeProps(
          message.scene_id || "",
          message.name,
          message.updates,
        );
        return;
      }

      case "RemoveSceneNodeMessage": {
        sceneOwner.removeSceneNode(message.scene_id || "", message.name);
        return;
      }

      case "SetPositionMessage": {
        const sid = message.scene_id || "";
        return sceneOwner.createPoseUpdate(sid, message.name, {
          position: message.position,
        });
      }

      case "SetOrientationMessage": {
        const sid = message.scene_id || "";
        return sceneOwner.createPoseUpdate(sid, message.name, {
          wxyz: message.wxyz,
        });
      }

      case "SetPoseMessage": {
        const sid = message.scene_id || "";
        return sceneOwner.createPoseUpdate(sid, message.name, {
          wxyz: message.wxyz,
          position: message.position,
        });
      }

      case "SetSceneNodeVisibilityMessage": {
        return {
          targetNode: message.name,
          sceneId: message.scene_id || "",
          domain: { visibility: message.visible },
        };
      }

      case "SetSceneNodeClickableMessage": {
        return {
          targetNode: message.name,
          sceneId: message.scene_id || "",
          domain: { clickable: message.clickable },
        };
      }

      case "SetSceneNodeHoverableMessage": {
        return {
          targetNode: message.name,
          sceneId: message.scene_id || "",
          domain: { hoverable: message.hoverable },
        };
      }

      case "SetBoneOrientationMessage": {
        sceneOwner.setBoneOrientation(message);
        return;
      }

      case "SetBonePositionMessage": {
        sceneOwner.setBonePosition(message);
        return;
      }

      case "SetBonePosesMessage": {
        sceneOwner.setBonePoses(message);
        return;
      }

      case "InstanceGizmoEnableMessage": {
        const gizmoState: InstanceGizmoState = {
          enabled: true,
          gizmoUuid: message.gizmo_uuid,
          instanceIndex: message.instance_index,
          scale: message.scale,
          depthTest: message.depth_test,
          opacity: message.opacity,
          mode: message.mode,
          space: message.space,
        };

        sceneOwner.updateNodeDomainState(message.scene_id || "", message.name, {
          instanceGizmo: gizmoState,
        });
        return;
      }

      case "InstanceGizmoDisableMessage": {
        sceneOwner.disableInstanceGizmo(
          message.scene_id || "",
          message.name,
          message.gizmo_uuid,
        );
        return;
      }

      case "SceneNodeGizmoEnableMessage": {
        const gizmoState: SceneNodeGizmo = {
          enabled: true,
          mode: message.props.mode,
          space: message.props.space,
          scale: message.props.scale,
          lineWidth: message.props.line_width,
          depthTest: message.props.depth_test,
          opacity: message.props.opacity,
        };

        sceneOwner.updateNodeDomainState(message.scene_id || "", message.name, {
          gizmo: gizmoState,
        });
        return;
      }

      case "SceneNodeGizmoDisableMessage": {
        sceneOwner.updateNodeDomainState(message.scene_id || "", message.name, {
          gizmo: undefined,
        });
        return;
      }

      default: {
        if (isSceneNodeMessage(message)) {
          sceneOwner.addSceneNode(message);
        }
        return;
      }
    }
  },
};

export default sceneHandler;
