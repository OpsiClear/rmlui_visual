import { createMemo, For } from "solid-js";
import {
  ACTIVITY_BAR_POSITIONS,
  PANEL_ALIGNMENTS,
  PANEL_POSITIONS,
  SIDE_BAR_POSITIONS,
} from "../../protocol/generated/contracts.ts";
import { WorkbenchDialog } from "../ui/WorkbenchDialog.tsx";
import { commandCenterId, layoutButtons, toggleVisibility } from "../components/chromeVisibility.ts";
import { message, t } from "../locale.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import type { LayoutCommandBindings } from "./layoutCommands.ts";
import { isHorizontalPanel } from "./shellLayoutState.ts";

const positions = {
  Left: message("Left"), Right: message("Right"), Top: message("Top"), Bottom: message("Bottom"),
  Side: message("Side"), Hidden: message("Hidden"),
};
const alignments = {
  FullWidth: message("Full Width"), EditorWidth: message("Editor Width"), Left: positions.Left, Right: positions.Right,
};
const buttonNames = {
  PrimarySideBar: message("Primary Side Bar Button"),
  Panel: message("Panel Button"),
  SecondarySideBar: message("Secondary Side Bar Button"),
};
const menuItemNames = {
  PrimarySideBar: message("Primary Side Bar Menu Item"),
  Panel: message("Panel Menu Item"),
  SecondarySideBar: message("Secondary Side Bar Menu Item"),
};

function LayoutChoice<T extends string>(props: {
  label: string;
  options: readonly T[];
  labels: Readonly<Record<T, string>>;
  value: T;
  disabled?: boolean;
  choose: (value: T) => void;
}) {
  return (
    <label class="wb-layout-choice">
      <span>{props.label}</span>
      <select
        aria-label={props.label}
        disabled={props.disabled}
        value={props.value}
        onChange={(event) => props.choose(props.options[event.currentTarget.selectedIndex])}
      >
        <For each={props.options}>
          {(value) => <option value={value}>{t(props.labels[value])}</option>}
        </For>
      </select>
    </label>
  );
}

export function CustomizeLayout(props: {
  store: WorkbenchStore;
  bindings?: LayoutCommandBindings;
  layoutMenu?: boolean;
  open: boolean;
  onOpenChange: (open: boolean) => void;
}) {
  const { store } = props;
  const title = store.titleBar;
  function Toggle(input: { label: string; checked?: boolean } & ({ action: string } | { tool: string })) {
    const status = createMemo(() => "action" in input ? store.describeAction(input.action)?.status :
      { enabled: true, checked: !store.preferences.values().hiddenTools.includes(input.tool) });
    return (
      <label class="rvis-setting-check">
        <input
          type="checkbox"
          aria-label={input.label}
          disabled={!status()?.enabled}
          checked={input.checked ?? status()?.checked}
          onChange={() => "action" in input ? store.invokeAction(input.action, {}, "click") :
            toggleVisibility(store.preferences, "hiddenTools", input.tool)}
        />
        <span>{input.label}</span>
      </label>
    );
  }

  return (
    <WorkbenchDialog open={props.open} onOpenChange={props.onOpenChange}>
      <WorkbenchDialog.Header>
        <WorkbenchDialog.Title>{t("Customize Layout")}</WorkbenchDialog.Title>
        <WorkbenchDialog.CloseButton />
      </WorkbenchDialog.Header>
      <WorkbenchDialog.Body>
        <section class="rvis-settings-section">
          <h3>{t("Visibility")}</h3>
          <div class="wb-layout-toggles">
            <Toggle label={t("Primary Side Bar")} action={props.bindings?.toggles?.PrimarySideBar ?? "workbench.action.toggleSidebarVisibility"} />
            <Toggle label={t("Secondary Side Bar")} action={props.bindings?.toggles?.SecondarySideBar ?? "workbench.action.toggleAuxiliaryBar"} />
            <Toggle label={t("Panel")} action={props.bindings?.toggles?.Panel ?? "workbench.action.togglePanel"} />
            <Toggle label={t("Status Bar")} action="local.layout.status" />
            <Toggle label={t("Activity Bar")} action="workbench.action.toggleActivityBarVisibility" />
            <Toggle label={t("Zen Mode")} checked={store.zenMode()}
              action={props.bindings?.zen?.[store.zenMode() ? "exit" : "enter"] ?? "local.layout.zen"} />
          </div>
        </section>
        {title().visible && (title().commandCenter || title().layoutControls) && (
          <section class="rvis-settings-section">
            <h3>{t("Title Bar")}</h3>
            <div class="wb-layout-toggles">
              {title().commandCenter && <Toggle tool={commandCenterId} label={t("Command Center")} />}
              {title().layoutControls && (
                <For each={props.bindings?.controls ?? layoutButtons}>
                  {({ id, area }) => <Toggle tool={id} label={t((props.layoutMenu ? menuItemNames : buttonNames)[area])} />}
                </For>
              )}
            </div>
          </section>
        )}
        <section class="rvis-settings-section">
          <h3>{t("Placement")}</h3>
          <LayoutChoice
            label={t("Primary Side Bar Position")}
            options={SIDE_BAR_POSITIONS}
            labels={positions}
            value={store.sideBarPosition()}
            choose={(value) => store.invokeAction("local.layout.sidebar." + value, {}, "click")}
          />
          <LayoutChoice
            label={t("Panel Position")}
            options={PANEL_POSITIONS}
            labels={positions}
            value={store.panelPosition()}
            choose={(value) => store.invokeAction("workbench.action.positionPanel" + value, {}, "click")}
          />
          <LayoutChoice
            label={t("Panel Alignment")}
            options={PANEL_ALIGNMENTS}
            labels={alignments}
            value={store.panelAlignment()}
            disabled={!isHorizontalPanel(store.panelPosition())}
            choose={(value) => store.invokeAction("local.layout.align." + value, {}, "click")}
          />
          <LayoutChoice
            label={t("Activity Bar Position")}
            options={ACTIVITY_BAR_POSITIONS}
            labels={positions}
            value={store.activityBarPosition()}
            choose={(value) =>
              store.invokeAction(props.bindings?.activity?.[value] ?? "local.layout.activity." + value, {}, "click")}
          />
          <div class="wb-layout-toggles">
            <Toggle label={t("Compact Side Rail")} action={props.bindings?.compactRail ?? "local.layout.compactRail"} />
            <Toggle label={t("Centered Layout")} action="local.layout.centered" />
          </div>
        </section>
        <section class="rvis-settings-section">
          <LayoutChoice
            label={t("Quick Input Position")}
            options={["top", "center"] as const}
            labels={{ top: positions.Top, center: message("Center") }}
            value={store.preferences.values().quickInput}
            choose={(value) => store.invokeAction("local.layout.quickInput." + value, {}, "click")}
          />
          <button
            type="button"
            class="wb-view-action"
            onClick={() => store.invokeAction("local.layout.quickInput.top", {}, "click")}
          >
            {t("Reset Quick Input Position")}
          </button>
        </section>
      </WorkbenchDialog.Body>
      <WorkbenchDialog.Footer>
        <button
          type="button"
          class="wb-view-action"
          onClick={() => store.invokeAction("workbench.action.resetLayout", {}, "click")}
        >
          {t("Reset Layout")}
        </button>
        <button
          type="button"
          class="wb-view-action wb-view-primary"
          onClick={() => props.onOpenChange(false)}
        >
          {t("Done")}
        </button>
      </WorkbenchDialog.Footer>
    </WorkbenchDialog>
  );
}
