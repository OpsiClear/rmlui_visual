import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  __setImageTextureLoaderFactoryForTesting,
  createFrame,
  createImage,
  createLineSegments,
  createPointCloud,
  type ImageTextureLoaderLike,
} from "./basicFactories.ts";
import { tryExtractedFactory } from "./index.ts";

function asBytes(
  values: Float32Array | Uint32Array | Uint8Array,
): Uint8Array<ArrayBuffer> {
  const buffer = new ArrayBuffer(values.byteLength);
  new Uint8Array(buffer).set(
    new Uint8Array(values.buffer, values.byteOffset, values.byteLength),
  );
  return new Uint8Array(buffer) as Uint8Array<ArrayBuffer>;
}

Deno.test("createFrame builds axes and origin geometry", () => {
  const object = createFrame({
    type: "FrameMessage",
    name: "/frame",
    scene_id: "",
    props: {
      show_axes: true,
      axes_length: 2,
      axes_radius: 0.1,
      origin_radius: 0.25,
      origin_color: [10, 20, 30],
    },
  }).makeObject() as THREE.Group;

  assertEquals(object.children.length, 4);
  const origin = object.children[3] as THREE.Mesh;
  assert(origin.material instanceof THREE.MeshBasicMaterial);
  assertEquals(origin.material.color.getHex(), 0x0a141e);
});

Deno.test("createPointCloud preserves point attributes and click mapping", () => {
  const result = createPointCloud({
    type: "PointCloudMessage",
    name: "/points",
    scene_id: "",
    props: {
      points: asBytes(new Float32Array([0, 0, 0, 1, 2, 3])),
      colors: asBytes(new Uint8Array([255, 0, 0, 0, 255, 0])),
      point_size: 3.5,
      point_shape: "circle",
      precision: "float32",
    },
  });
  const object = result.makeObject() as THREE.Points;
  const position = object.geometry.getAttribute("position");
  const color = object.geometry.getAttribute("color");

  assert(object.material instanceof THREE.PointsMaterial);
  assertEquals(position.count, 2);
  assertEquals(color.count, 2);
  assertEquals(color.normalized, true);
  assertEquals(object.material.size, 3.5);
  assertEquals(object.material.vertexColors, true);
  assertEquals(result.computeClickInstanceIndexFromInstanceId?.(7), 7);
  assertEquals(
    result.computeClickInstanceIndexFromInstanceId?.(undefined),
    null,
  );
});

Deno.test("createLineSegments handles uniform colors without vertex color buffers", () => {
  const object = createLineSegments({
    type: "LineSegmentsMessage",
    name: "/segments",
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
      line_width: 2,
      colors: asBytes(new Uint8Array([12, 34, 56])),
    },
  }).makeObject() as THREE.LineSegments;

  assert(object.material instanceof THREE.LineBasicMaterial);
  assertEquals(object.material.color.getHex(), 0x0c2238);
  assertEquals(object.geometry.getAttribute("position").count, 2);
  assertEquals(object.geometry.getAttribute("color"), undefined);
});

/**
 * Build a fake TextureLoader that defers `load` resolution so the test
 * can choose when (and whether) to deliver the texture. Returns the
 * dispose spy from a captured texture so the test can assert that
 * mid-load cancellation released it.
 */
type DeferredLoaderHandle = {
  factory: () => ImageTextureLoaderLike;
  resolveSuccess: () => void;
  resolveError: (error: unknown) => void;
  textureDisposeCalls: () => number;
  loadCalledWithUrl: () => string | null;
};

function deferredLoader(): DeferredLoaderHandle {
  let onLoad: ((texture: THREE.Texture) => void) | null = null;
  let onError: ((error: unknown) => void) | null = null;
  let capturedUrl: string | null = null;
  let disposeCount = 0;

  const texture = new THREE.Texture();
  const originalDispose = texture.dispose.bind(texture);
  texture.dispose = () => {
    disposeCount += 1;
    originalDispose();
  };

  return {
    factory: () => ({
      load: (
        url: string,
        load: (texture: THREE.Texture) => void,
        _progress: undefined,
        error: (err: unknown) => void,
      ) => {
        capturedUrl = url;
        onLoad = load;
        onError = error;
      },
    }),
    resolveSuccess: () => {
      assert(onLoad !== null, "loader.load() was not called");
      onLoad!(texture);
    },
    resolveError: (error: unknown) => {
      assert(onError !== null, "loader.load() was not called");
      onError!(error);
    },
    textureDisposeCalls: () => disposeCount,
    loadCalledWithUrl: () => capturedUrl,
  };
}

Deno.test(
  "createImage cleanup disposes texture if load resolves after cancel",
  () => {
    const handle = deferredLoader();
    __setImageTextureLoaderFactoryForTesting(handle.factory);

    try {
      const result = createImage({
        type: "ImageMessage",
        name: "/image",
        scene_id: "",
        props: {
          _format: "png",
          _data: new Uint8Array([1, 2, 3]) as Uint8Array<ArrayBuffer>,
          render_width: 1,
          render_height: 1,
          cast_shadow: false,
          receive_shadow: false,
        },
      });

      const mesh = result.makeObject() as THREE.Mesh;
      assert(mesh instanceof THREE.Mesh);
      assert(handle.loadCalledWithUrl() !== null);

      // Simulate the SceneTree disposing the node mid-load (before the
      // loader's success callback runs).
      result.cleanup?.();
      assertEquals(handle.textureDisposeCalls(), 0);

      // Late-arriving texture must be disposed instead of attached to
      // the now-stale material.
      handle.resolveSuccess();
      assertEquals(handle.textureDisposeCalls(), 1);

      const material = mesh.material as THREE.MeshBasicMaterial;
      assertEquals(material.map, null);
    } finally {
      __setImageTextureLoaderFactoryForTesting(null);
    }
  },
);

Deno.test(
  "createImage cleanup disposes texture that arrived before cancel",
  () => {
    const handle = deferredLoader();
    __setImageTextureLoaderFactoryForTesting(handle.factory);

    try {
      const result = createImage({
        type: "ImageMessage",
        name: "/image",
        scene_id: "",
        props: {
          _format: "png",
          _data: new Uint8Array([4, 5, 6]) as Uint8Array<ArrayBuffer>,
          render_width: 1,
          render_height: 1,
          cast_shadow: false,
          receive_shadow: false,
        },
      });

      const mesh = result.makeObject() as THREE.Mesh;
      // Texture lands first (normal happy path).
      handle.resolveSuccess();

      const material = mesh.material as THREE.MeshBasicMaterial;
      assert(material.map !== null);
      assertEquals(handle.textureDisposeCalls(), 0);

      // Later, the node is removed from the scene — cleanup must dispose
      // the texture that was attached.
      result.cleanup?.();
      assertEquals(handle.textureDisposeCalls(), 1);
    } finally {
      __setImageTextureLoaderFactoryForTesting(null);
    }
  },
);

Deno.test("createImage cleanup is safe on error path", () => {
  const handle = deferredLoader();
  __setImageTextureLoaderFactoryForTesting(handle.factory);

  // Suppress console.error noise from the expected failure path. The
  // factory intentionally logs through the global console; we restore it
  // immediately after.
  const originalError = console.error;
  console.error = () => {};

  try {
    const result = createImage({
      type: "ImageMessage",
      name: "/image",
      scene_id: "",
      props: {
        _format: "png",
        _data: new Uint8Array([7]) as Uint8Array<ArrayBuffer>,
        render_width: 1,
        render_height: 1,
        cast_shadow: false,
        receive_shadow: false,
      },
    });
    result.makeObject();
    handle.resolveError(new Error("decode failed"));

    // No texture was ever produced; cleanup must remain safe.
    result.cleanup?.();
    assertEquals(handle.textureDisposeCalls(), 0);
  } finally {
    console.error = originalError;
    __setImageTextureLoaderFactoryForTesting(null);
  }
});

Deno.test("tryExtractedFactory dispatches newly extracted basic node types", () => {
  const messages = [
    {
      type: "GridMessage",
      name: "/grid",
      scene_id: "",
      props: {
        width: 5,
        height: 5,
        plane: "xz",
        cell_color: [100, 100, 100] as [number, number, number],
        cell_thickness: 1,
        cell_size: 1,
        section_color: [200, 200, 200] as [number, number, number],
        section_thickness: 1,
        section_size: 5,
        infinite_grid: false,
        fade_distance: 0,
        fade_strength: 0,
        fade_from: "origin" as const,
        shadow_opacity: 0,
      },
    },
    {
      type: "LabelMessage",
      name: "/label",
      scene_id: "",
      props: {
        text: "Hello",
        font_size_mode: "screen",
        font_screen_scale: 1,
        font_scene_height: 0.1,
        depth_test: true,
        anchor: "top-left",
      },
    },
    {
      type: "ImageMessage",
      name: "/image",
      scene_id: "",
      props: {
        _format: null,
        _data: null,
        render_width: 2,
        render_height: 1,
        cast_shadow: false,
        receive_shadow: false,
      },
    },
    {
      type: "Gui3DMessage",
      name: "/gui",
      scene_id: "",
      props: {
        order: 0,
        container_uuid: "container",
      },
    },
  ] as const;

  for (const message of messages) {
    assert(tryExtractedFactory(message as never) !== null);
  }
});
