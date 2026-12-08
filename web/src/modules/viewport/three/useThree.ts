import { useContext } from "solid-js";
import { ThreeContext, type ThreeState } from "./ThreeContext.tsx";

/**
 * Access Three.js state from within a Canvas component.
 * @throws Error if called outside of a Canvas component
 * @returns The current Three.js state (renderer, scene, camera, etc.)
 */
export function useThree(): ThreeState {
  const context = useContext(ThreeContext);

  if (!context) {
    throw new Error(
      "useThree must be called within a Canvas component. " +
        "Make sure your component is a child of <Canvas>.",
    );
  }

  return context;
}
