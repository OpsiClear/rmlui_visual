import type {
  DocumentObjectJson,
  DocumentValueJson,
} from "../../protocol/layer1Messages.ts";

export function resolveDocumentProperties(
  obj: DocumentObjectJson,
  evaluatedValues: Record<string, Record<string, DocumentValueJson>>,
  streamValues?: Record<string, Record<string, DocumentValueJson>>,
): Record<string, DocumentValueJson> {
  return {
    ...obj.properties,
    ...(Object.hasOwn(evaluatedValues, obj.id) ? evaluatedValues[obj.id] : undefined),
    ...(streamValues && Object.hasOwn(streamValues, obj.id)
      ? streamValues[obj.id]
      : undefined),
  };
}

export function readRealValue(val: DocumentValueJson | undefined): number | undefined {
  if (typeof val === "number" && Number.isFinite(val)) return val;
  if (
    val && typeof val === "object" && !Array.isArray(val) &&
    val.$type === "int" && Number.isFinite(val.value)
  ) {
    return val.value;
  }
  return undefined;
}

export function readVec3Value(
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
