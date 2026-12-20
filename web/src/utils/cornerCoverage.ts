// Match the native 8×8 pixel-center grid using integer sixteenths.
export function coverage(x: number, y: number, radius: number) {
  if (x < 0 || y < 0) return 0;
  if (x >= radius || y >= radius) return 64;
  const dx = (radius - x) * 16;
  const dy = (radius - y) * 16;
  const squared = radius * radius * 256;
  let inside = 0;
  for (let v = dy - 15; v < dy; v += 2) {
    for (let u = dx - 15; u < dx; u += 2) {
      if (u * u + v * v <= squared) inside++;
    }
  }
  return inside;
}
