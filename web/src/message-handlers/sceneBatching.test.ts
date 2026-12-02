import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { Message } from "../WebsocketMessages.ts";
import { mergeSceneTreeUpdates } from "./sceneBatching.ts";

Deno.test("mergeSceneTreeUpdates merges per-node deltas and keeps the last value for overlapping keys", () => {
  const messages = [
    { type: "SetPositionMessage", id: 1 },
    { type: "SetOrientationMessage", id: 2 },
    { type: "NoopMessage", id: 3 },
    { type: "SetPositionMessage", id: 4 },
  ] as unknown as Message[];

  const merged = mergeSceneTreeUpdates(messages, (message) => {
    const msg = message as unknown as { id: number };

    switch (msg.id) {
      case 1:
        return {
          targetNode: "/rig/camera",
          domain: {
            position: [1, 2, 3],
          },
          runtime: {
            poseUpdateState: "needsUpdate",
          },
        };
      case 2:
        return {
          targetNode: "/rig/camera",
          domain: {
            wxyz: [1, 0, 0, 0],
          },
        };
      case 4:
        return {
          targetNode: "/rig/camera",
          domain: {
            position: [4, 5, 6],
          },
        };
      default:
        return;
    }
  });

  // Default scene (sceneId "") should contain the merged updates.
  assertEquals(merged.size, 1);
  assertEquals(merged.get(""), {
    "/rig/camera": {
      domain: {
        position: [4, 5, 6],
        wxyz: [1, 0, 0, 0],
      },
      projection: undefined,
      runtime: {
        poseUpdateState: "needsUpdate",
      },
    },
  });
});

Deno.test("mergeSceneTreeUpdates keeps nodes isolated when batching mixed scene deltas", () => {
  const messages = [
    { type: "SetSceneNodeVisibilityMessage", id: "parent" },
    { type: "SetSceneNodeClickableMessage", id: "child" },
  ] as unknown as Message[];

  const merged = mergeSceneTreeUpdates(messages, (message) => {
    const msg = message as unknown as { id: string };

    if (msg.id === "parent") {
      return {
        targetNode: "/parent",
        domain: { visibility: false },
      };
    }

    return {
      targetNode: "/parent/child",
      domain: { clickable: true },
    };
  });

  assertEquals(merged.size, 1);
  assertEquals(merged.get(""), {
    "/parent": {
      domain: { visibility: false },
      projection: undefined,
      runtime: undefined,
    },
    "/parent/child": {
      domain: { clickable: true },
      projection: undefined,
      runtime: undefined,
    },
  });
});

Deno.test("mergeSceneTreeUpdates groups updates by sceneId", () => {
  const messages = [
    { type: "SetPositionMessage", id: 1 },
    { type: "SetPositionMessage", id: 2 },
  ] as unknown as Message[];

  const merged = mergeSceneTreeUpdates(messages, (message) => {
    const msg = message as unknown as { id: number };

    if (msg.id === 1) {
      return {
        targetNode: "/mesh",
        sceneId: "",
        domain: { position: [1, 2, 3] },
      };
    }
    return {
      targetNode: "/mesh",
      sceneId: "scene_a",
      domain: { position: [4, 5, 6] },
    };
  });

  assertEquals(merged.size, 2);
  assertEquals(merged.get("")!["/mesh"].domain?.position, [1, 2, 3]);
  assertEquals(merged.get("scene_a")!["/mesh"].domain?.position, [4, 5, 6]);
});
