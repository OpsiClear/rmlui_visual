import type {
  Viewport2DCamera,
  Viewport2DLayerSpec,
} from "../../workbench/types.ts";
import { positive, viewToWorld, type WorldBounds } from "./viewport2dCamera.ts";

export interface TileCoord {
  level: number;
  tx: number;
  ty: number;
}

interface PlannedTile extends TileCoord {
  distance2: number;
}

const maxTile = 2 ** 31 - 1;

export function levelScale(layer: Viewport2DLayerSpec, level: number) {
  return layer.levelScales.length ? layer.levelScales[level] : 2 ** level;
}

export function tileBounds(
  layer: Viewport2DLayerSpec,
  coord: TileCoord,
): WorldBounds {
  const span = layer.tileSize * layer.pixelSize *
    levelScale(layer, coord.level);
  return {
    minX: coord.tx * span,
    minY: coord.ty * span,
    maxX: Math.min((coord.tx + 1) * span, layer.width * layer.pixelSize),
    maxY: Math.min((coord.ty + 1) * span, layer.height * layer.pixelSize),
  };
}

export function intersect(a: WorldBounds, b: WorldBounds): WorldBounds {
  return {
    minX: Math.max(a.minX, b.minX),
    minY: Math.max(a.minY, b.minY),
    maxX: Math.min(a.maxX, b.maxX),
    maxY: Math.min(a.maxY, b.maxY),
  };
}

export function nonempty(bounds: WorldBounds): boolean {
  return bounds.minX < bounds.maxX && bounds.minY < bounds.maxY;
}

export function visitParents(
  layer: Viewport2DLayerSpec,
  bounds: WorldBounds,
  levels: readonly number[],
  visit: (parent: TileCoord, covering: WorldBounds) => boolean,
): boolean {
  // Declared scales need not nest. Draw coarser tiles only over uncovered regions.
  let remaining = [bounds], used = false;
  for (const level of levels) {
    for (const coord of coordsIn(layer, bounds, level)) {
      const area = tileBounds(layer, coord);
      remaining = remaining.flatMap((box) => {
        const covered = intersect(box, area);
        if (!nonempty(covered) || !visit(coord, covered)) return [box];
        used = true;
        return [
          { ...box, maxY: covered.minY },
          { ...box, minY: covered.maxY },
          { ...covered, minX: box.minX, maxX: covered.minX },
          { ...covered, minX: covered.maxX, maxX: box.maxX },
        ].filter(nonempty);
      });
      if (!remaining.length) return true;
    }
  }
  return used;
}

function chooseLevel(layer: Viewport2DLayerSpec, target: number) {
  if (!layer.levelScales.length) {
    const limit = Math.min(target, Number.MAX_VALUE);
    let power = target >= 1 ? Math.min(1023, Math.floor(Math.log2(limit))) : 0;
    if (power > 0 && 2 ** power > limit) power--;
    return Math.min(layer.maxLevel, power);
  }
  let level = -1, scale = 0;
  for (let i = 0; i < layer.levelScales.length; i++) {
    const candidate = layer.levelScales[i];
    if (!positive(candidate)) continue;
    const fits = candidate <= target;
    const better = scale === 0 ||
      (fits
        ? scale > target || candidate > scale
        : scale > target && candidate < scale);
    if (better) {
      level = i;
      scale = candidate;
    }
  }
  return level;
}

export function planPyramidTiles(
  camera: Viewport2DCamera,
  layer: Viewport2DLayerSpec,
  width: number,
  height: number,
  dpr = 1,
): PlannedTile[] {
  dpr = Math.fround(dpr);
  if (
    !layer.visible || layer.tileSize <= 0 ||
    ![
      width,
      height,
      layer.width,
      layer.height,
      layer.pixelSize,
      camera.zoom,
      dpr,
    ].every(positive)
  ) return [];
  const layerWidth = layer.width * layer.pixelSize,
    layerHeight = layer.height * layer.pixelSize;
  if (!positive(layerWidth) || !positive(layerHeight)) return [];
  let level = chooseLevel(layer, 1 / (camera.zoom * dpr * layer.pixelSize));
  if (level < 0) return [];
  const view = { minX: layerWidth, minY: layerHeight, maxX: 0, maxY: 0 };
  for (const x of [0, width]) {
    for (const y of [0, height]) {
      const p = viewToWorld(camera, { x, y }, width, height);
      if (!Number.isFinite(p.x) || !Number.isFinite(p.y)) return [];
      view.minX = Math.min(view.minX, p.x);
      view.minY = Math.min(view.minY, p.y);
      view.maxX = Math.max(view.maxX, p.x);
      view.maxY = Math.max(view.maxY, p.y);
    }
  }
  const bounds = intersect(view, {
    minX: 0,
    minY: 0,
    maxX: layerWidth,
    maxY: layerHeight,
  });
  if (bounds.minX >= bounds.maxX || bounds.minY >= bounds.maxY) return [];
  const cap = 4096;
  const tileRange = (scale: number) => {
    const span = layer.tileSize * layer.pixelSize * scale;
    if (!positive(span)) return [0, 0, -1, -1] as const;
    return [
      Math.floor(bounds.minX / span),
      Math.floor(bounds.minY / span),
      Math.min(maxTile, Math.ceil(bounds.maxX / span) - 1),
      Math.min(maxTile, Math.ceil(bounds.maxY / span) - 1),
    ] as const;
  };
  const count = ([x, y, right, bottom]: readonly number[]) =>
    Math.max(0, right - x + 1) * Math.max(0, bottom - y + 1);
  let scale = levelScale(layer, level);
  let range = tileRange(scale);
  if (count(range) > cap) {
    for (const candidateLevel of parentLevels(layer, level)) {
      const candidate = levelScale(layer, candidateLevel);
      const next = tileRange(candidate);
      if (!count(next)) continue;
      scale = candidate;
      level = candidateLevel;
      range = next;
      if (count(range) <= cap) break;
    }
  }
  let [firstX, firstY, lastX, lastY] = range;
  const span = layer.tileSize * layer.pixelSize * scale;
  if (count(range) > cap) {
    const columns = Math.min(lastX - firstX + 1, Math.max(64, Math.floor(cap / (lastY - firstY + 1))));
    const rows = Math.min(lastY - firstY + 1, Math.floor(cap / columns));
    firstX = Math.max(firstX, Math.min(lastX - columns + 1, Math.floor(camera.centerX / span) - Math.floor(columns / 2)));
    firstY = Math.max(firstY, Math.min(lastY - rows + 1, Math.floor(camera.centerY / span) - Math.floor(rows / 2)));
    lastX = firstX + columns - 1;
    lastY = firstY + rows - 1;
  }
  const result: PlannedTile[] = [];
  for (let ty = firstY; ty <= lastY; ty++) {
    for (let tx = firstX; tx <= lastX; tx++) {
      const left = tx * span, top = ty * span;
      const dx = left + Math.min(span, layerWidth - left) * 0.5 - camera.centerX;
      const dy = top + Math.min(span, layerHeight - top) * 0.5 - camera.centerY;
      result.push({ level, tx, ty, distance2: dx * dx + dy * dy });
    }
  }
  return result.sort((a, b) =>
    a.distance2 - b.distance2 || a.level - b.level || a.ty - b.ty || a.tx - b.tx
  );
}

export function* coordsIn(
  layer: Viewport2DLayerSpec,
  bounds: WorldBounds,
  level: number,
): Iterable<TileCoord> {
  const span = layer.tileSize * layer.pixelSize * levelScale(layer, level);
  if (!positive(span)) return;
  const firstX = Math.floor(bounds.minX / span),
    firstY = Math.floor(bounds.minY / span);
  const lastX = Math.min(maxTile, Math.ceil(bounds.maxX / span) - 1);
  const lastY = Math.min(maxTile, Math.ceil(bounds.maxY / span) - 1);
  for (let ty = firstY; ty <= lastY; ty++) {
    for (let tx = firstX; tx <= lastX; tx++) yield { level, tx, ty };
  }
}

export function parentLevels(
  layer: Viewport2DLayerSpec,
  level: number,
): number[] {
  if (!layer.levelScales.length) {
    const count = Math.max(0, Math.min(1023, layer.maxLevel) - level);
    return Array.from({ length: count }, (_, i) => i + level + 1);
  }
  return layer.levelScales.map((scale, index) => ({ scale, index }))
    .filter(({ scale }) =>
      Number.isFinite(scale) && scale > levelScale(layer, level)
    )
    .sort((a, b) => a.scale - b.scale).map(({ index }) => index);
}
