import type { StandaloneDefaults } from "../protocol/config/index.ts";
import { message } from "../workbench/locale.ts";

// Keep offline boot usable without bundling a second copy of the Studio fixture.
export const studioStandaloneDefaults: StandaloneDefaults = {
  configUrl: "./configs/studio_workbench.json",
  offline: {
    schemaVersion: 1,
    title: message("Studio Workbench"),
    mode: "web",
    contributions: {
      views: [
        { id: "scene.tree", title: message("Scene"), defaultArea: "PrimarySideBar" },
        {
          id: "inspector.properties",
          title: message("Properties"),
          defaultArea: "SecondarySideBar",
        },
        { id: "output.log", title: message("Output"), defaultArea: "Panel" },
        { id: "viewport.main", title: message("Viewport"), defaultArea: "Editor" },
      ],
    },
    views: {
      "viewport.main": { kind: "viewport3d" },
      "scene.tree": { kind: "collection" },
      "inspector.properties": { kind: "propertyPanel" },
      "output.log": {
        kind: "log",
        lines: ["Studio started with the offline configuration."],
      },
    },
  },
};
