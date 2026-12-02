import { createEffect, createSignal, onCleanup, Show } from "solid-js";
import { Portal } from "solid-js/web";
import { useControlPanelServerState } from "../apps/hooks/index.ts";
import GeneratedGuiContainer from "../solid-control-panel/Generated.tsx";
import { useViewer } from "../context/ViewerContext.tsx";
import { attachDelayedDismissListeners } from "../utils/delayedDismiss.ts";

export default function ContextMenu(props: {
  visible: boolean;
  x: number;
  y: number;
  onClose: () => void;
}) {
  let ref: HTMLDivElement | undefined;
  const viewer = useViewer();
  const controlPanelState = useControlPanelServerState();

  // Clamped position signals — start at click position, then adjust after measuring.
  const [clampedX, setClampedX] = createSignal(props.x);
  const [clampedY, setClampedY] = createSignal(props.y);

  // Check if there are any items in the context menu container.
  // Use containerVersion for fine-grained reactivity - only re-evaluate when context_menu changes
  const hasItems = () => {
    const state = controlPanelState();
    if (!state) return false;
    // deno-lint-ignore no-unused-vars
    const _version = state.containerVersion["context_menu"] ?? 0;
    return Object.keys(
      state.guiUuidSetFromContainerUuid["context_menu"] ?? {},
    )
      .length > 0;
  };

  // Whenever the menu becomes visible at a new position, measure and clamp.
  createEffect(() => {
    if (!props.visible || !hasItems()) return;
    // Reset to click position first so the element renders near the cursor.
    setClampedX(props.x);
    setClampedY(props.y);
    // After the DOM updates, measure the actual menu size and clamp.
    requestAnimationFrame(() => {
      if (!ref) return;
      const rect = ref.getBoundingClientRect();
      const vw = globalThis.innerWidth;
      const vh = globalThis.innerHeight;
      setClampedX(Math.min(props.x, Math.max(0, vw - rect.width)));
      setClampedY(Math.min(props.y, Math.max(0, vh - rect.height)));
    });
  });

  createEffect(() => {
    if (!props.visible || !hasItems()) return;

    const cleanup = attachDelayedDismissListeners({
      documentApi: document,
      timerApi: window,
      onClose: props.onClose,
      isTargetInside: (target) =>
        !!ref && !!target && ref.contains(target as Node),
    });

    onCleanup(cleanup);
  });

  return (
    <Show when={props.visible && hasItems()}>
      <Portal>
        <div
          ref={ref}
          class="viser-context-menu"
          style={{
            position: "fixed",
            top: `${clampedY()}px`,
            left: `${clampedX()}px`,
            "z-index": "var(--viser-zIndex-dropdown)",
            "min-width": "var(--viser-component-contextMenu-minWidth)",
            padding: "var(--viser-spacing-sm)",
            "border-width": "1px",
            "border-style": "solid",
            "border-color": "var(--vscode-editorWidget-border)",
            "border-radius": "var(--viser-radius-sm)",
            "background-color": "var(--vscode-editor-background)",
            "box-shadow": "var(--viser-shadow-dropdown)",
          }}
        >
          <div
            style={{
              display: "flex",
              "flex-direction": "column",
              gap: "var(--viser-spacing-xs)",
            }}
          >
            <GeneratedGuiContainer containerUuid="context_menu" />
          </div>
        </div>
      </Portal>
    </Show>
  );
}
