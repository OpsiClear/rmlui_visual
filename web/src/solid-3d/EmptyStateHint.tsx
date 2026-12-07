/**
 * EmptyStateHint - First-run welcome card.
 *
 * Shows a dismissable, center-overlay card when the user has not added any
 * scene nodes or GUI controls yet. The intent is to give brand-new
 * `viser.ViserServer()` users a hint that they need to populate the scene
 * from Python — otherwise the canvas is just black with no signal.
 *
 * Visibility is driven by two predicates ("is the scene empty?" and "does the
 * root GUI container have any children?") and a session-scoped dismiss flag
 * — we deliberately do *not* persist dismissal across reloads so the user
 * sees the hint again on the next connection.
 */
import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  Show,
} from "solid-js";

import { useViewer } from "../context/ViewerContext.tsx";
import { useControlPanelServerState } from "../apps/hooks/index.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import {
  createEmptyStateHintLatch,
  type EmptyStateHintVisibilityInputs,
  shouldShowEmptyStateHint,
  SYNTHETIC_SCENE_NODE_NAMES,
} from "./emptyStateHint.ts";

// Re-export the pure helpers so callers can import them from either the
// component or the helper module — both surfaces are stable for tests and
// downstream code.
export {
  createEmptyStateHintLatch,
  shouldShowEmptyStateHint,
  SYNTHETIC_SCENE_NODE_NAMES,
};
export type { EmptyStateHintVisibilityInputs };

// =============================================================================
// Component
// =============================================================================

interface EmptyStateHintProps {
  /** Override visibility — when omitted the component computes its own. */
  show?: () => boolean;
}

const ROOT_CONTAINER_UUID = "root";
const LEARN_MORE_HREF = "https://viser.studio";

/**
 * Welcome card shown on first connection when no content is yet on screen.
 */
export const EmptyStateHint: Component<EmptyStateHintProps> = (props) => {
  const viewer = useViewer();
  const controlPanelState = useControlPanelServerState();
  const [dismissed, setDismissed] = createSignal(false);
  // Latched verdict — once the hint becomes "hidden", we stop re-reading
  // the scene-graph keys on every delta. Reset whenever the dismissed
  // flag flips back to false (e.g. on reconnect — see below).
  let latch = createEmptyStateHintLatch();

  // Reset the dismissed flag whenever the websocket reconnects: the
  // component itself does not unmount across reconnects (the viewer keeps
  // the canvas mounted), so without this hook the docstring claim ("the
  // user sees the hint again on the next connection") never holds. We
  // watch the same signal `ConnectionStatus.tsx` uses.
  createEffect((prevConnected: boolean | undefined) => {
    const isConnected = viewer.websocketConnected();
    if (isConnected && prevConnected === false) {
      // Disconnected → connected transition. Reset both the dismiss flag
      // and the short-circuit latch so the hint can re-evaluate from
      // scratch on the new session.
      setDismissed(false);
      latch = createEmptyStateHintLatch();
    }
    return isConnected;
  }, undefined);

  // Read the scene-tree node names reactively. The Solid store proxy makes
  // `Object.keys(...)` a tracked read so we re-evaluate when nodes appear.
  // Once the latch has decided "hidden" we stop reading this entirely.
  const sceneNodeNames = () => Object.keys(viewer.sceneTreeStore.domainState);

  // Count of GUI ids directly under the root container, mirroring the
  // pattern used by `RightPanel.tsx` (`guiUuidSetFromContainerUuid["root"]`).
  const rootGuiCount = createMemo(() => {
    const state = controlPanelState();
    if (!state) return 0;
    const idSet = state.guiUuidSetFromContainerUuid[ROOT_CONTAINER_UUID];
    return idSet ? Object.keys(idSet).length : 0;
  });

  const computedShow = createMemo(() =>
    latch.visible({
      sceneNodeNames: sceneNodeNames(),
      rootGuiCount: rootGuiCount(),
      dismissed: dismissed(),
    })
  );

  const visible = () => (props.show ? props.show() : computedShow());

  return (
    <Show when={visible()}>
      <div
        role="status"
        aria-live="polite"
        aria-label="Welcome to Viser"
        data-testid="viser-empty-state-hint"
        style={{
          position: "absolute",
          top: "50%",
          left: "50%",
          transform: "translate(-50%, -50%)",
          "z-index": "5",
          "max-width": "min(28rem, calc(100% - 2rem))",
          padding: "var(--viser-spacing-lg, 1.5rem)",
          "background-color":
            "var(--vscode-editorWidget-background, rgba(30, 30, 30, 0.92))",
          color: "var(--vscode-foreground, #d4d4d4)",
          border:
            "1px solid var(--vscode-editorWidget-border, rgba(255, 255, 255, 0.1))",
          "border-radius": "var(--viser-radius-md, 8px)",
          "box-shadow":
            "var(--viser-shadow-dropdown, 0 8px 24px rgba(0, 0, 0, 0.4))",
          "font-family":
            "var(--viser-typography-fontFamily-base, system-ui, -apple-system, sans-serif)",
          "font-size": "var(--viser-typography-fontSize-sm, 13px)",
          "line-height": "1.5",
          "pointer-events": "auto",
        }}
      >
        <div
          style={{
            display: "flex",
            "align-items": "center",
            "justify-content": "space-between",
            "margin-bottom": "var(--viser-spacing-sm, 0.5rem)",
          }}
        >
          <h2
            style={{
              margin: 0,
              "font-size": "var(--viser-typography-fontSize-md, 15px)",
              "font-weight": "600",
              color: "var(--vscode-foreground, #d4d4d4)",
            }}
          >
            Welcome to Viser
          </h2>
          <button
            type="button"
            onClick={() => setDismissed(true)}
            aria-label="Dismiss welcome hint"
            data-testid="viser-empty-state-hint-dismiss"
            style={{
              background: "none",
              border: "none",
              color: "var(--vscode-foreground, #d4d4d4)",
              cursor: "pointer",
              padding: "var(--viser-spacing-xs, 0.25rem)",
              display: "flex",
              "align-items": "center",
              "justify-content": "center",
              "border-radius": "var(--viser-radius-xs, 3px)",
              opacity: "var(--viser-opacity-subtle, 0.7)",
            }}
          >
            <LucideIcon name="x" size={16} stroke-width={2} />
          </button>
        </div>

        <p style={{ margin: "0 0 var(--viser-spacing-sm, 0.5rem)" }}>
          Add 3D content from Python:
        </p>
        <pre
          style={{
            margin: "0 0 var(--viser-spacing-md, 1rem)",
            padding: "var(--viser-spacing-sm, 0.5rem)",
            "background-color":
              "var(--vscode-textCodeBlock-background, rgba(0, 0, 0, 0.3))",
            "border-radius": "var(--viser-radius-xs, 3px)",
            "font-family":
              "var(--viser-typography-fontFamily-mono, 'SF Mono', Menlo, monospace)",
            "font-size": "var(--viser-typography-fontSize-xs, 12px)",
            "white-space": "pre",
            overflow: "auto",
            color: "var(--vscode-textPreformat-foreground, #ce9178)",
          }}
        >{`server.scene.add_icosphere(...)
server.gui.add_slider(...)`}</pre>

        <p
          style={{
            margin: "0 0 var(--viser-spacing-md, 1rem)",
            color: "var(--vscode-descriptionForeground, #9d9d9d)",
            "font-size": "var(--viser-typography-fontSize-xs, 12px)",
          }}
        >
          Tip: drag to orbit, right-click for context menu.
        </p>

        <a
          href={LEARN_MORE_HREF}
          target="_blank"
          rel="noreferrer noopener"
          style={{
            display: "inline-flex",
            "align-items": "center",
            gap: "var(--viser-spacing-xs, 0.25rem)",
            color: "var(--vscode-textLink-foreground, #3794ff)",
            "text-decoration": "none",
            "font-size": "var(--viser-typography-fontSize-sm, 13px)",
          }}
        >
          Learn more
          <LucideIcon name="arrow-right" size={14} stroke-width={2} />
        </a>
      </div>
    </Show>
  );
};

export default EmptyStateHint;
