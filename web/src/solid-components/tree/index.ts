/**
 * TreeBase component exports.
 */

// Main component
export { TreeBase, type TreeBaseProps } from "./TreeBase.tsx";

// Context and types
export type { TreeNodeData } from "./types.ts";
export {
  type TreeContextValue,
  TreeProvider,
  type TreeRowRenderContext,
  type TreeSlots,
  useTreeContext,
} from "./TreeContext.tsx";

// Row primitive
export { TreeRow, type TreeRowProps } from "./TreeRow.tsx";

// Visual components
export {
  ExpansionIndicator,
  type ExpansionIndicatorProps,
} from "./ExpansionIndicator.tsx";
export { HierarchyLine, type HierarchyLineProps } from "./HierarchyLine.tsx";

// Re-export hooks for convenience
export {
  type TreeExpansionResult,
  useTreeExpansion,
  type UseTreeExpansionOptions,
} from "../hooks/useTreeExpansion.ts";
export {
  type TreeSelectionResult,
  useTreeSelection,
  type UseTreeSelectionOptions,
} from "../hooks/useTreeSelection.ts";
export {
  type PaintingModeResult,
  usePaintingMode,
  type UsePaintingModeOptions,
} from "../hooks/usePaintingMode.ts";
export {
  type ExclusiveStateResult,
  useExclusiveState,
  type UseExclusiveStateOptions,
} from "../hooks/useExclusiveState.ts";
