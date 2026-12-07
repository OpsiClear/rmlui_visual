import { Component, createEffect, For, onCleanup, Show } from "solid-js";
import type { GuiLogMessage } from "../WebsocketMessages.ts";
import { useViewer } from "../context/ViewerContext.tsx";
import { ViserDisplayComponent } from "./common.tsx";
import { useGuiConfig } from "./hooks/useGuiConfig.ts";

/**
 * A log/console output component.
 * Displays scrollable text output from the server.
 */
const LogComponent: Component<{ uuid: string }> = (props) => {
  const viewer = useViewer();
  const { config, visible } = useGuiConfig<GuiLogMessage>(props.uuid);

  // Get config and log content reactively
  const logLines = () => viewer.logContentFromUuid()[props.uuid] ?? [];
  const autoScroll = () => config()?.props?.auto_scroll ?? true;
  const maxHeight = () => config()?.props?.max_height ?? 200;

  // Reference to the scroll container
  let scrollRef: HTMLDivElement | undefined;

  // Auto-scroll to bottom when content changes
  createEffect(() => {
    const lines = logLines();
    if (autoScroll() && scrollRef && lines.length > 0) {
      // Use requestAnimationFrame to ensure DOM is updated
      requestAnimationFrame(() => {
        if (scrollRef) {
          scrollRef.scrollTop = scrollRef.scrollHeight;
        }
      });
    }
  });

  // Clean up log content when component is removed
  onCleanup(() => {
    viewer.setLogContentFromUuid((prev) => {
      const next = { ...prev };
      delete next[props.uuid];
      return next;
    });
  });

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <div
          ref={scrollRef}
          style={{
            "max-height": `${maxHeight()}px`,
            "min-height": `${Math.min(80, maxHeight())}px`,
            "overflow-y": "auto",
            "overflow-x": "hidden",
            "background-color":
              "var(--vscode-terminal-background, var(--vscode-editor-background))",
            border: "1px solid var(--vscode-panel-border)",
            "border-radius": "var(--viser-radius-sm)",
            padding: "var(--viser-spacing-xs)",
            "font-family": "var(--vscode-editor-font-family, monospace)",
            "font-size": "var(--viser-typography-fontSize-xs)",
            "line-height": "1.4",
          }}
        >
          <Show
            when={logLines().length > 0}
            fallback={
              <div
                style={{
                  color: "var(--vscode-descriptionForeground)",
                  "font-style": "italic",
                }}
              >
                No log output
              </div>
            }
          >
            <For each={logLines()}>
              {(line) => (
                <div
                  style={{
                    "white-space": "pre-wrap",
                    "word-break": "break-all",
                    color:
                      "var(--vscode-terminal-foreground, var(--vscode-foreground))",
                  }}
                >
                  {line || "\u00A0"}
                </div>
              )}
            </For>
          </Show>
        </div>
      </ViserDisplayComponent>
    </Show>
  );
};

export default LogComponent;
