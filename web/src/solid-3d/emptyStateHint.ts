/**
 * Pure visibility predicate for the empty-state welcome hint shown over the
 * 3D viewport. Lives in its own `.ts` module (no JSX) so the Deno test
 * runner can import it without a JSX transformer — the corresponding
 * `EmptyStateHint.tsx` component re-exports the helpers for ergonomics.
 */

/**
 * Names of synthetic scene nodes that are *always* present and do not count
 * as "user content". The empty root key `""` is the scene root and
 * `/WorldAxes` is the synthetic world-axes helper — both are seeded at
 * startup in `createInitialSceneDomainState()`.
 */
export const SYNTHETIC_SCENE_NODE_NAMES: ReadonlySet<string> = new Set([
  "",
  "/WorldAxes",
]);

/** Inputs the visibility predicate consumes. Decoupled from Solid signals
 * for easy testing — callers pass already-read snapshots in. */
export interface EmptyStateHintVisibilityInputs {
  /** All scene-node names currently in the scene domain state. */
  sceneNodeNames: ReadonlyArray<string>;
  /** Number of GUI elements directly under the root container. */
  rootGuiCount: number;
  /** Has the user clicked dismiss this session? */
  dismissed: boolean;
}

/**
 * Returns true when the welcome hint should be visible. The hint is
 * suppressed once *either* the scene contains user-added nodes or the root
 * GUI container has any children, or once the user dismisses it.
 */
export function shouldShowEmptyStateHint(
  inputs: EmptyStateHintVisibilityInputs,
): boolean {
  if (inputs.dismissed) return false;

  // "Scene has user content" means any node name beyond the synthetic ones.
  const hasSceneContent = inputs.sceneNodeNames.some(
    (name) => !SYNTHETIC_SCENE_NODE_NAMES.has(name),
  );
  if (hasSceneContent) return false;

  if (inputs.rootGuiCount > 0) return false;

  return true;
}

/**
 * Stateful latch around {@link shouldShowEmptyStateHint}. Once the verdict
 * latches to "hidden" (either via dismissal or because scene content
 * arrived), the helper short-circuits and returns `false` forever —
 * callers can stop reading reactive sources to avoid recomputing on every
 * scene delta. Construct a fresh latch (e.g. on reconnect, when the
 * component resets the dismissed flag) to start re-evaluating.
 */
export interface EmptyStateHintLatch {
  /** Returns the current verdict; once `false`, stays `false`. */
  visible: (inputs: EmptyStateHintVisibilityInputs) => boolean;
  /** Force the verdict back to "unknown" — used by tests. */
  reset: () => void;
}

export function createEmptyStateHintLatch(): EmptyStateHintLatch {
  let latched: boolean | null = null;
  return {
    visible(inputs) {
      if (latched === false) return false;
      const verdict = shouldShowEmptyStateHint(inputs);
      if (!verdict) {
        latched = false;
        return false;
      }
      latched = true;
      return true;
    },
    reset() {
      latched = null;
    },
  };
}
