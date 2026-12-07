import { createStore, produce } from "solid-js/store";

import type {
  AnimationDocumentMessage,
  AnimationRegistryMessage,
  AnimationSequenceLibraryMessage,
} from "../WebsocketMessages.ts";

export type AnimationRegistrySpec = AnimationRegistryMessage["specs"][number];
export type AnimationDocument = NonNullable<AnimationDocumentMessage["document"]>;
export type AnimationSequenceAsset =
  AnimationSequenceLibraryMessage["assets"][number];
export type AnimationCameraBundle =
  AnimationSequenceLibraryMessage["camera_bundles"][number];

export interface AnimationState {
  registryLoaded: boolean;
  registry: AnimationRegistrySpec[];
  sequenceLibraryLoaded: boolean;
  sequenceAssets: AnimationSequenceAsset[];
  cameraBundles: AnimationCameraBundle[];
  documentsBySceneId: Record<string, AnimationDocument | undefined>;
}

export interface AnimationActions {
  setRegistry: (specs: AnimationRegistrySpec[]) => void;
  setSequenceLibrary: (
    assets: AnimationSequenceAsset[],
    cameraBundles: AnimationCameraBundle[],
  ) => void;
  setDocument: (
    sceneId: string,
    document: AnimationDocument | null,
  ) => void;
  reset: () => void;
}

export interface AnimationStore {
  state: AnimationState;
  actions: AnimationActions;
}

function createInitialAnimationState(): AnimationState {
  return {
    registryLoaded: false,
    registry: [],
    sequenceLibraryLoaded: false,
    sequenceAssets: [],
    cameraBundles: [],
    documentsBySceneId: {},
  };
}

export function createAnimationStore(): AnimationStore {
  const [state, setState] = createStore<AnimationState>(
    createInitialAnimationState(),
  );

  const actions: AnimationActions = {
    setRegistry: (specs) =>
      setState(
        produce((draft) => {
          draft.registryLoaded = true;
          draft.registry = [...specs];
          draft.documentsBySceneId = {};
        }),
      ),

    setSequenceLibrary: (assets, cameraBundles) =>
      setState(
        produce((draft) => {
          draft.sequenceLibraryLoaded = true;
          draft.sequenceAssets = [...assets];
          draft.cameraBundles = [...cameraBundles];
        }),
      ),

    setDocument: (sceneId, document) =>
      setState(
        produce((draft) => {
          if (document === null) {
            delete draft.documentsBySceneId[sceneId];
            return;
          }
          draft.documentsBySceneId[sceneId] = document;
        }),
      ),

    reset: () => setState(createInitialAnimationState()),
  };

  return { state, actions };
}

export default createAnimationStore;
