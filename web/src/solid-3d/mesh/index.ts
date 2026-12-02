/**
 * SolidJS Mesh Components Index
 *
 * Re-exports all ported mesh components for the viser 3D client.
 */

// Utilities
export * from "./MeshUtils.tsx";
export { useGlbLoader } from "./GlbLoaderUtils.tsx";

// Basic mesh components
export { BasicMesh } from "./BasicMesh.tsx";
export { BoxMesh } from "./BoxMesh.tsx";
export { IcosphereMesh } from "./IcosphereMesh.tsx";

// Batched mesh components
export { BatchedMeshBase } from "./BatchedMeshBase.tsx";
export { BatchedMesh } from "./BatchedMesh.tsx";
export { BatchedMeshHoverOutlines } from "./BatchedMeshHoverOutlines.tsx";
export { BatchedGlbAsset } from "./BatchedGlbAsset.tsx";

// GLB/GLTF components
export { SingleGlbAsset } from "./SingleGlbAsset.tsx";
export { SkinnedMesh } from "./SkinnedMesh.tsx";
