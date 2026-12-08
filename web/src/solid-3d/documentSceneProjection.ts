import * as THREE from "three";
import {
  GUI_CONTROL_TYPES,
  SPATIAL_SCENE_TYPES,
} from "../workbench/protocol/generated/sceneTypes.ts";
import type {
  DocumentBlobValueJson,
  DocumentObjectJson,
  DocumentValueJson,
} from "../workbench/protocol/layer1Messages.ts";
import type { PropertyField } from "../workbench/types.ts";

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

  function resolveAllProperties(
    obj: DocumentObjectJson,
  ): Record<string, DocumentValueJson> {
    const evaluated = Object.hasOwn(input.evaluatedValues, obj.id)
      ? input.evaluatedValues[obj.id]
      : undefined;
    const streamed = input.streamValues &&
        Object.hasOwn(input.streamValues, obj.id)
      ? input.streamValues[obj.id]
      : undefined;
    return {
      ...obj.properties,
      ...(evaluated ?? {}),
      ...(streamed ?? {}),
    };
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
        properties: resolveAllProperties(obj),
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

function guiResolvedProps(
  obj: DocumentObjectJson,
  evaluatedValues: Record<string, Record<string, DocumentValueJson>>,
  streamValues?: Record<string, Record<string, DocumentValueJson>>,
): Record<string, DocumentValueJson> {
  return {
    ...obj.properties,
    ...(Object.hasOwn(evaluatedValues, obj.id) ? evaluatedValues[obj.id] : {}),
    ...(streamValues && Object.hasOwn(streamValues, obj.id)
      ? streamValues[obj.id]
      : {}),
  };
}

function readRealValue(val: DocumentValueJson | undefined): number | undefined {
  if (typeof val === "number" && Number.isFinite(val)) return val;
  if (
    val && typeof val === "object" && !Array.isArray(val) &&
    val.$type === "int" && Number.isFinite(val.value)
  ) {
    return val.value;
  }
  return undefined;
}

function readVec3Value(
  val: DocumentValueJson | undefined,
): [number, number, number] {
  if (Array.isArray(val) && val.length >= 3) {
    return [Number(val[0]) || 0, Number(val[1]) || 0, Number(val[2]) || 0];
  }
  if (
    val && typeof val === "object" && !Array.isArray(val) &&
    val.$type === "vec3"
  ) {
    return val.value;
  }
  return [0, 0, 0];
}

export function projectDocumentGuiFields(
  objects: Record<string, DocumentObjectJson>,
  evaluatedValues: Record<string, Record<string, DocumentValueJson>> = {},
  streamValues?: Record<string, Record<string, DocumentValueJson>>,
): PropertyField[] {
  const guiObjects = Object.values(objects).filter((obj) =>
    GUI_CONTROL_TYPES.has(obj.type)
  );
  const resolvedMap = new Map<string, Record<string, DocumentValueJson>>();
  for (const obj of guiObjects) {
    resolvedMap.set(
      obj.id,
      guiResolvedProps(obj, evaluatedValues, streamValues),
    );
  }

  const isVisible = (obj: DocumentObjectJson): boolean => {
    const visited = new Set<string>();
    let cur: DocumentObjectJson | undefined = obj;
    while (cur) {
      if (visited.has(cur.id)) break;
      visited.add(cur.id);
      const props = resolvedMap.get(cur.id);
      if (props && props.visible === false) return false;
      cur = cur.parent && Object.hasOwn(objects, cur.parent)
        ? objects[cur.parent]
        : undefined;
    }
    return true;
  };

  const items = guiObjects
    .filter((obj) => obj.type !== "gui_folder" && isVisible(obj))
    .sort((a, b) => {
      const oa = readRealValue(resolvedMap.get(a.id)?.order) ?? 0;
      const ob = readRealValue(resolvedMap.get(b.id)?.order) ?? 0;
      return oa !== ob ? oa - ob : a.id.localeCompare(b.id);
    });

  return items.map((obj): PropertyField => {
    const props = resolvedMap.get(obj.id) ?? obj.properties;
    const label = typeof props.label === "string" && props.label
      ? props.label
      : obj.id;
    const enabled = props.disabled === true ? false : undefined;
    const placeholder = typeof props.hint === "string" && props.hint
      ? props.hint
      : undefined;
    const base = {
      id: obj.id,
      label,
      ...(enabled === undefined ? {} : { enabled }),
      ...(placeholder === undefined ? {} : { placeholder }),
    };

    switch (obj.type) {
      case "gui_checkbox": {
        const checked = props.value === true;
        return {
          ...base,
          kind: "Boolean",
          value: checked,
          draft: String(checked),
        };
      }
      case "gui_button":
        return { ...base, kind: "Boolean", value: false, draft: "false" };
      case "gui_number":
      case "gui_slider": {
        const num = readRealValue(props.value) ?? 0;
        const min = readRealValue(props.min);
        const max = readRealValue(props.max);
        return {
          ...base,
          kind: "Real",
          value: num,
          draft: String(num),
          ...(min === undefined ? {} : { min }),
          ...(max === undefined ? {} : { max }),
        };
      }
      case "gui_vector3": {
        const vec = readVec3Value(props.value);
        const axes = ["X", "Y", "Z"];
        return {
          ...base,
          kind: "Vector",
          value: vec,
          draft: "",
          components: vec.map((n, index) => ({
            suffix: axes[index].toLowerCase(),
            label: axes[index],
            draft: String(n),
          })),
        };
      }
      case "gui_dropdown": {
        const val = typeof props.value === "string" ? props.value : "";
        const rawOptions = typeof props.options === "string"
          ? props.options
          : "";
        const choices = rawOptions
          .split(/\r?\n/)
          .filter((line) => line.length > 0)
          .map((line) => ({ value: line, label: line }));
        return {
          ...base,
          kind: "Choice",
          value: val,
          draft: val,
          choices,
        };
      }
      case "gui_color": {
        const { color } = parseDocumentColor(props.value);
        return { ...base, kind: "Color", value: color, draft: color };
      }
      case "gui_markdown": {
        const text = typeof props.content === "string" ? props.content : "";
        return { ...base, kind: "Text", value: text, draft: text, enabled: false };
      }
      case "gui_text":
      default: {
        const text = typeof props.value === "string" ? props.value : "";
    return { ...base, kind: "Text", value: text, draft: text };
      }
    }
  });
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

export interface ProjectedGuiNode {
  id: string;
  type: string;
  label: string;
  hint: string;
  order: number;
  visible: boolean;
  disabled: boolean;
  properties: Record<string, DocumentValueJson>;
  children: ProjectedGuiNode[];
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
  const seen = new Set<string>();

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

    const props = guiResolvedProps(
      obj,
      input.evaluatedValues,
      input.streamValues,
    );
    const visible = parentVisible && props.visible !== false;
    const local = localTransformMatrix(props.transform);
    const worldMatrix = parentWorld ? parentWorld.clone().multiply(local) : local;

    if (visible) {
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
        const pos = new THREE.Vector3().setFromMatrixPosition(worldMatrix);
        settings.activeCamera = {
          id: obj.id,
          position: [pos.x, pos.y, pos.z],
          target: readVec3Value(props.target),
          fov: readRealValue(props.fov) ?? 50,
          near: readRealValue(props.near) ?? 0.1,
          far: readRealValue(props.far) ?? 1000,
        };
      }
    }

    for (const childId of obj.children) {
      visit(childId, worldMatrix, visible);
    }
  }

  for (const rootId of input.roots) {
    visit(rootId, null, true);
  }
  return settings;
}

export function projectDocumentGuiTree(
  roots: readonly string[],
  objects: Record<string, DocumentObjectJson>,
  evaluatedValues: Record<string, Record<string, DocumentValueJson>> = {},
  streamValues?: Record<string, Record<string, DocumentValueJson>>,
): ProjectedGuiNode[] {
  const seen = new Set<string>();

  function buildNode(id: string): ProjectedGuiNode | null {
    if (seen.has(id) || !Object.hasOwn(objects, id)) return null;
    const obj = objects[id];
    if (!GUI_CONTROL_TYPES.has(obj.type)) return null;
    seen.add(id);

    const props = guiResolvedProps(obj, evaluatedValues, streamValues);
    if (props.visible === false) return null;

    const children: ProjectedGuiNode[] = [];
    for (const childId of obj.children) {
      const child = buildNode(childId);
      if (child) children.push(child);
    }
    children.sort((a, b) =>
      a.order !== b.order ? a.order - b.order : a.id.localeCompare(b.id)
    );

    return {
      id: obj.id,
      type: obj.type,
      label: typeof props.label === "string" && props.label
        ? props.label
        : obj.id,
      hint: typeof props.hint === "string" ? props.hint : "",
      order: readRealValue(props.order) ?? 0,
      visible: true,
      disabled: props.disabled === true,
      properties: props,
      children,
    };
  }

  const rootNodes: ProjectedGuiNode[] = [];
  for (const rootId of roots) {
    const node = buildNode(rootId);
    if (node) rootNodes.push(node);
  }
  rootNodes.sort((a, b) =>
    a.order !== b.order ? a.order - b.order : a.id.localeCompare(b.id)
  );
  return rootNodes;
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
