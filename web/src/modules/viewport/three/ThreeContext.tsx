import { createContext } from "solid-js";
import * as THREE from "three";
import type { FrameLoop } from "./frameLoop.ts";

export interface ThreeState {
  gl: THREE.WebGLRenderer;
  scene: THREE.Scene;
  camera: THREE.PerspectiveCamera;
  size: { width: number; height: number };
  clock: THREE.Clock;
  frameLoop: FrameLoop<ThreeState>;
}

export const ThreeContext = createContext<ThreeState>();
