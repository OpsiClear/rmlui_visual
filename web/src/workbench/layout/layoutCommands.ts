import { batch, createEffect, createSignal, onCleanup } from "solid-js";
import {
  ACTIVITY_BAR_POSITIONS,
  SIDE_BAR_POSITIONS,
} from "../../protocol/generated/contracts.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";
import type { ActivityBarPosition, ToolbarPresentation } from "../types.ts";
import type { LayoutButton } from "../components/chromeVisibility.ts";

/** Allow the controller's own actions to serve both dialogs and keyboard shortcuts. */
export interface LayoutCommandBindings {
  toggles?: Partial<Record<LayoutButton["area"], string>>;
  controls?: readonly LayoutButton[];
  compactRail?: string;
  activity?: Partial<Record<ActivityBarPosition, string>>;
  zen?: { enter: string; exit: string };
}

export function compactRailCommand(store: WorkbenchStore, sideAction?: string) {
  const checked = () => store.activityBarPosition() === "Side" && store.preferences.values().compactRail;
  function invoke() {
    const enable = !checked();
    if (store.activityBarPosition() !== "Side") {
      if (sideAction) {
        if (!store.invokeAction(sideAction)) return;
      } else store.setActivityBarPosition("Side");
    }
    store.preferences.setEffective("compactRail", enable);
  }
  return { checked, invoke };
}

export function useLayoutCommands(store: WorkbenchStore, bindings: LayoutCommandBindings = {}) {
  const { preferences, zenMode, setZenMode } = store;
  const [customizing, setCustomizing] = createSignal(false);

  function resetSetting(key: "compactRail" | "centeredLayout" | "statusBarVisible" | "quickInput") {
    const scope = preferences.has(key, "workspace") ? "workspace" : "user";
    const value = preferences.inherited(key, "user");
    // Never remove another profile's workspace override just to reveal a
    // non-default user preference. Only write an override when necessary.
    if (preferences.inherited(key, scope) === value) preferences.reset(key, scope);
    else preferences.set(key, value, scope);
  }

  function register(
    name: string,
    title: string,
    invoke: () => void,
    checked?: () => boolean,
    menu?: {
      order: number;
      group?: number;
      shortcut?: string;
      toolbar?: ToolbarPresentation;
      visible?: () => boolean;
      enabled?: () => boolean;
    },
  ) {
    onCleanup(store.registerLocalAction({
      id: "local.layout." + name,
      title,
      category: "View",
      shortcut: menu?.shortcut,
      toolbar: menu?.toolbar,
      placements: menu ? [{ surface: "menubar.view", group: menu.group ?? 4, order: menu.order }] : [],
    }, invoke, () => ({
      visible: menu?.visible?.(),
      enabled: !store.dialog()?.open && (menu?.enabled?.() ?? true),
      checked: checked?.(),
    })));
  }

  for (const maximize of [true, false]) {
    register(maximize ? "panel.maximize" : "panel.restore", maximize ? "Maximize Panel" : "Restore Panel",
      () => store.setPanelMaximized(maximize, true), undefined, {
        group: 2,
        order: -1,
        visible: () => store.panelExtent().maximized !== maximize,
        enabled: () => store.areaToggleStatus("Panel").enabled && store.containersInArea("Panel", true).length > 0,
      });
  }
  register("customize", "Customize Layout", () => setCustomizing(true), undefined, { order: -3 });
  if (!bindings.zen) {
    register("zen", "Toggle Zen Mode", () => setZenMode((v) => !v), zenMode,
      { order: -2, shortcut: "Ctrl+Alt+Z", toolbar: { role: "toggle" } });
  }
  register("centered", "Toggle Centered Layout", () => {
    preferences.setEffective("centeredLayout", !preferences.values().centeredLayout);
  }, () => preferences.values().centeredLayout, { order: -1, toolbar: { role: "toggle" } });
  register("status", "Toggle Status Bar", () => {
    preferences.setEffective("statusBarVisible", !preferences.values().statusBarVisible);
  }, () => preferences.values().statusBarVisible);
  if (!bindings.compactRail) {
    const compact = compactRailCommand(store, bindings.activity?.Side);
    register("compactRail", "Toggle Compact Side Rail", compact.invoke, compact.checked);
  }
  for (const position of SIDE_BAR_POSITIONS) {
    register("sidebar." + position, "Move Primary Side Bar " + position,
      () => store.setSideBarPosition(position), () => store.sideBarPosition() === position);
  }
  for (const position of ACTIVITY_BAR_POSITIONS) {
    if (bindings.activity?.[position]) continue;
    register("activity." + position, position === "Hidden" ? "Hide Activity Bar" : "Move Activity Bar to " + position,
      () => store.setActivityBarPosition(position), () => store.activityBarPosition() === position);
  }
  for (const position of ["top", "center"] as const) {
    register("quickInput." + position, position === "top"
      ? "Move Quick Input to Top (Reset Position)" : "Move Quick Input to Center",
      () => position === "top"
        ? resetSetting("quickInput")
        : preferences.setEffective("quickInput", position),
      () => preferences.values().quickInput === position);
  }

  createEffect(() => {
    if (store.dialog()?.open || store.quickPick()) setCustomizing(false);
  });
  onCleanup(store.onActionInvoke((id) => {
    if (id !== "workbench.action.resetLayout") return;
    batch(() => {
      setZenMode(false);
      resetSetting("compactRail");
      resetSetting("centeredLayout");
      resetSetting("statusBarVisible");
      resetSetting("quickInput");
    });
  }));

  return {
    customizing, setCustomizing, zenMode,
    exitZen() {
      if (bindings.zen) store.invokeAction(bindings.zen.exit);
      else setZenMode(false);
    },
  };
}
