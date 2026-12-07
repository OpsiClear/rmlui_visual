import * as THREE from "three";
import type {
  DocumentObjectJson,
  DocumentValueJson,
} from "../workbench/protocol/layer1Messages.ts";

export interface ProjectedDocumentObject {
  id: string;
  name: string;
  type: string;
  worldMatrix: THREE.Matrix4;
  parentWorldMatrix: THREE.Matrix4 | null;
  color: string;
  opacity: number;
  selected: boolean;
  primary: boolean;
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

const RENDERABLE_TYPES = new Set(["cube", "mesh"]);
const DEFAULT_COLOR = "#c7c7c7";

export function parseDocumentColor(
  value: DocumentValueJson | undefined,
): { color: string; opacity: number } {
  const raw = typeof value === "string"
    ? value
    : value && typeof value === "object" && !Array.isArray(value) &&
        value.$type === "color"
    ? value.value
    : undefined;
  if (raw) {
    const match = /^#([0-9a-f]{6})([0-9a-f]{2})?$/i.exec(raw);
    if (match) {
      return {
        color: `#${match[1].toLowerCase()}`,
        opacity: match[2] ? parseInt(match[2], 16) / 255 : 1,
      };
    }
  }
  return { color: DEFAULT_COLOR, opacity: 1 };
}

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
    const euler = new THREE.Euler(
      THREE.MathUtils.degToRad(rx),
      THREE.MathUtils.degToRad(ry),
      THREE.MathUtils.degToRad(rz),
      "ZYX",
    );
    const quat = new THREE.Quaternion().setFromEuler(euler);
    return new THREE.Matrix4().compose(
      new THREE.Vector3(tx, ty, tz),
      quat,
      new THREE.Vector3(sx, sy, sz),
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

  function visit(id: string, parentWorld: THREE.Matrix4 | null) {
    if (seen.has(id) || !Object.hasOwn(input.objects, id)) return;
    seen.add(id);
    const obj = input.objects[id];
    if (NON_SPATIAL_TYPES.has(obj.type)) return;

    const local = localTransformMatrix(resolveProperty(obj, "transform"));
    const worldMatrix = parentWorld ? parentWorld.clone().multiply(local) : local;

    if (RENDERABLE_TYPES.has(obj.type)) {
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
        selected: input.selectedIds.has(obj.id),
        primary: input.primaryId === obj.id,
      });
    }

    for (const childId of obj.children) {
      visit(childId, worldMatrix);
    }
  }

  for (const rootId of input.roots) {
    visit(rootId, null);
  }

  return result;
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
