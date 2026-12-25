import type * as visual from "../src/visual/visual.ts";
import type * as PublicSdk from "../sdk/index.d.ts";

// Compile-time checks ensuring web/sdk/index.d.ts stays in sync with visual.ts.
type RuntimeExports = {
  VSCODE_BUILTIN_THEMES: typeof PublicSdk.VSCODE_BUILTIN_THEMES;
  findBuiltinColorTheme: typeof PublicSdk.findBuiltinColorTheme;
  fetchVSCodeThemeWithIncludes: typeof PublicSdk.fetchVSCodeThemeWithIncludes;
  loadVSCodeThemeFromFile: typeof PublicSdk.loadVSCodeThemeFromFile;
  parseThemeJson: typeof PublicSdk.parseThemeJson;
  resolveThemeVariables: typeof PublicSdk.resolveThemeVariables;
  mountWorkbench: typeof PublicSdk.mountWorkbench;
  createWorkbenchController: typeof PublicSdk.createWorkbenchController;
  capitalize: typeof PublicSdk.capitalize;
  language: typeof PublicSdk.language;
  message: typeof PublicSdk.message;
  t: typeof PublicSdk.t;
  actionStorySentence: typeof PublicSdk.actionStorySentence;
  createStoryGuide: typeof PublicSdk.createStoryGuide;
  attachToolHelp: typeof PublicSdk.attachToolHelp;
  createNodeGraphViewport: typeof PublicSdk.createNodeGraphViewport;
  createCollectionFacets: typeof PublicSdk.createCollectionFacets;
  mountCollection: typeof PublicSdk.mountCollection;
  mountStatusBar: typeof PublicSdk.mountStatusBar;
};
const _checkForward: (v: typeof visual) => RuntimeExports = (v) => v;
void _checkForward;
