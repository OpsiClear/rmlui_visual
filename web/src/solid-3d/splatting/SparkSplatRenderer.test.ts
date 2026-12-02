/**
 * R2-W7.7 regression coverage. `createSparkSplatNode` loads SparkJS
 * lazily; we drive the loader through a deferred promise so the test
 * can interleave `cleanup()` with the resolution and assert that no
 * `SplatMesh` is ever attached to the THREE.Group when cleanup wins
 * the race.
 */
import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  __setSparkModuleLoaderForTesting,
  createSparkSplatNode,
} from "./SparkSplatRenderer.tsx";

interface FakeSplatMesh {
  disposed: boolean;
  dispose(): void;
}

function makeFakeSparkModule() {
  const meshes: FakeSplatMesh[] = [];
  return {
    meshes,
    module: {
      SparkRenderer: class FakeSparkRenderer {
        constructor(_args: unknown) {}
        dispose() {}
      },
      // deno-lint-ignore no-explicit-any
      SplatMesh: class FakeSplatMesh3D extends (THREE as any).Group {
        disposed = false;
        // deno-lint-ignore no-explicit-any
        constructor(_opts: any) {
          super();
          meshes.push(this as unknown as FakeSplatMesh);
        }
        dispose() {
          this.disposed = true;
        }
      },
      // deno-lint-ignore no-explicit-any
      PackedSplats: class FakePackedSplats {
        // deno-lint-ignore no-explicit-any
        constructor(opts: { construct: (splats: any) => void }) {
          // Invoke `construct` with a tiny stub to mimic SparkJS's
          // contract; the inner loop reads from the props arrays.
          // deno-lint-ignore no-explicit-any
          const stub: any = { pushSplat: () => {} };
          opts.construct(stub);
        }
      },
    },
  };
}

function defaultProps() {
  return {
    centers: new Float32Array([0, 0, 0]),
    scales: new Float32Array([1, 1, 1]),
    wxyzs: new Float32Array([1, 0, 0, 0]),
    rgbs: new Uint8Array([255, 0, 0]),
    opacities: new Uint8Array([255]),
  };
}

Deno.test(
  "createSparkSplatNode does not attach a mesh if cleanup fires before module load",
  async () => {
    const fake = makeFakeSparkModule();
    let resolver: ((module: typeof fake.module) => void) | null = null;
    const pending = new Promise<typeof fake.module>((resolve) => {
      resolver = resolve;
    });

    __setSparkModuleLoaderForTesting(() => pending);

    try {
      const node = createSparkSplatNode(defaultProps());
      const group = node.makeObject() as THREE.Group;
      assertEquals(group.children.length, 0);

      // Simulate scene removal before the SparkJS module resolves.
      node.cleanup?.();
      assertEquals(group.children.length, 0);

      // Now resolve the loader. The first `shouldAbort()` gate inside
      // the .then runs before PackedSplats / SplatMesh construction, so
      // no SparkJS resources are ever produced. This is the most
      // important property: the race-fix bails out *before* allocating
      // GPU buffers when cleanup already happened.
      resolver!(fake.module);
      await pending;
      // Yield once so the .then microtask completes.
      await new Promise((r) => globalThis.setTimeout(r, 0));

      assertEquals(group.children.length, 0);
      assertEquals(fake.meshes.length, 0);
    } finally {
      __setSparkModuleLoaderForTesting(null);
    }
  },
);

Deno.test(
  "createSparkSplatNode attaches the mesh when cleanup does not race",
  async () => {
    const fake = makeFakeSparkModule();
    __setSparkModuleLoaderForTesting(() => Promise.resolve(fake.module));

    try {
      const node = createSparkSplatNode(defaultProps());
      const group = node.makeObject() as THREE.Group;

      // Let the microtask queue drain so the mesh is attached.
      await new Promise((r) => globalThis.setTimeout(r, 0));

      assertEquals(group.children.length, 1);
      assertEquals(fake.meshes.length, 1);
      assertEquals(fake.meshes[0].disposed, false);

      // Cleanup tears the mesh down.
      node.cleanup?.();
      assertEquals(fake.meshes[0].disposed, true);
      assertEquals(group.children.length, 0);
    } finally {
      __setSparkModuleLoaderForTesting(null);
    }
  },
);

Deno.test(
  "createSparkSplatNode disposes a mesh that lands after a same-microtask cleanup",
  async () => {
    // This exercises the third gate: cleanup fires *after* the SplatMesh
    // has been constructed (so `lifecycle.shouldAbort()` was still false
    // at construction time) but *before* attachment. The fix routes the
    // mesh through `lifecycle.onDispose` which runs synchronously on
    // dispose, so the test asserts the mesh is torn down even though
    // it was constructed.
    const fake = makeFakeSparkModule();

    // The fake module's SplatMesh constructor records itself in
    // `fake.meshes`. We hijack the loader to call cleanup *between*
    // when the module resolves and when the test inspects the group —
    // but that's a sync window inside the .then callback. To force the
    // race, we monkey-patch the SplatMesh constructor to dispose the
    // node from inside its own constructor.
    const originalSplatMesh = fake.module.SplatMesh;
    let nodeRef: ReturnType<typeof createSparkSplatNode> | null = null;
    fake.module.SplatMesh = class extends originalSplatMesh {
      constructor(opts: unknown) {
        super(opts);
        // Trigger cleanup mid-construction; `onDispose` registration
        // for this mesh happens immediately after the constructor
        // returns, but because `onDispose` runs synchronously when the
        // lifecycle is already disposed, the mesh still gets torn down.
        nodeRef?.cleanup?.();
      }
      // deno-lint-ignore no-explicit-any
    } as any;

    __setSparkModuleLoaderForTesting(() => Promise.resolve(fake.module));

    try {
      nodeRef = createSparkSplatNode(defaultProps());
      const group = nodeRef.makeObject() as THREE.Group;

      await new Promise((r) => globalThis.setTimeout(r, 0));

      // Mesh was constructed because cleanup happened mid-construction.
      assertEquals(fake.meshes.length, 1);
      // ...but it's disposed because `onDispose` ran synchronously when
      // we registered it after the lifecycle had already been disposed.
      assert(fake.meshes[0].disposed);
      // ...and it was never attached to the group.
      assertEquals(group.children.length, 0);
    } finally {
      __setSparkModuleLoaderForTesting(null);
    }
  },
);

Deno.test(
  "createSparkSplatNode tolerates a loader rejection without throwing",
  async () => {
    const originalError = console.error;
    const captured: string[] = [];
    console.error = (...args) => {
      captured.push(args.map(String).join(" "));
    };

    __setSparkModuleLoaderForTesting(() =>
      Promise.reject(new Error("module load failed"))
    );

    try {
      const node = createSparkSplatNode(defaultProps());
      const group = node.makeObject() as THREE.Group;

      // Drain microtasks so the .catch runs.
      await new Promise((r) => globalThis.setTimeout(r, 0));

      assertEquals(group.children.length, 0);
      assert(
        captured.some((c) => c.includes("Failed to load SparkJS")),
        `expected logged error, got ${JSON.stringify(captured)}`,
      );

      // Cleanup must still be safe.
      node.cleanup?.();
    } finally {
      console.error = originalError;
      __setSparkModuleLoaderForTesting(null);
    }
  },
);
