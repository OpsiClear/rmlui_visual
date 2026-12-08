import type { RmluiVisualClient } from "./client.ts";
import { GeneratedGuiApi, GeneratedSceneApi } from "./generatedBuilders.ts";
import {
  type GuiCommonOptions,
  GuiHandle,
  type MaterialCommonOptions,
  type NonSpatialCommonOptions,
  ObjectHandle,
  type SpatialCommonOptions,
  toColor,
  toTransform,
} from "./handles.ts";
import type { ColorInput, Vec3 } from "./types.ts";

export {
  asFloat32Blob,
  asMimeBlob,
  decodeDocumentValue,
  encodeRef,
  GuiHandle,
  ObjectHandle,
  toColor,
  toInt,
  toTransform,
  toVec3,
  type GuiCommonOptions,
  type MaterialCommonOptions,
  type NonSpatialCommonOptions,
  type SpatialCommonOptions,
} from "./handles.ts";
export type * from "./generatedBuilders.ts";

export class SceneApi extends GeneratedSceneApi {
  constructor(private readonly client: RmluiVisualClient) {
    super();
  }

  protected async addObject(
    typeId: string,
    opts: SpatialCommonOptions | NonSpatialCommonOptions = {},
    extra: Record<string, unknown> = {},
    spatial = true,
    hasMaterial = false,
  ): Promise<ObjectHandle> {
    const resolvedId = opts.objectId ?? this.client.nextId(typeId);
    const params: Record<string, unknown> = { type: typeId, id: resolvedId };
    if (opts.name !== undefined) params.name = opts.name;
    if (opts.visible !== undefined) params.visible = Boolean(opts.visible);
    if (spatial) {
      const sOpts = opts as SpatialCommonOptions;
      if (sOpts.parent !== undefined) {
        params.parent = typeof sOpts.parent === "string"
          ? sOpts.parent
          : sOpts.parent.id;
      }
      if (
        sOpts.position !== undefined ||
        sOpts.rotation !== undefined ||
        sOpts.scale !== undefined
      ) {
        params.transform = toTransform(
          sOpts.position ?? [0, 0, 0],
          sOpts.rotation ?? [0, 0, 0],
          sOpts.scale ?? [1, 1, 1],
        );
      }
      if (sOpts.color !== undefined) {
        params.color = toColor(sOpts.color);
      }
    }
    if (hasMaterial) {
      const mOpts = opts as MaterialCommonOptions;
      if (mOpts.wireframe !== undefined) params.wireframe = mOpts.wireframe;
      if (mOpts.flatShading !== undefined) {
        params.flat_shading = mOpts.flatShading;
      }
      if (mOpts.opacity !== undefined) params.opacity = mOpts.opacity;
      if (mOpts.castShadow !== undefined) params.cast_shadow = mOpts.castShadow;
      if (mOpts.receiveShadow !== undefined) {
        params.receive_shadow = mOpts.receiveShadow;
      }
    }
    Object.assign(params, extra);
    await this.client.requireOperator("scene.add_object", params);
    return new ObjectHandle(this.client, resolvedId);
  }

  async remove(objectOrId: string | ObjectHandle | GuiHandle): Promise<void> {
    const objId = typeof objectOrId === "string" ? objectOrId : objectOrId.id;
    await this.client.requireOperator("object.delete", { object: objId });
  }

  async setVisible(
    objectOrId: string | ObjectHandle | GuiHandle,
    visible: boolean,
  ): Promise<void> {
    const objId = typeof objectOrId === "string" ? objectOrId : objectOrId.id;
    await this.client.requireOperator("scene.set_visible", {
      object: objId,
      visible: Boolean(visible),
    });
  }

  setTransform(
    objectOrId: string | ObjectHandle,
    position: Vec3 = [0, 0, 0],
    rotation: Vec3 = [0, 0, 0],
    scale: Vec3 = [1, 1, 1],
  ): Promise<void> {
    return this.setProperty(
      objectOrId,
      "transform",
      toTransform(position, rotation, scale),
    );
  }

  async setProperty(
    objectOrId: string | ObjectHandle | GuiHandle,
    prop: string,
    value: unknown,
  ): Promise<void> {
    const objId = typeof objectOrId === "string" ? objectOrId : objectOrId.id;
    await this.client.requireOperator("scene.set_property", {
      object: objId,
      property: prop,
      value,
    });
  }

  stream(
    objectOrId: string | ObjectHandle | GuiHandle,
    prop: string,
    value: unknown,
  ): Promise<void> {
    const objId = typeof objectOrId === "string" ? objectOrId : objectOrId.id;
    const wire =
      prop === "color" &&
        (typeof value === "string" || Array.isArray(value))
        ? toColor(value as ColorInput)
        : value;
    return this.client.setStreamOverride(objId, prop, wire);
  }

  clearStream(
    objectOrId: string | ObjectHandle | GuiHandle,
    prop?: string,
  ): Promise<void> {
    const objId = typeof objectOrId === "string" ? objectOrId : objectOrId.id;
    if (prop === undefined) {
      return this.client.clearStreamOverrides(objId);
    }
    return this.client.clearStreamOverride(objId, prop).then(() => undefined);
  }
}

export class GuiApi extends GeneratedGuiApi {
  constructor(private readonly client: RmluiVisualClient) {
    super();
  }

  protected async addGui(
    typeId: string,
    label: string,
    opts: GuiCommonOptions = {},
    extra: Record<string, unknown> = {},
  ): Promise<GuiHandle> {
    const resolvedId = opts.objectId ?? this.client.nextId(typeId);
    const params: Record<string, unknown> = {
      type: typeId,
      id: resolvedId,
      label,
      hint: opts.hint ?? "",
      order: opts.order ?? 0,
      visible: opts.visible ?? true,
      disabled: opts.disabled ?? false,
    };
    if (opts.parent !== undefined) {
      params.parent = typeof opts.parent === "string"
        ? opts.parent
        : opts.parent.id;
    }
    Object.assign(params, extra);
    await this.client.requireOperator("scene.add_object", params);
    return new GuiHandle(this.client, resolvedId);
  }
}
