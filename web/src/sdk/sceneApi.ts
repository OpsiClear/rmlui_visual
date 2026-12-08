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

function asFloat32Blob(input: BlobInput): BlobInput {
  if (input instanceof ArrayBuffer || ArrayBuffer.isView(input)) {
    return input;
  }
  return { dtype: "float32", ...input };
}

export interface SpatialCommonOptions {
  name?: string;
  objectId?: string;
  parent?: string | ObjectHandle;
  position?: Vec3;
  rotation?: Vec3;
  scale?: Vec3;
  visible?: boolean;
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

export class SceneApi {
  constructor(private readonly client: RmluiVisualClient) {}

  private async addObject(
    typeId: string,
    opts: SpatialCommonOptions = {},
    extra: Record<string, unknown> = {},
    spatial = true,
  ): Promise<ObjectHandle> {
    const resolvedId = opts.objectId ?? this.client.nextId(typeId);
    const params: Record<string, unknown> = { type: typeId, id: resolvedId };
    if (opts.name !== undefined) params.name = opts.name;
    if (spatial) {
      if (opts.parent !== undefined) {
        params.parent = typeof opts.parent === "string"
          ? opts.parent
          : opts.parent.id;
      }
      if (
        opts.position !== undefined ||
        opts.rotation !== undefined ||
        opts.scale !== undefined
      ) {
        params.transform = toTransform(
          opts.position ?? [0, 0, 0],
          opts.rotation ?? [0, 0, 0],
          opts.scale ?? [1, 1, 1],
        );
      }
    }
    if (opts.visible !== undefined) params.visible = Boolean(opts.visible);
    if (spatial && opts.color !== undefined) {
      params.color = toColor(opts.color);
    }
    Object.assign(params, extra);
    await this.client.requireOperator("scene.add_object", params);
    return new ObjectHandle(this.client, resolvedId);
  }

  private materialExtra(opts: MaterialCommonOptions): Record<string, unknown> {
    const extra: Record<string, unknown> = {};
    if (opts.wireframe !== undefined) extra.wireframe = opts.wireframe;
    if (opts.flatShading !== undefined) extra.flat_shading = opts.flatShading;
    if (opts.opacity !== undefined) extra.opacity = opts.opacity;
    if (opts.castShadow !== undefined) extra.cast_shadow = opts.castShadow;
    if (opts.receiveShadow !== undefined) {
      extra.receive_shadow = opts.receiveShadow;
    }
    return extra;
  }

  addCube(opts: SpatialCommonOptions = {}): Promise<ObjectHandle> {
    return this.addObject("cube", opts);
  }

  addBox(
    opts: MaterialCommonOptions & { dimensions?: Vec3 } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("box", opts, {
      ...this.materialExtra(opts),
      dimensions: toVec3(opts.dimensions ?? [1, 1, 1]),
    });
  }

  addIcosphere(
    opts: MaterialCommonOptions & {
      radius?: number;
      subdivisions?: number;
    } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("icosphere", opts, {
      ...this.materialExtra(opts),
      radius: opts.radius ?? 0.5,
      subdivisions: toInt(opts.subdivisions ?? 2),
    });
  }

  addCylinder(
    opts: MaterialCommonOptions & {
      radius?: number;
      height?: number;
      radialSegments?: number;
    } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("cylinder", opts, {
      ...this.materialExtra(opts),
      radius: opts.radius ?? 0.5,
      height: opts.height ?? 1,
      radial_segments: toInt(opts.radialSegments ?? 24),
    });
  }

  addMesh(
    opts: MaterialCommonOptions & {
      vertices: BlobInput;
      faces: BlobInput;
      normals?: BlobInput;
      uvs?: BlobInput;
      colors?: BlobInput;
    },
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      ...this.materialExtra(opts),
      vertices: opts.vertices,
      faces: opts.faces,
    };
    if (opts.normals !== undefined) extra.normals = opts.normals;
    if (opts.uvs !== undefined) extra.uvs = opts.uvs;
    if (opts.colors !== undefined) extra.colors = opts.colors;
    return this.addObject("mesh", opts, extra);
  }

  addGlb(
    opts: SpatialCommonOptions & { data: BlobInput; scaleFactor?: number },
  ): Promise<ObjectHandle> {
    const blob: BlobInput =
      opts.data instanceof ArrayBuffer || ArrayBuffer.isView(opts.data)
        ? {
          data: opts.data,
          dtype: "bytes",
          shape: [opts.data.byteLength],
          mime: "model/gltf-binary",
        }
        : { mime: "model/gltf-binary", ...opts.data };
    return this.addObject("glb", opts, {
      data: blob,
      scale: opts.scaleFactor ?? 1,
    });
  }

  addPointCloud(
    opts: SpatialCommonOptions & {
      points: BlobInput;
      colors?: BlobInput;
      pointSize?: number;
      pointShape?: "square" | "diamond" | "circle";
    },
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      points: opts.points,
      point_size: opts.pointSize ?? 0.05,
      point_shape: opts.pointShape ?? "square",
    };
    if (opts.colors !== undefined) extra.colors = opts.colors;
    return this.addObject("point_cloud", opts, extra);
  }

  addGaussianSplats(
    opts: SpatialCommonOptions & {
      centers: BlobInput;
      rgbs: BlobInput;
      opacities: BlobInput;
      covariances: BlobInput;
    },
  ): Promise<ObjectHandle> {
    return this.addObject("gaussian_splats", opts, {
      centers: opts.centers,
      rgbs: opts.rgbs,
      opacities: opts.opacities,
      covariances: opts.covariances,
    });
  }

  addLineSegments(
    opts: SpatialCommonOptions & {
      points: BlobInput;
      colors?: BlobInput;
      lineWidth?: number;
    },
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      points: opts.points,
      line_width: opts.lineWidth ?? 1,
    };
    if (opts.colors !== undefined) extra.colors = opts.colors;
    return this.addObject("line_segments", opts, extra);
  }

  addSplineCatmullRom(
    opts: SpatialCommonOptions & {
      points: BlobInput;
      curveType?: "centripetal" | "chordal" | "catmullrom";
      tension?: number;
      closed?: boolean;
      lineWidth?: number;
      segments?: number;
    },
  ): Promise<ObjectHandle> {
    return this.addObject("spline_catmull_rom", opts, {
      points: opts.points,
      curve_type: opts.curveType ?? "centripetal",
      tension: opts.tension ?? 0.5,
      closed: opts.closed ?? false,
      line_width: opts.lineWidth ?? 1,
      segments: toInt(opts.segments ?? 64),
    });
  }

  addSplineCubicBezier(
    opts: SpatialCommonOptions & {
      points: BlobInput;
      controlPoints: BlobInput;
      lineWidth?: number;
      segments?: number;
    },
  ): Promise<ObjectHandle> {
    return this.addObject("spline_cubic_bezier", opts, {
      points: opts.points,
      control_points: opts.controlPoints,
      line_width: opts.lineWidth ?? 1,
      segments: toInt(opts.segments ?? 64),
    });
  }

  addGroup(opts: SpatialCommonOptions = {}): Promise<ObjectHandle> {
    return this.addObject("group", opts);
  }

  addFrame(
    opts: SpatialCommonOptions & {
      showAxes?: boolean;
      axesLength?: number;
      axesRadius?: number;
      originRadius?: number;
      originColor?: ColorInput;
    } = {},
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      show_axes: opts.showAxes ?? true,
      axes_length: opts.axesLength ?? 0.5,
      axes_radius: opts.axesRadius ?? 0.025,
      origin_radius: opts.originRadius ?? 0.05,
    };
    if (opts.originColor !== undefined) {
      extra.origin_color = toColor(opts.originColor);
    }
    return this.addObject("frame", opts, extra);
  }

  addGrid(
    opts: SpatialCommonOptions & {
      width?: number;
      height?: number;
      plane?: "xy" | "xz" | "yz";
      cellColor?: ColorInput;
      cellSize?: number;
      sectionColor?: ColorInput;
      sectionSize?: number;
    } = {},
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      width: opts.width ?? 10,
      height: opts.height ?? 10,
      plane: opts.plane ?? "xy",
      cell_size: opts.cellSize ?? 0.5,
      section_size: opts.sectionSize ?? 1,
    };
    if (opts.cellColor !== undefined) extra.cell_color = toColor(opts.cellColor);
    if (opts.sectionColor !== undefined) {
      extra.section_color = toColor(opts.sectionColor);
    }
    return this.addObject("grid", opts, extra);
  }

  addImage(
    opts: SpatialCommonOptions & {
      data: BlobInput;
      format?: "png" | "jpeg";
      renderWidth?: number;
      renderHeight?: number;
    },
  ): Promise<ObjectHandle> {
    const format = opts.format ?? "png";
    const blob: BlobInput =
      opts.data instanceof ArrayBuffer || ArrayBuffer.isView(opts.data)
        ? {
          data: opts.data,
          dtype: "bytes",
          shape: [opts.data.byteLength],
          mime: `image/${format}`,
        }
        : { mime: `image/${format}`, ...opts.data };
    return this.addObject("image", opts, {
      data: blob,
      format,
      render_width: opts.renderWidth ?? 1,
      render_height: opts.renderHeight ?? 1,
    });
  }

  addLabel(
    opts: SpatialCommonOptions & {
      text: string;
      fontSizeMode?: "screen" | "scene";
      fontSizeScene?: number;
      fontSizeScreen?: number;
      depthTest?: boolean;
      anchor?: string;
    },
  ): Promise<ObjectHandle> {
    return this.addObject("label", opts, {
      text: opts.text,
      font_size_mode: opts.fontSizeMode ?? "screen",
      font_size_scene: opts.fontSizeScene ?? 0.25,
      font_size_screen: opts.fontSizeScreen ?? 14,
      depth_test: opts.depthTest ?? true,
      anchor: opts.anchor ?? "center",
    });
  }

  addCameraFrustum(
    opts: SpatialCommonOptions & {
      fov?: number;
      aspect?: number;
      frustumScale?: number;
      lineWidth?: number;
      image?: BlobInput;
    } = {},
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      fov: opts.fov ?? 1.04719755,
      aspect: opts.aspect ?? 1.77777778,
      scale: opts.frustumScale ?? 0.3,
      line_width: opts.lineWidth ?? 2,
    };
    if (opts.image !== undefined) extra.image = opts.image;
    return this.addObject("camera_frustum", opts, extra);
  }

  addDirectionalLight(
    opts: SpatialCommonOptions & { intensity?: number; castShadow?: boolean } =
      {},
  ): Promise<ObjectHandle> {
    return this.addObject("light_directional", opts, {
      intensity: opts.intensity ?? 1,
      cast_shadow: opts.castShadow ?? false,
    });
  }

  addAmbientLight(
    opts: SpatialCommonOptions & { intensity?: number } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("light_ambient", opts, {
      intensity: opts.intensity ?? 1,
    });
  }

  addHemisphereLight(
    opts: SpatialCommonOptions & {
      skyColor?: ColorInput;
      groundColor?: ColorInput;
      intensity?: number;
    } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("light_hemisphere", opts, {
      sky_color: toColor(opts.skyColor ?? [1, 1, 1, 1]),
      ground_color: toColor(opts.groundColor ?? [0.3, 0.3, 0.3, 1]),
      intensity: opts.intensity ?? 1,
    });
  }

  addPointLight(
    opts: SpatialCommonOptions & {
      intensity?: number;
      distance?: number;
      decay?: number;
    } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("light_point", opts, {
      intensity: opts.intensity ?? 1,
      distance: opts.distance ?? 0,
      decay: opts.decay ?? 2,
    });
  }

  addSpotLight(
    opts: SpatialCommonOptions & {
      intensity?: number;
      distance?: number;
      angle?: number;
      penumbra?: number;
      decay?: number;
    } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("light_spot", opts, {
      intensity: opts.intensity ?? 1,
      distance: opts.distance ?? 0,
      angle: opts.angle ?? 1.04719755,
      penumbra: opts.penumbra ?? 0,
      decay: opts.decay ?? 2,
    });
  }

  addEnvironment(
    opts: {
      name?: string;
      objectId?: string;
      visible?: boolean;
      hdri?: string;
      background?: boolean;
      backgroundColor?: ColorInput;
      backgroundBlurriness?: number;
      backgroundIntensity?: number;
      environmentIntensity?: number;
      enableDefaultLights?: boolean;
      backgroundImage?: BlobInput;
    } = {},
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      hdri: opts.hdri ?? "",
      background: opts.background ?? false,
      background_blurriness: opts.backgroundBlurriness ?? 0,
      background_intensity: opts.backgroundIntensity ?? 1,
      environment_intensity: opts.environmentIntensity ?? 1,
      enable_default_lights: opts.enableDefaultLights ?? true,
    };
    if (opts.backgroundColor !== undefined) {
      extra.background_color = toColor(opts.backgroundColor);
    }
    if (opts.backgroundImage !== undefined) {
      extra.background_image = opts.backgroundImage;
    }
    return this.addObject("scene_environment", opts, extra, false);
  }

  addFog(
    opts: {
      name?: string;
      objectId?: string;
      visible?: boolean;
      enabled?: boolean;
      color?: ColorInput;
      near?: number;
      far?: number;
    } = {},
  ): Promise<ObjectHandle> {
    const extra: Record<string, unknown> = {
      enabled: opts.enabled ?? false,
      near: opts.near ?? 10,
      far: opts.far ?? 50,
    };
    if (opts.color !== undefined) {
      extra.color = toColor(opts.color);
    }
    return this.addObject("scene_fog", opts, extra, false);
  }

  addPostFx(
    opts: {
      name?: string;
      objectId?: string;
      visible?: boolean;
      exposure?: number;
      bloomIntensity?: number;
    } = {},
  ): Promise<ObjectHandle> {
    return this.addObject(
      "viewport_post_fx",
      opts,
      {
        exposure: opts.exposure ?? 1,
        bloom_intensity: opts.bloomIntensity ?? 0,
      },
      false,
    );
  }

  addCamera(
    opts: SpatialCommonOptions & {
      target?: Vec3;
      fov?: number;
      near?: number;
      far?: number;
      active?: boolean;
    } = {},
  ): Promise<ObjectHandle> {
    return this.addObject("scene_camera", opts, {
      target: toVec3(opts.target ?? [0, 0, 0]),
      fov: opts.fov ?? 50,
      near: opts.near ?? 0.1,
      far: opts.far ?? 1000,
      active: opts.active ?? false,
    });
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

export class GuiApi {
  constructor(private readonly client: RmluiVisualClient) {}

  private async addGui(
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

  addFolder(
    opts: GuiCommonOptions & { label?: string; expandByDefault?: boolean } = {},
  ): Promise<GuiHandle> {
    return this.addGui("gui_folder", opts.label ?? "Folder", opts, {
      expand_by_default: opts.expandByDefault ?? true,
    });
  }

  addButton(
    opts: GuiCommonOptions & { label?: string } = {},
  ): Promise<GuiHandle> {
    return this.addGui("gui_button", opts.label ?? "Button", opts);
  }

  addCheckbox(
    opts: GuiCommonOptions & { label?: string; initialValue?: boolean } = {},
  ): Promise<GuiHandle> {
    return this.addGui("gui_checkbox", opts.label ?? "Checkbox", opts, {
      value: opts.initialValue ?? false,
    });
  }

  addNumber(
    opts: GuiCommonOptions & {
      label?: string;
      initialValue?: number;
      min?: number;
      max?: number;
      step?: number;
    } = {},
  ): Promise<GuiHandle> {
    const extra: Record<string, unknown> = {
      value: opts.initialValue ?? 0,
      step: opts.step ?? 0.1,
    };
    if (opts.min !== undefined) extra.min = opts.min;
    if (opts.max !== undefined) extra.max = opts.max;
    return this.addGui("gui_number", opts.label ?? "Number", opts, extra);
  }

  addSlider(
    opts: GuiCommonOptions & {
      label?: string;
      min?: number;
      max?: number;
      step?: number;
      initialValue?: number;
    } = {},
  ): Promise<GuiHandle> {
    return this.addGui("gui_slider", opts.label ?? "Slider", opts, {
      value: opts.initialValue ?? 0.5,
      min: opts.min ?? 0,
      max: opts.max ?? 1,
      step: opts.step ?? 0.01,
    });
  }

  addVector3(
    opts: GuiCommonOptions & {
      label?: string;
      initialValue?: Vec3;
      step?: number;
    } = {},
  ): Promise<GuiHandle> {
    return this.addGui("gui_vector3", opts.label ?? "Vector3", opts, {
      value: toVec3(opts.initialValue ?? [0, 0, 0]),
      step: opts.step ?? 0.1,
    });
  }

  addText(
    opts: GuiCommonOptions & { label?: string; initialValue?: string } = {},
  ): Promise<GuiHandle> {
    return this.addGui("gui_text", opts.label ?? "Text", opts, {
      value: opts.initialValue ?? "",
    });
  }

  addDropdown(
    opts: GuiCommonOptions & {
      label?: string;
      options: readonly string[];
      initialValue?: string;
    },
  ): Promise<GuiHandle> {
    const choice = opts.initialValue ?? opts.options[0] ?? "";
    return this.addGui("gui_dropdown", opts.label ?? "Dropdown", opts, {
      value: choice,
      options: opts.options.join("\n"),
    });
  }

  addColor(
    opts: GuiCommonOptions & { label?: string; initialValue?: ColorInput } = {},
  ): Promise<GuiHandle> {
    return this.addGui("gui_color", opts.label ?? "Color", opts, {
      value: toColor(opts.initialValue ?? [0.78, 0.78, 0.78, 1]),
    });
  }

  addMarkdown(
    opts: GuiCommonOptions & { content: string; label?: string },
  ): Promise<GuiHandle> {
    return this.addGui("gui_markdown", opts.label ?? "Markdown", opts, {
      content: opts.content,
    });
  }

  addPlot(
    opts: GuiCommonOptions & {
      label?: string;
      x: BlobInput;
      y: BlobInput;
      seriesLabels?: string | readonly string[];
      xLabel?: string;
      yLabel?: string;
      height?: number;
    },
  ): Promise<GuiHandle> {
    const seriesLabels = Array.isArray(opts.seriesLabels)
      ? opts.seriesLabels.join(", ")
      : (opts.seriesLabels ?? "");
    return this.addGui("gui_plot", opts.label ?? "Plot", opts, {
      x: asFloat32Blob(opts.x),
      y: asFloat32Blob(opts.y),
      series_labels: seriesLabels,
      x_label: opts.xLabel ?? "",
      y_label: opts.yLabel ?? "",
      height: opts.height ?? 180,
    });
  }

  addImage(
    opts: GuiCommonOptions & {
      label?: string;
      data: BlobInput;
      format?: string;
      caption?: string;
      maxHeight?: number;
    },
  ): Promise<GuiHandle> {
    const format = opts.format ?? "png";
    const blob: BlobInput =
      opts.data instanceof ArrayBuffer || ArrayBuffer.isView(opts.data)
        ? {
          data: opts.data,
          dtype: "bytes",
          shape: [opts.data.byteLength],
          mime: `image/${format}`,
        }
        : opts.data;
    return this.addGui("gui_image", opts.label ?? "Image", opts, {
      data: blob,
      format,
      caption: opts.caption ?? "",
      max_height: opts.maxHeight ?? 240,
    });
  }
}
