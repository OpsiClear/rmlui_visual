// SolidJS 3D scene components for the viser client.
// These components are designed to work with imperative Three.js object creation
// rather than JSX-based scene rendering.

export { Line, LineSegments } from "./Line.tsx";
export type { LineProps } from "./Line.tsx";

export { Billboard } from "./Billboard.tsx";
export type { BillboardProps } from "./Billboard.tsx";

export { Outlines, OutlinesMaterial } from "./Outlines.tsx";

export { OutlinesIfHovered } from "./OutlinesIfHovered.tsx";

export { SynchronizedCameraControls } from "./CameraControls.tsx";

export { SceneNodeThreeObject, SceneTree } from "./SceneTree.tsx";
export type { UseSceneTree } from "./SceneTree.tsx";
