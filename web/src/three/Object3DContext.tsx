import { createContext, useContext } from "solid-js";
import * as THREE from "three";

/**
 * Context that provides the current parent Object3D for nested components.
 * This allows components to attach themselves to the scene graph hierarchy.
 */
export const Object3DContext = createContext<THREE.Object3D | null>(null);

/**
 * Hook to access the parent Object3D.
 */
export function useParent() {
  return useContext(Object3DContext);
}
