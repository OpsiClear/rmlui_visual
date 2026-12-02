import { Show } from "solid-js";
import { useViewer } from "../context/ViewerContext.tsx";
import { ConnectionStatus } from "./ConnectionStatus.tsx";
import GeneratedGuiContainer from "./Generated.tsx";
import { useHoverText } from "../solid-components/HoverTooltip.tsx";
import { STATUS_BAR } from "../solid-components/StyleConstants.ts";

export function StatusPanel() {
  const viewer = useViewer();
  const hoverText = useHoverText();

  return (
    <div
      style={{
        height: STATUS_BAR.height,
        margin: 0,
        border: "0",
        "z-index": 10,
        "flex-shrink": 0,
      }}
    >
      <div
        style={{
          height: "100%",
          "background-color": "var(--vscode-statusBar-background)",
          color: "var(--vscode-statusBar-foreground)",
          display: "flex",
          "align-items": "center",
          "padding-left": "var(--viser-spacing-sm)",
          "padding-right": "var(--viser-spacing-sm)",
          "font-size": "var(--viser-typography-fontSize-sm)",
          "border-radius": "0",
          "border-top": "1px solid var(--vscode-statusBar-border)",
        }}
      >
        <div
          style={{
            display: "flex",
            "align-items": "center",
            "margin-right": "var(--viser-spacing-lg)",
            position: "relative",
          }}
        >
          <ConnectionStatus />
        </div>
        <GeneratedGuiContainer
          containerUuid="status_bar"
          orientation="horizontal"
          controlSize="compact-sm"
          controlVariant="subtle"
          controlColor="white"
        />

        {/* Hover info — pushed to the right end of the status bar */}
        <Show when={hoverText()}>
          <div
            style={{
              "margin-left": "auto",
              "white-space": "nowrap",
              overflow: "hidden",
              "text-overflow": "ellipsis",
              "max-width": "50%",
              opacity: "0.8",
              "font-size": "var(--viser-typography-fontSize-xs)",
            }}
          >
            {hoverText()}
          </div>
        </Show>
      </div>
    </div>
  );
}
