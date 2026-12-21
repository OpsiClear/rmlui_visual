import type {
  DialogState,
  JobsSnapshot,
  Layer1ViewMessage,
  TableSnapshot,
  Viewport2DState,
} from "./layer1Messages.ts";

import type { PendingViewport2DInvalidation } from "../workbench/types.ts";

export interface Layer1ViewState {
  tables: Record<string, TableSnapshot>;
  jobs: Record<string, JobsSnapshot>;
  dialog: DialogState | null;
  viewport2d: Record<string, Viewport2DState>;
  viewport2dInvalidations: Record<string, Record<string, PendingViewport2DInvalidation>>;
}

export function emptyLayer1ViewState(): Layer1ViewState {
  return { tables: {}, jobs: {}, dialog: null, viewport2d: {}, viewport2dInvalidations: {} };
}

function without<T>(values: Record<string, T>, id: string): Record<string, T> {
  if (!Object.hasOwn(values, id)) return values;
  const copy = { ...values };
  delete copy[id];
  return copy;
}

export function applyLayer1ViewMessage(
  state: Layer1ViewState,
  msg: Layer1ViewMessage,
): Layer1ViewState {
  switch (msg.type) {
    case "TableSnapshotMessage": {
      const { type: _type, removed, ...table } = msg;
      return {
        ...state,
        tables: removed ? without(state.tables, table.viewId) : { ...state.tables, [table.viewId]: table },
      };
    }
    case "JobsSnapshotMessage": {
      const { type: _type, ...jobs } = msg;
      return { ...state, jobs: { ...state.jobs, [jobs.viewId]: jobs } };
    }
    case "DialogStateMessage": {
      const current = state.dialog;
      if (current && (msg.open || msg.id) &&
        (msg.id === current.id ? msg.revision < current.revision : !msg.open)) return state;
      const { type: _type, ...dialog } = msg;
      return { ...state, dialog: dialog.open ? dialog : null };
    }
    case "Viewport2DStateMessage": {
      const { type: _type, removed, ...view } = msg;
      if (removed) {
        return {
          ...state,
          viewport2d: without(state.viewport2d, view.viewId),
          viewport2dInvalidations: without(state.viewport2dInvalidations, view.viewId),
        };
      }
      const previous = Object.hasOwn(state.viewport2d, view.viewId) ? state.viewport2d[view.viewId] : undefined;
      const floors = new Map(previous?.layers.map((layer) => [layer.id, layer.revision]));
      const pending = Object.hasOwn(state.viewport2dInvalidations, view.viewId)
        ? state.viewport2dInvalidations[view.viewId] : {};
      const layers = view.layers.map((layer) => {
        const revision = Math.max(layer.revision, floors.get(layer.id) ?? 0);
        return revision === layer.revision ? layer : { ...layer, revision };
      });
      const retained = Object.fromEntries(layers.filter((layer) => Object.hasOwn(pending, layer.id))
        .map((layer) => [layer.id, pending[layer.id]]));
      return {
        ...state,
        viewport2d: { ...state.viewport2d, [view.viewId]: { ...view, layers } },
        viewport2dInvalidations: Object.keys(retained).length
          ? { ...state.viewport2dInvalidations, [view.viewId]: retained }
          : without(state.viewport2dInvalidations, view.viewId),
      };
    }
    case "Viewport2DInvalidateMessage": {
      const { viewId, layerId, revision, dirtyWorldBounds } = msg;
      const view = Object.hasOwn(state.viewport2d, viewId) ? state.viewport2d[viewId] : undefined;
      const layer = view?.layers.find((layer) => layer.id === layerId);
      if (!view || !layer || revision < layer.revision) return state;
      const previous = Object.hasOwn(state.viewport2dInvalidations, viewId) ? state.viewport2dInvalidations[viewId] : {};
      const pending = Object.hasOwn(previous, layerId) ? previous[layerId] : undefined;
      const nextRects = dirtyWorldBounds && !(pending?.fullLayer) ? [...(pending?.rects ?? []), dirtyWorldBounds] : [];
      const fullLayer = !dirtyWorldBounds || pending?.fullLayer === true || nextRects.length > 64;
      return {
        ...state,
        viewport2d: {
          ...state.viewport2d,
          [viewId]: { ...view, layers: view.layers.map((item) => item === layer ? { ...item, revision } : item) },
        },
        viewport2dInvalidations: {
          ...state.viewport2dInvalidations,
          [viewId]: {
            ...previous,
            [layerId]: {
              revision,
              fullLayer,
              rects: fullLayer ? [] : nextRects,
            },
          },
        },
      };
    }
  }
}
