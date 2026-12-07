/**
 * useGuiContainer - Hook for accessing the GuiContainer component.
 *
 * Provides the GuiContainer component for rendering nested GUI containers.
 * This is typically used by container-type components like Folder and TabGroup.
 *
 * @example
 * ```typescript
 * const GuiContainer = useGuiContainer();
 *
 * return (
 *   <div>
 *     <GuiContainer containerUuid={folderUuid} />
 *   </div>
 * );
 * ```
 */

import { type JSX, useContext } from "solid-js";
import { GuiComponentContext } from "../../solid-control-panel/GuiComponentContext.tsx";

/**
 * Hook for accessing the GuiContainer rendering component.
 *
 * @returns GuiContainer component that renders children of a container UUID
 * @throws Error if used outside GuiComponentContext.Provider
 */
export function useGuiContainer(): (
  props: { containerUuid: string },
) => JSX.Element {
  const context = useContext(GuiComponentContext);

  if (!context) {
    throw new Error(
      "useGuiContainer must be used within GuiComponentContext.Provider",
    );
  }

  return context.GuiContainer;
}
