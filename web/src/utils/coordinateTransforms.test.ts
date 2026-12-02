/**
 * Tests for coordinate system conversion utilities.
 *
 * These tests verify consistency with the Python implementation by testing
 * against expected values generated from Python.
 *
 * To run: deno test src/utils/coordinateTransforms.test.ts
 */

import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  getRootRotationWxyz,
  getRootRotationXyzw,
  type Position,
  quaternionFromWxyz,
  quaternionToWxyz,
  type QuaternionWxyz,
  ROOT_ROTATION,
  threejsToViserPosition,
  threejsToViserQuaternion,
  viserToThreejsPosition,
  viserToThreejsQuaternion,
  wxyzToXyzw,
  xyzwToWxyz,
} from "./coordinateTransforms.ts";

const TOLERANCE = 1e-9;

function assertClose(actual: number, expected: number, msg?: string): void {
  const diff = Math.abs(actual - expected);
  if (diff > TOLERANCE) {
    throw new Error(
      `${
        msg || "Values not close"
      }: actual=${actual}, expected=${expected}, diff=${diff}`,
    );
  }
}

function assertArrayClose(
  actual: readonly number[],
  expected: readonly number[],
  msg?: string,
): void {
  assertEquals(actual.length, expected.length, `${msg}: length mismatch`);
  for (let i = 0; i < actual.length; i++) {
    assertClose(actual[i], expected[i], `${msg}[${i}]`);
  }
}

// Expected values from Python - these MUST match the Python implementation
// Root rotation: Euler(PI/2, PI, -PI/2) in XYZ intrinsic order
const EXPECTED_ROOT_WXYZ: QuaternionWxyz = [0.5, -0.5, 0.5, 0.5];
const EXPECTED_ROOT_XYZW = [-0.5, 0.5, 0.5, 0.5];

// Test cases from Python (coordinate_test_cases.json)
interface TestCase {
  name: string;
  viser_position: Position;
  viser_quaternion: QuaternionWxyz;
  expected_threejs_position: Position;
  expected_threejs_quaternion: QuaternionWxyz;
}

const TEST_CASES: TestCase[] = [
  {
    name: "origin_identity",
    viser_position: [0.0, 0.0, 0.0],
    viser_quaternion: [1.0, 0.0, 0.0, 0.0],
    expected_threejs_position: [0.0, 0.0, 0.0],
    expected_threejs_quaternion: [0.5, -0.5, 0.5, 0.5],
  },
  {
    name: "unit_x",
    viser_position: [1.0, 0.0, 0.0],
    viser_quaternion: [1.0, 0.0, 0.0, 0.0],
    expected_threejs_position: [0.0, 0.0, -1.0],
    expected_threejs_quaternion: [0.5, -0.5, 0.5, 0.5],
  },
  {
    name: "unit_y",
    viser_position: [0.0, 1.0, 0.0],
    viser_quaternion: [1.0, 0.0, 0.0, 0.0],
    expected_threejs_position: [-1.0, 0.0, 0.0],
    expected_threejs_quaternion: [0.5, -0.5, 0.5, 0.5],
  },
  {
    name: "unit_z",
    viser_position: [0.0, 0.0, 1.0],
    viser_quaternion: [1.0, 0.0, 0.0, 0.0],
    expected_threejs_position: [0.0, 1.0, 0.0],
    expected_threejs_quaternion: [0.5, -0.5, 0.5, 0.5],
  },
  {
    name: "arbitrary",
    viser_position: [1.0, 2.0, 3.0],
    viser_quaternion: [0.5, 0.5, 0.5, 0.5],
    expected_threejs_position: [-2.0, 3.0, -1.0],
    expected_threejs_quaternion: [0.0, 0.0, 1.0, 0.0],
  },
  {
    name: "negative",
    viser_position: [-1.0, -2.0, -3.0],
    viser_quaternion: [1.0, 0.0, 0.0, 0.0],
    expected_threejs_position: [2.0, -3.0, 1.0],
    expected_threejs_quaternion: [0.5, -0.5, 0.5, 0.5],
  },
];

// Tests
Deno.test("Root rotation matches Python", () => {
  const wxyz = getRootRotationWxyz();
  assertArrayClose(wxyz, EXPECTED_ROOT_WXYZ, "root rotation wxyz");
});

Deno.test("Root rotation xyzw matches Python", () => {
  const xyzw = getRootRotationXyzw();
  assertArrayClose(xyzw, EXPECTED_ROOT_XYZW, "root rotation xyzw");
});

Deno.test("Root rotation is unit quaternion", () => {
  const norm = Math.sqrt(
    ROOT_ROTATION.x ** 2 +
      ROOT_ROTATION.y ** 2 +
      ROOT_ROTATION.z ** 2 +
      ROOT_ROTATION.w ** 2,
  );
  assertClose(norm, 1.0, "root rotation norm");
});

Deno.test("wxyzToXyzw conversion", () => {
  const wxyz: QuaternionWxyz = [1.0, 2.0, 3.0, 4.0];
  const xyzw = wxyzToXyzw(wxyz);
  assertEquals(xyzw, [2.0, 3.0, 4.0, 1.0]);
});

Deno.test("xyzwToWxyz conversion", () => {
  const xyzw = [1.0, 2.0, 3.0, 4.0] as const;
  const wxyz = xyzwToWxyz(xyzw);
  assertEquals(wxyz, [4.0, 1.0, 2.0, 3.0]);
});

Deno.test("wxyz/xyzw roundtrip", () => {
  const original: QuaternionWxyz = [0.5, 0.5, 0.5, 0.5];
  const xyzw = wxyzToXyzw(original);
  const recovered = xyzwToWxyz(xyzw);
  assertArrayClose(recovered, original, "roundtrip");
});

Deno.test("quaternionFromWxyz creates correct quaternion", () => {
  const wxyz: QuaternionWxyz = [1.0, 0.0, 0.0, 0.0];
  const q = quaternionFromWxyz(wxyz);
  assertEquals(q.w, 1.0);
  assertEquals(q.x, 0.0);
  assertEquals(q.y, 0.0);
  assertEquals(q.z, 0.0);
});

Deno.test("quaternionToWxyz extracts correct values", () => {
  const wxyz: QuaternionWxyz = [0.5, 0.5, 0.5, 0.5];
  const q = quaternionFromWxyz(wxyz);
  const recovered = quaternionToWxyz(q);
  assertArrayClose(recovered, wxyz, "quaternion roundtrip");
});

// Test position transforms against Python expected values
for (const tc of TEST_CASES) {
  Deno.test(`Position transform: ${tc.name}`, () => {
    const threejsPos = viserToThreejsPosition(tc.viser_position);
    assertArrayClose(
      threejsPos,
      tc.expected_threejs_position,
      `${tc.name} position`,
    );
  });
}

// Test quaternion transforms against Python expected values
for (const tc of TEST_CASES) {
  Deno.test(`Quaternion transform: ${tc.name}`, () => {
    const threejsQuat = viserToThreejsQuaternion(tc.viser_quaternion);
    assertArrayClose(
      threejsQuat,
      tc.expected_threejs_quaternion,
      `${tc.name} quaternion`,
    );
  });
}

// Test roundtrip
for (const tc of TEST_CASES) {
  Deno.test(`Position roundtrip: ${tc.name}`, () => {
    const threejsPos = viserToThreejsPosition(tc.viser_position);
    const recovered = threejsToViserPosition(threejsPos);
    assertArrayClose(
      recovered,
      tc.viser_position,
      `${tc.name} position roundtrip`,
    );
  });

  Deno.test(`Quaternion roundtrip: ${tc.name}`, () => {
    const threejsQuat = viserToThreejsQuaternion(tc.viser_quaternion);
    const recovered = threejsToViserQuaternion(threejsQuat);
    assertArrayClose(
      recovered,
      tc.viser_quaternion,
      `${tc.name} quaternion roundtrip`,
    );
  });
}

// Test magnitude preservation
Deno.test("Position magnitude preserved", () => {
  const positions: Position[] = [
    [1.0, 0.0, 0.0],
    [0.0, 1.0, 0.0],
    [0.0, 0.0, 1.0],
    [1.0, 2.0, 3.0],
  ];

  for (const pos of positions) {
    const originalMag = Math.sqrt(pos[0] ** 2 + pos[1] ** 2 + pos[2] ** 2);
    const threejsPos = viserToThreejsPosition(pos);
    const threejsMag = Math.sqrt(
      threejsPos[0] ** 2 + threejsPos[1] ** 2 + threejsPos[2] ** 2,
    );
    assertClose(originalMag, threejsMag, `magnitude for ${pos}`);
  }
});

// Test quaternion unit preservation
Deno.test("Quaternion unit preserved", () => {
  const quaternions: QuaternionWxyz[] = [
    [1.0, 0.0, 0.0, 0.0],
    [Math.SQRT1_2, Math.SQRT1_2, 0.0, 0.0],
    [0.5, 0.5, 0.5, 0.5],
  ];

  for (const q of quaternions) {
    const threejsQ = viserToThreejsQuaternion(q);
    const norm = Math.sqrt(
      threejsQ[0] ** 2 + threejsQ[1] ** 2 + threejsQ[2] ** 2 + threejsQ[3] ** 2,
    );
    assertClose(norm, 1.0, `quaternion norm for ${q}`);
  }
});

console.log("All coordinate transform tests passed!");
