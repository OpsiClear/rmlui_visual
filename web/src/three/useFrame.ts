import { onCleanup } from "solid-js";
import type { ThreeState } from "./ThreeContext.tsx";
import { useThree } from "./useThree.ts";
import type { FrameLoopErrorHandler } from "./frameLoop.ts";

export type FrameCallback = (state: ThreeState, delta: number) => void;

/**
 * Register a callback to run on each animation frame.
 * @param callback - Function to run each frame with (state, delta) parameters
 * @param priority - Optional priority (lower runs first, default 0)
 */
export function useFrame(callback: FrameCallback, priority = 0) {
  const { frameLoop } = useThree();
  const unregister = frameLoop.register(callback, priority);
  onCleanup(unregister);
}

/**
 * Execute all registered frame callbacks.
 * Called internally by the Canvas component.
 * @param delta - Time elapsed since last frame in seconds
 * @param state - Current Three.js state
 */
export function executeFrameCallbacks(
  delta: number,
  state: ThreeState,
  onError?: FrameLoopErrorHandler<ThreeState>,
) {
  state.frameLoop.execute(delta, state, onError);
}
