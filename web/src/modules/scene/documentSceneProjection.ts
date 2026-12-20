import * as THREE from "three";
import {
  GUI_CONTROL_TYPES,
  SPATIAL_SCENE_TYPES,
} from "../../protocol/generated/sceneTypes.ts";
import type {
  DocumentBlobValueJson,
  DocumentObjectJson,
  DocumentValueJson,
} from "../../protocol/layer1Messages.ts";
import {
  parseDocumentColor,
  readRealValue,
  readVec3Value,
  resolveDocumentProperties,
} from "./documentValues.ts";

export interface ProjectedDocumentObject {
  id: string;
  name: string;
  type: string;
  worldMatrix: THREE.Matrix4;
  parentWorldMatrix: THREE.Matrix4 | null;
  color: string;
  opacity: number;
  visible: boolean;
  selected: boolean;
  primary: boolean;
  properties: Record<string, DocumentValueJson>;
}

export interface DocumentTransformValue {
  translation: [number, number, number];
  rotation: [number, number, number];
  scale: [number, number, number];
}

export interface DocumentSceneProjectionInput {
  roots: readonly string[];
  objects: Record<string, DocumentObjectJson>;
  evaluatedValues: Record<string, Record<string, DocumentValueJson>>;
  streamValues?: Record<string, Record<string, DocumentValueJson>>;
  selectedIds: ReadonlySet<string>;
  primaryId: string | null;
}

const NON_SPATIAL_TYPES = new Set([
  "sequence",
  "track",
  "clip",
  "channel",
  "key",
]);

const scratchEuler = new THREE.Euler(0, 0, 0, "ZYX");
const scratchQuat = new THREE.Quaternion();
const scratchPos = new THREE.Vector3();
const scratchScale = new THREE.Vector3();

export function localTransformMatrix(
  value: DocumentValueJson | undefined,
): THREE.Matrix4 {
  if (
    value && typeof value === "object" && !Array.isArray(value) &&
    value.$type === "transform"
  ) {
    const [tx, ty, tz] = value.translation;
    const [rx, ry, rz] = value.rotation;
    const [sx, sy, sz] = value.scale;
    scratchEuler.set(
      THREE.MathUtils.degToRad(rx),
      THREE.MathUtils.degToRad(ry),
      THREE.MathUtils.degToRad(rz),
      "ZYX",
    );
    scratchQuat.setFromEuler(scratchEuler);
    return new THREE.Matrix4().compose(
      scratchPos.set(tx, ty, tz),
      scratchQuat,
      scratchScale.set(sx, sy, sz),
    );
  }
  return new THREE.Matrix4();
}

export function projectDocumentScene(
  input: DocumentSceneProjectionInput,
): ProjectedDocumentObject[] {
  const result: ProjectedDocumentObject[] = [];
  const seen = new Set<string>();

  function resolveProperty(
    obj: DocumentObjectJson,
    property: string,
  ): DocumentValueJson | undefined {
    const streamed = input.streamValues &&
        Object.hasOwn(input.streamValues, obj.id)
      ? input.streamValues[obj.id]
      : undefined;
    if (streamed && Object.hasOwn(streamed, property)) {
      return streamed[property];
    }
    const evaluated = Object.hasOwn(input.evaluatedValues, obj.id)
      ? input.evaluatedValues[obj.id]
      : undefined;
    if (evaluated && Object.hasOwn(evaluated, property)) {
      return evaluated[property];
    }
    return Object.hasOwn(obj.properties, property)
      ? obj.properties[property]
      : undefined;
  }

  function visit(
    id: string,
    parentWorld: THREE.Matrix4 | null,
    parentVisible: boolean,
  ) {
    if (seen.has(id) || !Object.hasOwn(input.objects, id)) return;
    seen.add(id);
    const obj = input.objects[id];
    if (NON_SPATIAL_TYPES.has(obj.type) || GUI_CONTROL_TYPES.has(obj.type)) {
      return;
    }

    const visibleVal = resolveProperty(obj, "visible");
    const visible = parentVisible && visibleVal !== false;
    const local = localTransformMatrix(resolveProperty(obj, "transform"));
    const worldMatrix = parentWorld ? parentWorld.clone().multiply(local) : local;

    if (
      SPATIAL_SCENE_TYPES.has(obj.type) &&
      obj.type !== "group" &&
      obj.type !== "scene_camera"
    ) {
      const nameVal = resolveProperty(obj, "name");
      const { color, opacity } = parseDocumentColor(
        resolveProperty(obj, "color"),
      );
      result.push({
        id: obj.id,
        name: typeof nameVal === "string" && nameVal ? nameVal : obj.id,
        type: obj.type,
        worldMatrix,
        parentWorldMatrix: parentWorld ? parentWorld.clone() : null,
        color,
        opacity,
        visible,
        selected: input.selectedIds.has(obj.id),
        primary: input.primaryId === obj.id,
        properties: resolveDocumentProperties(obj, input.evaluatedValues, input.streamValues),
      });
    }

    for (const childId of obj.children) {
      visit(childId, worldMatrix, visible);
    }
  }

  for (const rootId of input.roots) {
    visit(rootId, null, true);
  }

  return result;
}

export interface ProjectedViewportEnvironment {
  hdri: string;
  background: boolean;
  backgroundColor: string;
  backgroundBlurriness: number;
  backgroundIntensity: number;
  environmentIntensity: number;
  enableDefaultLights: boolean;
  backgroundImage: DocumentBlobValueJson | null;
}

export interface ProjectedViewportFog {
  enabled: boolean;
  color: string;
  near: number;
  far: number;
}

export interface ProjectedViewportPostFx {
  exposure: number;
  bloomIntensity: number;
}

export interface ProjectedViewportCamera {
  id: string;
  position: [number, number, number];
  target: [number, number, number];
  fov: number;
  near: number;
  far: number;
}

export interface ProjectedViewportSettings {
  hasSceneLights: boolean;
  environment: ProjectedViewportEnvironment | null;
  fog: ProjectedViewportFog | null;
  postFx: ProjectedViewportPostFx | null;
  activeCamera: ProjectedViewportCamera | null;
}

function asBlobValue(
  val: DocumentValueJson | undefined,
): DocumentBlobValueJson | null {
  return val && typeof val === "object" && !Array.isArray(val) &&
      val.$type === "blob"
    ? val
    : null;
}

export function projectDocumentViewportSettings(
  input: Pick<
    DocumentSceneProjectionInput,
    "roots" | "objects" | "evaluatedValues" | "streamValues"
  >,
): ProjectedViewportSettings {
  const settings: ProjectedViewportSettings = {
    hasSceneLights: false,
    environment: null,
    fog: null,
    postFx: null,
    activeCamera: null,
  };
  let hasSettingsNode = false;
  let hasCameraNode = false;
  for (const id in input.objects) {
    if (!Object.hasOwn(input.objects, id)) continue;
    const t = input.objects[id].type;
    if (t === "scene_camera") {
      hasSettingsNode = true;
      hasCameraNode = true;
      break;
    }
    if (
      t.startsWith("light_") ||
      t === "scene_environment" ||
      t === "scene_fog" ||
      t === "viewport_post_fx"
    ) {
      hasSettingsNode = true;
    }
  }
  if (!hasSettingsNode) return settings;

  const seen = new Set<string>();
  const parentOf = new Map<string, string>();
  const resolveProperty = (
    obj: DocumentObjectJson,
    property: string,
  ): DocumentValueJson | undefined => {
    const streamed = input.streamValues && Object.hasOwn(input.streamValues, obj.id)
      ? input.streamValues[obj.id]
      : undefined;
    if (streamed && Object.hasOwn(streamed, property)) {
      return streamed[property];
    }
    const evaluated = Object.hasOwn(input.evaluatedValues, obj.id)
      ? input.evaluatedValues[obj.id]
      : undefined;
    if (evaluated && Object.hasOwn(evaluated, property)) {
      return evaluated[property];
    }
    return Object.hasOwn(obj.properties, property) ? obj.properties[property] : undefined;
  };

  let activeCameraNode: { obj: DocumentObjectJson; props: Record<string, DocumentValueJson> } | undefined;

  function visit(
    id: string,
    parentVisible: boolean,
  ) {
    if (seen.has(id) || !Object.hasOwn(input.objects, id)) return;
    seen.add(id);
    const obj = input.objects[id];
    if (NON_SPATIAL_TYPES.has(obj.type) || GUI_CONTROL_TYPES.has(obj.type)) {
      return;
    }

    const isSettingsType =
      obj.type.startsWith("light_") ||
      obj.type === "scene_environment" ||
      obj.type === "scene_fog" ||
      obj.type === "viewport_post_fx" ||
      obj.type === "scene_camera";
    const visibleVal = resolveProperty(obj, "visible");
    const visible = parentVisible && visibleVal !== false;

    if (visible && isSettingsType) {
      const props = resolveDocumentProperties(
        obj,
        input.evaluatedValues,
        input.streamValues,
      );
      if (obj.type.startsWith("light_")) {
        settings.hasSceneLights = true;
      } else if (obj.type === "scene_environment") {
        settings.environment = {
          hdri: typeof props.hdri === "string" ? props.hdri : "",
          background: props.background === true,
          backgroundColor: parseDocumentColor(props.background_color).color,
          backgroundBlurriness: readRealValue(props.background_blurriness) ?? 0,
          backgroundIntensity: readRealValue(props.background_intensity) ?? 1,
          environmentIntensity: readRealValue(props.environment_intensity) ?? 1,
          enableDefaultLights: props.enable_default_lights !== false,
          backgroundImage: asBlobValue(props.background_image),
        };
      } else if (obj.type === "scene_fog") {
        settings.fog = {
          enabled: props.enabled === true,
          color: parseDocumentColor(props.color).color,
          near: readRealValue(props.near) ?? 10,
          far: readRealValue(props.far) ?? 50,
        };
      } else if (obj.type === "viewport_post_fx") {
        settings.postFx = {
          exposure: readRealValue(props.exposure) ?? 1,
          bloomIntensity: readRealValue(props.bloom_intensity) ?? 0,
        };
      } else if (obj.type === "scene_camera" && props.active === true) {
        activeCameraNode = { obj, props };
      }
    }

    for (const childId of obj.children) {
      if (hasCameraNode && !seen.has(childId) && !parentOf.has(childId)) {
        parentOf.set(childId, id);
      }
      visit(childId, visible);
    }
  }

  for (const rootId of input.roots) {
    visit(rootId, true);
  }
  if (activeCameraNode) {
    const chain: DocumentObjectJson[] = [];
    let cur: string | undefined = activeCameraNode.obj.id;
    while (cur !== undefined && Object.hasOwn(input.objects, cur)) {
      chain.push(input.objects[cur]);
      cur = parentOf.get(cur);
    }
    const world = new THREE.Matrix4();
    for (let i = chain.length - 1; i >= 0; i--) {
      world.multiply(localTransformMatrix(resolveProperty(chain[i], "transform")));
    }
    scratchPos.setFromMatrixPosition(world);
    settings.activeCamera = {
      id: activeCameraNode.obj.id,
      position: [scratchPos.x, scratchPos.y, scratchPos.z],
      target: readVec3Value(activeCameraNode.props.target),
      fov: readRealValue(activeCameraNode.props.fov) ?? 50,
      near: readRealValue(activeCameraNode.props.near) ?? 0.1,
      far: readRealValue(activeCameraNode.props.far) ?? 1000,
    };
  }
  return settings;
}

function sameBlobValue(
  a: DocumentBlobValueJson | null,
  b: DocumentBlobValueJson | null,
): boolean {
  if (a === b) return true;
  if (!a || !b) return false;
  return a.hash === b.hash && a.dtype === b.dtype && a.byteSize === b.byteSize &&
    a.mime === b.mime && a.shape.length === b.shape.length &&
    a.shape.every((v, i) => v === b.shape[i]);
}

export function sameProjectedViewportSettings(
  a: ProjectedViewportSettings | null,
  b: ProjectedViewportSettings | null,
): boolean {
  if (a === b) return true;
  if (!a || !b) return false;
  if (a.hasSceneLights !== b.hasSceneLights) return false;
  if (a.environment !== b.environment) {
    if (!a.environment || !b.environment) return false;
    if (
      a.environment.hdri !== b.environment.hdri ||
      a.environment.background !== b.environment.background ||
      a.environment.backgroundColor !== b.environment.backgroundColor ||
      a.environment.backgroundBlurriness !== b.environment.backgroundBlurriness ||
      a.environment.backgroundIntensity !== b.environment.backgroundIntensity ||
      a.environment.environmentIntensity !== b.environment.environmentIntensity ||
      a.environment.enableDefaultLights !== b.environment.enableDefaultLights ||
      !sameBlobValue(a.environment.backgroundImage, b.environment.backgroundImage)
    ) return false;
  }
  if (a.fog !== b.fog) {
    if (!a.fog || !b.fog) return false;
    if (
      a.fog.enabled !== b.fog.enabled ||
      a.fog.color !== b.fog.color ||
      a.fog.near !== b.fog.near ||
      a.fog.far !== b.fog.far
    ) return false;
  }
  if (a.postFx !== b.postFx) {
    if (!a.postFx || !b.postFx) return false;
    if (
      a.postFx.exposure !== b.postFx.exposure ||
      a.postFx.bloomIntensity !== b.postFx.bloomIntensity
    ) return false;
  }
  if (a.activeCamera !== b.activeCamera) {
    if (!a.activeCamera || !b.activeCamera) return false;
    if (
      a.activeCamera.id !== b.activeCamera.id ||
      a.activeCamera.fov !== b.activeCamera.fov ||
      a.activeCamera.near !== b.activeCamera.near ||
      a.activeCamera.far !== b.activeCamera.far ||
      a.activeCamera.position[0] !== b.activeCamera.position[0] ||
      a.activeCamera.position[1] !== b.activeCamera.position[1] ||
      a.activeCamera.position[2] !== b.activeCamera.position[2] ||
      a.activeCamera.target[0] !== b.activeCamera.target[0] ||
      a.activeCamera.target[1] !== b.activeCamera.target[1] ||
      a.activeCamera.target[2] !== b.activeCamera.target[2]
    ) return false;
  }
  return true;
}

const finiteOr = (value: number, fallback: number) =>
  Number.isFinite(value) ? value : fallback;

const clampScale = (value: number) =>
  Math.min(1000, Math.max(0.001, finiteOr(value, 1)));

export function decomposeLocalTransform(
  worldMatrix: THREE.Matrix4,
  parentWorldMatrix: THREE.Matrix4 | null,
): DocumentTransformValue {
  const local =
    parentWorldMatrix && Math.abs(parentWorldMatrix.determinant()) > 1e-12
      ? parentWorldMatrix.clone().invert().multiply(worldMatrix)
      : worldMatrix.clone();
  const pos = new THREE.Vector3();
  const quat = new THREE.Quaternion();
  const scale = new THREE.Vector3();
  local.decompose(pos, quat, scale);
  const euler = new THREE.Euler().setFromQuaternion(quat, "ZYX");
  return {
    translation: [finiteOr(pos.x, 0), finiteOr(pos.y, 0), finiteOr(pos.z, 0)],
    rotation: [
      finiteOr(THREE.MathUtils.radToDeg(euler.x), 0),
      finiteOr(THREE.MathUtils.radToDeg(euler.y), 0),
      finiteOr(THREE.MathUtils.radToDeg(euler.z), 0),
    ],
    scale: [clampScale(scale.x), clampScale(scale.y), clampScale(scale.z)],
  };
}

export function buildLayer1TransformInvoke(params: {
  objectId: string;
  transform: DocumentTransformValue;
  gesture: number;
  evaluatedValues: Record<string, Record<string, DocumentValueJson>>;
  timeFlicks: number;
}): {
  id: "object.set_transform" | "animation.set_transform";
  params: Record<string, unknown>;
} {
  const transformValue = {
    $type: "transform",
    translation: params.transform.translation,
    rotation: params.transform.rotation,
    scale: params.transform.scale,
  };
  const driven =
    Object.hasOwn(params.evaluatedValues, params.objectId) &&
    Object.hasOwn(params.evaluatedValues[params.objectId], "transform");
  if (driven) {
    return {
      id: "animation.set_transform",
      params: {
        object: params.objectId,
        transform: transformValue,
        time: { $type: "time", flicks: params.timeFlicks },
        gesture: { $type: "int", value: params.gesture },
      },
    };
  }
  return {
    id: "object.set_transform",
    params: {
      object: params.objectId,
      transform: transformValue,
      gesture: { $type: "int", value: params.gesture },
    },
  };
}
