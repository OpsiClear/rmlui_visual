export type FrameLoopCallback<TState> = (state: TState, delta: number) => void;

export interface FrameLoopError<TState> {
  error: unknown;
  callback: FrameLoopCallback<TState>;
  priority: number;
  index: number;
}

export type FrameLoopErrorHandler<TState> = (
  error: FrameLoopError<TState>,
) => void;

interface FrameCallbackEntry<TState> {
  callback: FrameLoopCallback<TState>;
  priority: number;
}

export interface FrameLoop<TState> {
  register: (
    callback: FrameLoopCallback<TState>,
    priority?: number,
  ) => () => void;
  execute: (
    delta: number,
    state: TState,
    onError?: FrameLoopErrorHandler<TState>,
  ) => void;
  clear: () => void;
}

export function createFrameLoop<TState>(): FrameLoop<TState> {
  const frameCallbacks = new Map<symbol, FrameCallbackEntry<TState>>();
  let sortedCallbacks: FrameCallbackEntry<TState>[] = [];
  let needsSort = false;

  return {
    register(callback, priority = 0) {
      const id = Symbol();
      frameCallbacks.set(id, { callback, priority });
      needsSort = true;

      return () => {
        frameCallbacks.delete(id);
        needsSort = true;
      };
    },
    execute(delta, state, onError) {
      if (needsSort) {
        sortedCallbacks = Array.from(frameCallbacks.values()).sort(
          (a, b) => a.priority - b.priority,
        );
        needsSort = false;
      }

      for (const [index, entry] of sortedCallbacks.entries()) {
        try {
          entry.callback(state, delta);
        } catch (error) {
          onError?.({
            error,
            callback: entry.callback,
            priority: entry.priority,
            index,
          });
        }
      }
    },
    clear() {
      frameCallbacks.clear();
      sortedCallbacks = [];
      needsSort = false;
    },
  };
}
