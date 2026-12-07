import { Component, Show } from "solid-js";
import { GuiProgressBarMessage } from "../WebsocketMessages.ts";
import { toHexColor } from "./colorUtils.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { PROGRESS_BAR } from "./StyleConstants.ts";
import { useGuiConfig } from "./hooks/index.ts";

const ProgressBarComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, value } = useGuiConfig<GuiProgressBarMessage>(
    props.uuid,
  );

  const colorValue = () =>
    toHexColor(config()?.props?.color ?? null) ||
    "var(--vscode-button-background)";
  const numValue = () => (value() as number) ?? 0;

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <div
          class="progress-bar"
          role="progressbar"
          aria-valuenow={numValue()}
          aria-valuemin={0}
          aria-valuemax={100}
        >
          <div
            style={{
              display: "flex",
              "justify-content": "space-between",
              "align-items": "center",
              "margin-bottom": "var(--viser-spacing-xs)",
            }}
          >
            <span
              style={{
                color: "var(--vscode-foreground)",
                "font-size": "var(--viser-component-input-fontSize)",
                "font-weight": "400",
              }}
            >
              Progress
            </span>
            <span
              style={{
                color: "var(--vscode-foreground)",
                "font-size": "var(--viser-component-input-fontSize)",
                "font-weight": "400",
              }}
            >
              {`${Math.round(numValue())}%`}
            </span>
          </div>
          <div
            class="progress-track"
            style={{
              width: "100%",
              height: PROGRESS_BAR.height,
              "background-color": "var(--vscode-editorWidget-border)",
              "border-radius": PROGRESS_BAR.borderRadius,
              overflow: "hidden",
            }}
          >
            <div
              class="progress-fill"
              style={{
                height: "100%",
                "background-color": colorValue(),
                transition: config()?.props?.animated
                  ? "width 0.3s ease"
                  : "none",
                width: `${numValue()}%`,
              }}
            />
          </div>
        </div>
      </ViserDisplayComponent>
    </Show>
  );
};

export default ProgressBarComponent;
