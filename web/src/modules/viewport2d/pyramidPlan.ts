import { isViewport2DOverviewSourcePixelLimit } from "../../protocol/layer1Messages.ts";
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

function visitRemainder(box: WorldBounds, covered: WorldBounds, visit: (part: WorldBounds) => void) {
  if (box.minY < covered.minY) visit({ ...box, maxY: covered.minY });
  if (box.maxY > covered.maxY) visit({ ...box, minY: covered.maxY });
  if (box.minX < covered.minX) visit({ ...covered, minX: box.minX, maxX: covered.minX });
  if (box.maxX > covered.maxX) visit({ ...covered, minX: covered.maxX, maxX: box.maxX });
}

export function visitParents(
  layer: Viewport2DLayerSpec,
  bounds: WorldBounds,
  levels: readonly number[],
  visit: (parent: TileCoord, covering: WorldBounds) => boolean,
  uncovered?: (part: WorldBounds) => void,
): boolean {
  if (!nonempty(bounds)) return false;
  if (!levels.length) {
    uncovered?.(bounds);
    return false;
  }
  // Declared scales need not nest. Draw coarser tiles only over uncovered regions.
  const remaining = [bounds];
  let used = false;
  for (const level of levels) {
    for (const coord of coordsIn(layer, bounds, level)) {
      const area = tileBounds(layer, coord);
      for (let i = remaining.length - 1; i >= 0; i--) {
        const box = remaining[i], covered = intersect(box, area);
        if (!nonempty(covered) || !visit(coord, covered)) continue;
        used = true;
        remaining.splice(i, 1);
        visitRemainder(box, covered, (part) => remaining.push(part));
      }
      if (!remaining.length) return true;
    }
  }
  if (uncovered) for (const box of remaining) uncovered(box);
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

export interface OverviewPlan {
  width: number;
  height: number;
  sourceWidth: number;
  sourceHeight: number;
  bounds: WorldBounds;
  level: number;
}

export function overviewSource(layer: Viewport2DLayerSpec, maxBytes: number) {
  const { overviewSourcePixelLimit = 4 * 1024 * 1024 } = layer;
  if (!isViewport2DOverviewSourcePixelLimit(overviewSourcePixelLimit) || maxBytes < 4) return;
  if (![layer.width, layer.height, layer.tileSize, layer.pixelSize].every(positive)) return;
  const bounds = {
    minX: 0, minY: 0,
    maxX: layer.width * layer.pixelSize,
    maxY: layer.height * layer.pixelSize,
  };
  if (!positive(bounds.maxX) || !positive(bounds.maxY)) return;
  return { bounds, maxPixels: Math.min(overviewSourcePixelLimit, maxBytes / 4), maxTiles: 128 };
}

// Initial coverage may use a level smaller than the navigator's sampling target.
export function planOverview(
  layer: Viewport2DLayerSpec,
  maxSide: number,
  maxBytes: number,
  coarsest = false,
): OverviewPlan | undefined {
  const source = overviewSource(layer, maxBytes);
  if (!source) return;
  const width = Math.max(1, Math.floor(Math.min(layer.width, 250, 150 * layer.width / layer.height)));
  const height = Math.max(1, Math.floor(Math.min(layer.height, 150, 250 * layer.height / layer.width)));
  const level = chooseLevel(layer, coarsest ? Infinity : Math.min(layer.width / width, layer.height / height));
  if (level < 0) return;
  const scale = levelScale(layer, level);
  const sourceWidth = Math.ceil(layer.width / scale);
  const sourceHeight = Math.ceil(layer.height / scale);
  if (
    !positive(sourceWidth) || !positive(sourceHeight) ||
    (!coarsest && (sourceWidth < width || sourceHeight < height)) ||
    sourceWidth > maxSide || sourceHeight > maxSide ||
    sourceWidth * sourceHeight > source.maxPixels ||
    Math.ceil(sourceWidth / layer.tileSize) * Math.ceil(sourceHeight / layer.tileSize) > source.maxTiles
  ) return;
  return {
    width: Math.min(width, sourceWidth), height: Math.min(height, sourceHeight),
    sourceWidth, sourceHeight, bounds: source.bounds, level,
  };
}

// At the slide edge use the same integer source dimensions as planOverview.
// Dividing scaled world coordinates can round an exact tile count upward.
function lastTile(layer: Viewport2DLayerSpec, pixels: number, edge: number, scale: number, span: number) {
  const count = edge === pixels * layer.pixelSize
    ? Math.ceil(Math.ceil(pixels / scale) / layer.tileSize)
    : Math.ceil(edge / span);
  return Math.min(maxTile, count - 1);
}

export function planPyramidTiles(
  camera: Viewport2DCamera,
  layer: Viewport2DLayerSpec,
  width: number,
  height: number,
  dpr = 1,
  unplanned?: (part: WorldBounds) => void,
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
      lastTile(layer, layer.width, bounds.maxX, scale, span),
      lastTile(layer, layer.height, bounds.maxY, scale, span),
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
  if (unplanned && positive(span)) {
    // The bounded, centre-first plan can cover less than the visible slide.
    const planned = intersect(bounds, {
      minX: firstX * span, minY: firstY * span,
      maxX: (lastX + 1) * span, maxY: (lastY + 1) * span,
    });
    if (nonempty(planned)) visitRemainder(bounds, planned, unplanned);
    else unplanned(bounds);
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
  const scale = levelScale(layer, level);
  const span = layer.tileSize * layer.pixelSize * scale;
  if (!positive(span)) return;
  const firstX = Math.floor(bounds.minX / span),
    firstY = Math.floor(bounds.minY / span);
  const lastX = lastTile(layer, layer.width, bounds.maxX, scale, span);
  const lastY = lastTile(layer, layer.height, bounds.maxY, scale, span);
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
