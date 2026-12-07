import { batch, createSignal } from "solid-js";
import type {
  CollectionRow,
  CollectionSnapshot,
  PropertyField,
} from "../types.ts";
import type {
  DocumentObjectJson,
  DocumentPatchMessage,
  DocumentSnapshotMessage,
  DocumentValueJson,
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
  }
}

export type DocumentStore = ReturnType<typeof createDocumentStore>;

export function createDocumentStore(
  primitives = { batch, createSignal },
) {
  const { batch, createSignal } = primitives;
  const [revision, setRevision] = createSignal(0);
  const [roots, setRoots] = createSignal<string[]>([]);
  const [objects, setObjects] = createSignal<DocumentObjects>({});
  const [selectedObjectId, setSelectedObjectId] = createSignal<string | null>(
    null,
  );
  const positions = () => hierarchy(roots(), objects());
  const preorder = () => positions().map(({ id }) => id);

  function replace(
    nextRevision: number,
    nextRoots: string[],
    nextObjects: DocumentObjects,
  ) {
    batch(() => {
      setRevision(nextRevision);
      setRoots(nextRoots);
      setObjects(nextObjects);
      setSelectedObjectId((current) =>
        current !== null && Object.hasOwn(nextObjects, current)
          ? current
          : nextRoots.find((id) => Object.hasOwn(nextObjects, id)) ??
            Object.keys(nextObjects)[0] ?? null
      );
    });
  }

  function applySnapshot(msg: DocumentSnapshotMessage) {
    replace(msg.revision, msg.roots, msg.objects);
  }

  function applyPatch(msg: DocumentPatchMessage) {
    if (msg.replaced) {
      replace(msg.revision, msg.roots, msg.objects);
      return;
    }
    const next = Object.assign(
      Object.create(null) as DocumentObjects,
      objects(),
    );
    for (const change of msg.changes) {
      if (change.removed) delete next[change.id];
    }
    Object.assign(next, msg.objects);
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
      propertyField(id, value)
    );
  }

  return {
    revision,
    roots,
    objects,
    selectedObjectId,
    setSelectedObjectId,
    preorder,
    applySnapshot,
    applyPatch,
    reset: () => {
      replace(0, [], {});
    },
    toCollectionSnapshot,
    toPropertyFields,
  };
}
