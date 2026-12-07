/**
 * Pure lifecycle controller for async Spark mounts.
 *
 * The Spark loader resolves asynchronously via `await getSparkModule()`.
 * Both the `SparkSplatManager` component (which owns the global
 * `SparkRenderer`) and `createSparkSplatNode` (which owns a per-message
 * `SplatMesh`) need to abort cleanly if `onCleanup` / `cleanup()` fires
 * between calling the loader and the loader resolving.
 *
 * It is not enough to set a `disposed` flag once at the top of the async
 * callback: every side effect inside the callback runs at an arbitrary
 * point in time relative to cleanup, so each `scene.add(...)`-shaped
 * mutation has to re-check whether disposal already happened. Extracting
 * the bookkeeping into a tiny pure helper makes the contract explicit
 * and lets us unit-test the race without mocking SparkJS.
 *
 * Usage:
 *   const lifecycle = createSparkSplatLifecycle();
 *   getSparkModule().then((spark) => {
 *     if (lifecycle.shouldAbort()) return;
 *     const mesh = new spark.SplatMesh(...);
 *     // Race window — cleanup() may have fired during construction:
 *     if (lifecycle.shouldAbort()) {
 *       mesh.dispose?.();
 *       return;
 *     }
 *     lifecycle.runIfActive(() => group.add(mesh));
 *   });
 *   onCleanup(() => lifecycle.dispose());
 */
export interface SparkSplatLifecycle {
  /** True once `dispose()` has been called. */
  isDisposed: () => boolean;
  /**
   * Convenience that mirrors `isDisposed()` from the perspective of
   * callers that want to bail out — purely a readability alias.
   */
  shouldAbort: () => boolean;
  /**
   * Mark the lifecycle as disposed and synchronously run every
   * cleanup callback registered with `onDispose` (in registration
   * order). Idempotent: subsequent calls are no-ops.
   */
  dispose: () => void;
  /**
   * Register a cleanup callback that should run once `dispose()` is
   * invoked. If `dispose()` has already been called, the callback runs
   * synchronously — this matters when the async loader finishes
   * **after** cleanup fired and the caller still wants to release the
   * resource it just produced. Returns an unregister function for
   * callers that want to drop the cleanup early (e.g. after a successful
   * mount when the resource is already owned elsewhere).
   */
  onDispose: (callback: () => void) => () => void;
  /**
   * Run a side effect only if the lifecycle is still active. Returns
   * `true` if the side effect was executed; `false` if it was skipped
   * because disposal already happened.
   */
  runIfActive: (sideEffect: () => void) => boolean;
}

export function createSparkSplatLifecycle(): SparkSplatLifecycle {
  let disposed = false;
  const callbacks: Array<() => void> = [];

  const dispose = () => {
    if (disposed) return;
    disposed = true;
    // Snapshot the callback list so registrations made during dispose
    // (e.g. a late-arriving resource registering its own cleanup) don't
    // mutate the array we're iterating.
    const snapshot = callbacks.splice(0, callbacks.length);
    for (const cb of snapshot) {
      cb();
    }
  };

  const onDispose = (callback: () => void) => {
    if (disposed) {
      // Race: cleanup already fired. Run the callback immediately so
      // the resource the caller is registering still gets released.
      callback();
      return () => {};
    }
    callbacks.push(callback);
    return () => {
      const index = callbacks.indexOf(callback);
      if (index !== -1) {
        callbacks.splice(index, 1);
      }
    };
  };

  return {
    isDisposed: () => disposed,
    shouldAbort: () => disposed,
    dispose,
    onDispose,
    runIfActive: (sideEffect) => {
      if (disposed) return false;
      sideEffect();
      return true;
    },
  };
}
