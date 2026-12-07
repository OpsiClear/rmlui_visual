// Custom Three.js wrapper for SolidJS
// This module provides Three.js integration without @react-three/fiber

export { Canvas } from "./Canvas.tsx";
export type { CanvasProps } from "./Canvas.tsx";
export { ThreeContext } from "./ThreeContext.tsx";
export type { ThreeState } from "./ThreeContext.tsx";
export { executeFrameCallbacks, useFrame } from "./useFrame.ts";
export type { FrameCallback } from "./useFrame.ts";
export { createFrameLoop } from "./frameLoop.ts";
export type { FrameLoop, FrameLoopCallback } from "./frameLoop.ts";
export { useThree } from "./useThree.ts";
