import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  createCatmullRomSpline,
  createCubicBezierSpline,
} from "./curveFactories.ts";
import { tryExtractedFactory } from "./index.ts";

function asBytes(values: Float32Array): Uint8Array<ArrayBuffer> {
  const buffer = new ArrayBuffer(values.byteLength);
  new Uint8Array(buffer).set(
    new Uint8Array(values.buffer, values.byteOffset, values.byteLength),
  );
  return new Uint8Array(buffer) as Uint8Array<ArrayBuffer>;
}

Deno.test("createCatmullRomSpline generates a line with configured color", () => {
  const object = createCatmullRomSpline({
    type: "CatmullRomSplineMessage",
    name: "/curve",
    scene_id: "",
    props: {
      points: asBytes(
        new Float32Array([
          0,
          0,
          0,
          1,
          1,
          0,
          2,
          0,
          0,
        ]),
      ),
      curve_type: "centripetal",
      tension: 0.5,
      closed: false,
      line_width: 2,
      color: [255, 128, 0],
      segments: 8,
    },
  }).makeObject() as THREE.Line;

  assert(object.material instanceof THREE.LineBasicMaterial);
  assertEquals(object.material.color.getHex(), 0xff8000);
  assertEquals(object.geometry.getAttribute("position").count, 9);
});

Deno.test("createCubicBezierSpline chains segment samples into one line", () => {
  const object = createCubicBezierSpline({
    type: "CubicBezierSplineMessage",
    name: "/bezier",
    scene_id: "",
    props: {
      points: asBytes(
        new Float32Array([
          0,
          0,
          0,
          1,
          0,
          0,
          2,
          0,
          0,
        ]),
      ),
      control_points: asBytes(
        new Float32Array([
          0.25,
          1,
          0,
          0.75,
          1,
          0,
          1.25,
          -1,
          0,
          1.75,
          -1,
          0,
        ]),
      ),
      line_width: 1,
      color: [0, 200, 255],
      segments: 4,
    },
  }).makeObject() as THREE.Line;

  assert(object.material instanceof THREE.LineBasicMaterial);
  assertEquals(object.material.color.getHex(), 0x00c8ff);
  assertEquals(object.geometry.getAttribute("position").count, 10);
});

Deno.test("tryExtractedFactory dispatches extracted curve node types", () => {
  const messages = [
    {
      type: "CatmullRomSplineMessage",
      name: "/curve",
      scene_id: "",
      props: {
        points: asBytes(
          new Float32Array([
            0,
            0,
            0,
            1,
            1,
            0,
          ]),
        ),
        curve_type: "centripetal" as const,
        tension: 0.5,
        closed: false,
        line_width: 1,
        color: [255, 0, 0] as [number, number, number],
        segments: 2,
      },
    },
    {
      type: "CubicBezierSplineMessage",
      name: "/bezier",
      scene_id: "",
      props: {
        points: asBytes(
          new Float32Array([
            0,
            0,
            0,
            1,
            0,
            0,
          ]),
        ),
        control_points: asBytes(
          new Float32Array([
            0.25,
            0.5,
            0,
            0.75,
            0.5,
            0,
          ]),
        ),
        line_width: 1,
        color: [0, 255, 0] as [number, number, number],
        segments: 2,
      },
    },
  ] as const;

  for (const message of messages) {
    assert(tryExtractedFactory(message as never) !== null);
  }
});
