import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import { cameraHandler } from "./camera.ts";
import type { MessageHandlerContext } from "../types.ts";

function createContext(): MessageHandlerContext {
  const camera = new THREE.PerspectiveCamera();
  let projectionUpdates = 0;
  let cameraUpUpdates = 0;
  camera.updateProjectionMatrix = () => {
    projectionUpdates += 1;
  };

  const positionCalls: Array<[number, number, number]> = [];
  const positionTransitionFlags: Array<boolean | undefined> = [];
  const targetCalls: Array<[number, number, number, boolean | undefined]> = [];

  return {
    viewer: {
      sceneTreeStore: {
        domainState: {},
      },
    },
    runtime: {
      viewport: {
        camera,
        cameraControl: {
          setTarget: (
            x: number,
            y: number,
            z: number,
            enableTransition?: boolean,
          ) => {
            targetCalls.push([x, y, z, enableTransition]);
          },
          getPosition: (target: THREE.Vector3) => {
            target.set(10, 20, 30);
          },
          updateCameraUp: () => {
            cameraUpUpdates += 1;
          },
          setPosition: (
            x: number,
            y: number,
            z: number,
            enableTransition?: boolean,
          ) => {
            positionCalls.push([x, y, z]);
            positionTransitionFlags.push(enableTransition);
          },
        },
      },
    },
    get cameraUpUpdates() {
      return cameraUpUpdates;
    },
    get projectionUpdates() {
      return projectionUpdates;
    },
    get positionCalls() {
      return positionCalls;
    },
    get positionTransitionFlags() {
      return positionTransitionFlags;
    },
    get targetCalls() {
      return targetCalls;
    },
  } as unknown as MessageHandlerContext & {
    cameraUpUpdates: number;
    projectionUpdates: number;
    positionCalls: Array<[number, number, number]>;
    positionTransitionFlags: Array<boolean | undefined>;
    targetCalls: Array<[number, number, number, boolean | undefined]>;
  };
}

Deno.test("cameraHandler applies position updates through runtime viewport controls", () => {
  const context = createContext() as MessageHandlerContext & {
    positionCalls: Array<[number, number, number]>;
    positionTransitionFlags: Array<boolean | undefined>;
  };

  cameraHandler.handle({
    type: "SetCameraPositionMessage",
    position: [1, 2, 3],
  } as never, context);

  assertEquals(context.positionCalls, [[1, 2, 3]]);
  assertEquals(context.positionTransitionFlags, [undefined]);
});

Deno.test("cameraHandler applies look-at through runtime viewport controls", () => {
  const context = createContext() as MessageHandlerContext & {
    targetCalls: Array<[number, number, number, boolean | undefined]>;
  };

  cameraHandler.handle({
    type: "SetCameraLookAtMessage",
    look_at: [4, 5, 6],
  } as never, context);

  assertEquals(context.targetCalls, [[4, 5, 6, false]]);
});

Deno.test("cameraHandler preserves position while updating up direction", () => {
  const context = createContext() as MessageHandlerContext & {
    cameraUpUpdates: number;
    positionCalls: Array<[number, number, number]>;
    positionTransitionFlags: Array<boolean | undefined>;
    runtime: {
      viewport: {
        camera: THREE.PerspectiveCamera;
      };
    };
  };

  cameraHandler.handle({
    type: "SetCameraUpDirectionMessage",
    up_direction: [0, 1, 0],
  } as never, context);

  assertEquals(context.runtime.viewport.camera.up.toArray(), [0, 1, 0]);
  assertEquals(context.cameraUpUpdates, 1);
  assertEquals(context.positionCalls, [[10, 20, 30]]);
  assertEquals(context.positionTransitionFlags, [false]);
});

Deno.test("cameraHandler updates camera clipping planes through runtime viewport camera", () => {
  const context = createContext() as MessageHandlerContext & {
    projectionUpdates: number;
    runtime: {
      viewport: {
        camera: THREE.PerspectiveCamera;
      };
    };
  };

  cameraHandler.handle({
    type: "SetCameraNearMessage",
    near: 0.5,
  } as never, context);
  cameraHandler.handle({
    type: "SetCameraFarMessage",
    far: 250,
  } as never, context);

  assertEquals(context.runtime.viewport.camera.near, 0.5);
  assertEquals(context.runtime.viewport.camera.far, 250);
  assertEquals(context.projectionUpdates, 2);
});
