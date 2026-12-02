import { createStore, produce } from "solid-js/store";

export type AnimationEditorOwnerKind = "scene" | "scene_node" | "viewport";

export interface AnimationEditorBinding {
  sceneId: string;
  ownerKind: AnimationEditorOwnerKind;
  targetRef: string;
  propertyId: string;
}

export interface AnimationEditorSceneNodeTarget {
  sceneId: string;
  targetRef: string;
}

export interface AnimationEditorState {
  activeBinding: AnimationEditorBinding | null;
  sceneNodeTarget: AnimationEditorSceneNodeTarget | null;
}

export interface AnimationEditorActions {
  setActiveBinding: (binding: AnimationEditorBinding | null) => void;
  selectSceneTime: (sceneId: string) => void;
  selectSceneNodePosition: (sceneId: string, targetRef: string) => void;
  reset: () => void;
}

export interface AnimationEditorStore {
  state: AnimationEditorState;
  actions: AnimationEditorActions;
}

function createInitialAnimationEditorState(): AnimationEditorState {
  return {
    activeBinding: null,
    sceneNodeTarget: null,
  };
}

export function createAnimationEditorStore(): AnimationEditorStore {
  const [state, setState] = createStore<AnimationEditorState>(
    createInitialAnimationEditorState(),
  );

  const actions: AnimationEditorActions = {
    setActiveBinding: (binding) =>
      setState(
        produce((draft) => {
          draft.activeBinding = binding;
          if (binding?.ownerKind === "scene_node") {
            draft.sceneNodeTarget = {
              sceneId: binding.sceneId,
              targetRef: binding.targetRef,
            };
          }
        }),
      ),

    selectSceneTime: (sceneId) =>
      setState(
        produce((draft) => {
          draft.activeBinding = {
            sceneId,
            ownerKind: "scene",
            targetRef: "",
            propertyId: "time",
          };
        }),
      ),

    selectSceneNodePosition: (sceneId, targetRef) =>
      setState(
        produce((draft) => {
          draft.activeBinding = {
            sceneId,
            ownerKind: "scene_node",
            targetRef,
            propertyId: "position",
          };
          draft.sceneNodeTarget = {
            sceneId,
            targetRef,
          };
        }),
      ),

    reset: () => setState(createInitialAnimationEditorState()),
  };

  return { state, actions };
}

export default createAnimationEditorStore;
