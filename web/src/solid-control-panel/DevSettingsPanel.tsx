import { Show } from "solid-js";
import { Select } from "@kobalte/core/select";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import type { Accessor, Setter } from "solid-js";
import type { DevSettingsStore } from "../stores/devSettingsStore.ts";
import {
  inputBase,
  interactiveBase,
} from "../solid-components/ComponentStyles.css.ts";
import { LabeledInput } from "../solid-components/common.tsx";

interface DevSettingsPanelProps {
  devSettingsStore: DevSettingsStore;
  serverUrl?: Accessor<string>;
  setServerUrl?: Setter<string>;
}

// DPR options for the select
const dprOptions = [
  { value: "adaptive", label: "Adaptive" },
  { value: "0.5", label: "0.5" },
  { value: "1", label: "1.0" },
  { value: "1.5", label: "1.5" },
  { value: "2", label: "2.0" },
];

/** Native checkbox replacement for Kobalte Checkbox in dev settings */
function NativeCheckbox(props: {
  checked: boolean;
  onChange: (checked: boolean) => void;
}) {
  return (
    <label
      style={{
        position: "relative",
        display: "inline-flex",
        "align-items": "center",
      }}
    >
      <input
        type="checkbox"
        checked={props.checked}
        onChange={(e) => props.onChange(e.currentTarget.checked)}
        style={{
          position: "absolute",
          opacity: "0",
          width: "var(--viser-component-checkbox-size)",
          height: "var(--viser-component-checkbox-size)",
          margin: "0",
          cursor: "pointer",
          "z-index": "1",
        }}
      />
      <span
        class={interactiveBase}
        style={{
          width: "var(--viser-component-checkbox-size)",
          height: "var(--viser-component-checkbox-size)",
          border: "1px solid var(--vscode-checkbox-border)",
          "border-radius": "var(--viser-radius-sm)",
          "background-color": "var(--vscode-checkbox-background)",
          display: "inline-flex",
          "align-items": "center",
          "justify-content": "center",
          cursor: "pointer",
        }}
      >
        <Show when={props.checked}>
          <span style={{ color: "var(--vscode-checkbox-foreground)" }}>
            <LucideIcon
              name="check"
              size="var(--viser-component-checkbox-checkSize)"
              stroke-width={3}
            />
          </span>
        </Show>
      </span>
    </label>
  );
}

export function DevSettingsPanel(props: DevSettingsPanelProps) {
  const showStats = () => props.devSettingsStore.state.showStats;
  const fixedDpr = () => props.devSettingsStore.state.fixedDpr;
  const logCamera = () => props.devSettingsStore.state.logCamera;
  const enableOrbitCrosshair = () =>
    props.devSettingsStore.state.enableOrbitCrosshair;
  const showUiDebugLabels = () =>
    props.devSettingsStore.state.showUiDebugLabels;
  const server = () => props.serverUrl?.() ?? "";

  const dprValue = () => fixedDpr()?.toString() ?? "adaptive";
  const dprLabel = () =>
    dprOptions.find((o) => o.value === dprValue())?.label ?? "Adaptive";

  return (
    <div
      style={{
        border: "1px solid var(--vscode-editorWidget-border)",
        padding: "var(--viser-spacing-md)",
        "border-radius": "var(--viser-radius-sm)",
      }}
    >
      <div
        style={{
          display: "flex",
          "flex-direction": "column",
          gap: "var(--viser-spacing-md)",
        }}
      >
        {/* Server */}
        <Show when={props.serverUrl && props.setServerUrl}>
          <div title="WebSocket server address">
            <LabeledInput
              label="Server"
              input={
                <input
                  type="text"
                  class={inputBase}
                  value={server()}
                  onBlur={(event) =>
                    props.setServerUrl?.(
                      event.currentTarget.value,
                    )}
                  onKeyDown={(event) => {
                    if (event.key === "Enter") {
                      event.currentTarget.blur();
                      event.currentTarget.focus();
                    }
                  }}
                  style={{
                    width: "100%",
                    "background-color": "var(--vscode-input-background)",
                    color: "var(--vscode-input-foreground)",
                    height: "var(--viser-component-input-height)",
                    padding: "var(--viser-component-input-padding)",
                    "font-size": "var(--viser-component-input-fontSize)",
                    border: "1px solid var(--vscode-input-border)",
                    "border-radius": "var(--viser-radius-sm)",
                    "box-sizing": "border-box",
                  }}
                />
              }
            />
          </div>
        </Show>

        {/* WebGL Stats */}
        <LabeledInput
          label="WebGL Stats"
          input={
            <NativeCheckbox
              checked={showStats()}
              onChange={(checked) =>
                props.devSettingsStore.actions.setShowStats(checked)}
            />
          }
        />

        {/* Log Camera to Console */}
        <div title="Log camera position and orientation to the Javascript console.">
          <LabeledInput
            label="Log Camera"
            input={
              <NativeCheckbox
                checked={logCamera()}
                onChange={(checked) =>
                  props.devSettingsStore.actions.setLogCamera(checked)}
              />
            }
          />
        </div>

        {/* Show Orbit Crosshair */}
        <div title="Show crosshair at look-at point when moving camera.">
          <LabeledInput
            label="Orbit Crosshair"
            input={
              <NativeCheckbox
                checked={enableOrbitCrosshair()}
                onChange={(checked) =>
                  props.devSettingsStore.actions.setEnableOrbitCrosshair(
                    checked,
                  )}
              />
            }
          />
        </div>

        {/* Show UI debug labels */}
        <div title="Append developer-only suffixes like [ui] or #widget-id to hover tooltips and panel labels.">
          <LabeledInput
            label="UI Debug Labels"
            input={
              <NativeCheckbox
                checked={showUiDebugLabels()}
                onChange={(checked) =>
                  props.devSettingsStore.actions.setShowUiDebugLabels(checked)}
              />
            }
          />
        </div>

        {/* Device Pixel Ratio */}
        <div title="Device pixel ratio for rendering. Default (adaptive) behavior dynamically reduces resolution to maintain framerates.">
          <LabeledInput
            label="Pixel Ratio"
            input={
              <Select
                value={dprValue()}
                onChange={(value) =>
                  props.devSettingsStore.actions.setFixedDpr(
                    value && value !== "adaptive" ? parseFloat(value) : null,
                  )}
                options={dprOptions.map((o) => o.value)}
                itemComponent={(itemProps) => (
                  <Select.Item item={itemProps.item} class="viser-select-item">
                    <Select.ItemLabel class="viser-select-item-label">
                      {dprOptions.find((o) =>
                        o.value === itemProps.item.rawValue
                      )?.label}
                    </Select.ItemLabel>
                    <Select.ItemIndicator class="viser-select-item-indicator">
                      <LucideIcon name="check" size={16} stroke-width={2} />
                    </Select.ItemIndicator>
                  </Select.Item>
                )}
              >
                <Select.Trigger
                  class={`kobalte-select-trigger ${inputBase}`}
                  style={{
                    "border-radius": "var(--viser-radius-sm)",
                    padding: "var(--viser-component-input-padding)",
                    height: "var(--viser-component-input-height)",
                    width: "100%",
                    border: "1px solid var(--vscode-dropdown-border)",
                    background: "var(--vscode-dropdown-background)",
                    color: "var(--vscode-dropdown-foreground)",
                    cursor: "pointer",
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "space-between",
                    "box-sizing": "border-box",
                    "font-size": "var(--viser-component-input-fontSize)",
                  }}
                >
                  <Select.Value<string>>{() => dprLabel()}</Select.Value>
                  <Select.Icon>
                    <LucideIcon
                      name="chevron-down"
                      size={12}
                      stroke-width={2}
                    />
                  </Select.Icon>
                </Select.Trigger>
                <Select.Portal>
                  <Select.Content class="kobalte-select-content">
                    <Select.Listbox class="viser-dropdown-listbox-reset" />
                  </Select.Content>
                </Select.Portal>
              </Select>
            }
          />
        </div>
      </div>
    </div>
  );
}
