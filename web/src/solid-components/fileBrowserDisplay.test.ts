import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  createFileBrowserBreadcrumbs,
  type FileBrowserNodeData,
  filterFileBrowserData,
  flattenFileBrowserData,
} from "./fileBrowserDisplay.ts";

const sampleTree: FileBrowserNodeData[] = [
  {
    path: "project",
    label: "project",
    is_folder: true,
    children: [
      {
        path: "project/src",
        label: "src",
        is_folder: true,
        children: [
          {
            path: "project/src/main.py",
            label: "main.py",
            is_folder: false,
          },
        ],
      },
      {
        path: "project/README.md",
        label: "README.md",
        is_folder: false,
      },
    ],
  },
];

Deno.test("filterFileBrowserData returns the original tree for an empty query", () => {
  assertStrictEquals(filterFileBrowserData(sampleTree, ""), sampleTree);
});

Deno.test("filterFileBrowserData keeps ancestor folders for descendant matches", () => {
  const filtered = filterFileBrowserData(sampleTree, "main.py");
  const flattened = flattenFileBrowserData(filtered);

  assertEquals(flattened.rootIds, ["project"]);
  assertEquals(flattened.allNodeIds, [
    "project/src/main.py",
    "project/src",
    "project",
  ]);
});

Deno.test("filterFileBrowserData keeps full subtree when a folder label matches", () => {
  const filtered = filterFileBrowserData(sampleTree, "src");
  const flattened = flattenFileBrowserData(filtered);

  assertEquals(flattened.allNodeIds, [
    "project/src/main.py",
    "project/src",
    "project",
  ]);
});

Deno.test("createFileBrowserBreadcrumbs uses label lookups for each segment", () => {
  const breadcrumbs = createFileBrowserBreadcrumbs(
    "project/src/main.py",
    (path) =>
      ({
        "project": "Project",
        "project/src": "Source",
        "project/src/main.py": "main.py",
      })[path],
  );

  assertEquals(breadcrumbs, [
    { label: "Project", path: "project" },
    { label: "Source", path: "project/src" },
    { label: "main.py", path: "project/src/main.py" },
  ]);
});
