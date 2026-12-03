/**
 * Keyboard controls hook for SolidJS
 * Provides WASD + Arrow key camera navigation
 */
import { createSignal, onCleanup, onMount } from "solid-js";
import { useFrame } from "../three/useFrame.ts";
import {
  applyPressedCameraKeys,
  type CameraKeyboardCode,
  clearPressedCameraKeys,
  type KeyboardNavigableCameraControl,
  releasePressedCameraKey,
  trackPressedCameraKey,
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

  const syncKeyboardCrosshairCounter = () => {
    setKeyboardCrosshairCounter(pressedKeys.size);
  };

  useFrame((_, delta) => {
    applyPressedCameraKeys({
      control: getCameraControl(),
      deltaSeconds: delta,
      pressedKeys,
    });
  });

  onMount(() => {
    const handleKeyDown = (event: KeyboardEvent) => {
      if (
        trackPressedCameraKey({
          activeElement: document.activeElement,
          code: event.code,
          pressedKeys,
          repeat: event.repeat,
          target: event.target as HTMLElement | null,
        })
      ) {
        syncKeyboardCrosshairCounter();
      }
    };

    const handleKeyUp = (event: KeyboardEvent) => {
      if (
        releasePressedCameraKey({
          code: event.code,
          pressedKeys,
        })
      ) {
        syncKeyboardCrosshairCounter();
      }
    };

    const handleBlur = () => {
      if (clearPressedCameraKeys(pressedKeys)) {
        syncKeyboardCrosshairCounter();
      }
    };

    document.addEventListener("keydown", handleKeyDown);
    document.addEventListener("keyup", handleKeyUp);
    globalThis.addEventListener("blur", handleBlur);

    // Cleanup on unmount
    onCleanup(() => {
      document.removeEventListener("keydown", handleKeyDown);
      document.removeEventListener("keyup", handleKeyUp);
      globalThis.removeEventListener("blur", handleBlur);
      clearPressedCameraKeys(pressedKeys);
      syncKeyboardCrosshairCounter();
    });
  });

  return keyboardCrosshairCounter;
}
