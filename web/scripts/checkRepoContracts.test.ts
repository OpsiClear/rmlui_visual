import {
  checkCameraGuards,
  checkGizmoArbitration,
  checkLegacyImports,
  checkManifestParity,
  checkSdkPurity,
  checkStrictSheets,
  checkStudioWorkbenchConfigParity,
  checkTypeDocEntries,
  checkWebLayerBoundaries,
  classifyWebLayer,
  WEB_LAYER_ALLOWED,
} from "./checkRepoContracts.ts";

function expectErrors(actual: string[], ...expected: string[]) {
  if (
    actual.length !== expected.length ||
    expected.some((text, index) => !actual[index].includes(text))
  ) {
    throw new Error(
      `Expected diagnostics containing ${JSON.stringify(expected)}, got ${
        JSON.stringify(actual)
      }`,
    );
  }
}

Deno.test("manifest accepts scoped aliases, subpaths, and extra package dependencies", () => {
  expectErrors(checkManifestParity({
    solid: "npm:solid-js@^1.9.10/web",
    ui: "npm:@kobalte/core@^0.13.11",
    local: "./src/index.tsx",
  }, { "solid-js": "^1.9.10", "@kobalte/core": "^0.13.11", vite: "^5.4.21" }));
});

Deno.test("manifest reports missing dependencies, version drift, and unversioned specs", () => {
  expectErrors(
    checkManifestParity({
      ui: "npm:@kobalte/core@^0.13.11",
      three: "npm:three@^0.182.0",
      solid: "npm:solid-js",
    }, { three: "0.182.0" }),
    "missing @kobalte/core",
    "expected ^0.182.0",
    "needs a versioned npm specifier",
  );
});

Deno.test("legacy import check distinguishes module specifiers from text and relative paths", () => {
  expectErrors(checkLegacyImports(
    "fixture.tsx",
    `
    // import React from "react";
    const example = 'import("uuid")';
    export const view = <div>react-dom</div>;
    import { createSignal } from "solid-js";
    import "./react";
    import "react-compatible";
  `,
  ));
});

Deno.test("legacy import check covers all banned packages and import forms", () => {
  expectErrors(
    checkLegacyImports(
      "fixture.tsx",
      [
        'import React from "react";',
        'import "react-dom/client";',
        'import type { State }\nfrom "@react-three/fiber";',
        "const tools = import(`@react-three/drei`);",
        'export { create } from "zustand";',
        'type Draft = import("npm:immer@10").Draft<object>;',
        'import uuid = require("uuid");',
      ].join("\n"),
    ),
    "fixture.tsx:1: banned import react",
    "fixture.tsx:2: banned import react-dom/client",
    "fixture.tsx:4: banned import @react-three/fiber",
    "fixture.tsx:5: banned import @react-three/drei",
    "fixture.tsx:6: banned import zustand",
    "fixture.tsx:7: banned import npm:immer@10",
    "fixture.tsx:8: banned import uuid",
  );
});

const sceneGuard = "if (info?.enabled) return;";
const hoverGuard = "if (interaction.transformControlsHovered) { return; }";
function camera(guards: string, afterDrag = ""): string {
  return `
    const handlePointerDown = (event: PointerEvent) => {
      const info = interaction.scenePointerInfo;
      ${guards}
      dragStart = { x: event.clientX, y: event.clientY };
      ${afterDrag}
    };
    canvas.addEventListener("pointerdown", handlePointerDown);
  `;
}

Deno.test("camera checks aliased or direct early-return guards before drag", () => {
  expectErrors(checkCameraGuards(camera(`${sceneGuard}\n${hoverGuard}`)));
  expectErrors(checkCameraGuards(`canvas.addEventListener("pointerdown", () => {
    if (interaction.scenePointerInfo?.enabled || interaction.transformControlsHovered) return;
    dragStart = {};
  });`));
});

Deno.test("camera rejects missing, late, commented, or ineffective guards", () => {
  expectErrors(
    checkCameraGuards(camera(hoverGuard, sceneGuard)),
    "must check scenePointerInfo",
  );
  expectErrors(
    checkCameraGuards(camera(`${sceneGuard}\n// ${hoverGuard}`)),
    "must check transformControlsHovered",
  );
  expectErrors(
    checkCameraGuards(
      camera(
        `if (info?.enabled && interaction.transformControlsHovered) return;`,
      ),
    ),
    "must check scenePointerInfo",
    "must check transformControlsHovered",
  );
  expectErrors(
    checkCameraGuards(camera(`if (info?.enabled) console.log(info);`)),
    "must check scenePointerInfo",
    "must check transformControlsHovered",
  );
  expectErrors(
    checkCameraGuards(
      camera(`${sceneGuard}\n${hoverGuard}`).replace(
        '"pointerdown"',
        '"pointermove"',
      ),
    ),
    "cannot find the pointerdown handler",
  );
});

const hoverBridge = `
  function installTransformControlsHoverBridge() {
    canvas.addEventListener("pointerdown", syncHovered, true);
  }
`;
const lifecycle =
  "installTransformControlsHoverBridge(canvas, controls, interaction);";

Deno.test("gizmo accepts capture through the hover bridge or directly in the lifecycle", () => {
  expectErrors(checkGizmoArbitration(hoverBridge, lifecycle));
  expectErrors(checkGizmoArbitration(
    "",
    `canvas.addEventListener(
    "pointerdown", (event) => syncHovered(event, controls), { passive: true, capture: true },
  );`,
  ));
});

Deno.test("gizmo rejects bubbling, commented registration and an unused hover bridge", () => {
  for (
    const utils of [
      hoverBridge.replace(", true", ""),
      hoverBridge.replace("true", "{ capture: false, passive: true }"),
      hoverBridge.replace(
        "canvas.addEventListener",
        "// canvas.addEventListener",
      ),
    ]
  ) {
    expectErrors(
      checkGizmoArbitration(utils, lifecycle),
      "needs a capture-phase pointerdown listener",
    );
  }
  expectErrors(
    checkGizmoArbitration(hoverBridge, `// ${lifecycle}`),
    "needs a capture-phase pointerdown listener",
  );
});

Deno.test("gizmo rejects synthetic pointer handlers in either arbitration file", () => {
  expectErrors(
    checkGizmoArbitration(
      `${hoverBridge}\nconst handlers = { onPointerDown: syncHovered };`,
      `${lifecycle}\nconst handlers = { "onPointerDown": syncHovered };`,
    ),
    "gizmoUtils.ts: synthetic onPointerDown",
    "DocumentSceneLayer.tsx: synthetic onPointerDown",
  );
  expectErrors(
    checkGizmoArbitration(
      `${hoverBridge}\n// { onPointerDown: syncHovered }`,
      lifecycle,
    ),
  );
});

Deno.test("TypeDoc entry points must all exist", () => {
  const exists = (path: string) => path === "src/index.ts";
  expectErrors(checkTypeDocEntries(["src/index.ts"], exists));
  expectErrors(
    checkTypeDocEntries(["src/index.ts", "src/missing.ts"], exists),
    "typedoc.json: missing entry point src/missing.ts",
  );
});

Deno.test("strict token sheet list requires each of the three workbench sheets", () => {
  const sheets = [
    "src/workbench/workbenchChrome.css",
    "src/workbench/workbenchContrast.css",
    "src/icons/workbenchIcon.css",
  ];
  expectErrors(checkStrictSheets([...sheets, "src/other.css"]));
  for (const sheet of sheets) {
    expectErrors(
      checkStrictSheets(sheets.filter((path) => path !== sheet)),
      `STRICT_WORKBENCH_SHEETS is missing ${sheet}`,
    );
  }
});

Deno.test("studio_workbench.json parity detects drift and ignores CRLF differences", () => {
  expectErrors(checkStudioWorkbenchConfigParity('{"a": 1}\n', '{"a": 1}\r\n'));
  expectErrors(
    checkStudioWorkbenchConfigParity('{"a": 1}\n', '{"a": 2}\n'),
    "must stay byte-identical",
  );
});

Deno.test("web layer boundary check allows downward DAG imports and rejects upward or forbidden imports", () => {
  if (classifyWebLayer("src/protocol/generated/contracts.ts") !== "contracts") {
    throw new Error("Expected protocol/generated to classify as contracts");
  }
  if (classifyWebLayer("src/session/ViewerContext.test.tsx") !== null) {
    throw new Error("Expected test files to be exempt");
  }
  if (!Object.hasOwn(WEB_LAYER_ALLOWED, "session")) {
    throw new Error("Expected session layer in WEB_LAYER_ALLOWED");
  }

  expectErrors(
    checkWebLayerBoundaries(
      "src/protocol/layer1Handler.ts",
      'import type { WorkbenchStore } from "../workbench/workbenchStore.ts";',
    ),
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/viewLayout.ts",
      'import { VIEW_AREAS } from "../protocol/generated/contracts.ts";',
    ),
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/modules/viewport/CameraControls.tsx",
      'import { useViewer } from "../../session/ViewerContext.tsx";',
    ),
  );
  expectErrors(checkWebLayerBoundaries(
    "src/modules/viewport2d/Viewport2DRenderer.ts",
    'import type { Viewport2DState } from "../../workbench/types.ts";',
  ));
  expectErrors(checkWebLayerBoundaries(
    "src/app/renderWorkbenchView.tsx",
    'import { Viewport2DView } from "../modules/viewport2d/Viewport2DView.tsx";',
  ));
  expectErrors(
    checkWebLayerBoundaries(
      "src/modules/viewport2d/bad.ts",
      'import { Viewer3DViewport } from "../viewport/Viewer3DViewport.tsx";',
    ),
    "modules/viewport2d must not import modules/viewport",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/sdk/bad.ts",
      'import { Viewport2DRenderer } from "../modules/viewport2d/Viewport2DRenderer.ts";',
    ),
    "sdk must not import modules/viewport2d",
  );

  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/chromeLike.tsx",
      'import { useViewer } from "../session/ViewerContext.tsx";',
    ),
    "workbench must not import session",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/protocol/bad.ts",
      'import { StudioApp } from "../app/StudioApp.tsx";',
    ),
    "protocol must not import app",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/session/bad.ts",
      'import { TimelineBar } from "../modules/timeline/index.ts";',
    ),
    "session must not import modules/timeline",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/modules/scene/bad.ts",
      'import { ViewerToolbar } from "../viewport/ViewerToolbar.tsx";',
    ),
    "modules/scene must not import modules/viewport",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/sdk/bad.ts",
      'import { createSignal } from "solid-js";\nimport * as THREE from "three";',
    ),
    "sdk must not import solid-js",
    "sdk must not import three",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/parity.test.ts",
      'import { TopPanel } from "../app/chrome/TopPanel.tsx";',
    ),
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/badUrl.ts",
      'new Worker(new URL("../app/Worker.ts", import.meta.url));',
    ),
    "workbench must not import app",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/badEscape.ts",
      'import { StudioApp } from "../../../web/src/app/StudioApp.tsx";',
    ),
    "relative import escapes src/",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/badTestImport.ts",
      'import { x } from "./viewLayout.test.ts";',
    ),
    "production code must not import test file",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/badExtless.ts",
      'import { useViewer } from "../session";',
    ),
    "workbench must not import session",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/sdk/badThreeStdlib.ts",
      'import { OrbitControls } from "three-stdlib";',
    ),
    "sdk must not import three-stdlib",
  );

  const sdkFiles: Record<string, string> = {
    "src/sdk/index.ts": 'export * from "./client.ts";',
    "src/sdk/client.ts": 'import { foo } from "../protocol/index.ts";',
    "src/protocol/index.ts": 'import { createSignal } from "solid-js";',
  };
  expectErrors(
    checkSdkPurity("src/sdk/index.ts", (p) => sdkFiles[p]),
    "sdk graph must not transitively import solid-js",
  );
});
