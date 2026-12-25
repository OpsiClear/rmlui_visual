import { COMMAND_BUDGET_MS } from "./waitTier.ts";

export const INTERACTION_TIMING_CAPACITY = 4096; // chosen: hours of commands in about 64 KiB

export interface InteractionEvent {
  ms: number;
  budget_ms: number;
}

interface Entry extends InteractionEvent {
  seq: number;
}

export function createInteractionTimings(
  options: {
    now?: () => number;
    frame?: ((done: () => void) => void) | null;
    capacity?: number;
  } = {},
) {
  const now = options.now ?? (() => performance.now());
  let frame = options.frame !== undefined
    ? options.frame
    : typeof requestAnimationFrame === "function"
    ? (done: () => void) => requestAnimationFrame(() => done())
    : null;
  const capacity = Math.max(1, options.capacity ?? INTERACTION_TIMING_CAPACITY);
  let ring: Entry[] = [];
  let nextSeq = 0;

  function push(ms: number, budget_ms: number): Entry | undefined {
    if (!Number.isFinite(ms) || !Number.isFinite(budget_ms)) return; // JSON would write null
    const entry = { ms, budget_ms, seq: nextSeq++ };
    ring.push(entry);
    if (ring.length > capacity) ring.shift();
    return entry;
  }

  return {
    // Records when the handler returns or throws, then again at the first frame after it.
    command<T>(run: () => T): T {
      const start = now();
      try {
        return run();
      } finally {
        const written = push(now() - start, COMMAND_BUDGET_MS);
        let open = written !== undefined;
        // Each queued callback holds only its own sample, so nothing grows beyond the host's frame queue.
        if (written) {
          frame?.(() => {
            // An evicted or cleared sample is gone from the ring, so a late frame writes nothing.
            if (!open || !ring.includes(written)) return;
            open = false;
            const ms = now() - start;
            if (Number.isFinite(ms)) written.ms = ms;
          });
        }
      }
    },
    // Lets a test harness stop the recorder from scheduling real animation frames it would leak.
    setFrame(next: ((done: () => void) => void) | null): void {
      frame = next;
    },
    sample(ms: number, budgetMs: number): void {
      push(ms, budgetMs);
    },
    events(): InteractionEvent[] {
      return ring.map(({ ms, budget_ms }) => ({ ms, budget_ms }));
    },
    json(): string {
      return JSON.stringify(this.events());
    },
    clear(): void {
      ring = [];
    },
  };
}

export const interactionTimings = createInteractionTimings();
