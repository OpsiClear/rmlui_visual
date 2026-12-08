import * as THREE from "three";
import type { BlobCache } from "../../workbench/protocol/blobCache.ts";
import type {
  DocumentBlobValueJson,
  DocumentValueJson,
} from "../../workbench/protocol/layer1Messages.ts";
import {
  type ProjectedDocumentObject,
  parseDocumentColor,
} from "../documentSceneProjection.ts";

export interface Layer1ObjectEntry {
  type: string;
  object: THREE.Object3D;
  update(item: ProjectedDocumentObject): void;
  dispose(): void;
}

const SELECTION_TINT = new THREE.Color("#72a4dc");
const SHARED_UNIT_BOX = new THREE.BoxGeometry(1, 1, 1);

function asBlob(val: DocumentValueJson | undefined): DocumentBlobValueJson | null {
  if (val && typeof val === "object" && !Array.isArray(val) && val.$type === "blob") {
    return val;
  }
  return null;
}

function asBool(val: DocumentValueJson | undefined, fallback: boolean): boolean {
  return typeof val === "boolean" ? val : fallback;
}

function asNumber(val: DocumentValueJson | undefined, fallback: number): number {
  if (typeof val === "number" && Number.isFinite(val)) return val;
  if (val && typeof val === "object" && !Array.isArray(val) && val.$type === "int") {
    return val.value;
  }
  return fallback;
}

function asString(val: DocumentValueJson | undefined, fallback: string): string {
  return typeof val === "string" ? val : fallback;
}

function asVec3(
  val: DocumentValueJson | undefined,
  fallback: [number, number, number],
): [number, number, number] {
  if (Array.isArray(val) && val.length >= 3) {
    return [
      asNumber(val[0], fallback[0]),
      asNumber(val[1], fallback[1]),
      asNumber(val[2], fallback[2]),
    ];
  }
  if (val && typeof val === "object" && !Array.isArray(val) && val.$type === "vec3") {
    return val.value;
  }
  return fallback;
}

function tagTree(root: THREE.Object3D, id: string): void {
  root.traverse((node) => {
    node.userData.documentObjectId = id;
  });
}

function disposeTree(root: THREE.Object3D, keepGeometries?: Set<THREE.BufferGeometry>): void {
  root.traverse((node) => {
    const meshLike = node as {
      geometry?: THREE.BufferGeometry;
      material?: THREE.Material | THREE.Material[];
    };
    if (meshLike.geometry && !keepGeometries?.has(meshLike.geometry)) {
      meshLike.geometry.dispose();
    }
    const materials = Array.isArray(meshLike.material)
      ? meshLike.material
      : meshLike.material
      ? [meshLike.material]
      : [];
    for (const mat of materials) {
      const withMap = mat as THREE.Material & { map?: THREE.Texture | null };
      withMap.map?.dispose();
      mat.dispose();
    }
  });
}

function applyMeshMaterialProps(
  material: THREE.MeshStandardMaterial,
  item: ProjectedDocumentObject,
): void {
  const opacity = asNumber(item.properties.opacity, item.opacity);
  material.color.set(item.color);
  if (item.selected) {
    material.color.lerp(SELECTION_TINT, 0.35);
    material.emissive.copy(SELECTION_TINT);
    material.emissiveIntensity = item.primary ? 0.28 : 0.16;
  } else {
    material.emissive.setHex(0x000000);
    material.emissiveIntensity = 0;
  }
  material.wireframe = asBool(item.properties.wireframe, false);
  material.flatShading = asBool(item.properties.flat_shading, false);
  material.opacity = opacity;
  material.transparent = opacity < 1;
  material.needsUpdate = true;
}

function applyMeshShadowProps(
  mesh: THREE.Mesh,
  item: ProjectedDocumentObject,
): void {
  mesh.castShadow = asBool(item.properties.cast_shadow, true);
  mesh.receiveShadow = asBool(item.properties.receive_shadow, true);
}

function buildPrimitiveGeometry(item: ProjectedDocumentObject): THREE.BufferGeometry {
  switch (item.type) {
    case "box": {
      const [dx, dy, dz] = asVec3(item.properties.dimensions, [1, 1, 1]);
      return new THREE.BoxGeometry(dx, dy, dz);
    }
    case "icosphere": {
      const radius = Math.max(0.001, asNumber(item.properties.radius, 0.5));
      const subdivisions = Math.max(
        0,
        Math.min(5, Math.round(asNumber(item.properties.subdivisions, 2))),
      );
      return new THREE.IcosahedronGeometry(radius, subdivisions);
    }
    case "cylinder": {
      const radius = Math.max(0.001, asNumber(item.properties.radius, 0.5));
      const height = Math.max(0.001, asNumber(item.properties.height, 1.0));
      const segments = Math.max(
        3,
        Math.min(128, Math.round(asNumber(item.properties.radial_segments, 24))),
      );
      return new THREE.CylinderGeometry(radius, radius, height, segments);
    }
    case "cube":
    default:
      return SHARED_UNIT_BOX;
  }
}

function primitiveKey(item: ProjectedDocumentObject): string {
  switch (item.type) {
    case "box":
      return asVec3(item.properties.dimensions, [1, 1, 1]).join(",");
    case "icosphere":
      return `${asNumber(item.properties.radius, 0.5)}:${
        Math.round(asNumber(item.properties.subdivisions, 2))
      }`;
    case "cylinder":
      return `${asNumber(item.properties.radius, 0.5)}:${
        asNumber(item.properties.height, 1.0)
      }:${Math.round(asNumber(item.properties.radial_segments, 24))}`;
    default:
      return "cube";
  }
}

function createPrimitiveEntry(initial: ProjectedDocumentObject): Layer1ObjectEntry {
  const shared = new Set<THREE.BufferGeometry>([SHARED_UNIT_BOX]);
  const material = new THREE.MeshStandardMaterial({
    roughness: 0.55,
    metalness: 0.08,
  });
  let currentKey = primitiveKey(initial);
  const mesh = new THREE.Mesh(buildPrimitiveGeometry(initial), material);
  mesh.matrixAutoUpdate = false;
  tagTree(mesh, initial.id);

  const update = (item: ProjectedDocumentObject) => {
    const nextKey = primitiveKey(item);
    if (nextKey !== currentKey) {
      if (mesh.geometry !== SHARED_UNIT_BOX) mesh.geometry.dispose();
      mesh.geometry = buildPrimitiveGeometry(item);
      currentKey = nextKey;
    }
    applyMeshShadowProps(mesh, item);
    applyMeshMaterialProps(material, item);
  };
  update(initial);

  return {
    type: initial.type,
    object: mesh,
    update,
    dispose: () => disposeTree(mesh, shared),
  };
}

function createFrameEntry(initial: ProjectedDocumentObject): Layer1ObjectEntry {
  const group = new THREE.Group();
  group.matrixAutoUpdate = false;
  let signature = "";

  const rebuild = (item: ProjectedDocumentObject) => {
    const showAxes = asBool(item.properties.show_axes, true);
    const axesLen = Math.max(0.01, asNumber(item.properties.axes_length, 0.5));
    const originRadius = Math.max(
      0.001,
      asNumber(item.properties.origin_radius, 0.05),
    );
    const originColor = parseDocumentColor(item.properties.origin_color).color;
    const nextSig = `${showAxes}:${axesLen}:${originRadius}:${originColor}`;
    if (nextSig === signature) return;
    signature = nextSig;

    while (group.children.length > 0) {
      const child = group.children[0];
      group.remove(child);
      disposeTree(child);
    }

    const originGeom = new THREE.SphereGeometry(originRadius, 12, 8);
    const originMat = new THREE.MeshBasicMaterial({ color: originColor });
    group.add(new THREE.Mesh(originGeom, originMat));

    if (showAxes) {
      const lineGeom = new THREE.BufferGeometry();
      lineGeom.setAttribute(
        "position",
        new THREE.Float32BufferAttribute(
          [
            0, 0, 0, axesLen, 0, 0,
            0, 0, 0, 0, axesLen, 0,
            0, 0, 0, 0, 0, axesLen,
          ],
          3,
        ),
      );
      lineGeom.setAttribute(
        "color",
        new THREE.Float32BufferAttribute(
          [
            1, 0.2, 0.2, 1, 0.2, 0.2,
            0.2, 0.9, 0.2, 0.2, 0.9, 0.2,
            0.2, 0.5, 1, 0.2, 0.5, 1,
          ],
          3,
        ),
      );
      const lineMat = new THREE.LineBasicMaterial({ vertexColors: true });
      group.add(new THREE.LineSegments(lineGeom, lineMat));
    }
    tagTree(group, item.id);
  };

  rebuild(initial);
  return {
    type: initial.type,
    object: group,
    update: rebuild,
    dispose: () => disposeTree(group),
  };
}

function createGridEntry(initial: ProjectedDocumentObject): Layer1ObjectEntry {
  const group = new THREE.Group();
  group.matrixAutoUpdate = false;
  let signature = "";

  const rebuild = (item: ProjectedDocumentObject) => {
    const width = Math.max(0.1, asNumber(item.properties.width, 10));
    const height = Math.max(0.1, asNumber(item.properties.height, 10));
    const cellSize = Math.max(0.05, asNumber(item.properties.cell_size, 0.5));
    const plane = asString(item.properties.plane, "xy");
    const cellColor = parseDocumentColor(item.properties.cell_color).color;
    const sectionColor = parseDocumentColor(item.properties.section_color).color;
    const nextSig =
      `${width}:${height}:${cellSize}:${plane}:${cellColor}:${sectionColor}`;
    if (nextSig === signature) return;
    signature = nextSig;

    while (group.children.length > 0) {
      const child = group.children[0];
      group.remove(child);
      disposeTree(child);
    }

    const divisions = Math.max(
      2,
      Math.min(200, Math.round(Math.max(width, height) / cellSize)),
    );
    const size = Math.max(width, height);
    const helper = new THREE.GridHelper(size, divisions, sectionColor, cellColor);
    if (plane === "xy") helper.rotation.x = Math.PI / 2;
    else if (plane === "yz") helper.rotation.z = Math.PI / 2;
    group.add(helper);
    tagTree(group, item.id);
  };

  rebuild(initial);
  return {
    type: initial.type,
    object: group,
    update: rebuild,
    dispose: () => disposeTree(group),
  };
}

function createCameraFrustumEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  const group = new THREE.Group();
  group.matrixAutoUpdate = false;
  const geom = new THREE.BufferGeometry();
  const mat = new THREE.LineBasicMaterial({ color: initial.color });
  const lines = new THREE.LineSegments(geom, mat);
  group.add(lines);
  tagTree(group, initial.id);

  let signature = "";
  let imageHash = "";
  let imageGen = 0;
  let disposed = false;
  let previewMesh: THREE.Mesh | null = null;

  const removePreview = () => {
    if (!previewMesh) return;
    group.remove(previewMesh);
    disposeTree(previewMesh);
    previewMesh = null;
  };

  const update = (item: ProjectedDocumentObject) => {
    const fov = Math.max(0.05, Math.min(3.0, asNumber(item.properties.fov, 1.04719755)));
    const aspect = Math.max(0.1, asNumber(item.properties.aspect, 1.77777778));
    const scale = Math.max(0.01, asNumber(item.properties.scale, 0.3));
    mat.color.set(item.selected ? SELECTION_TINT : item.color);

    const halfH = Math.tan(fov * 0.5) * scale;
    const halfW = halfH * aspect;
    const z = -scale;

    const nextSig = `${fov}:${aspect}:${scale}`;
    if (nextSig !== signature) {
      signature = nextSig;
      const pts = [
        0, 0, 0, -halfW, halfH, z,
        0, 0, 0, halfW, halfH, z,
        0, 0, 0, halfW, -halfH, z,
        0, 0, 0, -halfW, -halfH, z,
        -halfW, halfH, z, halfW, halfH, z,
        halfW, halfH, z, halfW, -halfH, z,
        halfW, -halfH, z, -halfW, -halfH, z,
        -halfW, -halfH, z, -halfW, halfH, z,
      ];
      geom.setAttribute("position", new THREE.Float32BufferAttribute(pts, 3));
      if (previewMesh) {
        previewMesh.geometry.dispose();
        previewMesh.geometry = new THREE.PlaneGeometry(2 * halfW, 2 * halfH);
        previewMesh.position.set(0, 0, z);
      }
    }

    const imgBlob = asBlob(item.properties.image);
    const nextHash = imgBlob?.hash ?? "";
    if (nextHash !== imageHash) {
      imageHash = nextHash;
      const gen = ++imageGen;
      if (!imgBlob || !blobCache) {
        removePreview();
        return;
      }
      void blobCache.getBytes(imgBlob.hash).then(async (bytes) => {
        if (disposed || gen !== imageGen) return;
        const format = asString(item.properties.format, "png");
        let texture: THREE.Texture | null = null;
        if (typeof createImageBitmap === "function") {
          const copied = new Uint8Array(bytes.byteLength);
          copied.set(bytes);
          const bitmap = await createImageBitmap(
            new Blob([copied], { type: `image/${format}` }),
          );
          if (disposed || gen !== imageGen) {
            bitmap.close();
            return;
          }
          texture = new THREE.Texture(bitmap);
          texture.needsUpdate = true;
        }
        if (disposed || gen !== imageGen) {
          texture?.dispose();
          return;
        }
        removePreview();
        const planeGeom = new THREE.PlaneGeometry(2 * halfW, 2 * halfH);
        const planeMat = new THREE.MeshBasicMaterial({
          side: THREE.DoubleSide,
          map: texture,
          transparent: true,
        });
        previewMesh = new THREE.Mesh(planeGeom, planeMat);
        previewMesh.position.set(0, 0, z);
        group.add(previewMesh);
        tagTree(group, item.id);
      }).catch((err) => {
        if (!disposed && gen === imageGen) {
          console.error("[Layer1Renderer] Failed loading frustum preview:", err);
        }
      });
    }
  };

  update(initial);
  return {
    type: initial.type,
    object: group,
    update,
    dispose: () => {
      disposed = true;
      ++imageGen;
      disposeTree(group);
    },
  };
}

function createLabelEntry(initial: ProjectedDocumentObject): Layer1ObjectEntry {
  const material = new THREE.SpriteMaterial({ transparent: true });
  const sprite = new THREE.Sprite(material);
  sprite.matrixAutoUpdate = false;
  tagTree(sprite, initial.id);
  let lastText = "";

  const update = (item: ProjectedDocumentObject) => {
    const text = asString(item.properties.text, item.name);
    if (text === lastText) return;
    lastText = text;

    if (typeof document !== "undefined") {
      const canvas = document.createElement("canvas");
      const ctx = canvas.getContext("2d");
      if (ctx) {
        canvas.width = 256;
        canvas.height = 64;
        ctx.clearRect(0, 0, canvas.width, canvas.height);
        ctx.fillStyle = "rgba(20, 22, 26, 0.85)";
        ctx.fillRect(0, 0, canvas.width, canvas.height);
        ctx.fillStyle = "#f0f0f0";
        ctx.font = "24px sans-serif";
        ctx.textAlign = "center";
        ctx.textBaseline = "middle";
        ctx.fillText(text, canvas.width / 2, canvas.height / 2);
        material.map?.dispose();
        const texture = new THREE.CanvasTexture(canvas);
        texture.needsUpdate = true;
        material.map = texture;
        material.needsUpdate = true;
      }
    }
  };

  update(initial);
  return {
    type: initial.type,
    object: sprite,
    update,
    dispose: () => disposeTree(sprite),
  };
}

function createLightEntry(initial: ProjectedDocumentObject): Layer1ObjectEntry {
  let light: THREE.Light;
  switch (initial.type) {
    case "light_ambient":
      light = new THREE.AmbientLight(initial.color, 1);
      break;
    case "light_hemisphere":
      light = new THREE.HemisphereLight("#ffffff", "#4d4d4d", 1);
      break;
    case "light_point":
      light = new THREE.PointLight(initial.color, 1);
      break;
    case "light_spot":
      light = new THREE.SpotLight(initial.color, 1);
      break;
    case "light_directional":
    default:
      light = new THREE.DirectionalLight(initial.color, 1);
      break;
  }
  light.matrixAutoUpdate = false;
  tagTree(light, initial.id);

  const update = (item: ProjectedDocumentObject) => {
    light.intensity = asNumber(item.properties.intensity, 1.0);
    if (light instanceof THREE.HemisphereLight) {
      light.color.set(parseDocumentColor(item.properties.sky_color).color);
      light.groundColor.set(
        parseDocumentColor(item.properties.ground_color).color,
      );
    } else {
      light.color.set(parseDocumentColor(item.properties.color).color);
    }
    if (light instanceof THREE.PointLight || light instanceof THREE.SpotLight) {
      light.distance = asNumber(item.properties.distance, 0);
      light.decay = asNumber(item.properties.decay, 2);
    }
    if (light instanceof THREE.SpotLight) {
      light.angle = asNumber(item.properties.angle, 1.04719755);
      light.penumbra = asNumber(item.properties.penumbra, 0);
    }
    if ("castShadow" in light) {
      light.castShadow = asBool(item.properties.cast_shadow, false);
    }
  };

  update(initial);
  return {
    type: initial.type,
    object: light,
    update,
    dispose: () => {
      light.dispose?.();
    },
  };
}

function toTypedFloat32(bytes: Uint8Array): Float32Array {
  if (bytes.byteOffset % 4 === 0) {
    return new Float32Array(bytes.buffer, bytes.byteOffset, bytes.byteLength / 4);
  }
  const copy = new Uint8Array(bytes.byteLength);
  copy.set(bytes);
  return new Float32Array(copy.buffer, 0, copy.byteLength / 4);
}

function toTypedUint32(bytes: Uint8Array, dtype: DocumentBlobValueJson["dtype"]): Uint32Array | Uint16Array {
  if (dtype === "uint16") {
    if (bytes.byteOffset % 2 === 0) {
      return new Uint16Array(bytes.buffer, bytes.byteOffset, bytes.byteLength / 2);
    }
    const copy = new Uint8Array(bytes.byteLength);
    copy.set(bytes);
    return new Uint16Array(copy.buffer, 0, copy.byteLength / 2);
  }
  if (bytes.byteOffset % 4 === 0) {
    return new Uint32Array(bytes.buffer, bytes.byteOffset, bytes.byteLength / 4);
  }
  const copy = new Uint8Array(bytes.byteLength);
  copy.set(bytes);
  return new Uint32Array(copy.buffer, 0, copy.byteLength / 4);
}

function normalizeColorFloat32(
  bytes: Uint8Array,
  dtype: DocumentBlobValueJson["dtype"],
): Float32Array {
  if (dtype === "float32") return toTypedFloat32(bytes);
  const out = new Float32Array(bytes.length);
  for (let i = 0; i < bytes.length; i++) out[i] = bytes[i] / 255;
  return out;
}

function createAsyncBlobEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
  loader: (
    item: ProjectedDocumentObject,
    group: THREE.Group,
    cache: BlobCache,
    isStale: () => boolean,
  ) => Promise<void>,
  syncUpdater?: (item: ProjectedDocumentObject, group: THREE.Group) => void,
  signatureOf?: (item: ProjectedDocumentObject) => string,
): Layer1ObjectEntry {
  const group = new THREE.Group();
  group.matrixAutoUpdate = false;
  tagTree(group, initial.id);

  let disposed = false;
  let generation = 0;
  let lastSig = "";

  const runLoad = (item: ProjectedDocumentObject) => {
    if (!blobCache) return;
    const sig = signatureOf ? signatureOf(item) : JSON.stringify(item.properties);
    if (sig === lastSig) {
      syncUpdater?.(item, group);
      return;
    }
    lastSig = sig;
    const currentGen = ++generation;
    const isStale = () => disposed || currentGen !== generation;

    void loader(item, group, blobCache, isStale).then(() => {
      if (isStale()) return;
      tagTree(group, item.id);
      syncUpdater?.(item, group);
    }).catch((error) => {
      if (!isStale()) {
        console.error(`[Layer1Renderer] Failed loading ${item.type}:`, error);
      }
    });
  };

  runLoad(initial);
  return {
    type: initial.type,
    object: group,
    update: (item) => runLoad(item),
    dispose: () => {
      disposed = true;
      ++generation;
      while (group.children.length > 0) {
        const child = group.children[0];
        group.remove(child);
        disposeTree(child);
      }
    },
  };
}

function replaceChild(group: THREE.Group, next: THREE.Object3D): void {
  while (group.children.length > 0) {
    const child = group.children[0];
    group.remove(child);
    disposeTree(child);
  }
  group.add(next);
}

function createMeshEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  return createAsyncBlobEntry(
    initial,
    blobCache,
    async (item, group, cache, isStale) => {
      const vBlob = asBlob(item.properties.vertices);
      const fBlob = asBlob(item.properties.faces);
      if (!vBlob || !fBlob) return;
      const nBlob = asBlob(item.properties.normals);
      const uvBlob = asBlob(item.properties.uvs);
      const cBlob = asBlob(item.properties.colors);
      const [vBytes, fBytes, nBytes, uvBytes, cBytes] = await Promise.all([
        cache.getBytes(vBlob.hash),
        cache.getBytes(fBlob.hash),
        nBlob ? cache.getBytes(nBlob.hash) : Promise.resolve(null),
        uvBlob ? cache.getBytes(uvBlob.hash) : Promise.resolve(null),
        cBlob ? cache.getBytes(cBlob.hash) : Promise.resolve(null),
      ]);
      if (isStale()) return;

      const geom = new THREE.BufferGeometry();
      geom.setAttribute(
        "position",
        new THREE.BufferAttribute(toTypedFloat32(vBytes), 3),
      );
      const indexData = toTypedUint32(fBytes, fBlob.dtype);
      geom.setIndex(new THREE.BufferAttribute(indexData, 1));
      if (nBytes) {
        geom.setAttribute(
          "normal",
          new THREE.BufferAttribute(toTypedFloat32(nBytes), 3),
        );
      } else {
        geom.computeVertexNormals();
      }
      if (uvBytes) {
        geom.setAttribute("uv", new THREE.BufferAttribute(toTypedFloat32(uvBytes), 2));
      }
      if (cBytes && cBlob) {
        geom.setAttribute(
          "color",
          new THREE.BufferAttribute(normalizeColorFloat32(cBytes, cBlob.dtype), 3),
        );
      }
      const mat = new THREE.MeshStandardMaterial({
        roughness: 0.55,
        metalness: 0.08,
        vertexColors: Boolean(cBytes),
      });
      const mesh = new THREE.Mesh(geom, mat);
      replaceChild(group, mesh);
    },
    (item, group) => {
      const child = group.children[0];
      if (child instanceof THREE.Mesh && child.material instanceof THREE.MeshStandardMaterial) {
        applyMeshShadowProps(child, item);
        applyMeshMaterialProps(child.material, item);
      }
    },
    (item) =>
      [
        asBlob(item.properties.vertices)?.hash ?? "",
        asBlob(item.properties.faces)?.hash ?? "",
        asBlob(item.properties.normals)?.hash ?? "",
        asBlob(item.properties.uvs)?.hash ?? "",
        asBlob(item.properties.colors)?.hash ?? "",
      ].join(":"),
  );
}

function createPointCloudEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  return createAsyncBlobEntry(
    initial,
    blobCache,
    async (item, group, cache, isStale) => {
      const pBlob = asBlob(item.properties.points);
      if (!pBlob) return;
      const cBlob = asBlob(item.properties.colors);
      const [pBytes, cBytes] = await Promise.all([
        cache.getBytes(pBlob.hash),
        cBlob ? cache.getBytes(cBlob.hash) : Promise.resolve(null),
      ]);
      if (isStale()) return;

      const geom = new THREE.BufferGeometry();
      geom.setAttribute(
        "position",
        new THREE.BufferAttribute(toTypedFloat32(pBytes), 3),
      );
      if (cBytes && cBlob) {
        geom.setAttribute(
          "color",
          new THREE.BufferAttribute(normalizeColorFloat32(cBytes, cBlob.dtype), 3),
        );
      }
      const mat = new THREE.PointsMaterial({
        size: Math.max(0.001, asNumber(item.properties.point_size, 0.05)),
        vertexColors: Boolean(cBytes),
        color: cBytes ? "#ffffff" : item.color,
      });
      replaceChild(group, new THREE.Points(geom, mat));
    },
    (item, group) => {
      const child = group.children[0];
      if (child instanceof THREE.Points && child.material instanceof THREE.PointsMaterial) {
        child.material.size = Math.max(0.001, asNumber(item.properties.point_size, 0.05));
        if (!child.material.vertexColors) child.material.color.set(item.color);
      }
    },
    (item) =>
      `${asBlob(item.properties.points)?.hash ?? ""}:${
        asBlob(item.properties.colors)?.hash ?? ""
      }`,
  );
}

function createLineSegmentsEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  return createAsyncBlobEntry(
    initial,
    blobCache,
    async (item, group, cache, isStale) => {
      const pBlob = asBlob(item.properties.points);
      if (!pBlob) return;
      const cBlob = asBlob(item.properties.colors);
      const [pBytes, cBytes] = await Promise.all([
        cache.getBytes(pBlob.hash),
        cBlob ? cache.getBytes(cBlob.hash) : Promise.resolve(null),
      ]);
      if (isStale()) return;

      const geom = new THREE.BufferGeometry();
      geom.setAttribute(
        "position",
        new THREE.BufferAttribute(toTypedFloat32(pBytes), 3),
      );
      if (cBytes && cBlob) {
        geom.setAttribute(
          "color",
          new THREE.BufferAttribute(normalizeColorFloat32(cBytes, cBlob.dtype), 3),
        );
      }
      const mat = new THREE.LineBasicMaterial({
        color: cBytes ? "#ffffff" : item.color,
        vertexColors: Boolean(cBytes),
      });
      replaceChild(group, new THREE.LineSegments(geom, mat));
    },
    (item, group) => {
      const child = group.children[0];
      if (
        child instanceof THREE.LineSegments &&
        child.material instanceof THREE.LineBasicMaterial &&
        !child.material.vertexColors
      ) {
        child.material.color.set(item.color);
      }
    },
    (item) =>
      `${asBlob(item.properties.points)?.hash ?? ""}:${
        asBlob(item.properties.colors)?.hash ?? ""
      }`,
  );
}

function createSplineEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  return createAsyncBlobEntry(
    initial,
    blobCache,
    async (item, group, cache, isStale) => {
      const pBlob = asBlob(item.properties.points);
      if (!pBlob) return;
      const cBlob = item.type === "spline_cubic_bezier"
        ? asBlob(item.properties.control_points)
        : null;
      const [pBytes, cBytes] = await Promise.all([
        cache.getBytes(pBlob.hash),
        cBlob ? cache.getBytes(cBlob.hash) : Promise.resolve(null),
      ]);
      if (isStale()) return;

      const pts = toTypedFloat32(pBytes);
      const numPts = Math.floor(pts.length / 3);
      const vectors: THREE.Vector3[] = [];
      for (let i = 0; i < numPts; i++) {
        vectors.push(new THREE.Vector3(pts[i * 3], pts[i * 3 + 1], pts[i * 3 + 2]));
      }
      const segments = Math.max(4, Math.round(asNumber(item.properties.segments, 64)));
      let sampled: THREE.Vector3[] = [];
      if (item.type === "spline_cubic_bezier" && cBytes && numPts >= 2) {
        const ctrl = toTypedFloat32(cBytes);
        for (let i = 0; i < numPts - 1 && (i * 6 + 5) < ctrl.length; i++) {
          const curve = new THREE.CubicBezierCurve3(
            vectors[i],
            new THREE.Vector3(ctrl[i * 6], ctrl[i * 6 + 1], ctrl[i * 6 + 2]),
            new THREE.Vector3(ctrl[i * 6 + 3], ctrl[i * 6 + 4], ctrl[i * 6 + 5]),
            vectors[i + 1],
          );
          sampled.push(...curve.getPoints(segments));
        }
      } else if (vectors.length >= 2) {
        const curveType = asString(item.properties.curve_type, "centripetal") as
          | "centripetal"
          | "chordal"
          | "catmullrom";
        const curve = new THREE.CatmullRomCurve3(
          vectors,
          asBool(item.properties.closed, false),
          curveType,
          asNumber(item.properties.tension, 0.5),
        );
        sampled = curve.getPoints(segments);
      } else {
        sampled = vectors;
      }

      const geom = new THREE.BufferGeometry().setFromPoints(sampled);
      const mat = new THREE.LineBasicMaterial({ color: item.color });
      replaceChild(group, new THREE.Line(geom, mat));
    },
    (item, group) => {
      const child = group.children[0];
      if (child instanceof THREE.Line && child.material instanceof THREE.LineBasicMaterial) {
        child.material.color.set(item.color);
      }
    },
    (item) =>
      `${item.type}:${asBlob(item.properties.points)?.hash ?? ""}:${
        asBlob(item.properties.control_points)?.hash ?? ""
      }:${asNumber(item.properties.segments, 64)}:${
        asString(item.properties.curve_type, "centripetal")
      }:${asNumber(item.properties.tension, 0.5)}:${
        asBool(item.properties.closed, false)
      }`,
  );
}

function createGaussianSplatsEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  return createAsyncBlobEntry(
    initial,
    blobCache,
    async (item, group, cache, isStale) => {
      const centersBlob = asBlob(item.properties.centers);
      const rgbsBlob = asBlob(item.properties.rgbs);
      if (!centersBlob || !rgbsBlob) return;
      const opacitiesBlob = asBlob(item.properties.opacities);
      const covsBlob = asBlob(item.properties.covariances);
      const [centersBytes, rgbsBytes, opBytes, covBytes] = await Promise.all([
        cache.getBytes(centersBlob.hash),
        cache.getBytes(rgbsBlob.hash),
        opacitiesBlob ? cache.getBytes(opacitiesBlob.hash) : Promise.resolve(null),
        covsBlob ? cache.getBytes(covsBlob.hash) : Promise.resolve(null),
      ]);
      if (isStale()) return;

      const positions = toTypedFloat32(centersBytes);
      const count = Math.floor(positions.length / 3);
      const colors = normalizeColorFloat32(rgbsBytes, rgbsBlob.dtype);
      const opacityArr = new Float32Array(count);
      const rawOpacity = opBytes ? toTypedFloat32(opBytes) : null;
      const radiusArr = new Float32Array(count);
      const rawCov = covBytes ? toTypedFloat32(covBytes) : null;
      const covStride = rawCov
        ? rawCov.length >= count * 9 ? 9 : rawCov.length >= count * 6 ? 6 : 0
        : 0;

      for (let i = 0; i < count; i++) {
        const a = rawOpacity && i < rawOpacity.length ? rawOpacity[i] : 1;
        opacityArr[i] = Number.isFinite(a) ? Math.max(0, Math.min(1, a)) : 1;
        let sigma = 0.05;
        if (rawCov && covStride === 6) {
          const dmax = Math.max(rawCov[i * 6], rawCov[i * 6 + 3], rawCov[i * 6 + 5]);
          sigma = Math.sqrt(Math.max(dmax, 1e-6));
        } else if (rawCov && covStride === 9) {
          const dmax = Math.max(rawCov[i * 9], rawCov[i * 9 + 4], rawCov[i * 9 + 8]);
          sigma = Math.sqrt(Math.max(dmax, 1e-6));
        }
        radiusArr[i] = Math.max(0.005, Math.min(50, Number.isFinite(sigma) ? sigma : 0.05)) * 2.5;
      }

      const geom = new THREE.BufferGeometry();
      geom.setAttribute("position", new THREE.BufferAttribute(positions, 3));
      geom.setAttribute("color", new THREE.BufferAttribute(colors, 3));
      geom.setAttribute("aOpacity", new THREE.BufferAttribute(opacityArr, 1));
      geom.setAttribute("aRadius", new THREE.BufferAttribute(radiusArr, 1));

      const mat = new THREE.ShaderMaterial({
        vertexColors: true,
        transparent: true,
        depthWrite: false,
        uniforms: {
          uViewportHeight: {
            value: typeof globalThis.innerHeight === "number" ? globalThis.innerHeight : 720,
          },
          uSelected: { value: item.selected ? 1.0 : 0.0 },
        },
        vertexShader: `
          attribute float aOpacity;
          attribute float aRadius;
          varying vec3 vColor;
          varying float vOpacity;
          uniform float uViewportHeight;
          uniform float uSelected;
          void main() {
            vColor = mix(color, vec3(0.447, 0.643, 0.863), uSelected * 0.45);
            vOpacity = aOpacity;
            vec4 mvPosition = modelViewMatrix * vec4(position, 1.0);
            float dist = max(0.05, -mvPosition.z);
            gl_PointSize = clamp((aRadius * 2.0 * uViewportHeight) / dist, 2.0, 256.0);
            gl_Position = projectionMatrix * mvPosition;
          }
        `,
        fragmentShader: `
          varying vec3 vColor;
          varying float vOpacity;
          void main() {
            vec2 uv = gl_PointCoord * 2.0 - 1.0;
            float r2 = dot(uv, uv);
            if (r2 > 1.0) discard;
            float alpha = vOpacity * exp(-3.125 * r2);
            if (alpha < 0.005) discard;
            gl_FragColor = vec4(vColor, alpha);
          }
        `,
      });
      replaceChild(group, new THREE.Points(geom, mat));
    },
    (item, group) => {
      const child = group.children[0];
      if (child instanceof THREE.Points && child.material instanceof THREE.ShaderMaterial) {
        child.material.uniforms.uSelected.value = item.selected ? 1.0 : 0.0;
      }
    },
    (item) =>
      `${asBlob(item.properties.centers)?.hash ?? ""}:${
        asBlob(item.properties.rgbs)?.hash ?? ""
      }:${asBlob(item.properties.opacities)?.hash ?? ""}:${
        asBlob(item.properties.covariances)?.hash ?? ""
      }`,
  );
}

function createImageEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  return createAsyncBlobEntry(
    initial,
    blobCache,
    async (item, group, cache, isStale) => {
      const dataBlob = asBlob(item.properties.data);
      if (!dataBlob) return;
      const bytes = await cache.getBytes(dataBlob.hash);
      if (isStale()) return;

      const width = Math.max(0.01, asNumber(item.properties.render_width, 1));
      const height = Math.max(0.01, asNumber(item.properties.render_height, 1));
      const geom = new THREE.PlaneGeometry(width, height);
      const mat = new THREE.MeshBasicMaterial({ side: THREE.DoubleSide });
      if (typeof createImageBitmap === "function") {
        const format = asString(item.properties.format, "png");
        const copied = new Uint8Array(bytes.byteLength);
        copied.set(bytes);
        const bitmap = await createImageBitmap(
          new Blob([copied], { type: `image/${format}` }),
        );
        if (isStale()) {
          bitmap.close();
          geom.dispose();
          mat.dispose();
          return;
        }
        const tex = new THREE.Texture(bitmap);
        tex.needsUpdate = true;
        mat.map = tex;
        mat.needsUpdate = true;
      }
      replaceChild(group, new THREE.Mesh(geom, mat));
    },
    undefined,
    (item) =>
      `${asBlob(item.properties.data)?.hash ?? ""}:${
        asNumber(item.properties.render_width, 1)
      }:${asNumber(item.properties.render_height, 1)}`,
  );
}

function createGlbEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  return createAsyncBlobEntry(
    initial,
    blobCache,
    async (item, group, cache, isStale) => {
      const dataBlob = asBlob(item.properties.data);
      if (!dataBlob) return;
      const bytes = await cache.getBytes(dataBlob.hash);
      if (isStale()) return;

      const { GLTFLoader } = await import("three-stdlib");
      if (isStale()) return;
      const copy = new Uint8Array(bytes.byteLength);
      copy.set(bytes);
      const gltf = await new GLTFLoader().parseAsync(copy.buffer, "");
      if (isStale()) {
        disposeTree(gltf.scene);
        return;
      }
      const scale = Math.max(0.0001, asNumber(item.properties.scale, 1));
      gltf.scene.scale.set(scale, scale, scale);
      replaceChild(group, gltf.scene);
    },
    undefined,
    (item) =>
      `${asBlob(item.properties.data)?.hash ?? ""}:${
        asNumber(item.properties.scale, 1)
      }`,
  );
}

export function createLayer1ObjectEntry(
  initial: ProjectedDocumentObject,
  blobCache: BlobCache | null,
): Layer1ObjectEntry {
  switch (initial.type) {
    case "cube":
    case "box":
    case "icosphere":
    case "cylinder":
      return createPrimitiveEntry(initial);
    case "frame":
      return createFrameEntry(initial);
    case "grid":
      return createGridEntry(initial);
    case "camera_frustum":
      return createCameraFrustumEntry(initial, blobCache);
    case "label":
      return createLabelEntry(initial);
    case "light_directional":
    case "light_ambient":
    case "light_hemisphere":
    case "light_point":
    case "light_spot":
      return createLightEntry(initial);
    case "mesh":
      return createMeshEntry(initial, blobCache);
    case "point_cloud":
      return createPointCloudEntry(initial, blobCache);
    case "line_segments":
      return createLineSegmentsEntry(initial, blobCache);
    case "spline_catmull_rom":
    case "spline_cubic_bezier":
      return createSplineEntry(initial, blobCache);
    case "gaussian_splats":
      return createGaussianSplatsEntry(initial, blobCache);
    case "image":
      return createImageEntry(initial, blobCache);
    case "glb":
      return createGlbEntry(initial, blobCache);
    default: {
      const placeholder = new THREE.Group();
      placeholder.matrixAutoUpdate = false;
      tagTree(placeholder, initial.id);
      return {
        type: initial.type,
        object: placeholder,
        update: () => {},
        dispose: () => {},
      };
    }
  }
}
