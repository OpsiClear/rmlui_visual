import type {
  AnimationRegistryMessage,
  AnimationSetKeyframeInterpolationMessage,
  AnimationSetKeyframeMessage,
} from "../../WebsocketMessages.ts";

export type TimelineBindingValueType =
  AnimationRegistryMessage["specs"][number]["value_type"];
export type TimelineBindingEditorKind =
  AnimationRegistryMessage["specs"][number]["editor_kind"];
export type TimelineKeyframeValue = AnimationSetKeyframeMessage["value"];
export type TimelineInterpolation =
  AnimationSetKeyframeInterpolationMessage["interpolation"];

export function formatValueNumber(value: number) {
  if (!Number.isFinite(value)) {
    return "";
  }
  if (value === 0) {
    return "0";
  }
  if (Math.abs(value) >= 1_000 || Math.abs(value) < 0.001) {
    return value.toExponential(3).replace(/\.?0+e/, "e");
  }
  return value.toFixed(4).replace(/\.?0+$/, "");
}

export function parseValueNumber(text: string) {
  const parsed = Number.parseFloat(text.trim());
  return Number.isFinite(parsed) ? parsed : null;
}

export function isVec3Value(
  value: TimelineKeyframeValue | null,
): value is [number, number, number] {
  return Array.isArray(value) && value.length === 3;
}

export function isQuatValue(
  value: TimelineKeyframeValue | null,
): value is [number, number, number, number] {
  return Array.isArray(value) && value.length === 4;
}

export function clampColorChannel(value: number) {
  return Math.min(255, Math.max(0, Math.round(value)));
}

export function colorHexFromValue(rgb: [number, number, number]) {
  return `#${
    rgb.map((channel) =>
      clampColorChannel(channel).toString(16).padStart(2, "0")
    ).join("")
  }`;
}

export function parseColorHexValue(
  hex: string,
): [number, number, number] | null {
  const match = /^#?([0-9a-f]{6})$/i.exec(hex.trim());
  if (match === null) {
    return null;
  }
  const digits = match[1];
  return [
    Number.parseInt(digits.slice(0, 2), 16),
    Number.parseInt(digits.slice(2, 4), 16),
    Number.parseInt(digits.slice(4, 6), 16),
  ];
}

export function valueDraftFromKeyframeValue(
  valueType: TimelineBindingValueType | null,
  value: TimelineKeyframeValue | null,
): string[] {
  switch (valueType) {
    case "float":
      return [typeof value === "number" ? formatValueNumber(value) : ""];
    case "bool":
      return [typeof value === "boolean" ? (value ? "true" : "false") : ""];
    case "string":
      return [typeof value === "string" ? value : ""];
    case "vec3":
    case "color":
      return isVec3Value(value)
        ? value.map((item) => formatValueNumber(item))
        : ["", "", ""];
    case "quat":
      return isQuatValue(value)
        ? value.map((item) => formatValueNumber(item))
        : ["", "", "", ""];
    default:
      return [];
  }
}

export function parseDraftKeyframeValue(
  valueType: TimelineBindingValueType,
  draft: readonly string[],
): TimelineKeyframeValue | null {
  if (valueType === "float") {
    return parseValueNumber(draft[0] ?? "");
  }
  if (valueType === "bool") {
    const normalized = (draft[0] ?? "").trim().toLowerCase();
    if (normalized === "true") {
      return true;
    }
    if (normalized === "false") {
      return false;
    }
    return null;
  }
  if (valueType === "string") {
    return draft[0] ?? "";
  }
  if (valueType === "vec3") {
    const x = parseValueNumber(draft[0] ?? "");
    const y = parseValueNumber(draft[1] ?? "");
    const z = parseValueNumber(draft[2] ?? "");
    if (x === null || y === null || z === null) {
      return null;
    }
    return [x, y, z];
  }
  if (valueType === "quat") {
    const w = parseValueNumber(draft[0] ?? "");
    const x = parseValueNumber(draft[1] ?? "");
    const y = parseValueNumber(draft[2] ?? "");
    const z = parseValueNumber(draft[3] ?? "");
    if (w === null || x === null || y === null || z === null) {
      return null;
    }
    return [w, x, y, z];
  }
  const r = parseValueNumber(draft[0] ?? "");
  const g = parseValueNumber(draft[1] ?? "");
  const b = parseValueNumber(draft[2] ?? "");
  if (r === null || g === null || b === null) {
    return null;
  }
  return [
    clampColorChannel(r),
    clampColorChannel(g),
    clampColorChannel(b),
  ];
}

export function valueEditorFieldLabels(
  componentLabels: readonly string[] | null,
) {
  return componentLabels?.slice() ?? [];
}

export function valueEditorInputWidth(
  editorKind: TimelineBindingEditorKind | null,
) {
  switch (editorKind) {
    case "number":
    case "string":
      return "4.8rem";
    case "quat":
      return "2.5rem";
    case "vec3":
    case "color":
      return "2.9rem";
    default:
      return "4rem";
  }
}

export function interpolationOptionsForSpec(
  spec:
    | Pick<
      AnimationRegistryMessage["specs"][number],
      "allowed_interpolations"
    >
    | null,
): TimelineInterpolation[] {
  return spec?.allowed_interpolations.slice() ?? [];
}

export function formatInterpolationLabel(interpolation: TimelineInterpolation) {
  switch (interpolation) {
    case "step":
      return "Step";
    case "linear":
      return "Linear";
    case "slerp":
      return "Slerp";
    case "cubic":
      return "Cubic";
  }
}
