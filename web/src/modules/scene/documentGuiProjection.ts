import { GUI_CONTROL_TYPES } from "../../protocol/generated/sceneTypes.ts";
import type {
  DocumentObjectJson,
  DocumentValueJson,
} from "../../protocol/layer1Messages.ts";
import type { PropertyField } from "../../workbench/types.ts";
import {
  parseDocumentColor,
  readRealValue,
  readVec3Value,
  resolveDocumentProperties,
} from "./documentValues.ts";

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

    const props = resolveDocumentProperties(obj, evaluatedValues, streamValues);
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
      resolveDocumentProperties(obj, evaluatedValues, streamValues),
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
