/**
 * UI debug label helpers.
 *
 * Hover tooltips, status bar entries, and panel headers in the viewer
 * shell historically appended developer-oriented suffixes to their labels
 * (e.g. `"Settings  [ui]"`, `"Top Bar  [ui]"`, `"Connected  [ui]"`,
 * `"  #widget_id"`). These were intended as a dev debugging aid but
 * surfaced unconditionally to end users. To keep them available while
 * hiding them by default, all call sites route their suffix through the
 * helpers in this module and the suffix is dropped unless the
 * `showUiDebugLabels` dev setting is enabled.
 *
 * Call these from inside a reactive context (component body, memo, effect)
 * so SolidJS tracks the dependency on the dev setting and the UI text
 * updates when the flag flips.
 */

import { useViewer } from "../context/ViewerContext.tsx";
import type { DevSettingsStore } from "../stores/devSettingsStore.ts";

/** Visible separator inserted between a label and its debug suffix. */
const SUFFIX_SEPARATOR = "  ";

/** Label suffix for purely client-only chrome (panels, viewer regions, …). */
const CLIENT_ONLY_SUFFIX = "[ui]";

/**
 * Read the current `showUiDebugLabels` flag from a store. Equivalent to
 * `store.state.showUiDebugLabels` but written as a function so callers can
 * treat the result as a reactive read.
 */
export function isUiDebugLabelsEnabled(store: DevSettingsStore): boolean {
  return store.state.showUiDebugLabels;
}

/**
 * Compose a debug-aware label string from a base text and an optional
 * suffix. The suffix is appended (with a two-space separator) only when
 * the `showUiDebugLabels` dev setting is enabled. Use `appendClientUiSuffix`
 * for the common `[ui]` case.
 *
 * @param base   The user-facing label that is always shown.
 * @param suffix The debug-only annotation (e.g. `"[ui]"`, `"#button_id"`).
 *               If `null` or empty, no suffix is appended.
 * @param store  The dev settings store to read the flag from.
 */
export function withUiDebugSuffix(
  base: string,
  suffix: string | null | undefined,
  store: DevSettingsStore,
): string {
  if (!suffix || !isUiDebugLabelsEnabled(store)) return base;
  return `${base}${SUFFIX_SEPARATOR}${suffix}`;
}

/**
 * Convenience helper that appends the `[ui]` debug suffix to a label when
 * dev labels are enabled. Intended for client-only viewer chrome that has
 * no associated server-authored widget id.
 */
export function appendClientUiSuffix(
  base: string,
  store: DevSettingsStore,
): string {
  return withUiDebugSuffix(base, CLIENT_ONLY_SUFFIX, store);
}

/**
 * Compute the debug suffix for a toolbar button that may correspond to a
 * server-authored widget. Server-created widgets surface their `#widget-id`
 * (helpful for matching console logs to clicks). Client-only widgets fall
 * back to the generic `[ui]` marker. Returns `null` when dev labels are
 * disabled so callers can render the plain tooltip.
 */
export function debugSuffixForWidget(
  widgetId: string | undefined,
  store: DevSettingsStore,
): string | null {
  if (!isUiDebugLabelsEnabled(store)) return null;
  if (widgetId && !widgetId.startsWith("__")) {
    return `#${widgetId}`;
  }
  return CLIENT_ONLY_SUFFIX;
}

/**
 * Hook variant of {@link appendClientUiSuffix} that reads the dev settings
 * store from the surrounding `ViewerContext`. Convenient for the many call
 * sites that already live inside a viewer-scoped component but don't
 * otherwise need a direct reference to the store.
 */
export function useUiDebugLabel() {
  const viewer = useViewer();
  return {
    /** Append the standard `[ui]` suffix when dev labels are enabled. */
    appendClientSuffix(base: string): string {
      return appendClientUiSuffix(base, viewer.devSettingsStore);
    },
    /** Append an arbitrary debug suffix when dev labels are enabled. */
    withSuffix(base: string, suffix: string | null | undefined): string {
      return withUiDebugSuffix(base, suffix, viewer.devSettingsStore);
    },
    /** Resolve the suffix for a (possibly server-authored) widget button. */
    suffixForWidget(widgetId: string | undefined): string | null {
      return debugSuffixForWidget(widgetId, viewer.devSettingsStore);
    },
  };
}
