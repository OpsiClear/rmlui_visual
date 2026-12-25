import { WAIT_SHORT_MS } from "./waitTier.ts";

export const ETA_MIN_SAMPLES = 3; // chosen: two intervals, so one burst cannot set the rate
export const ETA_MIN_WINDOW_MS = WAIT_SHORT_MS;
// chosen: about 116 days; a longer estimate gives the reader nothing to act on, and the hour count stays small
export const ETA_MAX_SECONDS = 1e7;

export interface JobEtaEstimator {
  observe(fraction: number, nowMs: number): void;
  secondsRemaining(nowMs: number): number | undefined;
}

// Average rate since the first sample. Progress that goes backwards restarts the estimate;
// a stalled or finished job has none.
export function createJobEtaEstimator(): JobEtaEstimator {
  let count = 0;
  let firstFraction = 0, lastFraction = 0, firstMs = 0, lastMs = 0;
  return {
    observe(fraction, nowMs) {
      if (!Number.isFinite(fraction) || !Number.isFinite(nowMs)) return;
      if (count === 0 || fraction < lastFraction) {
        firstFraction = lastFraction = fraction;
        firstMs = lastMs = nowMs;
        count = 1;
      } else if (fraction > lastFraction) {
        lastFraction = fraction;
        lastMs = nowMs;
        count++;
      }
    },
    secondsRemaining(nowMs) {
      if (count < ETA_MIN_SAMPLES || lastMs - firstMs < ETA_MIN_WINDOW_MS || lastFraction >= 1) return undefined;
      const rate = (lastFraction - firstFraction) / (lastMs - firstMs);
      const remainingMs = (1 - lastFraction) / rate - (nowMs - lastMs);
      return remainingMs > 0 ? remainingMs / 1000 : undefined;
    },
  };
}

// Empty for no estimate
export function etaLabel(seconds: number): string {
  if (!(seconds >= 0 && seconds <= ETA_MAX_SECONDS)) return "";
  if (seconds < 5) return "A few seconds left";
  const fiveSeconds = Math.ceil(seconds / 5) * 5;
  if (fiveSeconds < 60) return `About ${fiveSeconds} s left`;
  const minutes = Math.ceil(seconds / 60);
  if (minutes < 60) return `About ${minutes} min left`;
  return `About ${Math.ceil(seconds / 3600)} h left`;
}
