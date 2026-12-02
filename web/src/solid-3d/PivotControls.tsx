/**
 * PivotControls - Combined translate + rotate gizmo for viser
 *
 * Ported from @react-three/drei's PivotControls to vanilla Three.js + SolidJS.
 * Provides simultaneous translation and rotation handles.
 *
 * Architecture:
 * - AxisArrow: Cone + Line for translation along a single axis
 * - AxisRotator: Quarter-arc for rotation around an axis
 * - PlaneSlider: Small square for translation on a plane (XY, XZ, YZ)
 *
 * All interaction is handled via Three.js raycasting and pointer events.
 */

import * as THREE from "three";
import { Line2, LineGeometry, LineMaterial } from "three-stdlib";
import {
  findPivotComponentAncestor,
  PivotArrowGroup,
  type PivotComponentGroup,
  PivotRotatorGroup,
  PivotSliderGroup,
} from "./gizmoTypes.ts";

// Default colors (X=red, Y=green, Z=blue)
const DEFAULT_AXIS_COLORS: [number, number, number] = [
  0xff2060,
  0x20df80,
  0x2080ff,
];
const DEFAULT_HOVER_COLOR = 0xffff40;

// Geometry constants
const ARROW_CONE_RADIUS = 0.06;
const ARROW_CONE_HEIGHT = 0.15;
const ARROW_LINE_LENGTH = 0.85;
const ROTATION_ARC_RADIUS = 0.65;
const ROTATION_ARC_SEGMENTS = 32;
const PLANE_SLIDER_SIZE = 0.2;
const PLANE_SLIDER_OFFSET = 0.25;

// Direction vectors
const X_DIR = new THREE.Vector3(1, 0, 0);
const Y_DIR = new THREE.Vector3(0, 1, 0);
const Z_DIR = new THREE.Vector3(0, 0, 1);

export interface PivotControlsConfig {
  scale: number;
  lineWidth: number;
  fixed: boolean;
  depthTest: boolean;
  opacity: number;
  axisColors: [number, number, number];
  hoveredColor: number;
  disableAxes: boolean;
  disableSliders: boolean;
  disableRotations: boolean;
  activeAxes: [boolean, boolean, boolean];
  translationLimits?: [[number, number], [number, number], [number, number]];
  rotationLimits?: [[number, number], [number, number], [number, number]];
}

export interface PivotControlsCallbacks {
  onDragStart: () => void;
  onDrag: (position: THREE.Vector3, quaternion: THREE.Quaternion) => void;
  onDragEnd: () => void;
}

/**
 * Create an axis arrow for translation along a single axis.
 */
function createAxisArrow(
  axis: 0 | 1 | 2,
  direction: THREE.Vector3,
  config: PivotControlsConfig,
  resolution: THREE.Vector2,
): PivotArrowGroup {
  const group = new PivotArrowGroup();
  group.name = `axis_arrow_${axis}`;
  group.pivotAxis = axis;

  const scale = config.fixed ? 1 : config.scale;
  const color = config.axisColors[axis];

  // Create the cone (arrow head)
  const coneGeom = new THREE.ConeGeometry(
    ARROW_CONE_RADIUS * scale,
    ARROW_CONE_HEIGHT * scale,
    24,
  );
  const coneMat = new THREE.MeshBasicMaterial({
    color,
    transparent: true,
    opacity: config.opacity,
    depthTest: config.depthTest,
    side: THREE.DoubleSide,
  });
  const cone = new THREE.Mesh(coneGeom, coneMat);
  cone.name = "arrow_cone";

  // Position cone at the end of the arrow
  const conePosition = direction.clone().multiplyScalar(
    (ARROW_LINE_LENGTH + ARROW_CONE_HEIGHT / 2) * scale,
  );
  cone.position.copy(conePosition);

  // Rotate cone to point along direction
  const up = new THREE.Vector3(0, 1, 0);
  const quaternion = new THREE.Quaternion().setFromUnitVectors(up, direction);
  cone.quaternion.copy(quaternion);

  group.add(cone);

  // Create the line using Line2 for fat lines
  const lineGeom = new LineGeometry();
  const startPoint = new THREE.Vector3(0, 0, 0);
  const endPoint = direction.clone().multiplyScalar(ARROW_LINE_LENGTH * scale);
  lineGeom.setPositions([
    startPoint.x,
    startPoint.y,
    startPoint.z,
    endPoint.x,
    endPoint.y,
    endPoint.z,
  ]);

  const lineMat = new LineMaterial({
    color,
    linewidth: config.lineWidth,
    transparent: true,
    opacity: config.opacity,
    depthTest: config.depthTest,
    resolution,
  });

  const line = new Line2(lineGeom, lineMat);
  line.name = "arrow_line";
  line.computeLineDistances();
  group.add(line);

  // Create invisible hitbox for easier interaction
  const hitboxGeom = new THREE.CylinderGeometry(
    ARROW_CONE_RADIUS * 2 * scale,
    ARROW_CONE_RADIUS * 2 * scale,
    (ARROW_LINE_LENGTH + ARROW_CONE_HEIGHT) * scale,
    8,
  );
  const hitboxMat = new THREE.MeshBasicMaterial({
    visible: false,
  });
  const hitbox = new THREE.Mesh(hitboxGeom, hitboxMat);
  hitbox.name = "arrow_hitbox";

  // Position and rotate hitbox
  const hitboxCenter = direction.clone().multiplyScalar(
    (ARROW_LINE_LENGTH + ARROW_CONE_HEIGHT) / 2 * scale,
  );
  hitbox.position.copy(hitboxCenter);
  hitbox.quaternion.copy(quaternion);

  group.add(hitbox);

  // Store references for color updates
  group.coneMesh = cone;
  group.lineMesh = line;
  group.baseColor = color;

  return group;
}

/**
 * Create a rotation arc for rotation around an axis.
 */
function createAxisRotator(
  axis: 0 | 1 | 2,
  dir1: THREE.Vector3,
  dir2: THREE.Vector3,
  config: PivotControlsConfig,
  resolution: THREE.Vector2,
): PivotRotatorGroup {
  const group = new PivotRotatorGroup();
  group.name = `axis_rotator_${axis}`;
  group.pivotAxis = axis;

  const scale = config.fixed ? 1 : config.scale;
  const color = config.axisColors[axis];
  const r = ROTATION_ARC_RADIUS * scale;

  // Create arc points (quarter circle in the plane defined by dir1 and dir2)
  const arcPoints: number[] = [];
  for (let i = 0; i <= ROTATION_ARC_SEGMENTS; i++) {
    const angle = (i * Math.PI / 2) / ROTATION_ARC_SEGMENTS;
    const x = Math.cos(angle) * r;
    const y = Math.sin(angle) * r;
    // Transform to world space using dir1 and dir2 as basis
    const point = dir1.clone().multiplyScalar(x).add(
      dir2.clone().multiplyScalar(y),
    );
    arcPoints.push(point.x, point.y, point.z);
  }

  // Create the visible arc line
  const lineGeom = new LineGeometry();
  lineGeom.setPositions(arcPoints);

  const lineMat = new LineMaterial({
    color,
    linewidth: config.lineWidth,
    transparent: true,
    opacity: config.opacity,
    depthTest: config.depthTest,
    resolution,
  });

  const line = new Line2(lineGeom, lineMat);
  line.name = "rotator_arc";
  line.computeLineDistances();
  group.add(line);

  // Create invisible hitbox tube along the arc for easier interaction
  const tubeRadius = 0.04 * scale;
  const curve = new THREE.CatmullRomCurve3(
    Array.from({ length: ROTATION_ARC_SEGMENTS + 1 }, (_, i) => {
      const angle = (i * Math.PI / 2) / ROTATION_ARC_SEGMENTS;
      const x = Math.cos(angle) * r;
      const y = Math.sin(angle) * r;
      return dir1.clone().multiplyScalar(x).add(dir2.clone().multiplyScalar(y));
    }),
  );
  const tubeGeom = new THREE.TubeGeometry(
    curve,
    ROTATION_ARC_SEGMENTS,
    tubeRadius,
    8,
    false,
  );
  const tubeMat = new THREE.MeshBasicMaterial({ visible: false });
  const tube = new THREE.Mesh(tubeGeom, tubeMat);
  tube.name = "rotator_hitbox";
  group.add(tube);

  // Store references for color updates
  group.lineMesh = line;
  group.baseColor = color;
  group.dir1 = dir1.clone();
  group.dir2 = dir2.clone();

  return group;
}

/**
 * Create a plane slider for translation on a plane.
 */
function createPlaneSlider(
  axis: 0 | 1 | 2,
  dir1: THREE.Vector3,
  dir2: THREE.Vector3,
  config: PivotControlsConfig,
  resolution: THREE.Vector2,
): PivotSliderGroup {
  const group = new PivotSliderGroup();
  group.name = `plane_slider_${axis}`;
  group.pivotAxis = axis;

  const scale = config.fixed ? 1 : config.scale;
  const color = config.axisColors[axis];
  const size = PLANE_SLIDER_SIZE * scale;
  const offset = PLANE_SLIDER_OFFSET * scale;

  // Create the plane mesh
  const planeGeom = new THREE.PlaneGeometry(size, size);
  const planeMat = new THREE.MeshBasicMaterial({
    color,
    transparent: true,
    opacity: config.opacity * 0.5,
    depthTest: config.depthTest,
    side: THREE.DoubleSide,
  });
  const plane = new THREE.Mesh(planeGeom, planeMat);
  plane.name = "slider_plane";

  // Orient plane to lie in the dir1-dir2 plane
  const normal = dir1.clone().cross(dir2);
  const basis = new THREE.Matrix4().makeBasis(dir1, dir2, normal);
  plane.setRotationFromMatrix(basis);

  // Position at offset along both directions
  const position = dir1.clone().multiplyScalar(offset).add(
    dir2.clone().multiplyScalar(offset),
  );
  plane.position.copy(position);

  group.add(plane);

  // Create outline using Line2
  const outlinePoints: number[] = [];
  const corners = [
    new THREE.Vector3(-size / 2, -size / 2, 0),
    new THREE.Vector3(-size / 2, size / 2, 0),
    new THREE.Vector3(size / 2, size / 2, 0),
    new THREE.Vector3(size / 2, -size / 2, 0),
    new THREE.Vector3(-size / 2, -size / 2, 0), // Close the loop
  ];

  for (const corner of corners) {
    // Transform corner to world space
    const worldCorner = corner.clone().applyMatrix4(basis).add(position);
    outlinePoints.push(worldCorner.x, worldCorner.y, worldCorner.z);
  }

  const lineGeom = new LineGeometry();
  lineGeom.setPositions(outlinePoints);

  const lineMat = new LineMaterial({
    color,
    linewidth: config.lineWidth,
    transparent: true,
    opacity: config.opacity,
    depthTest: config.depthTest,
    resolution,
  });

  const outline = new Line2(lineGeom, lineMat);
  outline.name = "slider_outline";
  outline.computeLineDistances();
  group.add(outline);

  // Store references
  group.planeMesh = plane;
  group.lineMesh = outline;
  group.baseColor = color;
  group.dir1 = dir1.clone();
  group.dir2 = dir2.clone();

  return group;
}

/**
 * Calculate offset along a direction from pointer ray.
 */
function calculateAxisOffset(
  clickPoint: THREE.Vector3,
  direction: THREE.Vector3,
  rayOrigin: THREE.Vector3,
  rayDir: THREE.Vector3,
): number {
  const e1 = direction.dot(direction);
  const e2 = direction.dot(clickPoint) - direction.dot(rayOrigin);
  const e3 = direction.dot(rayDir);

  if (Math.abs(e3) < 1e-10) {
    return -e2 / e1;
  }

  const vec1 = rayDir.clone().multiplyScalar(e1 / e3).sub(direction);
  const vec2 = rayDir.clone().multiplyScalar(e2 / e3).add(rayOrigin).sub(
    clickPoint,
  );

  const offset = -vec1.dot(vec2) / vec1.dot(vec1);
  return offset;
}

/**
 * Calculate rotation angle from pointer ray intersection with plane.
 */
function calculateRotationAngle(
  clickPoint: THREE.Vector3,
  intersectionPoint: THREE.Vector3,
  origin: THREE.Vector3,
  e1: THREE.Vector3,
  e2: THREE.Vector3,
): number {
  const clickDir = clickPoint.clone().sub(origin);
  const intersectionDir = intersectionPoint.clone().sub(origin);

  const dote1e1 = e1.dot(e1);
  const dote2e2 = e2.dot(e2);

  const uClick = clickDir.dot(e1) / dote1e1;
  const vClick = clickDir.dot(e2) / dote2e2;
  const uIntersection = intersectionDir.dot(e1) / dote1e1;
  const vIntersection = intersectionDir.dot(e2) / dote2e2;

  const angleClick = Math.atan2(vClick, uClick);
  const angleIntersection = Math.atan2(vIntersection, uIntersection);

  return angleIntersection - angleClick;
}

/**
 * Main PivotControls class - creates and manages the combined gizmo.
 */
export class PivotControls extends THREE.Group {
  private config: PivotControlsConfig;
  private callbacks: PivotControlsCallbacks;
  private resolution: THREE.Vector2;

  private arrowGroups: PivotArrowGroup[] = [];
  private rotatorGroups: PivotRotatorGroup[] = [];
  private sliderGroups: PivotSliderGroup[] = [];

  private raycaster = new THREE.Raycaster();
  private hoveredObject: PivotComponentGroup | null = null;

  // Drag state
  private isDragging = false;
  private dragComponent: "arrow" | "rotator" | "slider" | null = null;
  private dragAxis: 0 | 1 | 2 = 0;
  private dragStartPoint = new THREE.Vector3();
  private dragStartPosition = new THREE.Vector3();
  private dragStartQuaternion = new THREE.Quaternion();
  private dragPlane = new THREE.Plane();
  private dragDirection = new THREE.Vector3();
  private dragDir1 = new THREE.Vector3();
  private dragDir2 = new THREE.Vector3();
  private cumulativeAngle = 0;

  // The actual transform we're manipulating
  public targetPosition = new THREE.Vector3();
  public targetQuaternion = new THREE.Quaternion();

  constructor(
    config: Partial<PivotControlsConfig> = {},
    callbacks: PivotControlsCallbacks,
    resolution: THREE.Vector2,
  ) {
    super();
    this.name = "PivotControls";

    this.config = {
      scale: config.scale ?? 1,
      lineWidth: config.lineWidth ?? 2,
      fixed: config.fixed ?? false,
      depthTest: config.depthTest ?? true,
      opacity: config.opacity ?? 1,
      axisColors: config.axisColors ?? DEFAULT_AXIS_COLORS,
      hoveredColor: config.hoveredColor ?? DEFAULT_HOVER_COLOR,
      disableAxes: config.disableAxes ?? false,
      disableSliders: config.disableSliders ?? false,
      disableRotations: config.disableRotations ?? false,
      activeAxes: config.activeAxes ?? [true, true, true],
      translationLimits: config.translationLimits,
      rotationLimits: config.rotationLimits,
    };

    this.callbacks = callbacks;
    this.resolution = resolution;

    this.createGizmo();
  }

  private createGizmo(): void {
    const { config, resolution } = this;

    // Clear existing
    this.arrowGroups = [];
    this.rotatorGroups = [];
    this.sliderGroups = [];

    // Create axis arrows (translation)
    if (!config.disableAxes) {
      const directions: [THREE.Vector3, THREE.Vector3, THREE.Vector3] = [
        X_DIR,
        Y_DIR,
        Z_DIR,
      ];
      for (let axis = 0; axis < 3; axis++) {
        if (config.activeAxes[axis]) {
          const arrow = createAxisArrow(
            axis as 0 | 1 | 2,
            directions[axis],
            config,
            resolution,
          );
          this.add(arrow);
          this.arrowGroups.push(arrow);
        }
      }
    }

    // Create rotation arcs
    if (!config.disableRotations) {
      // XY plane rotation (around Z)
      if (config.activeAxes[0] && config.activeAxes[1]) {
        const rotator = createAxisRotator(2, X_DIR, Y_DIR, config, resolution);
        this.add(rotator);
        this.rotatorGroups.push(rotator);
      }
      // XZ plane rotation (around Y)
      if (config.activeAxes[0] && config.activeAxes[2]) {
        const rotator = createAxisRotator(1, Z_DIR, X_DIR, config, resolution);
        this.add(rotator);
        this.rotatorGroups.push(rotator);
      }
      // YZ plane rotation (around X)
      if (config.activeAxes[1] && config.activeAxes[2]) {
        const rotator = createAxisRotator(0, Y_DIR, Z_DIR, config, resolution);
        this.add(rotator);
        this.rotatorGroups.push(rotator);
      }
    }

    // Create plane sliders
    if (!config.disableSliders) {
      // XY plane slider
      if (config.activeAxes[0] && config.activeAxes[1]) {
        const slider = createPlaneSlider(2, X_DIR, Y_DIR, config, resolution);
        this.add(slider);
        this.sliderGroups.push(slider);
      }
      // XZ plane slider
      if (config.activeAxes[0] && config.activeAxes[2]) {
        const slider = createPlaneSlider(1, X_DIR, Z_DIR, config, resolution);
        this.add(slider);
        this.sliderGroups.push(slider);
      }
      // YZ plane slider
      if (config.activeAxes[1] && config.activeAxes[2]) {
        const slider = createPlaneSlider(0, Y_DIR, Z_DIR, config, resolution);
        this.add(slider);
        this.sliderGroups.push(slider);
      }
    }
  }

  /**
   * Update colors based on hover state.
   */
  private updateHoverColors(hovered: THREE.Object3D | null): void {
    const allGroups: PivotComponentGroup[] = [
      ...this.arrowGroups,
      ...this.rotatorGroups,
      ...this.sliderGroups,
    ];

    for (const group of allGroups) {
      const isHovered = hovered &&
        (hovered === group || hovered.parent === group);
      const color = isHovered ? this.config.hoveredColor : group.baseColor;

      // Update line mesh color (all three group kinds carry one).
      (group.lineMesh.material as LineMaterial).color.setHex(color);

      if (group instanceof PivotArrowGroup) {
        group.coneMesh.material.color.setHex(color);
      } else if (group instanceof PivotSliderGroup) {
        group.planeMesh.material.color.setHex(color);
      }
    }
  }

  /**
   * Handle pointer move for hover detection and drag updates.
   */
  public onPointerMove(
    pointer: THREE.Vector2,
    camera: THREE.Camera,
  ): boolean {
    this.raycaster.setFromCamera(pointer, camera);

    if (this.isDragging) {
      this.handleDrag();
      return true;
    }

    // Check for hover
    const allGroups: PivotComponentGroup[] = [
      ...this.arrowGroups,
      ...this.rotatorGroups,
      ...this.sliderGroups,
    ];
    const intersects = this.raycaster.intersectObjects(allGroups, true);

    let newHovered: PivotComponentGroup | null = null;
    if (intersects.length > 0) {
      // Walk up to the first PivotComponentGroup ancestor.
      newHovered = findPivotComponentAncestor(intersects[0].object);
    }

    if (newHovered !== this.hoveredObject) {
      this.hoveredObject = newHovered;
      this.updateHoverColors(newHovered);
    }

    return newHovered !== null;
  }

  /**
   * Handle pointer down - start drag if on a component.
   */
  public onPointerDown(
    pointer: THREE.Vector2,
    camera: THREE.Camera,
  ): boolean {
    this.raycaster.setFromCamera(pointer, camera);

    const allGroups: PivotComponentGroup[] = [
      ...this.arrowGroups,
      ...this.rotatorGroups,
      ...this.sliderGroups,
    ];
    const intersects = this.raycaster.intersectObjects(allGroups, true);

    if (intersects.length === 0) {
      return false;
    }

    const obj = findPivotComponentAncestor(intersects[0].object);
    if (!obj) return false;

    this.isDragging = true;
    this.dragComponent = obj.pivotComponent;
    this.dragAxis = obj.pivotAxis;
    this.dragStartPoint.copy(intersects[0].point);
    this.dragStartPosition.copy(this.targetPosition);
    this.dragStartQuaternion.copy(this.targetQuaternion);

    // Set up drag plane/direction based on component type
    const worldMatrix = this.matrixWorld;
    const worldQuaternion = new THREE.Quaternion();
    worldMatrix.decompose(
      new THREE.Vector3(),
      worldQuaternion,
      new THREE.Vector3(),
    );

    if (obj instanceof PivotArrowGroup) {
      // For arrow, drag along the axis direction
      const directions = [X_DIR, Y_DIR, Z_DIR];
      this.dragDirection.copy(directions[this.dragAxis]).applyQuaternion(
        worldQuaternion,
      ).normalize();
    } else {
      // PivotRotatorGroup or PivotSliderGroup: we need the plane basis
      this.dragDir1.copy(obj.dir1).applyQuaternion(worldQuaternion).normalize();
      this.dragDir2.copy(obj.dir2).applyQuaternion(worldQuaternion).normalize();
      const normal = this.dragDir1.clone().cross(this.dragDir2).normalize();

      const origin = new THREE.Vector3();
      worldMatrix.decompose(
        origin,
        new THREE.Quaternion(),
        new THREE.Vector3(),
      );
      this.dragPlane.setFromNormalAndCoplanarPoint(normal, origin);
    }

    if (this.dragComponent === "rotator") {
      this.cumulativeAngle = 0;
    }

    this.callbacks.onDragStart();
    return true;
  }

  /**
   * Handle ongoing drag.
   */
  private handleDrag(): void {
    const ray = this.raycaster.ray;

    if (this.dragComponent === "arrow") {
      // Translate along axis
      const offset = calculateAxisOffset(
        this.dragStartPoint,
        this.dragDirection,
        ray.origin,
        ray.direction,
      );

      // Apply translation limits if configured
      let clampedOffset = offset;
      if (this.config.translationLimits) {
        const limits = this.config.translationLimits[this.dragAxis];
        const startValue = this.dragStartPosition.getComponent(this.dragAxis);
        const newValue = startValue + offset;
        clampedOffset = Math.max(limits[0], Math.min(limits[1], newValue)) -
          startValue;
      }

      this.targetPosition.copy(this.dragStartPosition).addScaledVector(
        this.dragDirection,
        clampedOffset,
      );
    } else if (this.dragComponent === "slider") {
      // Translate on plane
      const intersection = new THREE.Vector3();
      if (ray.intersectPlane(this.dragPlane, intersection)) {
        const delta = intersection.sub(this.dragStartPoint);
        // Decompose delta into dir1 and dir2 components
        const offset1 = delta.dot(this.dragDir1);
        const offset2 = delta.dot(this.dragDir2);

        // Map axis to the two affected translation axes
        const axisMap: Record<number, [number, number]> = {
          0: [1, 2], // YZ plane affects Y and Z
          1: [0, 2], // XZ plane affects X and Z
          2: [0, 1], // XY plane affects X and Y
        };
        const [axis1, axis2] = axisMap[this.dragAxis];

        this.targetPosition.copy(this.dragStartPosition);
        this.targetPosition.setComponent(
          axis1,
          this.dragStartPosition.getComponent(axis1) + offset1,
        );
        this.targetPosition.setComponent(
          axis2,
          this.dragStartPosition.getComponent(axis2) + offset2,
        );
      }
    } else if (this.dragComponent === "rotator") {
      // Rotate around axis
      const intersection = new THREE.Vector3();
      const origin = new THREE.Vector3();
      this.matrixWorld.decompose(
        origin,
        new THREE.Quaternion(),
        new THREE.Vector3(),
      );

      if (ray.intersectPlane(this.dragPlane, intersection)) {
        const angle = calculateRotationAngle(
          this.dragStartPoint,
          intersection,
          origin,
          this.dragDir1,
          this.dragDir2,
        );

        // Create rotation quaternion around the axis
        const axisVectors = [X_DIR, Y_DIR, Z_DIR];
        const rotationAxis = axisVectors[this.dragAxis];
        const worldQuaternion = new THREE.Quaternion();
        this.matrixWorld.decompose(
          new THREE.Vector3(),
          worldQuaternion,
          new THREE.Vector3(),
        );
        const worldAxis = rotationAxis.clone().applyQuaternion(worldQuaternion)
          .normalize();

        const deltaRotation = new THREE.Quaternion().setFromAxisAngle(
          worldAxis,
          angle,
        );
        this.targetQuaternion.copy(deltaRotation).multiply(
          this.dragStartQuaternion,
        );
      }
    }

    // Update gizmo's visual position immediately for responsive feel
    this.position.copy(this.targetPosition);
    this.quaternion.copy(this.targetQuaternion);

    this.callbacks.onDrag(this.targetPosition, this.targetQuaternion);
  }

  /**
   * Handle pointer up - end drag.
   */
  public onPointerUp(): void {
    if (this.isDragging) {
      this.isDragging = false;
      this.dragComponent = null;
      this.callbacks.onDragEnd();
    }
  }

  /**
   * Check if currently dragging.
   */
  public get dragging(): boolean {
    return this.isDragging;
  }

  /**
   * Update configuration.
   */
  public updateConfig(config: Partial<PivotControlsConfig>): void {
    Object.assign(this.config, config);
    // Recreate gizmo with new config
    this.clear();
    this.createGizmo();
  }

  /**
   * Set the target transform.
   */
  public setTransform(
    position: THREE.Vector3,
    quaternion: THREE.Quaternion,
  ): void {
    this.targetPosition.copy(position);
    this.targetQuaternion.copy(quaternion);
    this.position.copy(position);
    this.quaternion.copy(quaternion);
  }

  /**
   * Dispose all resources.
   */
  public dispose(): void {
    this.traverse((obj) => {
      // Line2 / LineSegments2 extend THREE.Mesh, so this branch covers all
      // pivot sub-element renderables (cones, planes, lines, hitboxes).
      if (obj instanceof THREE.Mesh) {
        obj.geometry.dispose();
        const material = obj.material as
          | THREE.Material
          | THREE.Material[];
        if (Array.isArray(material)) {
          for (const mat of material) {
            mat.dispose();
          }
        } else {
          material.dispose();
        }
      }
    });
    this.clear();
  }
}

export default PivotControls;
