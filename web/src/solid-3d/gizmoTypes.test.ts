import {
  assert,
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";
import { LineGeometry, LineMaterial } from "three-stdlib";
import { Line2 } from "three-stdlib";

import {
  asTransformControlsInternal,
  clearAttachedTransformControlsIf,
  findPivotComponentAncestor,
  getAttachedTransformControls,
  isPivotComponentGroup,
  PivotArrowGroup,
  PivotRotatorGroup,
  PivotSliderGroup,
  setAttachedTransformControls,
} from "./gizmoTypes.ts";

function makeLine(): Line2 {
  const geom = new LineGeometry();
  geom.setPositions([0, 0, 0, 1, 0, 0]);
  const mat = new LineMaterial({ color: 0xff0000 });
  return new Line2(geom, mat);
}

Deno.test("PivotArrowGroup is a THREE.Group with typed pivot metadata", () => {
  const group = new PivotArrowGroup();
  assert(group instanceof PivotArrowGroup);
  assert(group instanceof THREE.Group);
  assertEquals(group.pivotComponent, "arrow");

  group.pivotAxis = 1;
  group.baseColor = 0xff00ff;
  group.coneMesh = new THREE.Mesh(
    new THREE.ConeGeometry(1, 1, 8),
    new THREE.MeshBasicMaterial({ color: 0xff0000 }),
  );
  group.lineMesh = makeLine();

  assertEquals(group.pivotAxis, 1);
  assertEquals(group.baseColor, 0xff00ff);
  assert(group.coneMesh instanceof THREE.Mesh);
  assert(group.lineMesh instanceof Line2);
});

Deno.test("PivotRotatorGroup carries the basis directions", () => {
  const group = new PivotRotatorGroup();
  assert(group instanceof THREE.Group);
  assertEquals(group.pivotComponent, "rotator");

  group.pivotAxis = 2;
  group.baseColor = 0x00ff00;
  group.lineMesh = makeLine();
  group.dir1 = new THREE.Vector3(1, 0, 0);
  group.dir2 = new THREE.Vector3(0, 1, 0);

  assertEquals(group.pivotAxis, 2);
  assertEquals(group.dir1.x, 1);
  assertEquals(group.dir2.y, 1);
});

Deno.test("PivotSliderGroup combines plane mesh, outline, and basis directions", () => {
  const group = new PivotSliderGroup();
  assert(group instanceof THREE.Group);
  assertEquals(group.pivotComponent, "slider");

  group.pivotAxis = 0;
  group.baseColor = 0x0000ff;
  group.lineMesh = makeLine();
  group.planeMesh = new THREE.Mesh(
    new THREE.PlaneGeometry(1, 1),
    new THREE.MeshBasicMaterial({ color: 0x0000ff }),
  );
  group.dir1 = new THREE.Vector3(0, 1, 0);
  group.dir2 = new THREE.Vector3(0, 0, 1);

  assertEquals(group.pivotAxis, 0);
  assert(group.planeMesh.material instanceof THREE.MeshBasicMaterial);
});

Deno.test("isPivotComponentGroup discriminates pivot subclasses from plain groups", () => {
  assert(isPivotComponentGroup(new PivotArrowGroup()));
  assert(isPivotComponentGroup(new PivotRotatorGroup()));
  assert(isPivotComponentGroup(new PivotSliderGroup()));
  assertEquals(isPivotComponentGroup(new THREE.Group()), false);
  assertEquals(isPivotComponentGroup(new THREE.Mesh()), false);
  assertEquals(isPivotComponentGroup(null), false);
});

Deno.test("findPivotComponentAncestor walks the parent chain to the pivot group", () => {
  const arrow = new PivotArrowGroup();
  const inner = new THREE.Group();
  const leaf = new THREE.Mesh();
  arrow.add(inner);
  inner.add(leaf);

  assertStrictEquals(findPivotComponentAncestor(leaf), arrow);
  assertStrictEquals(findPivotComponentAncestor(inner), arrow);
  assertStrictEquals(findPivotComponentAncestor(arrow), arrow);

  // Unparented mesh should return null.
  const orphan = new THREE.Mesh();
  assertEquals(findPivotComponentAncestor(orphan), null);
  assertEquals(findPivotComponentAncestor(null), null);
});

Deno.test("findPivotComponentAncestor stops at the closest pivot ancestor", () => {
  const outer = new PivotSliderGroup();
  const inner = new PivotArrowGroup();
  const leaf = new THREE.Mesh();
  outer.add(inner);
  inner.add(leaf);

  assertStrictEquals(findPivotComponentAncestor(leaf), inner);
});

Deno.test("asTransformControlsInternal widens the structural type without runtime change", () => {
  const stub = {
    mode: "translate",
    space: "world",
    dragging: false,
    axis: null,
    showX: true,
    showY: true,
    showZ: true,
    gizmo: { mode: "translate", updateMatrixWorld: () => {} },
    updateMatrixWorld: () => {},
    addEventListener: () => {},
    removeEventListener: () => {},
  };
  // deno-lint-ignore no-explicit-any
  const widened = asTransformControlsInternal(stub as any);
  // Same identity, just a typed view.
  assertStrictEquals(widened, stub);
});

Deno.test("attached TransformControls WeakMap supports set, get, and guarded clear", () => {
  const wrapper = new THREE.Group();
  // deno-lint-ignore no-explicit-any
  const a = { id: "controls-a" } as any;
  // deno-lint-ignore no-explicit-any
  const b = { id: "controls-b" } as any;

  assertEquals(getAttachedTransformControls(wrapper), undefined);

  setAttachedTransformControls(wrapper, a);
  assertStrictEquals(getAttachedTransformControls(wrapper), a);

  // Guarded clear must NOT delete when the pinned value differs.
  clearAttachedTransformControlsIf(wrapper, b);
  assertStrictEquals(getAttachedTransformControls(wrapper), a);

  // Guarded clear DOES delete when it matches.
  clearAttachedTransformControlsIf(wrapper, a);
  assertEquals(getAttachedTransformControls(wrapper), undefined);

  // Re-pin should work after a guarded clear.
  setAttachedTransformControls(wrapper, b);
  assertStrictEquals(getAttachedTransformControls(wrapper), b);

  // Clearing on an unrelated object is a no-op.
  const other = new THREE.Group();
  clearAttachedTransformControlsIf(other, b);
  assertStrictEquals(getAttachedTransformControls(wrapper), b);
});

Deno.test("attached TransformControls keys are per-object, not shared", () => {
  const wrapper1 = new THREE.Group();
  const wrapper2 = new THREE.Group();
  // deno-lint-ignore no-explicit-any
  const controls = { id: "controls" } as any;

  setAttachedTransformControls(wrapper1, controls);
  assertEquals(getAttachedTransformControls(wrapper2), undefined);
  assertStrictEquals(getAttachedTransformControls(wrapper1), controls);
});
