// A clock the wait indicators read, so tests drive time instead of sleeping.
export interface WaitClock {
  now(): number;
  setTimeout(run: () => void, ms: number): number;
  clearTimeout(id: number): void;
}

export const systemWaitClock: WaitClock = {
  now: () => performance.now(),
  setTimeout: (run, ms) => globalThis.setTimeout(run, ms) as unknown as number,
  clearTimeout: (id) => globalThis.clearTimeout(id),
};

export function createManualWaitClock(): WaitClock & {
  advance(ms: number): void;
  jump(ms: number): void;
  pending(): number;
} {
  let time = 0;
  let nextId = 1;
  const timers = new Map<number, { due: number; run: () => void }>();

  // Earliest due timer at or before the limit; ties run in arming order.
  const runDue = (limit: number, setTime: boolean) => {
    for (;;) {
      let pickId = 0;
      let pickDue = Infinity;
      for (const [id, timer] of timers) {
        if (timer.due <= limit && timer.due < pickDue) {
          pickId = id;
          pickDue = timer.due;
        }
      }
      if (!pickId) return;
      const timer = timers.get(pickId)!;
      timers.delete(pickId);
      if (setTime) time = Math.max(time, pickDue);
      timer.run();
    }
  };

  return {
    now: () => time,
    setTimeout(run, ms) {
      const id = nextId++;
      timers.set(id, { due: time + Math.max(0, ms), run });
      return id;
    },
    clearTimeout: (id) => void timers.delete(id),
    advance(ms) {
      const target = time + ms;
      runDue(target, true);
      time = target;
    },
    // A throttled tab fires late: every due timer sees the final time.
    jump(ms) {
      time += ms;
      runDue(time, false);
    },
    pending: () => timers.size,
  };
}
