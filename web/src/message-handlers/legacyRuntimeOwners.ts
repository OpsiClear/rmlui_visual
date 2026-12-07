import type {
  GetRenderRequestMessage,
  KeyboardEnableMessage,
  NotificationMessage,
  RemoveNotificationMessage,
  SceneNodeMessage,
  ScenePointerEnableMessage,
  SetBoneOrientationMessage,
  SetBonePosesMessage,
  SetBonePositionMessage,
  SkinnedMeshMessage,
} from "../WebsocketMessages.ts";
import { resetScenePointerOverlayState } from "../solid-3d/viewportInteractionUtils.ts";
import type { SceneNodeDomainStatePatch } from "../apps/core/sceneModel.ts";
import type { MessageHandlerContext, SceneTreeUpdate } from "./types.ts";
import {
  createScene,
  getSceneActions,
  getSceneStore,
  removeScene,
  setActiveScene,
} from "./sceneRuntime.ts";

type LegacySceneRuntimeOwnerContext = Pick<
  MessageHandlerContext,
  "addSceneNodeMakeParents" | "runtime" | "viewer"
>;

type LegacySystemRuntimeOwnerContext = Pick<
  MessageHandlerContext,
  "runtime" | "viewer"
>;

type LegacyNotificationColor =
  | "dark"
  | "gray"
  | "red"
  | "pink"
  | "grape"
  | "violet"
  | "indigo"
  | "blue"
  | "cyan"
  | "green"
  | "lime"
  | "yellow"
  | "orange"
  | "teal";

type LegacyNotificationPayload = {
  id: string;
  title: string;
  message: string;
  withCloseButton: boolean;
  loading: boolean;
  autoClose: number | false;
  color: LegacyNotificationColor;
};

export interface LegacyNotificationStore {
  show: (notification: LegacyNotificationPayload) => void;
  update: (notification: LegacyNotificationPayload) => void;
  hide: (id: string) => void;
}

export interface LegacySystemRuntimeOwnerOptions {
  getNotificationStore?: () => LegacyNotificationStore | null | undefined;
}

type SkinnedMeshRuntimeState =
  LegacySceneRuntimeOwnerContext["runtime"]["animation"]["skinnedMeshState"][
    string
  ];

function toFloat32Array(bytes: Uint8Array<ArrayBuffer>): Float32Array {
  return new Float32Array(
    bytes.buffer.slice(
      bytes.byteOffset,
      bytes.byteOffset + bytes.byteLength,
    ),
  );
}

function toUint32Array(bytes: Uint8Array<ArrayBuffer>): Uint32Array {
  return new Uint32Array(
    bytes.buffer.slice(
      bytes.byteOffset,
      bytes.byteOffset + bytes.byteLength,
    ),
  );
}

function createSkinnedMeshState(
  message: SkinnedMeshMessage,
): SkinnedMeshRuntimeState {
  const poses: SkinnedMeshRuntimeState["poses"] = [];
  const boneWxyzs = toFloat32Array(message.props.bone_wxyzs);
  const bonePositions = toFloat32Array(message.props.bone_positions);

  const numBones = boneWxyzs.length / 4;
  for (let i = 0; i < numBones; i++) {
    poses.push({
      wxyz: [
        boneWxyzs[4 * i],
        boneWxyzs[4 * i + 1],
        boneWxyzs[4 * i + 2],
        boneWxyzs[4 * i + 3],
      ],
      position: [
        bonePositions[3 * i],
        bonePositions[3 * i + 1],
        bonePositions[3 * i + 2],
      ],
    });
  }

  return {
    initialized: false,
    dirty: false,
    poses,
  };
}

/**
 * Explicit owner for runtime-routed scene mutations.
 *
 * Scene messages are still routed through the handler registry, but their store,
 * scene-manager, and skinned-mesh runtime writes are centralized here instead
 * of being scattered through handler switch branches.
 */
export function createLegacySceneRuntimeOwner(
  context: LegacySceneRuntimeOwnerContext,
) {
  const { addSceneNodeMakeParents, runtime, viewer } = context;
  const { animation } = runtime;

  return {
    createScene(sceneId: string, label: string): void {
      createScene(viewer, sceneId, label);
    },

    removeScene(sceneId: string): void {
      removeScene(viewer, sceneId);
    },

    setActiveScene(sceneId: string): void {
      setActiveScene(viewer, sceneId);
    },

    updateSceneNodeProps(
      sceneId: string,
      name: string,
      updates: Record<string, unknown>,
    ): void {
      getSceneActions(viewer, sceneId).updateSceneNodeProps(name, updates);
    },

    updateNodeDomainState(
      sceneId: string,
      name: string,
      patch: SceneNodeDomainStatePatch,
    ): void {
      getSceneActions(viewer, sceneId).updateNodeDomainState(name, patch);
    },

    removeSceneNode(sceneId: string, name: string): void {
      const store = getSceneStore(viewer, sceneId);

      if (!(name in store.domainState)) {
        return;
      }

      store.actions.removeSceneNode(name);
      delete animation.skinnedMeshState[name];
    },

    createPoseUpdate(
      sceneId: string,
      name: string,
      domain: SceneTreeUpdate["domain"],
    ): SceneTreeUpdate {
      const store = getSceneStore(viewer, sceneId);
      const currentRuntime = store.runtimeState[name];
      const poseUpdateState =
        currentRuntime?.poseUpdateState !== "waitForMakeObject"
          ? "needsUpdate"
          : currentRuntime?.poseUpdateState || "needsUpdate";

      return {
        targetNode: name,
        sceneId,
        domain,
        runtime: {
          poseUpdateState,
        },
      };
    },

    disableInstanceGizmo(
      sceneId: string,
      name: string,
      gizmoUuid: string,
    ): void {
      const store = getSceneStore(viewer, sceneId);
      const node = store.domainState[name];

      if (node?.instanceGizmo?.gizmoUuid === gizmoUuid) {
        store.actions.updateNodeDomainState(name, {
          instanceGizmo: undefined,
        });
      }
    },

    setBoneOrientation(message: SetBoneOrientationMessage): void {
      const meshState = animation.skinnedMeshState[message.name];
      if (!meshState) return;

      meshState.poses[message.bone_index].wxyz = message.wxyz;
      meshState.dirty = true;
    },

    setBonePosition(message: SetBonePositionMessage): void {
      const meshState = animation.skinnedMeshState[message.name];
      if (!meshState) return;

      meshState.poses[message.bone_index].position = message.position;
      meshState.dirty = true;
    },

    setBonePoses(message: SetBonePosesMessage): void {
      const meshState = animation.skinnedMeshState[message.name];
      if (!meshState) return;

      const boneIndices = toUint32Array(message.bone_indices);
      const wxyzs = toFloat32Array(message.wxyzs);
      const positions = toFloat32Array(message.positions);

      for (let i = 0; i < boneIndices.length; i++) {
        const idx = boneIndices[i];
        meshState.poses[idx].wxyz = [
          wxyzs[i * 4],
          wxyzs[i * 4 + 1],
          wxyzs[i * 4 + 2],
          wxyzs[i * 4 + 3],
        ];
        meshState.poses[idx].position = [
          positions[i * 3],
          positions[i * 3 + 1],
          positions[i * 3 + 2],
        ];
      }
      meshState.dirty = true;
    },

    addSceneNode(message: SceneNodeMessage): void {
      if (message.type === "SkinnedMeshMessage") {
        animation.skinnedMeshState[message.name] = createSkinnedMeshState(
          message,
        );
      }

      addSceneNodeMakeParents(message);
    },
  };
}

/**
 * Execute JavaScript code from a trusted source (the viser Python server).
 *
 * This intentionally evaluates server-provided code for features such as
 * Plotly chart rendering. It must not be used for user-provided input.
 */
function executeServerJavascript(source: string): void {
  const codeWithSourceUrl = source + "\n//# sourceURL=viser-dynamic-script.js";
  const executeCode = Function(codeWithSourceUrl);
  executeCode();
}

/**
 * Explicit owner for runtime-routed system mutations.
 */
export function createLegacySystemRuntimeOwner(
  context: LegacySystemRuntimeOwnerContext,
  options: LegacySystemRuntimeOwnerOptions = {},
) {
  const { runtime, viewer } = context;
  const { interaction, transport, viewport } = runtime;
  const { getNotificationStore } = options;

  return {
    setShareUrl(shareUrl: string | null): void {
      viewer.setShareUrl(shareUrl);
    },

    triggerRenderRequest(message: GetRenderRequestMessage): void {
      transport.getRenderRequest = message;
      transport.getRenderRequestState = "triggered";
    },

    executeJavascript(source: string): void {
      executeServerJavascript(source);
    },

    showOrUpdateNotification(message: NotificationMessage): void {
      const store = getNotificationStore?.();
      if (!store) return;

      const notificationAction = message.mode === "show"
        ? store.show
        : store.update;
      const color = typeof message.props.color === "string"
        ? message.props.color
        : "blue";

      notificationAction({
        id: message.uuid,
        title: message.props.title,
        message: message.props.body,
        withCloseButton: message.props.with_close_button,
        loading: message.props.loading,
        autoClose: message.props.auto_close_seconds === null
          ? false
          : message.props.auto_close_seconds * 1000,
        color,
      });
    },

    removeNotification(message: RemoveNotificationMessage): void {
      const store = getNotificationStore?.();
      if (store) store.hide(message.uuid);
    },

    configureScenePointer(message: ScenePointerEnableMessage): void {
      const prevEnabled = interaction.scenePointerInfo.enabled;
      const newEnabled = message.enable ? message.event_type : false;

      if (prevEnabled && prevEnabled !== newEnabled) {
        resetScenePointerOverlayState(interaction.scenePointerInfo, viewport);
      }

      interaction.scenePointerInfo.enabled = newEnabled;
      interaction.scenePointerInfo.polygonMode = message.polygon_mode;
      interaction.scenePointerInfo.paintBrushSize = message.brush_size;
      interaction.scenePointerInfo.paintBrushColor = message.brush_color;

      viewer.setCanvasCursor(message.enable ? "pointer" : "auto");
    },

    configureKeyboard(message: KeyboardEnableMessage): void {
      interaction.keyboardInfo.enabled = message.enable;
      interaction.keyboardInfo.keyFilter = message.key ?? null;
    },
  };
}
