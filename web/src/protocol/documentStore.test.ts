import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  batch,
  createEffect,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import { createDocumentStore } from "./documentStore.ts";
import type {
  DocumentObjectJson,
  DocumentSnapshotMessage,
} from "./layer1Messages.ts";

const node = (
  id: string,
  parent = "",
  children: string[] = [],
  properties: DocumentObjectJson["properties"] = {},
): DocumentObjectJson => ({ id, type: "node", parent, children, properties });

const snapshot: DocumentSnapshotMessage = {
  type: "DocumentSnapshotMessage",
  revision: 7,
  roots: ["world", "loose"],
  objects: {
    loose: node("loose"),
    world: node("world", "", ["leaf", "branch"], { name: "World" }),
    leaf: node("leaf", "world"),
    branch: node("branch", "world", ["nested"]),
    nested: node("nested", "branch"),
  },
};

function documentTest(
  run: (store: ReturnType<typeof createDocumentStore>) => void,
) {
  return () =>
    createRoot((dispose: () => void) => {
      try {
        run(createDocumentStore({ batch, createSignal }));
      } finally {
        dispose();
      }
    });
}

Deno.test(
  "document store starts empty, respects hierarchy order, projects tree, and resets",
  documentTest((store) => {
    assertEquals([
      store.revision(),
      store.roots(),
      store.objects(),
      store.selectedObjectId(),
    ], [0, [], {}, null]);
    assertEquals(store.toCollectionSnapshot(), {
      id: "document",
      label: "Document",
      tree: true,
      state: "Empty",
      rows: [],
    });
    store.applySnapshot(snapshot);
    assertEquals(store.preorder(), [
      "world",
      "leaf",
      "branch",
      "nested",
      "loose",
    ]);
    assertEquals(store.selectedObjectId(), "world");
    assertEquals(store.toCollectionSnapshot("scene.tree", "Scene"), {
      id: "scene.tree",
      label: "Scene",
      tree: true,
      state: "Ready",
      rows: [
        {
          id: "world",
          title: "World",
          detail: "node",
          depth: 0,
          expanded: true,
        },
        {
          id: "leaf",
          title: "leaf",
          detail: "node",
          parent: "world",
          depth: 1,
        },
        {
          id: "branch",
          title: "branch",
          detail: "node",
          parent: "world",
          depth: 1,
          expanded: true,
        },
        {
          id: "nested",
          title: "nested",
          detail: "node",
          parent: "branch",
          depth: 2,
        },
        { id: "loose", title: "loose", detail: "node", depth: 0 },
      ],
    });
    store.setSelectedObjectId("nested");
    store.applySnapshot({ ...snapshot, revision: 8 });
    assertEquals(store.selectedObjectId(), "nested");
    store.setSelectedObjectId(null);
    store.applySnapshot(snapshot);
    assertEquals(store.selectedObjectId(), "world");
    store.reset();
    assertEquals([
      store.revision(),
      store.roots(),
      store.objects(),
      store.selectedObjectId(),
      store.preorder(),
    ], [0, [], {}, null, []]);
  }),
);

Deno.test(
  "document patches delete removed IDs and include affected parents and moved objects",
  documentTest((store) => {
    store.applySnapshot(snapshot);
    store.setSelectedObjectId("leaf");
    store.applyPatch({
      type: "DocumentPatchMessage",
      revision: 8,
      replaced: false,
      roots: ["loose", "world"],
      changes: [
        {
          id: "leaf",
          removed: true,
          created: false,
          moved: false,
          properties: [],
        },
        {
          id: "nested",
          removed: false,
          created: false,
          moved: true,
          properties: ["name"],
        },
        {
          id: "new",
          removed: false,
          created: true,
          moved: false,
          properties: [],
        },
      ],
      objects: {
        world: node("world", "", ["branch"]),
        branch: node("branch", "world"),
        loose: node("loose", "", ["nested", "new"]),
        nested: node("nested", "loose", [], { name: "Moved" }),
        new: node("new", "loose"),
      },
    });
    assertEquals(store.revision(), 8);
    assertEquals(store.selectedObjectId(), "loose");
    assertEquals(store.preorder(), [
      "loose",
      "nested",
      "new",
      "world",
      "branch",
    ]);
    assertEquals(Object.hasOwn(store.objects(), "leaf"), false);
    assertEquals(store.toPropertyFields("nested")[0].value, "Moved");
    assertEquals(snapshot.objects.world.children, ["leaf", "branch"]);
    store.applyPatch({
      type: "DocumentPatchMessage",
      revision: 9,
      replaced: true,
      roots: [],
      changes: [],
      objects: { orphan: node("orphan") },
    });
    assertEquals(store.objects(), { orphan: node("orphan") });
    assertEquals(store.selectedObjectId(), "orphan");
    assertEquals(store.preorder(), []);
  }),
);

Deno.test(
  "document inspector projects every wire value and handles missing selection",
  documentTest((store) => {
    store.applySnapshot({
      ...snapshot,
      roots: ["props"],
      objects: {
        props: node("props", "", [], {
          name: "Camera",
          enabled: false,
          lens: 35,
          count: { $type: "int", value: 2 },
          array: [1, 2, 3],
          position: { $type: "vec3", value: [3, 4, 5] },
          transform: {
            $type: "transform",
            translation: [1, 2, 3],
            rotation: [4, 5, 6],
            scale: [7, 8, 9],
          },
          color: { $type: "color", value: "#AABBCCDD" },
          target: { $type: "ref", id: "other" },
          start: { $type: "time", flicks: 705600000 },
        }),
      },
    });
    const fields = store.toPropertyFields();
    assertEquals(fields.map(({ id, kind, value }) => [id, kind, value]), [
      ["name", "Text", "Camera"],
      ["enabled", "Boolean", false],
      ["lens", "Real", 35],
      ["count", "Integer", 2],
      ["array", "Vector", [1, 2, 3]],
      ["position", "Vector", [3, 4, 5]],
      ["transform", "Vector", [1, 2, 3, 4, 5, 6, 7, 8, 9]],
      ["color", "Color", "#AABBCCDD"],
      ["target", "Text", "other"],
      ["start", "Time", 705600000],
    ]);
    assertEquals(fields[6].components?.[3], {
      suffix: "rotation x",
      label: "Rotation X",
      draft: "4",
    });
    assertEquals(fields[1].draft, "false");
    assertEquals(store.toPropertyFields(null), []);
    assertEquals(store.toPropertyFields("missing"), []);
  }),
);

Deno.test(
  "document hierarchy skips missing nodes and visits duplicate or cyclic nodes once",
  documentTest((store) => {
    store.applySnapshot({
      ...snapshot,
      roots: ["missing", "world", "world"],
      objects: {
        world: node("world", "", ["child", "missing"]),
        child: node("child", "world", ["world"]),
      },
    });
    assertEquals(store.preorder(), ["world", "child"]);
    assertEquals(store.selectedObjectId(), "world");
  }),
);

Deno.test("document subscribers observe a complete update", () => {
  const observed: unknown[] = [];
  const { dispose, store } = createRoot((dispose: () => void) => {
    const store = createDocumentStore({ batch, createSignal });
    createEffect(() => {
      observed.push([
        store.revision(),
        store.selectedObjectId(),
        store.preorder(),
      ]);
    });
    return { dispose, store };
  });
  try {
    store.applySnapshot(snapshot);
    assertEquals(observed, [[0, null, []], [7, "world", [
      "world",
      "leaf",
      "branch",
      "nested",
      "loose",
    ]]]);
  } finally {
    dispose();
  }
});

Deno.test(
  "document store tracks server multi-selection, evaluated overrides, timeline state, and reset",
  documentTest((store) => {
    store.applySnapshot(snapshot);
    store.applySelection({
      type: "SelectionSnapshotMessage",
      primary: "branch",
      objects: ["world", "branch", "missing"],
    });
    assertEquals(store.selectedObjectId(), "branch");
    assertEquals(store.selectedObjectIds(), ["world", "branch"]);

    // Server selection may be empty and stays empty across patches.
    store.applySelection({
      type: "SelectionSnapshotMessage",
      primary: "",
      objects: [],
    });
    assertEquals(store.selectedObjectId(), null);
    assertEquals(store.selectedObjectIds(), []);

    store.applyPatch({
      type: "DocumentPatchMessage",
      revision: 8,
      replaced: false,
      roots: ["world", "loose"],
      changes: [],
      objects: {},
    });
    assertEquals(store.selectedObjectId(), null);
    assertEquals(store.selectedObjectIds(), []);

    // Evaluated overrides take precedence in evaluatedProperty and toPropertyFields.
    store.applyPatch({
      type: "DocumentPatchMessage",
      revision: 9,
      replaced: false,
      roots: ["world", "loose"],
      changes: [{
        id: "leaf",
        created: false,
        removed: false,
        moved: false,
        properties: ["transform", "tint"],
      }],
      objects: {
        leaf: node("leaf", "world", [], {
          transform: {
            $type: "transform",
            translation: [0, 0, 0],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
          },
          tint: { $type: "color", value: "#000000" },
        }),
      },
    });
    store.applySelection({
      type: "SelectionSnapshotMessage",
      primary: "leaf",
      objects: ["leaf"],
    });
    store.applyEvaluated({
      type: "EvaluatedValuesMessage",
      revision: 4,
      timeFlicks: 705_600_000,
      values: {
        leaf: {
          transform: {
            $type: "transform",
            translation: [9, 8, 7],
            rotation: [1, 2, 3],
            scale: [2, 2, 2],
          },
          tint: { $type: "color", value: "#11223344" },
        },
      },
    });
    assertEquals(store.evaluatedRevision(), 4);
    assertEquals(store.evaluatedTimeFlicks(), 705_600_000);
    assertEquals(store.evaluatedProperty("leaf", "tint"), {
      $type: "color",
      value: "#11223344",
    });
    const fields = store.toPropertyFields("leaf");
    const tint = fields.find((f) => f.id === "tint");
    const transform = fields.find((f) => f.id === "transform");
    assertEquals(tint?.draft, "#11223344");
    assertEquals(transform?.value, [9, 8, 7, 1, 2, 3, 2, 2, 2]);

    store.applyTimelineState({
      type: "TimelineStateMessage",
      sequenceId: "seq-1",
      timeFlicks: 141_120_000,
      startFlicks: 0,
      durationFlicks: 705_600_000,
      rateNumerator: 24,
      rateDenominator: 1,
      playing: true,
      loop: false,
      keyTimesFlicks: [0, 141_120_000],
    });
    assertEquals(store.timelineState()?.sequenceId, "seq-1");
    assertEquals(store.timelineState()?.playing, true);

    store.reset();
    assertEquals(store.selectedObjectIds(), []);
    assertEquals(store.evaluatedRevision(), 0);
    assertEquals(store.evaluatedValues(), {});
    assertEquals(store.timelineState(), null);
  }),
);

Deno.test(
  "document store applies propertyPatches incrementally without clobbering untouched properties",
  documentTest((store) => {
    store.applySnapshot({
      type: "DocumentSnapshotMessage",
      revision: 1,
      roots: ["cube-1"],
      objects: {
        "cube-1": node("cube-1", "", [], {
          name: "Cube 1",
          tag: "hero",
          count: { $type: "int", value: 3 },
        }),
      },
    });
    store.applyPatch({
      type: "DocumentPatchMessage",
      revision: 2,
      replaced: false,
      roots: ["cube-1"],
      changes: [{
        id: "cube-1",
        created: false,
        removed: false,
        moved: false,
        properties: ["name", "tag"],
      }],
      objects: {},
      propertyPatches: {
        "cube-1": {
          name: "Updated Cube",
          tag: null,
        },
      },
    });
    assertEquals(store.revision(), 2);
    assertEquals(store.objects()["cube-1"]?.properties, {
      name: "Updated Cube",
      count: { $type: "int", value: 3 },
    });
  }),
);

Deno.test(
  "document store resolves streamValues over evaluatedValues and clears on removal or snapshot",
  documentTest((store) => {
    store.applySnapshot({
      type: "DocumentSnapshotMessage",
      revision: 1,
      roots: ["cube-1"],
      objects: {
        "cube-1": node("cube-1", "", [], {
          transform: {
            $type: "transform",
            translation: [0, 0, 0],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
          },
        }),
      },
    });
    store.applyEvaluated({
      type: "EvaluatedValuesMessage",
      revision: 1,
      timeFlicks: 0,
      values: {
        "cube-1": {
          transform: {
            $type: "transform",
            translation: [1, 0, 0],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
          },
        },
      },
    });
    store.applyStreamFrame({
      type: "StreamFrameMessage",
      sequence: 42,
      overrides: {
        "cube-1": {
          transform: {
            $type: "transform",
            translation: [9, 8, 7],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
          },
        },
      },
    });
    assertEquals(store.streamSequence(), 42);
    assertEquals(store.evaluatedProperty("cube-1", "transform"), {
      $type: "transform",
      translation: [9, 8, 7],
      rotation: [0, 0, 0],
      scale: [1, 1, 1],
    });

    store.applyPatch({
      type: "DocumentPatchMessage",
      revision: 2,
      replaced: false,
      roots: [],
      changes: [{
        id: "cube-1",
        created: false,
        removed: true,
        moved: false,
        properties: [],
      }],
      objects: {},
    });
    assertEquals(store.streamValues(), {});
    assertEquals(store.evaluatedValues(), {});
  }),
);
