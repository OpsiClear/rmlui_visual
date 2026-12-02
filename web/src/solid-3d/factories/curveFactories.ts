/**
 * Curve scene node factories.
 *
 * Handles: CatmullRomSpline, CubicBezierSpline.
 */
import * as THREE from "three";

import type {
  CatmullRomSplineMessage,
  CubicBezierSplineMessage,
} from "../../WebsocketMessages.ts";
import { type ObjectFactoryResult, rgbToInt } from "./factoryUtils.ts";

export function createCatmullRomSpline(
  message: CatmullRomSplineMessage,
): ObjectFactoryResult {
  return {
    makeObject: () => {
      const props = message.props;
      const pointsData = props.points;
      const pointsView = new DataView(
        pointsData.buffer,
        pointsData.byteOffset,
        pointsData.byteLength,
      );

      const numPoints = pointsData.byteLength / 12;
      const controlPoints: THREE.Vector3[] = [];
      for (let i = 0; i < numPoints; i++) {
        controlPoints.push(
          new THREE.Vector3(
            pointsView.getFloat32(i * 12, true),
            pointsView.getFloat32(i * 12 + 4, true),
            pointsView.getFloat32(i * 12 + 8, true),
          ),
        );
      }

      const curve = new THREE.CatmullRomCurve3(
        controlPoints,
        props.closed,
        props.curve_type,
        props.tension,
      );

      const segments = props.segments ?? Math.max(50, numPoints * 10);
      const curvePoints = curve.getPoints(segments);
      const geometry = new THREE.BufferGeometry().setFromPoints(curvePoints);
      const material = new THREE.LineBasicMaterial({
        color: rgbToInt(props.color),
        linewidth: props.line_width,
      });

      return new THREE.Line(geometry, material);
    },
  };
}

export function createCubicBezierSpline(
  message: CubicBezierSplineMessage,
): ObjectFactoryResult {
  return {
    makeObject: () => {
      const props = message.props;
      const pointsData = props.points;
      const controlData = props.control_points;

      const pointsView = new DataView(
        pointsData.buffer,
        pointsData.byteOffset,
        pointsData.byteLength,
      );
      const controlView = new DataView(
        controlData.buffer,
        controlData.byteOffset,
        controlData.byteLength,
      );

      const numPoints = pointsData.byteLength / 12;
      const allCurvePoints: THREE.Vector3[] = [];

      for (let i = 0; i < numPoints - 1; i++) {
        const p0 = new THREE.Vector3(
          pointsView.getFloat32(i * 12, true),
          pointsView.getFloat32(i * 12 + 4, true),
          pointsView.getFloat32(i * 12 + 8, true),
        );
        const p3 = new THREE.Vector3(
          pointsView.getFloat32((i + 1) * 12, true),
          pointsView.getFloat32((i + 1) * 12 + 4, true),
          pointsView.getFloat32((i + 1) * 12 + 8, true),
        );
        const p1 = new THREE.Vector3(
          controlView.getFloat32(i * 24, true),
          controlView.getFloat32(i * 24 + 4, true),
          controlView.getFloat32(i * 24 + 8, true),
        );
        const p2 = new THREE.Vector3(
          controlView.getFloat32(i * 24 + 12, true),
          controlView.getFloat32(i * 24 + 16, true),
          controlView.getFloat32(i * 24 + 20, true),
        );

        const curve = new THREE.CubicBezierCurve3(p0, p1, p2, p3);
        const segments = props.segments ?? 20;
        allCurvePoints.push(...curve.getPoints(segments));
      }

      const geometry = new THREE.BufferGeometry().setFromPoints(allCurvePoints);
      const material = new THREE.LineBasicMaterial({
        color: rgbToInt(props.color),
        linewidth: props.line_width,
      });

      return new THREE.Line(geometry, material);
    },
  };
}
