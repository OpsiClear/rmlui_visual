import * as THREE from "three";

const MATERIAL_TEXTURE_KEYS = [
  "map",
  "lightMap",
  "bumpMap",
  "normalMap",
  "specularMap",
  "envMap",
  "alphaMap",
  "aoMap",
  "displacementMap",
  "emissiveMap",
  "gradientMap",
  "metalnessMap",
  "roughnessMap",
] as const;

type MaterialWithTextureSlots = THREE.Material & Partial<
  Record<(typeof MATERIAL_TEXTURE_KEYS)[number], THREE.Texture | null>
>;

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

function disposeMaterialResources(material: THREE.Material): void {
  const texturedMaterial = material as MaterialWithTextureSlots;
  for (const key of MATERIAL_TEXTURE_KEYS) {
    texturedMaterial[key]?.dispose();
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
