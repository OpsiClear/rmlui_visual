import * as THREE from "three";

import type { SceneNodeMessage } from "../../WebsocketMessages.ts";

/** State for instance gizmo on batched objects (TransformControls). */
export interface InstanceGizmoState {
  enabled: boolean;
  gizmoUuid: string;
  instanceIndex: number;
  scale: number;
  depthTest: boolean;
  opacity: number;
  mode: "translate" | "rotate" | "scale";
  space: "world" | "local";
}

/** State for unified gizmo on any scene node. */
export interface SceneNodeGizmo {
  enabled: boolean;
  mode: "translate" | "rotate" | "scale";
  space: "world" | "local";
  scale: number;
  lineWidth: number;
  depthTest: boolean;
  opacity: number;
}

/** Canonical server-authored scene node data. */
export interface SceneNodeDomainState {
  message: SceneNodeMessage;
  clickable: boolean;
  hoverable: boolean;
  wxyz?: [number, number, number, number];
  position?: [number, number, number];
  visibility?: boolean;
  overrideVisibility?: boolean;
  instanceGizmo?: InstanceGizmoState;
  gizmo?: SceneNodeGizmo;
}

/** Derived scene tree projection data used by the client tree/view model. */
export interface SceneNodeProjectionState {
  children: string[];
  effectiveVisibility?: boolean;
}

/** Client runtime state for render lifecycle and local UI behavior. */
export interface SceneNodeRuntimeState {
  labelVisible?: boolean;
  poseUpdateState?: "updated" | "needsUpdate" | "waitForMakeObject";
  messageVersion?: number;
  /** Only increments when message TYPE changes; used to trigger object recreation. */
  messageTypeVersion?: number;
}

export interface SceneNodeLayers {
  domain: SceneNodeDomainState;
  projection: SceneNodeProjectionState;
  runtime: SceneNodeRuntimeState;
}

export type SceneNodeDomainStatePatch = Partial<SceneNodeDomainState>;
export type SceneNodeProjectionStatePatch = Partial<SceneNodeProjectionState>;
export type SceneNodeRuntimeStatePatch = Partial<SceneNodeRuntimeState>;

export interface SceneNodeLayeredPatch {
  domain?: SceneNodeDomainStatePatch;
  projection?: SceneNodeProjectionStatePatch;
  runtime?: SceneNodeRuntimeStatePatch;
}

export interface SceneDomainTreeState {
  [name: string]: SceneNodeDomainState | undefined;
}

export interface SceneProjectionTreeState {
  [name: string]: SceneNodeProjectionState | undefined;
}

export interface SceneRuntimeTreeState {
  [name: string]: SceneNodeRuntimeState | undefined;
}

function cloneInstanceGizmoState(
  gizmo: InstanceGizmoState,
): InstanceGizmoState {
  return { ...gizmo };
}

export function cloneSceneNodeDomainState(
  node: Readonly<SceneNodeDomainState>,
): SceneNodeDomainState {
  return {
    ...node,
    wxyz: node.wxyz
      ? [...node.wxyz] as [number, number, number, number]
      : undefined,
    position: node.position
      ? [...node.position] as [number, number, number]
      : undefined,
    instanceGizmo: node.instanceGizmo
      ? cloneInstanceGizmoState(node.instanceGizmo)
      : undefined,
    gizmo: node.gizmo ? { ...node.gizmo } : undefined,
  };
}

export function cloneSceneNodeProjectionState(
  node: Readonly<SceneNodeProjectionState>,
): SceneNodeProjectionState {
  return {
    ...node,
    children: [...node.children],
  };
}

export function cloneSceneNodeRuntimeState(
  node: Readonly<SceneNodeRuntimeState>,
): SceneNodeRuntimeState {
  return { ...node };
}

const rootNodeLayersTemplate: Readonly<SceneNodeLayers> = {
  domain: {
    message: {
      type: "FrameMessage",
      name: "",
      scene_id: "",
      props: {
        show_axes: false,
        axes_length: 0.5,
        axes_radius: 0.0125,
        origin_radius: 0.025,
        origin_color: [236, 236, 0],
      },
    },
    clickable: false,
    hoverable: false,
    visibility: true,
    wxyz: (() => {
      const quat = new THREE.Quaternion().setFromEuler(
        new THREE.Euler(Math.PI / 2, Math.PI, -Math.PI / 2),
      );
      return [quat.w, quat.x, quat.y, quat.z] as [
        number,
        number,
        number,
        number,
      ];
    })(),
  },
  projection: {
    children: ["/WorldAxes"],
    effectiveVisibility: true,
  },
  runtime: {
    messageVersion: 1,
    messageTypeVersion: 1,
  },
};

const worldAxesNodeLayersTemplate: Readonly<SceneNodeLayers> = {
  domain: {
    message: {
      type: "FrameMessage",
      name: "/WorldAxes",
      scene_id: "",
      props: {
        show_axes: true,
        axes_length: 0.5,
        axes_radius: 0.0125,
        origin_radius: 0.025,
        origin_color: [236, 236, 0],
      },
    },
    clickable: false,
    hoverable: false,
    visibility: true,
  },
  projection: {
    children: [],
    effectiveVisibility: true,
  },
  runtime: {
    messageVersion: 1,
    messageTypeVersion: 1,
  },
};

export const rootNodeMessageTemplate: Readonly<SceneNodeMessage> =
  rootNodeLayersTemplate.domain.message;

export const rootNodeDomainTemplate: Readonly<SceneNodeDomainState> =
  rootNodeLayersTemplate.domain;

export const worldAxesNodeDomainTemplate: Readonly<SceneNodeDomainState> =
  worldAxesNodeLayersTemplate.domain;

export function createInitialSceneDomainState(): SceneDomainTreeState {
  return {
    "": cloneSceneNodeDomainState(rootNodeLayersTemplate.domain),
    "/WorldAxes": cloneSceneNodeDomainState(worldAxesNodeLayersTemplate.domain),
  };
}

export function createInitialSceneProjectionState(): SceneProjectionTreeState {
  return {
    "": cloneSceneNodeProjectionState(rootNodeLayersTemplate.projection),
    "/WorldAxes": cloneSceneNodeProjectionState(
      worldAxesNodeLayersTemplate.projection,
    ),
  };
}

export function createInitialSceneRuntimeState(): SceneRuntimeTreeState {
  return {
    "": cloneSceneNodeRuntimeState(rootNodeLayersTemplate.runtime),
    "/WorldAxes": cloneSceneNodeRuntimeState(
      worldAxesNodeLayersTemplate.runtime,
    ),
  };
}

export function createSceneNodeLayers(
  message: SceneNodeMessage,
  existing?: Partial<SceneNodeLayers>,
): SceneNodeLayers {
  const nextVersion = (existing?.runtime?.messageVersion ?? 0) + 1;
  const typeChanged = !existing?.domain ||
    existing.domain.message.type !== message.type;
  const nextTypeVersion = typeChanged
    ? (existing?.runtime?.messageTypeVersion ?? 0) + 1
    : (existing?.runtime?.messageTypeVersion ?? 1);

  return {
    domain: {
      message,
      clickable: existing?.domain?.clickable ?? false,
      hoverable: existing?.domain?.hoverable ?? false,
      wxyz: existing?.domain?.wxyz
        ? [...existing.domain.wxyz] as [number, number, number, number]
        : undefined,
      position: existing?.domain?.position
        ? [...existing.domain.position] as [number, number, number]
        : undefined,
      visibility: existing?.domain?.visibility,
      overrideVisibility: existing?.domain?.overrideVisibility,
      instanceGizmo: existing?.domain?.instanceGizmo
        ? cloneInstanceGizmoState(existing.domain.instanceGizmo)
        : undefined,
      gizmo: existing?.domain?.gizmo ? { ...existing.domain.gizmo } : undefined,
    },
    projection: {
      children: [...(existing?.projection?.children ?? [])],
      effectiveVisibility: existing?.projection?.effectiveVisibility ?? true,
    },
    runtime: {
      labelVisible: existing?.runtime?.labelVisible ?? false,
      poseUpdateState: "waitForMakeObject",
      messageVersion: nextVersion,
      messageTypeVersion: nextTypeVersion,
    },
  };
}

export function mergeSceneNodeMessageProps<TMessage extends SceneNodeMessage>(
  message: TMessage,
  updates: Record<string, unknown>,
): TMessage {
  const nextMessage = {
    ...message,
    props: {
      ...message.props,
      ...updates,
    },
  };

  return nextMessage as TMessage;
}

export function getParentNodeName(name: string): string {
  if (name === "") return "";

  const lastSlash = name.lastIndexOf("/");
  return lastSlash <= 0 ? "" : name.slice(0, lastSlash);
}

export function hasSceneNodeLayeredPatchChanges(
  domainNode: SceneNodeDomainState | undefined,
  projectionNode: SceneNodeProjectionState | undefined,
  runtimeNode: SceneNodeRuntimeState | undefined,
  patch: SceneNodeLayeredPatch,
): boolean {
  if (patch.domain) {
    for (const key in patch.domain) {
      if (
        domainNode?.[key as keyof SceneNodeDomainState] !==
          patch.domain[key as keyof SceneNodeDomainState]
      ) {
        return true;
      }
    }
  }

  if (patch.projection) {
    for (const key in patch.projection) {
      if (
        projectionNode?.[key as keyof SceneNodeProjectionState] !==
          patch.projection[key as keyof SceneNodeProjectionState]
      ) {
        return true;
      }
    }
  }

  if (patch.runtime) {
    for (const key in patch.runtime) {
      if (
        runtimeNode?.[key as keyof SceneNodeRuntimeState] !==
          patch.runtime[key as keyof SceneNodeRuntimeState]
      ) {
        return true;
      }
    }
  }

  return false;
}

export function isSceneLayeredVisibilityPatch(
  patch: SceneNodeLayeredPatch,
): boolean {
  return patch.domain !== undefined &&
    ("visibility" in patch.domain || "overrideVisibility" in patch.domain);
}

function isSameOrAncestorNode(candidate: string, name: string): boolean {
  return candidate === name || candidate === "" ||
    name.startsWith(`${candidate}/`);
}

export function collectSceneVisibilityRoots(
  names: readonly string[],
): string[] {
  const uniqueNames = [...new Set(names)].sort((a, b) => a.length - b.length);
  const roots: string[] = [];

  for (const name of uniqueNames) {
    if (!roots.some((root) => isSameOrAncestorNode(root, name))) {
      roots.push(name);
    }
  }

  return roots;
}

export function applySceneVisibilityToSubtree(
  domainState: SceneDomainTreeState,
  projectionState: SceneProjectionTreeState,
  name: string,
): void {
  const node = projectionState[name];
  if (!node) return;

  const parentName = getParentNodeName(name);
  const parentEffective = name === ""
    ? true
    : projectionState[parentName]?.effectiveVisibility ?? true;

  function updateNodeAndChildren(
    nodeName: string,
    inheritedVisibility: boolean,
  ): void {
    const currentProjection = projectionState[nodeName];
    const currentDomain = domainState[nodeName];
    if (!currentProjection || !currentDomain) return;

    const ownVisibility = currentDomain.overrideVisibility ??
      currentDomain.visibility ?? true;
    const effectiveVisibility = inheritedVisibility && ownVisibility;
    currentProjection.effectiveVisibility = effectiveVisibility;

    for (const childName of currentProjection.children) {
      updateNodeAndChildren(childName, effectiveVisibility);
    }
  }

  updateNodeAndChildren(name, parentEffective);
}
