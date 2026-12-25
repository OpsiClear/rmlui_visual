// Wait thresholds follow rule time-response-tiers: under 100 ms no indicator, 0.1-1 s a subtle
// busy cue, 1-10 s labelled progress, over 10 s a background state with a way out.
export const WAIT_BRIEF_MS = 100; // time-response-tiers
export const WAIT_SHORT_MS = 1000; // time-response-tiers
export const WAIT_LONG_MS = 10000; // time-response-tiers
// Rule time-indicator-delay: a busy cue waits out the instant tier, so a quick reply never flashes it.
export const INDICATOR_DELAY_MS = WAIT_BRIEF_MS;
export const INDICATOR_MIN_VISIBLE_MS = 500; // chosen: long enough to read as one state, not a flash
export const COMMAND_BUDGET_MS = 400; // time-command-speed
export const COMMAND_ACK_TIMEOUT_MS = WAIT_LONG_MS; // an unanswered command is a long wait
export const DISPLAY_REFRESH_HZ = 60; // display.refresh_hz of the default rules profile
export const FRAME_BUDGET_MS = 1000 / DISPLAY_REFRESH_HZ;

export type WaitTier = "instant" | "brief" | "short" | "long";
export type ShownTier = Exclude<WaitTier, "instant">;

// A tier starts at elapsed >= its threshold so a timer set for a threshold lands in the new tier.
// Negative and NaN elapsed times are instant.
export function waitTier(elapsedMs: number): WaitTier {
  if (elapsedMs >= WAIT_LONG_MS) return "long";
  if (elapsedMs >= WAIT_SHORT_MS) return "short";
  if (elapsedMs >= WAIT_BRIEF_MS) return "brief";
  return "instant";
}

// What a busy indicator shows now: nothing before the delay, the wait's tier after it, and after a
// settle the tier it had then until it has been visible for the minimum.
export function indicatorTier(
  pendingSinceMs: number,
  settledAtMs: number | undefined,
  nowMs: number,
): ShownTier | undefined {
  if (settledAtMs === undefined) {
    const elapsed = nowMs - pendingSinceMs; // a clock that stepped backwards shows nothing
    return elapsed >= INDICATOR_DELAY_MS ? (waitTier(elapsed) as ShownTier) : undefined;
  }
  const settledElapsed = settledAtMs - pendingSinceMs;
  if (!(settledElapsed >= INDICATOR_DELAY_MS)) return undefined;
  if (nowMs >= pendingSinceMs + INDICATOR_DELAY_MS + INDICATOR_MIN_VISIBLE_MS) return undefined;
  return waitTier(settledElapsed) as ShownTier;
}

// Milliseconds until indicatorTier can next change; Infinity when it never will.
export function nextIndicatorChangeMs(
  pendingSinceMs: number,
  settledAtMs: number | undefined,
  nowMs: number,
): number {
  if (settledAtMs !== undefined) {
    if (!(settledAtMs - pendingSinceMs >= INDICATOR_DELAY_MS)) return Infinity;
    const release = pendingSinceMs + INDICATOR_DELAY_MS + INDICATOR_MIN_VISIBLE_MS - nowMs;
    return release > 0 ? release : Infinity;
  }
  const elapsed = nowMs - pendingSinceMs;
  for (const threshold of [INDICATOR_DELAY_MS, WAIT_SHORT_MS, WAIT_LONG_MS]) {
    if (!(elapsed >= threshold)) return pendingSinceMs + threshold - nowMs;
  }
  return Infinity;
}

// Copy is provisional: the error-wording plan owns the final text.
export function longWaitMessage(noun: string, remedy: string): string {
  return `Still loading ${noun}. The host has not answered for ${WAIT_LONG_MS / 1000} seconds. ${remedy}`;
}
