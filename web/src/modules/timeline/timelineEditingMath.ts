export function clampNumber(value: number, min: number, max: number) {
  return Math.min(max, Math.max(min, value));
}

export function snapTimeToFrame(time: number, fps: number) {
  const safeFps = Math.max(fps, 1);
  return Math.round(time * safeFps) / safeFps;
}
