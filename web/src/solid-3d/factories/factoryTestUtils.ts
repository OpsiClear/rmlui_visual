import { createViewerMutable } from "../../context/viewerMutable.ts";
import type {
  FactoryContext,
  FactorySceneNodeDomainState,
  FactorySceneNodeRuntimeState,
} from "./factoryUtils.ts";
import { createFactoryViewerContext } from "./factoryUtils.ts";

export function createFactoryTestContext(overrides?: {
  domainState?: Record<string, FactorySceneNodeDomainState | undefined>;
  runtimeState?: Record<string, FactorySceneNodeRuntimeState | undefined>;
}): FactoryContext {
  const mutable = createViewerMutable();
  const viewer = createFactoryViewerContext({
    mutable,
    sceneTreeStore: {
      domainState: {
        "": { position: [0, 0, 0], wxyz: [1, 0, 0, 0] },
        ...overrides?.domainState,
      },
      runtimeState: overrides?.runtimeState ?? {},
      actions: {
        updateNodeDomainState: () => {},
      },
    },
  });

  return {
    viewer,
    sendMessage: () => {},
  };
}
