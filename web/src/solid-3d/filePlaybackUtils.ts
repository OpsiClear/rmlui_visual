import type { SceneDomainTreeState } from "../apps/core/sceneModel.ts";

/**
 * Playback reset should hide concrete scene content without hiding structural
 * frame nodes that are reused as parent containers during replay.
 */
export function getPlaybackSceneNodeNamesToHide(
  domainState: SceneDomainTreeState,
): string[] {
  return Object.entries(domainState)
    .flatMap(([name, node]) => {
      if (name === "" || !node) return [];

      const isStructuralFrame = node.message.type === "FrameMessage" &&
        !node.message.props.show_axes;

      return isStructuralFrame ? [] : [name];
    });
}
