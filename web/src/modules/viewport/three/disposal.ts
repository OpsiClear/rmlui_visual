import * as THREE from "three";

function isDisposable(
  value: unknown,
): value is { dispose: () => void } {
  return typeof value === "object" &&
    value !== null &&
    "dispose" in value &&
    typeof (value as { dispose?: unknown }).dispose === "function";
}

function isTroikaTextDisposable(
  value: unknown,
): value is { isTroikaText: true; dispose: () => void } {
  return typeof value === "object" &&
    value !== null &&
    "isTroikaText" in value &&
    (value as { isTroikaText?: unknown }).isTroikaText === true &&
    isDisposable(value);
}

function closeTextureBitmap(tex: THREE.Texture | null | undefined): void {
  const image = tex?.image as { close?: unknown } | null | undefined;
  if (image && typeof image.close === "function") {
    try {
      (image as { close: () => void }).close();
    } catch {
      // Ignore already-closed ImageBitmap.
    }
    if (tex) tex.image = null;
  }
}

function disposeTexture(
  tex: THREE.Texture,
  disposed: Set<THREE.Texture>,
): void {
  if (disposed.has(tex)) return;
  disposed.add(tex);
  closeTextureBitmap(tex);
  tex.dispose();
}

function disposeMaterialResources(material: THREE.Material): void {
  const seen = new Set<THREE.Texture>();
  const record = material as unknown as Record<string, unknown>;
  for (const key of Object.keys(material)) {
    const val = record[key];
    if (val instanceof THREE.Texture) {
      disposeTexture(val, seen);
    }
  }
  if ("uniforms" in material && material.uniforms && typeof material.uniforms === "object") {
    const uniforms = material.uniforms as Record<string, { value?: unknown } | undefined>;
    for (const key of Object.keys(uniforms)) {
      const val = uniforms[key]?.value;
      if (val instanceof THREE.Texture) {
        disposeTexture(val, seen);
      } else if (Array.isArray(val)) {
        for (const item of val) {
          if (item instanceof THREE.Texture) disposeTexture(item, seen);
        }
      }
    }
  }
  material.dispose();
}

export function disposeObject3DResources(obj: THREE.Object3D): void {
  obj.traverse((child) => {
    if (isTroikaTextDisposable(child)) {
      child.dispose();
      return;
    }

    if ("geometry" in child && isDisposable(child.geometry)) {
      child.geometry.dispose();
    }

    if ("material" in child) {
      const materialValue = child.material;
      if (Array.isArray(materialValue)) {
        materialValue.forEach((material) => disposeMaterialResources(material));
      } else if (materialValue instanceof THREE.Material) {
        disposeMaterialResources(materialValue);
      }
    }

    if ("shadow" in child && isDisposable(child.shadow)) {
      child.shadow.dispose();
    }
  });
}
