import type {
  PendingViewport2DInvalidation,
  Viewport2DState,
} from "../types.ts";
import type { SignalCreator } from "./storeTypes.ts";

export function createViewport2dState(signal: SignalCreator) {
  const [viewport2d, setRawViewport2d] = signal<
    Record<string, Viewport2DState>
  >({});
  const [viewport2dInvalidations, setRawViewport2dInvalidations] = signal<
    Record<string, Record<string, PendingViewport2DInvalidation>>
  >({});
  let invalidationSeq = 0;
  const invalidationHistory = new Map<
    string,
    Array<{ seq: number; layerId: string; entry: PendingViewport2DInvalidation }>
  >();
  const invalidationOverflow = new Map<
    string,
    { seq: number; layers: Map<string, number> }
  >();

  function setViewport2d(next: Parameters<typeof setRawViewport2d>[0]) {
    setRawViewport2d((current) => {
      const resolved = typeof next === "function" ? next(current) : next;
      for (const viewId of invalidationHistory.keys()) {
        if (!Object.hasOwn(resolved, viewId)) {
          invalidationHistory.delete(viewId);
          invalidationOverflow.delete(viewId);
        }
      }
      for (const [viewId, overflow] of invalidationOverflow) {
        if (!Object.hasOwn(resolved, viewId)) {
          invalidationOverflow.delete(viewId);
        } else {
          const activeLayers = resolved[viewId].layers;
          for (const layerId of overflow.layers.keys()) {
            if (!activeLayers.some((layer) => layer.id === layerId)) {
              overflow.layers.delete(layerId);
            }
          }
          if (!overflow.layers.size) invalidationOverflow.delete(viewId);
        }
      }
      return resolved;
    });
  }

  function recordViewport2dInvalidation(
    viewId: string,
    layerId: string,
    entry: PendingViewport2DInvalidation,
  ) {
    let entries = invalidationHistory.get(viewId);
    if (!entries) {
      entries = [];
      invalidationHistory.set(viewId, entries);
    }
    entries.push({ seq: ++invalidationSeq, layerId, entry });
    if (entries.length > 128) {
      const evicted = entries.shift();
      if (evicted) {
        let overflow = invalidationOverflow.get(viewId);
        if (!overflow) {
          overflow = { seq: evicted.seq, layers: new Map() };
          invalidationOverflow.set(viewId, overflow);
        }
        overflow.seq = Math.max(overflow.seq, evicted.seq);
        const prevRev = overflow.layers.get(evicted.layerId);
        if (prevRev === undefined || evicted.entry.revision > prevRev) {
          overflow.layers.set(evicted.layerId, evicted.entry.revision);
        }
      }
    }
  }

  function setViewport2dInvalidations(
    next: Parameters<typeof setRawViewport2dInvalidations>[0],
  ) {
    setRawViewport2dInvalidations(next);
  }

  function readViewport2dInvalidations(viewId: string, sinceSeq: number) {
    const overflow = invalidationOverflow.get(viewId);
    const entries = invalidationHistory.get(viewId);
    const merged: Record<string, PendingViewport2DInvalidation> = {};
    let latest = sinceSeq;
    if (overflow && sinceSeq < overflow.seq) {
      latest = Math.max(latest, overflow.seq);
      for (const [layerId, revision] of overflow.layers) {
        merged[layerId] = { revision, fullLayer: true, rects: [] };
      }
    }
    if (entries?.length) {
      const mutable = new Map<
        string,
        PendingViewport2DInvalidation["rects"][number][]
      >();
      for (const item of entries) {
        if (item.seq <= sinceSeq) continue;
        latest = Math.max(latest, item.seq);
        const prior = merged[item.layerId];
        if (!prior) {
          merged[item.layerId] = item.entry;
        } else if (item.entry.revision >= prior.revision) {
          const fullLayer = prior.fullLayer || item.entry.fullLayer;
          if (fullLayer) {
            merged[item.layerId] = {
              revision: item.entry.revision,
              fullLayer: true,
              rects: [],
            };
            mutable.delete(item.layerId);
          } else {
            let rects = mutable.get(item.layerId);
            if (!rects) {
              rects = prior.rects.slice();
              mutable.set(item.layerId, rects);
            }
            if (rects.length + item.entry.rects.length > 64) {
              merged[item.layerId] = {
                revision: item.entry.revision,
                fullLayer: true,
                rects: [],
              };
              mutable.delete(item.layerId);
            } else {
              for (const r of item.entry.rects) rects.push(r);
              merged[item.layerId] = {
                revision: item.entry.revision,
                fullLayer: false,
                rects,
              };
            }
          }
        }
      }
    }
    return { seq: latest, invalidations: merged };
  }

  function consumeViewport2dInvalidations(viewId: string) {
    let consumed: Record<string, PendingViewport2DInvalidation> = {};
    setRawViewport2dInvalidations((pending) => {
      if (!Object.hasOwn(pending, viewId)) return pending;
      consumed = pending[viewId];
      const next = { ...pending };
      delete next[viewId];
      return next;
    });
    return consumed;
  }

  return {
    viewport2d,
    setViewport2d,
    viewport2dInvalidations,
    readViewport2dInvalidations,
    consumeViewport2dInvalidations,
    recordViewport2dInvalidation,
    setViewport2dInvalidations,
  };
}
