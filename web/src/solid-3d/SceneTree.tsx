/**
 * SceneTree.tsx - Scene object factory and tree rendering
 *
 * Structure:
 *   Imports and utilities
 *   SceneNodeThreeObject - node component wiring extracted lifecycles
 *   SceneTree - root component
 */
import {
  createContext,
  createMemo,
  createSignal,
  For,
  Show,
  useContext,
} from "solid-js";
import * as THREE from "three";

import {
  useMessageSender,
  useViewer,
  useViewerAnimationMutable,
  useViewerInteractionMutable,
  useViewerSceneGraphMutable,
  useViewerViewportMutable,
} from "../context/ViewerContext.tsx";
import type { SceneTreeStore } from "../stores/sceneTreeStore.ts";
import type { SceneInfo } from "../stores/sceneManagerStore.ts";
import { useThree } from "../three/useThree.ts";
import { setupSceneRootLifecycle } from "./sceneRootLifecycle.ts";
import { setupSceneNodeFrameLifecycle } from "./sceneNodeFrameLifecycle.ts";
import { setupSceneNodeGizmoLifecycle } from "./sceneNodeGizmoLifecycle.ts";
import {
  getSceneNodeRecreationVersion,
  setupSceneNodeContainerLifecycle,
  setupSceneNodeObjectLifecycle,
} from "./sceneNodeObjectLifecycle.ts";
import { createFactoryViewerContext } from "./factories/index.ts";

/**
 * Context providing the active scene's store and nodeRefFromName.
 * Used by SceneNodeThreeObject to support multi-scene rendering.
 * When absent, falls back to viewer.sceneTreeStore (backward compatible).
 */
interface SceneContextValue {
  store: SceneTreeStore;
  nodeRefFromName: Record<string, THREE.Object3D | undefined>;
}
const SceneContext = createContext<SceneContextValue>();

// Hover state for scene nodes
export interface HoverState {
  isHovered: boolean;
  instanceId: number | null;
}

// SolidJS context for hover state - consumed by OutlinesIfHovered, BatchedMeshHoverOutlines, etc.
export const HoverableContext = createContext<
  {
    state: { current: HoverState };
    clickable: boolean;
  } | null
>(null);

/** Type corresponding to a SolidJS scene tree store. */
export type UseSceneTree = SceneTreeStore;

/**
 * Scene node component that creates and manages Three.js objects imperatively.
 */
export function SceneNodeThreeObject(
  props: { name: string; parentGroup?: THREE.Group },
) {
  const viewer = useViewer();
  const interaction = useViewerInteractionMutable();
  const sceneGraph = useViewerSceneGraphMutable();
  const viewport = useViewerViewportMutable();
  const animation = useViewerAnimationMutable();
  const sendMessage = useMessageSender();
  const three = useThree();
  // Resolve scene-specific store (from SceneContext if multi-scene, fallback to viewer).
  const sceneCtx = useContext(SceneContext);
  const store = sceneCtx?.store ?? viewer.sceneTreeStore;
  const nodeRefFromName = sceneCtx?.nodeRefFromName ??
    sceneGraph.nodeRefFromName;

  // Access store fields directly for fine-grained reactivity
  // Only create memos for fields that need reactive tracking
  const getMessage = () => store.domainState[props.name]?.message;
  const message = createMemo(getMessage);
  const recreationVersion = createMemo(() => {
    return getSceneNodeRecreationVersion(
      store.domainState[props.name],
      store.runtimeState[props.name],
    );
  });

  // Create mutable hover state object for HoverableContext
  // Uses { current: ... } pattern for high-frequency updates without reactivity overhead
  const hoverState = {
    state: { current: { isHovered: false, instanceId: null as number | null } },
    clickable: false,
  };

  // Track the group container using signals for reactivity
  const [containerGroup, setContainerGroup] = createSignal<THREE.Group | null>(
    null,
  );

  const factoryViewer = createFactoryViewerContext({
    mutable: {
      viewport,
      interaction,
      animation,
    },
    sceneTreeStore: store,
  });

  setupSceneNodeContainerLifecycle({
    name: props.name,
    parentGroup: props.parentGroup,
    three,
    containerGroup,
    setContainerGroup,
    nodeRefFromName,
    sceneGraph,
  });

  setupSceneNodeObjectLifecycle({
    name: props.name,
    containerGroup,
    recreationVersion,
    message,
    nodeRefFromName,
    store,
    three,
    factoryViewer,
    sceneGraph,
    sendMessage,
  });

  setupSceneNodeFrameLifecycle({
    name: props.name,
    store,
    containerGroup,
    interaction,
    hoverState,
  });

  setupSceneNodeGizmoLifecycle({
    name: props.name,
    store,
    containerGroup,
    three,
    runtime: {
      interaction,
      viewport,
    },
    sendMessage,
  });

  // Render children - only when containerGroup is available
  // Note: childrenNames must be reactive - access store inside a tracked context
  const childrenNames = createMemo(() => {
    return store.projectionState[props.name]?.children ?? [];
  });

  return (
    <HoverableContext.Provider value={hoverState}>
      <Show when={containerGroup()}>
        {(group: () => THREE.Group) => (
          <For each={childrenNames()}>
            {(childName: string) => (
              <SceneNodeThreeObject
                name={childName}
                parentGroup={group()}
              />
            )}
          </For>
        )}
      </Show>
    </HoverableContext.Provider>
  );
}

/**
 * Renders a single scene's tree inside a SceneContext provider.
 * The root THREE.Group is added to the Three.js scene and visibility is
 * toggled based on whether this scene is the active tab.
 */
function SceneTreeForScene(props: { sceneInfo: SceneInfo; active: boolean }) {
  const three = useThree();

  setupSceneRootLifecycle({
    rootGroup: props.sceneInfo.rootGroup,
    active: () => props.active,
    three,
  });

  return (
    <SceneContext.Provider
      value={{
        store: props.sceneInfo.store,
        nodeRefFromName: props.sceneInfo.nodeRefFromName,
      }}
    >
      <SceneNodeThreeObject
        name=""
        parentGroup={props.sceneInfo.rootGroup}
      />
    </SceneContext.Provider>
  );
}

/**
 * Main SceneTree component - renders scene trees for all scenes.
 *
 * When only the default scene exists, renders a single tree (backward compat).
 * When multiple scenes exist, renders one tree per scene with visibility toggling.
 */
export function SceneTree() {
  const viewer = useViewer();
  const sm = viewer.sceneManager;

  return (
    <For each={sm.scenes()}>
      {(scene) => (
        <SceneTreeForScene
          sceneInfo={scene}
          active={sm.activeSceneId() === scene.id}
        />
      )}
    </For>
  );
}
