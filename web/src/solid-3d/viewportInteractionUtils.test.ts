import {
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  resetScenePointerOverlayState,
  sendClickMessage,
  sendPaintSelectMessage,
  sendSceneNodeClickMessage,
  type ViewportPointerMessageRuntime,
} from "./viewportInteractionUtils.ts";

function createCanvas(
  clientWidth = 200,
  clientHeight = 100,
): HTMLCanvasElement {
  return {
    clientWidth,
    clientHeight,
  } as HTMLCanvasElement;
}

function createRuntime(
  overrides: Partial<ViewportPointerMessageRuntime> = {},
): ViewportPointerMessageRuntime {
  const camera = new THREE.PerspectiveCamera(75, 2, 0.1, 1000);
  camera.updateProjectionMatrix();
  camera.updateMatrixWorld(true);

  return {
    viewport: {
      canvas: createCanvas(),
      camera,
    },
    interaction: {
      hoveredNodeName: null,
      hoveredInstanceId: null,
    },
    sceneTreeState: {},
    ...overrides,
  };
}

Deno.test("sendSceneNodeClickMessage sends hovered clickable node", () => {
  const messages: unknown[] = [];
  const runtime = createRuntime({
    interaction: {
      hoveredNodeName: "box",
      hoveredInstanceId: 7,
    },
    sceneTreeState: {
      box: { clickable: true },
    },
  });

  const sent = sendSceneNodeClickMessage(
    (message) => messages.push(message),
    runtime,
    [19.5, 39.5],
  );

  assertEquals(sent, true);
  assertEquals(messages.length, 1);
  const message = messages[0] as {
    type: string;
    name: string;
    instance_index: number | null;
    ray_origin: [number, number, number];
    ray_direction: [number, number, number];
    screen_pos: [number, number];
  };
  assertEquals(message.type, "SceneNodeClickMessage");
  assertEquals(message.name, "box");
  assertEquals(message.instance_index, 7);
  assertEquals(message.ray_origin, [0, 0, 0]);
  assertEquals(message.screen_pos, [0.1, 0.4]);
  assertAlmostEquals(
    Math.hypot(...message.ray_direction),
    1,
    1e-12,
  );
});

Deno.test("sendClickMessage emits cancel payload when pointer is out of bounds", () => {
  const messages: unknown[] = [];
  const runtime = createRuntime();
  const event = {
    ctrlKey: true,
    shiftKey: false,
    altKey: true,
    metaKey: false,
  } as PointerEvent;

  sendClickMessage(
    (message) => messages.push(message),
    runtime,
    [999, 999],
    event,
    true,
    "double_click",
  );

  assertEquals(messages, [{
    type: "ScenePointerMessage",
    event_type: "double_click",
    ray_origin: null,
    ray_direction: null,
    screen_pos: [],
    brush_size: null,
    ctrl_key: true,
    shift_key: false,
    alt_key: true,
    meta_key: false,
    cancelled: true,
  }]);
});

Deno.test("sendPaintSelectMessage still sends cancel without a live canvas", () => {
  const messages: unknown[] = [];
  const runtime = createRuntime({
    viewport: {
      canvas: null,
      camera: null,
    },
  });
  const event = {
    ctrlKey: false,
    shiftKey: true,
    altKey: false,
    metaKey: true,
  } as PointerEvent;

  sendPaintSelectMessage(
    (message) => messages.push(message),
    runtime,
    [],
    24,
    event,
    true,
  );

  assertEquals(messages, [{
    type: "ScenePointerMessage",
    event_type: "paint-select",
    ray_origin: null,
    ray_direction: null,
    screen_pos: [],
    brush_size: 24,
    ctrl_key: false,
    shift_key: true,
    alt_key: false,
    meta_key: true,
    cancelled: true,
  }]);
});

Deno.test("resetScenePointerOverlayState clears drag state and overlay canvas", () => {
  const clearCalls: [number, number, number, number][] = [];
  const scenePointerInfo = {
    enabled: "rect-select" as
      | false
      | "click"
      | "double_click"
      | "right_click"
      | "rect-select"
      | "polygon-select"
      | "paint-select",
    dragStart: [12, 34] as [number, number],
    dragEnd: [56, 78] as [number, number],
    isDragging: true,
    polygonVertices: [[1, 2]] as [number, number][],
    paintPath: [[3, 4]] as [number, number][],
    canClose: true,
    currentMousePos: [9, 10] as [number, number],
  };
  const viewport = {
    cameraControl: { enabled: false },
    canvas2d: {
      getContext: () => ({
        canvas: { width: 200, height: 100 },
        clearRect: (...args: [number, number, number, number]) => {
          clearCalls.push(args);
        },
      }),
    } as unknown as HTMLCanvasElement,
  };

  resetScenePointerOverlayState(scenePointerInfo, viewport);

  assertEquals(scenePointerInfo.enabled, false);
  assertEquals(scenePointerInfo.dragStart, [0, 0]);
  assertEquals(scenePointerInfo.dragEnd, [0, 0]);
  assertEquals(scenePointerInfo.isDragging, false);
  assertEquals(scenePointerInfo.polygonVertices, []);
  assertEquals(scenePointerInfo.paintPath, []);
  assertEquals(scenePointerInfo.canClose, false);
  assertEquals(scenePointerInfo.currentMousePos, null);
  assertEquals(viewport.cameraControl.enabled, true);
  assertEquals(clearCalls, [[0, 0, 200, 100]]);
});
