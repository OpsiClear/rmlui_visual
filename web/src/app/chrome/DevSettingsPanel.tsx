import { type Accessor, createUniqueId, type Setter, Show } from "solid-js";
import { Select } from "@kobalte/core/select";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import type { DevSettingsStore } from "../../session/stores/devSettingsStore.ts";
import { message, t } from "../../workbench/locale.ts";

interface DevSettingsPanelProps {
  devSettingsStore: DevSettingsStore;
  serverUrl?: Accessor<string>;
  setServerUrl?: Setter<string>;
  show3DSettings?: boolean;
}

const dprOptions = [
  { ratio: null, label: message("Adaptive") },
  { ratio: 0.5, label: "0.5" },
  { ratio: 1, label: "1.0" },
  { ratio: 1.5, label: "1.5" },
  { ratio: 2, label: "2.0" },
];

function SettingCheckbox(props: {
  label: string;
  hint: string;
  checked: boolean;
  onChange: (checked: boolean) => void;
}) {
  const id = createUniqueId();
  return (
    <label class="rvis-setting-check">
      <input
        type="checkbox"
        aria-labelledby={id}
        aria-describedby={`${id}-hint`}
        checked={props.checked}
        onChange={(e) => props.onChange(e.currentTarget.checked)}
      />
      <span id={id}>{props.label}</span>
      <span class="rvis-setting-hint" id={`${id}-hint`}>{props.hint}</span>
    </label>
  );
}

export function DevSettingsPanel(props: DevSettingsPanelProps) {
  const commitServer = (value: string) => {
    if (value !== props.serverUrl?.()) props.setServerUrl?.(value);
  };

  return (
    <div class="rvis-settings">
      <Show when={props.serverUrl && props.setServerUrl}>
        <label class="rvis-setting-field">
          {t("Server")}
          <input
            type="text"
            class="rvis-input-base"
            title={t("WebSocket server address")}
            spellcheck={false}
            value={props.serverUrl?.()}
            onBlur={(e) => commitServer(e.currentTarget.value)}
            onKeyDown={(e) => {
              if (e.key === "Enter" && !e.isComposing) {
                e.preventDefault();
                commitServer(e.currentTarget.value);
              }
            }}
          />
        </label>
      </Show>

      <Show when={props.show3DSettings !== false}>
        <section class="rvis-settings-section" aria-label={t("3D viewport")}>
          <h3>{t("3D viewport")}</h3>
          <Select
            class="rvis-setting-field"
            options={dprOptions}
            optionValue="label"
            optionTextValue={(option) => t(option.label)}
            value={dprOptions.find((option) =>
              option.ratio === props.devSettingsStore.state.fixedDpr
            ) ?? dprOptions[0]}
            onChange={(option) =>
              props.devSettingsStore.actions.setFixedDpr(option?.ratio ?? null)}
            itemComponent={(itemProps) => (
              <Select.Item item={itemProps.item} class="rvis-select-item">
                <Select.ItemLabel class="rvis-select-item-label">
                  {t(itemProps.item.rawValue.label)}
                </Select.ItemLabel>
                <Select.ItemIndicator class="rvis-select-item-indicator">
                  <WorkbenchIcon name="check" />
                </Select.ItemIndicator>
              </Select.Item>
            )}
          >
            <Select.Label>{t("Pixel ratio")}</Select.Label>
            <Select.Trigger class="kobalte-select-trigger">
              <Select.Value<typeof dprOptions[number]>>
                {(state) => t(state.selectedOption().label)}
              </Select.Value>
              <Select.Icon>
                <WorkbenchIcon name="expand_more" />
              </Select.Icon>
            </Select.Trigger>
            <Select.Description class="rvis-setting-hint">
              {t("Adaptive reduces resolution to maintain the frame rate.")}
            </Select.Description>
            <Select.Portal>
              <Select.Content class="kobalte-select-content">
                <Select.Listbox class="rvis-dropdown-listbox-reset" />
              </Select.Content>
            </Select.Portal>
          </Select>
          <SettingCheckbox
            label={t("WebGL stats")}
            hint={t("Show rendering performance in the viewport.")}
            checked={props.devSettingsStore.state.showStats}
            onChange={props.devSettingsStore.actions.setShowStats}
          />
          <SettingCheckbox
            label={t("Log camera")}
            hint={t("Write camera position and orientation to the console.")}
            checked={props.devSettingsStore.state.logCamera}
            onChange={props.devSettingsStore.actions.setLogCamera}
          />
          <SettingCheckbox
            label={t("Orbit crosshair")}
            hint={t("Mark the orbit center while the camera moves.")}
            checked={props.devSettingsStore.state.enableOrbitCrosshair}
            onChange={props.devSettingsStore.actions.setEnableOrbitCrosshair}
          />
        </section>
      </Show>

      <section class="rvis-settings-section" aria-label={t("Interface")}>
        <h3>{t("Interface")}</h3>
        <SettingCheckbox
          label={t("UI debug labels")}
          hint={t("Include widget IDs and source labels in tooltips and panels.")}
          checked={props.devSettingsStore.state.showUiDebugLabels}
          onChange={props.devSettingsStore.actions.setShowUiDebugLabels}
        />
      </section>
    </div>
  );
}
