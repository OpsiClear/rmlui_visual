import {
  checkCameraGuards,
  checkGizmoArbitration,
  checkHeadlessWorkbench,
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
      drag = { id: event.pointerId, x: event.clientX, y: event.clientY };
      ${afterDrag}
    };
    canvas.addEventListener("pointerdown", handlePointerDown);
  `;
}

Deno.test("camera checks aliased or direct early-return guards before drag", () => {
  expectErrors(checkCameraGuards(camera(`${sceneGuard}\n${hoverGuard}`)));
  expectErrors(checkCameraGuards(`canvas.addEventListener("pointerdown", (event) => {
    if (interaction.scenePointerInfo?.enabled || interaction.transformControlsHovered) return;
    drag = { id: event.pointerId };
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

const requiredSheets = [
  "src/App.css",
  "src/component-styles.css",
  "src/index.css",
  "src/icons/workbenchIcon.css",
  "src/workbench/workbenchChrome.css",
  "src/workbench/workbenchContrast.css",
  "src/workbench/views/workbenchViews.css",
  "src/modules/timeline/AnimationEditor.css",
  "src/modules/timeline/AnimationTracks.css",
  "src/modules/viewport2d/viewport2d.css",
];

Deno.test("strict sheets remain mandatory even when removed from disk", () => {
  for (const sheet of requiredSheets) {
    const remaining = requiredSheets.filter((path) => path !== sheet);
    expectErrors(
      checkStrictSheets(remaining, remaining),
      `missing strict sheet ${sheet}`,
    );
  }
});

Deno.test("strict coverage includes all web CSS sheets except generated design tokens", () => {
  const added = [
    "src/workbench/components/new/tabs.css",
    "src/visual/host.css",
    "src/modules/node_graph/minimap.css",
    "src/app/chrome/new/panel.css",
    "src/modules/viewport2d/tools/overlay.css",
    "src/modules/viewport/overlay.css",
    "src/icons/new/glyph.css",
  ];
  const stylesheets = [
    ...requiredSheets,
    ...added,
    "src/theme/generated/designTokens.generated.css",
  ];
  expectErrors(
    checkStrictSheets(requiredSheets, stylesheets),
    ...added.map((path) => `missing strict sheet ${path}`),
  );
  expectErrors(checkStrictSheets([...requiredSheets, ...added], stylesheets));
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
    checkWebLayerBoundaries("src/visual/application.tsx", 'import "../app/StudioApp.tsx";'),
    "visual must not import app",
  );
  expectErrors(
    checkWebLayerBoundaries("src/sdk/client.ts", 'import "../visual/visual.ts";'),
    "sdk must not import visual",
  );
  expectErrors(
    checkWebLayerBoundaries("src/modules/node_graph/viewport.ts", 'import "../../visual/controller.ts";'),
    "modules/node_graph must not import visual",
  );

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

Deno.test("SDK and layer checks still follow type-only imports", () => {
  const files: Record<string, string> = {
    "src/sdk/index.ts": 'export type { Options } from "../protocol";',
    "src/protocol/index.ts": 'type Options = import("npm:solid-js@1").JSX;',
  };
  expectErrors(
    checkSdkPurity("src/sdk/index.ts", (path) => files[path]),
    "src/protocol/index.ts:1: sdk graph must not transitively import npm:solid-js@1",
  );
  expectErrors(
    checkWebLayerBoundaries(
      "src/workbench/model.ts",
      'import type { Session } from "../session";',
    ),
    "workbench must not import session",
  );
});

Deno.test("headless workbench allows signals and erased UI type dependencies", () => {
  const files: Record<string, string> = {
    "src/workbench/index.ts": `
      import { createSignal } from "solid-js";
      import type { Row } from "./Row.tsx";
      export type * from "./views.ts";
      type Icon = import("../icons/Icon.tsx").Icon;
    `,
    "src/workbench/views.ts": 'import "./chrome.css";',
    "src/workbench/ui/helpDialog.ts": `
      import { type Render } from "solid-js/web";
      export { type Props } from "./Help.jsx";
    `,
  };
  expectErrors(checkHeadlessWorkbench((path) => files[path]));
});

Deno.test("headless workbench rejects UI pulled through model and help re-exports", () => {
  const files: Record<string, string> = {
    "src/workbench/index.ts": 'export * from "./store.ts";',
    "src/workbench/store.ts": 'void import("npm:solid-js@1/web");',
    "src/workbench/ui/helpDialog.ts": 'export { type Row, rows } from "./help";',
    "src/workbench/ui/help/index.ts": [
      'export { Icon } from "../../../icons/Icon";',
      'import "./help.css?inline";',
      'new URL("./Help.jsx", import.meta.url);',
    ].join("\n"),
    "src/icons/Icon/index.tsx": "export const Icon = () => <svg />;",
  };
  expectErrors(
    checkHeadlessWorkbench((path) => files[path]),
    "src/workbench/store.ts:1: headless workbench graph must not transitively import npm:solid-js@1/web",
    "src/workbench/ui/help/index.ts:1: headless workbench graph must not transitively import ../../../icons/Icon",
    "src/workbench/ui/help/index.ts:2: headless workbench graph must not transitively import ./help.css?inline",
    "src/workbench/ui/help/index.ts:3: headless workbench graph must not transitively import ./Help.jsx",
  );
});
