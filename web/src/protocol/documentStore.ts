import { batch, createSignal } from "solid-js";
import { CANONICAL_SCENE_TYPE_MAP, GUI_CONTROL_TYPES } from "./generated/sceneTypes.ts";
import type {
  CollectionRow,
  CollectionSnapshot,
  PropertyField,
} from "../workbench/types.ts";
import type {
  DocumentObjectJson,
  DocumentPatchMessage,
  DocumentSnapshotMessage,
  DocumentValueJson,
  EvaluatedValuesMessage,
  SelectionSnapshotMessage,
  StreamFrameMessage,
  TimelineStateMessage,
} from "./layer1Messages.ts";

type DocumentObjects = Record<string, DocumentObjectJson>;
type Position = { id: string; depth: number };

function hierarchy(roots: string[], objects: DocumentObjects): Position[] {
  const seen = new Set<string>();
  const stack = [...roots].reverse().map((id) => ({ id, depth: 0 }));
  const positions: Position[] = [];
  while (stack.length > 0) {
    const position = stack.pop()!;
    const { id, depth } = position;
    if (seen.has(id) || !Object.hasOwn(objects, id)) continue;
    seen.add(id);
    positions.push(position);
    const children = objects[id].children;
    for (let index = children.length - 1; index >= 0; index--) {
      stack.push({ id: children[index], depth: depth + 1 });
    }
  }
  return positions;
}

function propertyField(id: string, value: DocumentValueJson): PropertyField {
  const scalar = (
    kind: PropertyField["kind"],
    value: string | boolean | number,
  ) => ({ id, label: id, kind, value, draft: String(value) });
  const vector = (value: number[], groups?: string[]): PropertyField => ({
    id,
    label: id,
    kind: "Vector",
    draft: "",
    value,
    components: value.map((number, index) => {
      const axis = ["X", "Y", "Z"][index % 3];
      const group = groups?.[Math.floor(index / 3)];
      const label = group
        ? group + " " + axis
        : value.length <= 3
        ? axis
        : String(index + 1);
      return { suffix: label.toLowerCase(), label, draft: String(number) };
    }),
  });

  if (typeof value === "string") return scalar("Text", value);
  if (typeof value === "boolean") return scalar("Boolean", value);
  if (typeof value === "number") return scalar("Real", value);
  if (Array.isArray(value)) return vector(value);
  switch (value.$type) {
    case "int":
      return scalar("Integer", value.value);
    case "vec3":
      return vector(value.value);
    case "transform":
      return vector([...value.translation, ...value.rotation, ...value.scale], [
        "Translation",
        "Rotation",
        "Scale",
      ]);
    case "color":
      return scalar("Color", value.value);
    case "ref":
      return scalar("Text", value.id);
    case "time":
      return scalar("Time", value.flicks);
    case "blob":
      return {
        id,
        label: id,
        kind: "Text",
        value,
        draft: `${value.dtype}[${value.shape.join("x")}] (${value.byteSize} B)`,
        enabled: false,
      };
  }
}

export function sameMembers<T>(a: readonly T[], b: readonly T[]) {
  if (a === b) return true;
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) {
    if (a[i] !== b[i]) return false;
  }
  return true;
}

export type TimelineSelection = NonNullable<TimelineStateMessage["selection"]> & {
  sequenceId: string;
};

export type DocumentStore = ReturnType<typeof createDocumentStore>;

export function createDocumentStore(
  primitives = { batch, createSignal },
) {
  const { batch, createSignal } = primitives;
  const [revision, setRevision] = createSignal(0);
  const [roots, setRoots] = createSignal<string[]>([]);
  const [objects, setObjects] = createSignal<DocumentObjects>({});
  const [selectedObjectId, setSelectedObjectIdRaw] = createSignal<
    string | null
  >(
    null,
  );
  const [selectedObjectIds, setSelectedObjectIds] = createSignal<string[]>([]);
  const [evaluatedRevision, setEvaluatedRevision] = createSignal(0);
  const [evaluatedTimeFlicks, setEvaluatedTimeFlicks] = createSignal(0);
  const [evaluatedValues, setEvaluatedValues] = createSignal<
    Record<string, Record<string, DocumentValueJson>>
  >({});
  const [streamSequence, setStreamSequence] = createSignal(0);
  const [streamValues, setStreamValues] = createSignal<
    Record<string, Record<string, DocumentValueJson>>
  >({});
  const [timelineState, setTimelineState] = createSignal<
    TimelineStateMessage | null
  >(null);
  const [timelineSelection, setTimelineSelection] = createSignal<TimelineSelection>();
  let hasServerSelection = false;
  const positions = () => hierarchy(roots(), objects());
  const preorder = () => positions().map(({ id }) => id);

  function hasScene() {
    if (!roots().length) return false;
    const current = objects();
    for (const id in current) {
      const { type } = current[id];
      if (Object.hasOwn(CANONICAL_SCENE_TYPE_MAP, type) && !GUI_CONTROL_TYPES.has(type)) return true;
    }
    return false;
  }

  function setSelection(primary: string | null, ids?: readonly string[]) {
    batch(() => {
      const unique: string[] = [];
      const seen = new Set<string>();
      for (const id of ids ?? (primary !== null ? [primary] : [])) {
        if (id && !seen.has(id)) {
          seen.add(id);
          unique.push(id);
        }
      }
      if (primary !== null && primary !== "" && !seen.has(primary)) {
        unique.push(primary);
      }
      const nextPrimary = primary !== null && primary !== ""
        ? primary
        : unique.at(-1) ?? null;
      setSelectedObjectIdRaw(nextPrimary);
      if (!sameMembers(selectedObjectIds(), unique)) {
        setSelectedObjectIds(unique);
      }
    });
  }

  function setSelectedObjectId(id: string | null) {
    hasServerSelection = false;
    setSelection(id, id !== null ? [id] : []);
  }

  function replace(
    nextRevision: number,
    nextRoots: string[],
    nextObjects: DocumentObjects,
  ) {
    batch(() => {
      setRevision(nextRevision);
      if (!sameMembers(roots(), nextRoots)) {
        setRoots(nextRoots);
      }
      setObjects(nextObjects);
      const validIds = selectedObjectIds().filter((id) =>
        Object.hasOwn(nextObjects, id)
      );
      const current = selectedObjectId();
      if (current !== null && Object.hasOwn(nextObjects, current)) {
        setSelection(current, validIds.length ? validIds : [current]);
      } else if (hasServerSelection) {
        setSelection(validIds.at(-1) ?? null, validIds);
      } else {
        const fallback = nextRoots.find((id) =>
          Object.hasOwn(nextObjects, id)
        ) ?? Object.keys(nextObjects)[0] ?? null;
        setSelection(fallback, fallback !== null ? [fallback] : []);
      }
    });
  }

  function applySelection(msg: SelectionSnapshotMessage) {
    hasServerSelection = true;
    const current = objects();
    const hasObjects = Object.keys(current).length > 0;
    const valid = hasObjects
      ? msg.objects.filter((id) => Object.hasOwn(current, id))
      : msg.objects;
    const primary = msg.primary && (!hasObjects || Object.hasOwn(current, msg.primary))
      ? msg.primary
      : valid.at(-1) ?? null;
    setSelection(primary, valid);
  }

  function applyEvaluated(msg: EvaluatedValuesMessage) {
    batch(() => {
      setEvaluatedRevision(msg.revision);
      setEvaluatedTimeFlicks(msg.timeFlicks);
      setEvaluatedValues(msg.values);
    });
  }

  function applyTimelineState(msg: TimelineStateMessage) {
    // Preserve identity on playback, not across A → B → A. A headless caller
    // can receive both an echo and a peer's next pick between reads.
    const previous = timelineSelection();
    const next = msg.selection;
    if (
      (!previous && !next) ||
      (next && previous?.sequenceId === msg.sequenceId &&
        previous.primary === next.primary && sameMembers(previous.objects, next.objects))
    ) {
      setTimelineState(msg);
      return;
    }
    batch(() => {
      setTimelineSelection(next && { ...next, sequenceId: msg.sequenceId });
      setTimelineState(msg);
    });
  }

  function applyStreamFrame(msg: StreamFrameMessage) {
    batch(() => {
      setStreamSequence(msg.sequence);
      setStreamValues(msg.overrides);
    });
  }

  function evaluatedProperty(
    objectId: string,
    property: string,
  ): DocumentValueJson | undefined {
    const streamed = streamValues();
    if (
      Object.hasOwn(streamed, objectId) &&
      Object.hasOwn(streamed[objectId], property)
    ) {
      return streamed[objectId][property];
    }
    const overrides = evaluatedValues();
    if (
      Object.hasOwn(overrides, objectId) &&
      Object.hasOwn(overrides[objectId], property)
    ) {
      return overrides[objectId][property];
    }
    const current = objects();
    if (
      Object.hasOwn(current, objectId) &&
      Object.hasOwn(current[objectId].properties, property)
    ) {
      return current[objectId].properties[property];
    }
    return undefined;
  }

  function applySnapshot(msg: DocumentSnapshotMessage) {
    batch(() => {
      setEvaluatedValues({});
      setStreamSequence(0);
      setStreamValues({});
      replace(msg.revision, msg.roots, msg.objects);
    });
  }

  function applyPatch(msg: DocumentPatchMessage) {
    if (msg.replaced) {
      batch(() => {
        setEvaluatedValues({});
        setStreamSequence(0);
        setStreamValues({});
        replace(msg.revision, msg.roots, msg.objects);
      });
      return;
    }
    const next = Object.assign(
      Object.create(null) as DocumentObjects,
      objects(),
    );
    const removedIds: string[] = [];
    for (const change of msg.changes) {
      if (change.removed) {
        delete next[change.id];
        removedIds.push(change.id);
      }
    }
    if (removedIds.length > 0) {
      const currentEvaluated = evaluatedValues();
      if (removedIds.some((id) => Object.hasOwn(currentEvaluated, id))) {
        const nextEvaluated = { ...currentEvaluated };
        for (const id of removedIds) delete nextEvaluated[id];
        setEvaluatedValues(nextEvaluated);
      }
      const currentStream = streamValues();
      if (removedIds.some((id) => Object.hasOwn(currentStream, id))) {
        const nextStream = { ...currentStream };
        for (const id of removedIds) delete nextStream[id];
        setStreamValues(nextStream);
      }
    }
    Object.assign(next, msg.objects);
    if (msg.propertyPatches) {
      for (const [id, patch] of Object.entries(msg.propertyPatches)) {
        const existing = next[id];
        if (!existing) continue;
        const properties: Record<string, DocumentValueJson> = {
          ...existing.properties,
        };
        for (const [prop, val] of Object.entries(patch)) {
          if (val === null) delete properties[prop];
          else properties[prop] = val;
        }
        next[id] = { ...existing, properties };
      }
    }
    replace(msg.revision, msg.roots, next);
  }

  function toCollectionSnapshot(
    id = "document",
    label = "Document",
  ): CollectionSnapshot {
    const current = objects();
    const rows = positions().map(({ id, depth }): CollectionRow => {
      const obj = current[id];
      const name = Object.hasOwn(obj.properties, "name")
        ? obj.properties.name
        : undefined;
      return {
        id,
        title: typeof name === "string" && name ? name : id,
        detail: obj.type,
        ...(obj.parent ? { parent: obj.parent } : {}),
        depth,
        ...(obj.children.some((child) => Object.hasOwn(current, child))
          ? { expanded: true }
          : {}),
      };
    });
    return {
      id,
      label,
      tree: true,
      state: rows.length ? "Ready" : "Empty",
      rows,
    };
  }

  function toPropertyFields(objectId = selectedObjectId()): PropertyField[] {
    const current = objects();
    if (objectId === null || !Object.hasOwn(current, objectId)) return [];
    return Object.entries(current[objectId].properties).map(([id, value]) =>
      propertyField(id, evaluatedProperty(objectId, id) ?? value)
    );
  }

  return {
    revision,
    roots,
    objects,
    selectedObjectId,
    selectedObjectIds,
    setSelectedObjectId,
    setSelection,
    evaluatedRevision,
    evaluatedTimeFlicks,
    evaluatedValues,
    streamSequence,
    streamValues,
    evaluatedProperty,
    timelineState,
    timelineSelection,
    hasScene,
    preorder,
    applySnapshot,
    applyPatch,
    applySelection,
    applyEvaluated,
    applyStreamFrame,
    applyTimelineState,
    reset: () => {
      batch(() => {
        hasServerSelection = false;
        setSelection(null, []);
        setEvaluatedRevision(0);
        setEvaluatedTimeFlicks(0);
        setEvaluatedValues({});
        setStreamSequence(0);
        setStreamValues({});
        setTimelineState(null);
        setTimelineSelection(undefined);
        replace(0, [], {});
      });
    },
    toCollectionSnapshot,
    toPropertyFields,
  };
}
