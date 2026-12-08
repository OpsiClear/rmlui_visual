import type { DocumentValueJson } from "../workbench/protocol/layer1Messages.ts";
import type { RmluiVisualClient } from "./client.ts";
import type { BlobInput, ColorInput, Vec3 } from "./types.ts";

export function toInt(value: number): { $type: "int"; value: number } {
  return { $type: "int", value: Math.trunc(value) };
}

export function toVec3(value: Vec3): {
  $type: "vec3";
  value: [number, number, number];
} {
  return {
    $type: "vec3",
    value: [Number(value[0]), Number(value[1]), Number(value[2])],
  };
}

export function toColor(value: ColorInput): {
  $type: "color";
  value: string;
} {
  if (typeof value === "string") {
    return { $type: "color", value };
  }
  const channels = value.length === 3
    ? [value[0], value[1], value[2], 1]
    : [value[0], value[1], value[2], value[3]];
  const hex = channels
    .map((c) => Math.max(0, Math.min(255, Math.round(c * 255))))
    .map((n) => n.toString(16).padStart(2, "0").toUpperCase())
    .join("");
  return { $type: "color", value: `#${hex}` };
}

export function toTransform(
  position: Vec3 = [0, 0, 0],
  rotation: Vec3 = [0, 0, 0],
  scale: Vec3 = [1, 1, 1],
): {
  $type: "transform";
  translation: [number, number, number];
  rotation: [number, number, number];
  scale: [number, number, number];
} {
  return {
    $type: "transform",
    translation: [Number(position[0]), Number(position[1]), Number(position[2])],
    rotation: [Number(rotation[0]), Number(rotation[1]), Number(rotation[2])],
    scale: [Number(scale[0]), Number(scale[1]), Number(scale[2])],
  };
}

export function decodeDocumentValue(
  val: DocumentValueJson | undefined,
): unknown {
  if (val && typeof val === "object" && "$type" in val) {
    switch (val.$type) {
      case "int":
        return val.value;
      case "vec3":
        return [...val.value] as [number, number, number];
      case "color":
        return val.value;
      case "time":
        return val.flicks;
      case "ref":
        return val.id;
    }
  }
  return val;
}

export function asFloat32Blob(input: BlobInput): BlobInput {
  if (input instanceof ArrayBuffer || ArrayBuffer.isView(input)) {
    return input;
  }
  return { dtype: "float32", ...input };
}

export function asMimeBlob(
  input: BlobInput,
  mime: string,
  bytesOnly = false,
): BlobInput {
  if (input instanceof ArrayBuffer || ArrayBuffer.isView(input)) {
    return {
      data: input,
      dtype: "bytes",
      shape: [input.byteLength],
      mime,
    };
  }
  return bytesOnly ? input : { mime, ...input };
}

export function encodeRef(
  value: string | ObjectHandle | GuiHandle,
): { $type: "ref"; id: string } {
  return { $type: "ref", id: typeof value === "string" ? value : value.id };
}

export interface NonSpatialCommonOptions {
  name?: string;
  objectId?: string;
  visible?: boolean;
}

export interface SpatialCommonOptions extends NonSpatialCommonOptions {
  parent?: string | ObjectHandle;
  position?: Vec3;
  rotation?: Vec3;
  scale?: Vec3;
  color?: ColorInput;
}

export interface MaterialCommonOptions extends SpatialCommonOptions {
  wireframe?: boolean;
  flatShading?: boolean;
  opacity?: number;
  castShadow?: boolean;
  receiveShadow?: boolean;
}

export interface GuiCommonOptions {
  objectId?: string;
  parent?: string | GuiHandle;
  hint?: string;
  order?: number;
  visible?: boolean;
  disabled?: boolean;
}

export class ObjectHandle {
  constructor(
    private readonly client: RmluiVisualClient,
    readonly id: string,
  ) {}

  get type(): string {
    return this.client.typeOf(this.id);
  }

  visible(): boolean {
    const v = this.getProperty("visible");
    return v === undefined ? true : Boolean(v);
  }

  setVisible(visible: boolean): Promise<void> {
    return this.client.scene.setVisible(this.id, visible);
  }

  getProperty(name: string): unknown {
    return decodeDocumentValue(this.client.effectiveProperty(this.id, name));
  }

  getBlob(name: string): Promise<Uint8Array | null> {
    return this.client.getPropertyBlob(this.id, name);
  }

  setProperty(name: string, value: unknown): Promise<void> {
    return this.client.scene.setProperty(this.id, name, value);
  }

  setTransform(
    position: Vec3 = [0, 0, 0],
    rotation: Vec3 = [0, 0, 0],
    scale: Vec3 = [1, 1, 1],
  ): Promise<void> {
    return this.client.scene.setTransform(this.id, position, rotation, scale);
  }

  stream(name: string, value: unknown): Promise<void> {
    return this.client.scene.stream(this.id, name, value);
  }

  clearStream(name?: string): Promise<void> {
    return this.client.scene.clearStream(this.id, name);
  }

  remove(): Promise<void> {
    return this.client.scene.remove(this.id);
  }
}

export class GuiHandle {
  constructor(
    private readonly client: RmluiVisualClient,
    readonly id: string,
  ) {}

  get type(): string {
    return this.client.typeOf(this.id);
  }

  value(): unknown {
    return decodeDocumentValue(this.client.effectiveProperty(this.id, "value"));
  }

  setValue(value: unknown): Promise<void> {
    return this.client.scene.setProperty(this.id, "value", value);
  }

  visible(): boolean {
    const v = decodeDocumentValue(
      this.client.effectiveProperty(this.id, "visible"),
    );
    return v === undefined ? true : Boolean(v);
  }

  setVisible(visible: boolean): Promise<void> {
    return this.client.scene.setVisible(this.id, visible);
  }

  disabled(): boolean {
    const v = decodeDocumentValue(
      this.client.effectiveProperty(this.id, "disabled"),
    );
    return v === undefined ? false : Boolean(v);
  }

  setDisabled(disabled: boolean): Promise<void> {
    return this.client.scene.setProperty(this.id, "disabled", disabled);
  }

  clicks(): number {
    const v = decodeDocumentValue(
      this.client.effectiveProperty(this.id, "clicks"),
    );
    return typeof v === "number" && Number.isFinite(v) ? Math.trunc(v) : 0;
  }

  async click(): Promise<number> {
    const next = this.clicks() + 1;
    await this.client.scene.setProperty(this.id, "clicks", toInt(next));
    return next;
  }

  getBlob(name: string): Promise<Uint8Array | null> {
    return this.client.getPropertyBlob(this.id, name);
  }

  setProperty(name: string, value: unknown): Promise<void> {
    return this.client.scene.setProperty(this.id, name, value);
  }

  remove(): Promise<void> {
    return this.client.scene.remove(this.id);
  }
}
