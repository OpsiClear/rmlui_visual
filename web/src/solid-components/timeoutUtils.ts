export interface TimeoutApi {
  clearTimeout: (timeoutId: number) => void;
  setTimeout: (callback: () => void, delayMs: number) => number;
}

export function scheduleResetTimeout(
  currentTimeoutId: number | undefined,
  delayMs: number,
  timeoutApi: TimeoutApi,
  onReset: () => void,
) {
  if (currentTimeoutId !== undefined) {
    timeoutApi.clearTimeout(currentTimeoutId);
  }
  return timeoutApi.setTimeout(onReset, delayMs);
}

export function clearResetTimeout(
  currentTimeoutId: number | undefined,
  timeoutApi: Pick<TimeoutApi, "clearTimeout">,
) {
  if (currentTimeoutId !== undefined) {
    timeoutApi.clearTimeout(currentTimeoutId);
  }
}
