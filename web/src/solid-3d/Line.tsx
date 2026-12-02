/** Adapted from: https://github.com/pmndrs/drei/blob/d5ee73265a49d59ab87aab0fad89e997e5495daa/src/core/Line.tsx
 *
 * But takes typed arrays as input instead of vanilla arrays.
 * Ported to SolidJS with imperative Three.js object creation.
 */

import {
  createComponent,
  createEffect,
  createMemo,
  onCleanup,
  useContext,
} from "solid-js";
import * as THREE from "three";
import { ColorRepresentation } from "three";
import { Object3DContext } from "../three/Object3DContext.tsx";
import { useThree } from "../three/useThree.ts";
import {
  Line2,
  LineGeometry,
  LineMaterial,
  LineMaterialParameters,
  LineSegments2,
  LineSegmentsGeometry,
} from "three-stdlib";
import type { LineSegmentsMessage } from "../WebsocketMessages.ts";

export type LineProps = {
  points: Float32Array; // length must be n * 3
  vertexColors?: Uint8Array; // length must be n * 3, values 0-255 for RGB
  lineWidth?: number;
  segments?: boolean;
  color?: ColorRepresentation;
  dashed?: boolean;
  ref?: (line: Line2 | LineSegments2) => void;
} & Omit<LineMaterialParameters, "vertexColors" | "color">;

export function Line(props: LineProps) {
  const { scene, size } = useThree();
  const parent = useContext(Object3DContext);

  const lineObject = createMemo(() =>
    props.segments ? new LineSegments2() : new Line2()
  );

  const lineMaterial = new LineMaterial();
  const itemSize = 3; // Always using RGB colors (3 components)

  createEffect(() => {
    const line = lineObject();
    const currentParent = parent || scene;
    currentParent.add(line);
    props.ref?.(line);

    onCleanup(() => {
      line.removeFromParent();
    });
  });

  createEffect(() => {
    const line = lineObject();
    const geom = props.segments
      ? new LineSegmentsGeometry()
      : new LineGeometry();

    // points is already a Float32Array of [x,y,z] values
    geom.setPositions(props.points);

    if (props.vertexColors) {
      // Convert Uint8Array (0-255) to Float32Array (0-1)
      const normalizedColors = new Float32Array(props.vertexColors).map(
        (c) => c / 255,
      );
      geom.setColors(normalizedColors, itemSize);
    }

    line.geometry = geom;
    line.material = lineMaterial;
    line.computeLineDistances();

    onCleanup(() => {
      geom.dispose();
    });
  });

  createEffect(() => {
    if (props.dashed) {
      lineMaterial.defines.USE_DASH = "";
    } else {
      // Setting lineMaterial.defines.USE_DASH to undefined is apparently not sufficient.
      delete lineMaterial.defines.USE_DASH;
    }
    lineMaterial.needsUpdate = true;
  });

  createEffect(() => {
    const color = props.vertexColors ? 0xffffff : (props.color ?? 0xffffff);

    lineMaterial.color.set(color as ColorRepresentation);
    lineMaterial.vertexColors = Boolean(props.vertexColors);
    lineMaterial.resolution.set(size.width, size.height);
    lineMaterial.linewidth = props.lineWidth ?? 1;
    lineMaterial.dashed = props.dashed ?? false;
    lineMaterial.transparent = false;
  });

  onCleanup(() => {
    lineMaterial.dispose();
  });

  // Return null - objects are managed imperatively
  return null;
}

// Wrapper component for LineSegments that handles color broadcasting.
export function LineSegments(
  props: LineSegmentsMessage & { ref?: (group: THREE.Group) => void },
) {
  const { scene } = useThree();
  const parent = useContext(Object3DContext);
  const group = new THREE.Group();

  // Convert buffer views to typed arrays.
  const pointsArray = createMemo(
    () =>
      new Float32Array(
        props.props.points.buffer.slice(
          props.props.points.byteOffset,
          props.props.points.byteOffset + props.props.points.byteLength,
        ),
      ),
  );

  const colorArray = createMemo(
    () =>
      new Uint8Array(
        props.props.colors.buffer.slice(
          props.props.colors.byteOffset,
          props.props.colors.byteOffset + props.props.colors.byteLength,
        ),
      ),
  );

  // Handle uniform color vs per-vertex colors.
  const colorData = createMemo(() => {
    const colors = colorArray();
    if (colors.length === 3) {
      // Uniform color: convert RGB uint8 to hex number.
      return {
        color: (colors[0] << 16) | (colors[1] << 8) | colors[2],
        vertexColors: undefined,
      };
    } else {
      // Per-vertex colors.
      return {
        color: undefined,
        vertexColors: colors,
      };
    }
  });

  createEffect(() => {
    const currentParent = parent || scene;
    currentParent.add(group);
    props.ref?.(group);

    onCleanup(() => {
      group.removeFromParent();
    });
  });

  return createComponent(Object3DContext.Provider, {
    value: group,
    get children() {
      return createComponent(Line, {
        points: pointsArray(),
        lineWidth: props.props.line_width,
        color: colorData().color,
        vertexColors: colorData().vertexColors,
        segments: true,
      });
    },
  });
}
