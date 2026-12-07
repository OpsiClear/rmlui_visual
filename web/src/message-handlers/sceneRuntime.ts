import type { MessageHandlerViewer } from "./types.ts";
import type { SceneTreeActions, SceneTreeStore } from "../stores/sceneTreeStore.ts";

type SceneLookupViewer = Pick<
  MessageHandlerViewer,
  "animationStore" | "sceneManager" | "sceneTreeStore"
>;

export function getSceneStore(
  viewer: Pick<SceneLookupViewer, "sceneManager" | "sceneTreeStore">,
  sceneId: string,
): SceneTreeStore {
  return viewer.sceneManager.getScene(sceneId)?.store ?? viewer.sceneTreeStore;
}

export function getSceneActions(
  viewer: Pick<SceneLookupViewer, "sceneManager" | "sceneTreeStore">,
  sceneId: string,
): SceneTreeActions {
  return getSceneStore(viewer, sceneId).actions;
}

export function createScene(
  viewer: Pick<SceneLookupViewer, "sceneManager">,
  sceneId: string,
  label: string,
): void {
  viewer.sceneManager.createScene(sceneId, label);
}

export function removeScene(
  viewer: Pick<SceneLookupViewer, "animationStore" | "sceneManager">,
  sceneId: string,
): void {
  viewer.sceneManager.removeScene(sceneId);
  viewer.animationStore.actions.setDocument(sceneId, null);
}

export function setActiveScene(
  viewer: Pick<SceneLookupViewer, "sceneManager">,
  sceneId: string,
): void {
  viewer.sceneManager.setActiveSceneId(sceneId);
}
