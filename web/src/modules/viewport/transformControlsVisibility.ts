export interface TransformControlsVisibilityTarget {
  visible: boolean;
}

export function syncTransformControlsVisibility(
  controls: TransformControlsVisibilityTarget,
  isVisible: boolean,
) {
  controls.visible = isVisible;
  const maybeGizmoOwner = controls as TransformControlsVisibilityTarget & {
    gizmo?: { visible: boolean } | null;
  };
  if (maybeGizmoOwner.gizmo) {
    maybeGizmoOwner.gizmo.visible = isVisible;
  }
}
