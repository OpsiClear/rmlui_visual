/**
 * Keyboard controls hook for SolidJS
 * Provides WASD + Arrow key camera navigation
 */
import { createSignal, onCleanup, onMount } from "solid-js";
import { useFrame } from "./three/useFrame.ts";
import { useThree } from "./three/useThree.ts";
import {
  applyPressedCameraKeys,
  bindCameraKeyboard,
  type CameraKeyboardCode,
  type KeyboardNavigableCameraControl,
} from "./keyboardControlUtils.ts";

/**
 * Hook to enable WASD and arrow key controls for camera navigation.
 * Returns a counter that indicates when keyboard navigation is active (for crosshair display).
 */
export function useKeyboardControls(
  getCameraControl: () => KeyboardNavigableCameraControl | null,
): () => number {
  const [keyboardCrosshairCounter, setKeyboardCrosshairCounter] = createSignal(
    0,
  );
  const pressedKeys = new Set<CameraKeyboardCode>();
  const three = useThree();

  useFrame((_, delta) => {
    if (!pressedKeys.size) return;
    applyPressedCameraKeys({
      control: getCameraControl(),
      deltaSeconds: delta,
      pressedKeys,
    });
  });

  onMount(() => {
    const surface = three.gl.domElement.parentElement;
    if (surface) {
      onCleanup(
        bindCameraKeyboard(surface, pressedKeys, setKeyboardCrosshairCounter, getCameraControl),
      );
    }
  });

  return keyboardCrosshairCounter;
}
