// Public @rmlui/visual browser UI framework entry point. Host web adapters must
// build UI through these exports (bundled via web/sdk.mjs) rather than custom
// shell chrome, 2D graph renderers, or private web/src/ imports. See
// docs/USING_THE_UI_FRAMEWORK.md and tools/contracts/check_ui_ownership.py --host.
export {
  type BuiltinColorThemeData,
  VSCODE_BUILTIN_THEMES,
} from "../theme/generated/vscodeBuiltinThemes.generated.ts";
export { findBuiltinColorTheme } from "../theme/themes/vscode/index.ts";
export {
  fetchVSCodeThemeWithIncludes,
  loadVSCodeThemeFromFile,
  parseThemeJson,
  type VSCodeTheme,
  type VSCodeThemeColors,
} from "../theme/VSCodeTheme.ts";
export { type ColorCustomizations, resolveThemeVariables } from "../theme/colorResolver.ts";
export type { ThemeMode } from "../theme/types.ts";
export { mountWorkbench } from "./application.tsx";
export type {
  MountedWorkbench,
  OpenEditorOptions,
  RevealOptions,
  WorkbenchSlots,
} from "./application.tsx";
export type { ConfirmOptions } from "./confirm.tsx";
export { createWorkbenchController } from "./controller.ts";
export type * from "./controller.ts";
export type { ActionContext } from "../workbench/types.ts";
export { capitalize, language, message, type MessageTable, t } from "../workbench/locale.ts";
export type { SettingDefinition, SettingValue } from "../workbench/workbenchPreferencesData.ts";
export { actionStorySentence } from "../workbench/actionStories.ts";
export { createStoryGuide, type StoryGuide, type StoryGuideOptions } from "../workbench/storyGuide.ts";
export { attachToolHelp, type ToolHelp } from "../workbench/ui/HoverTooltip.tsx";
export { createNodeGraphViewport, type NodeContextAction, type NodeGraphViewportOptions } from "./nodeGraph.tsx";
export type * from "../modules/node_graph/types.ts";
export { createCollectionFacets } from "./collectionFacets.ts";
export type {
  CollectionFacet,
  CollectionFacetGroup,
  CollectionFacets,
} from "./collectionFacets.ts";
export { mountCollection, mountStatusBar } from "./collection.tsx";
export type {
  CollectionInteractionEvent,
  CollectionMountOptions,
  CollectionRowAttributes,
  MountedCollection,
  MountedStatusBar,
  StatusBarEntry,
  StatusBarMountOptions,
} from "./collection.tsx";
export type {
  CollectionProgress,
  CollectionRow,
  CollectionSnapshot,
  CollectionState,
  QuickPickItem,
  StatusBarItem,
} from "../workbench/types.ts";
