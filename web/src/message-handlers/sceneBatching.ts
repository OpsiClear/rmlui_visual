import type { Message } from "../WebsocketMessages.ts";
import type { SceneNodeLayeredPatch } from "../apps/core/sceneModel.ts";
import type { SceneTreeUpdate, SceneTreeUpdateBatch } from "./types.ts";

/**
 * Per-scene batched updates. Maps scene_id -> node name -> patch.
 */
export type SceneTreeUpdateBatchByScene = Map<string, SceneTreeUpdateBatch>;

/**
 * Merge per-message scene deltas into one partial update per node, grouped by scene.
 *
 * This keeps the scene pipeline on partial node updates rather than inflating
 * every delta into a full SceneNode object each frame.
 */
export function mergeSceneTreeUpdates(
  messages: readonly Message[],
  handleMessage: (msg: Message) => SceneTreeUpdate | void,
): SceneTreeUpdateBatchByScene {
  const byScene: SceneTreeUpdateBatchByScene = new Map();

  for (const message of messages) {
    const update = handleMessage(message);
    if (update === undefined) continue;

    const sceneId = update.sceneId ?? "";
    let sceneBatch = byScene.get(sceneId);
    if (!sceneBatch) {
      sceneBatch = {};
      byScene.set(sceneId, sceneBatch);
    }

    const existingUpdates = sceneBatch[update.targetNode];
    if (existingUpdates !== undefined) {
      if (update.domain) {
        existingUpdates.domain = {
          ...(existingUpdates.domain ?? {}),
          ...update.domain,
        };
      }
      if (update.projection) {
        existingUpdates.projection = {
          ...(existingUpdates.projection ?? {}),
          ...update.projection,
        };
      }
      if (update.runtime) {
        existingUpdates.runtime = {
          ...(existingUpdates.runtime ?? {}),
          ...update.runtime,
        };
      }
    } else {
      sceneBatch[update.targetNode] = {
        domain: update.domain ? { ...update.domain } : undefined,
        projection: update.projection ? { ...update.projection } : undefined,
        runtime: update.runtime ? { ...update.runtime } : undefined,
      };
    }
  }

  return byScene;
}
