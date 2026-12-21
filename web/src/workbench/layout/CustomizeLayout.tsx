import { createMemo, For } from "solid-js";
import {
  ACTIVITY_BAR_POSITIONS,
  PANEL_ALIGNMENTS,
  PANEL_POSITIONS,
  SIDE_BAR_POSITIONS,
} from "../../protocol/generated/contracts.ts";
import { WorkbenchDialog } from "../ui/WorkbenchDialog.tsx";
import { commandCenterId, layoutButtons, toggleVisibility } from "../components/chromeVisibility.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import type { LayoutCommandBindings } from "./layoutCommands.ts";
import { alignmentNames, isHorizontalPanel } from "./shellLayoutState.ts";

function LayoutChoice<T extends string>(props: {
  label: string;
  options: readonly T[];
  labels?: Record<T, string>;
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
          {(value) => <option value={value}>{props.labels?.[value] ?? value}</option>}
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
          onChange={() => "action" in input ? store.invokeAction(input.action) :
            toggleVisibility(store.preferences, "hiddenTools", input.tool)}
        />
        <span>{input.label}</span>
      </label>
    );
  }

  return (
    <WorkbenchDialog open={props.open} onOpenChange={props.onOpenChange}>
      <WorkbenchDialog.Header>
        <WorkbenchDialog.Title>Customize Layout</WorkbenchDialog.Title>
        <WorkbenchDialog.CloseButton />
      </WorkbenchDialog.Header>
      <WorkbenchDialog.Body>
        <section class="rvis-settings-section">
          <h3>Visibility</h3>
          <div class="wb-layout-toggles">
            <Toggle label="Primary Side Bar" action={props.bindings?.toggles?.PrimarySideBar ?? "workbench.action.toggleSidebarVisibility"} />
            <Toggle label="Secondary Side Bar" action={props.bindings?.toggles?.SecondarySideBar ?? "workbench.action.toggleAuxiliaryBar"} />
            <Toggle label="Panel" action={props.bindings?.toggles?.Panel ?? "workbench.action.togglePanel"} />
            <Toggle label="Status Bar" action="local.layout.status" />
            <Toggle label="Activity Bar" action="workbench.action.toggleActivityBarVisibility" />
            <Toggle label="Zen Mode" checked={store.zenMode()}
              action={props.bindings?.zen?.[store.zenMode() ? "exit" : "enter"] ?? "local.layout.zen"} />
          </div>
        </section>
        {title().visible && (title().commandCenter || title().layoutControls) && (
          <section class="rvis-settings-section">
            <h3>Title Bar</h3>
            <div class="wb-layout-toggles">
              {title().commandCenter && <Toggle tool={commandCenterId} label="Command Center" />}
              {title().layoutControls && (
                <For each={props.bindings?.controls ?? layoutButtons}>
                  {({ id, label }) => <Toggle tool={id} label={`${label} ${props.layoutMenu ? "Menu Item" : "Button"}`} />}
                </For>
              )}
            </div>
          </section>
        )}
        <section class="rvis-settings-section">
          <h3>Placement</h3>
          <LayoutChoice
            label="Primary Side Bar Position"
            options={SIDE_BAR_POSITIONS}
            value={store.sideBarPosition()}
            choose={(value) => store.invokeAction("local.layout.sidebar." + value)}
          />
          <LayoutChoice
            label="Panel Position"
            options={PANEL_POSITIONS}
            value={store.panelPosition()}
            choose={(value) => store.invokeAction("workbench.action.positionPanel" + value)}
          />
          <LayoutChoice
            label="Panel Alignment"
            options={PANEL_ALIGNMENTS}
            labels={alignmentNames}
            value={store.panelAlignment()}
            disabled={!isHorizontalPanel(store.panelPosition())}
            choose={(value) => store.invokeAction("local.layout.align." + value)}
          />
          <LayoutChoice
            label="Activity Bar Position"
            options={ACTIVITY_BAR_POSITIONS}
            value={store.activityBarPosition()}
            choose={(value) => store.invokeAction(props.bindings?.activity?.[value] ?? "local.layout.activity." + value)}
          />
          <div class="wb-layout-toggles">
            <Toggle label="Compact Side Rail" action={props.bindings?.compactRail ?? "local.layout.compactRail"} />
            <Toggle label="Centered Layout" action="local.layout.centered" />
          </div>
        </section>
        <section class="rvis-settings-section">
          <LayoutChoice
            label="Quick Input Position"
            options={["top", "center"] as const}
            labels={{ top: "Top", center: "Center" }}
            value={store.preferences.values().quickInput}
            choose={(value) => store.invokeAction("local.layout.quickInput." + value)}
          />
          <button
            type="button"
            class="wb-view-action"
            onClick={() => store.invokeAction("local.layout.quickInput.top")}
          >
            Reset Quick Input Position
          </button>
        </section>
      </WorkbenchDialog.Body>
      <WorkbenchDialog.Footer>
        <button
          type="button"
          class="wb-view-action"
          onClick={() => store.invokeAction("workbench.action.resetLayout")}
        >
          Reset Layout
        </button>
        <button
          type="button"
          class="wb-view-action wb-view-primary"
          onClick={() => props.onOpenChange(false)}
        >
          Done
        </button>
      </WorkbenchDialog.Footer>
    </WorkbenchDialog>
  );
}
