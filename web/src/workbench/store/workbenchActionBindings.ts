import { batch } from "solid-js";
import { PANEL_ALIGNMENTS } from "../../protocol/generated/contracts.ts";
import { isHorizontalPanel } from "../layout/shellLayoutState.ts";
import { message } from "../locale.ts";
import { quickPickActions, quickPickModes } from "../quickPickProviders.ts";
import type {
  ActionDefinition,
  PanelAlignment,
  PanelPosition,
} from "../types.ts";
import type { ViewLayout } from "../viewLayout.ts";
import type {
  ActionAvailability,
  ActionHandler,
} from "../workbenchActions.ts";
import type { LayoutSlice } from "./layoutSlice.ts";
import {
  agentToggleId,
  agentViewId,
  type EditorController,
  type QuickInput,
  type SignalCreator,
  type WorkbenchActions,
  type WorkbenchStoreOptions,
} from "./storeTypes.ts";
import type { ViewOperations } from "./viewOperations.ts";

const movePanelTitles: Record<PanelPosition, string> = {
  Bottom: message("Move Panel Bottom"),
  Left: message("Move Panel Left"),
  Right: message("Move Panel Right"),
  Top: message("Move Panel Top"),
};
const alignPanelTitles: Record<PanelAlignment, string> = {
  FullWidth: message("Align Panel: Full Width"),
  EditorWidth: message("Align Panel: Editor Width"),
  Left: message("Align Panel: Left"),
  Right: message("Align Panel: Right"),
};

export interface WorkbenchActionBindingsDeps {
  signal: SignalCreator;
  options: WorkbenchStoreOptions;
  actions: WorkbenchActions;
  quickInput: QuickInput;
  blocked: () => boolean;
  layoutSlice: LayoutSlice;
  viewOps: ViewOperations;
  editors: () => EditorController;
}

export function createWorkbenchActionBindings(
  deps: WorkbenchActionBindingsDeps,
) {
  const {
    signal,
    options,
    actions,
    quickInput,
    blocked,
    layoutSlice,
    viewOps,
  } = deps;
  const {
    readLayout,
    rawLayout,
    mutateLayout,
    presentArea,
    docksLocked,
    areaOpen,
    areaToggleStatus,
    toggleArea,
    setActivityBarPosition,
    rememberedActivityBar,
    resetLayout,
  } = layoutSlice;
  const { registerLocalAction } = actions.api;

  const [agentAvailable, setAgentAvailable] = signal(false);
  let suppliedAgentAction = false;
  let suppliedAgentView = false;

  function toggleAgent() {
    const close = viewOps.viewShowing(agentViewId);
    mutateLayout((layout) => {
      if (close) {
        layout.close(agentViewId);
        return;
      }
      // An SDK session may share an assistant without contributing any chrome.
      if (!layout.hasView(agentViewId)) {
        layout.addContainer(
          agentViewId,
          "SecondarySideBar",
          message("Assistant"),
        );
        layout.addView({
          id: agentViewId,
          title: message("Assistant"),
          defaultArea: "SecondarySideBar",
          openByDefault: false,
        }, agentViewId);
        suppliedAgentView = true;
      }
      layout.reveal(agentViewId);
      presentArea(layout.area(agentViewId));
    });
  }

  function ensureAgentAction() {
    if (actions.hasAction(agentToggleId)) return;
    addAction({
      id: agentToggleId,
      title: message("Assistant"),
      category: message("View"),
      toolbar: { role: "toggle" },
      placements: [{ surface: "menubar.view", group: 5, order: 3 }],
    });
    suppliedAgentAction = true;
  }

  function onReplaceLayout(layout: ViewLayout) {
    suppliedAgentView = false;
    if (layout.container(agentViewId) === agentViewId) {
      layout.setContainerAvailable(agentViewId, agentAvailable());
    }
    if (agentAvailable()) ensureAgentAction();
  }

  function enableAgent(available: boolean) {
    if (agentAvailable() === available) return;
    batch(() => {
      setAgentAvailable(available);
      if (available) ensureAgentAction();
      else if (suppliedAgentAction) removeAction(agentToggleId);
      const removeSuppliedView = !available && suppliedAgentView;
      if (removeSuppliedView) suppliedAgentView = false;
      layoutSlice.updateAgentAvailability(available, removeSuppliedView);
    });
  }

  function addAction(
    definition: ActionDefinition,
    invoke?: ActionHandler,
    status?: ActionAvailability,
  ): void {
    const { id, placements } = definition;
    if (id !== agentToggleId) {
      // A host reveal can leave the saved selection unchanged. Request its live
      // dock here so a responsive drawer opens even without a new snapshot.
      const reveal = placements.some(({ surface }) =>
        surface === "titlebar.layout"
      );
      actions.registerAction(
        definition,
        "contributed",
        reveal
          ? (context) => {
            const area = viewOps.viewArea(id);
            if (area) presentArea(area);
            invoke?.(context);
          }
          : invoke,
        status,
      );
      return;
    }
    if (suppliedAgentAction) removeAction(agentToggleId);
    // Forward the resulting layout, not a second toggle on the native workbench.
    actions.registerAction(definition, "builtIn", toggleAgent, () => ({
      visible: agentAvailable(),
      enabled: !docksLocked(),
      checked: viewOps.viewShowing(agentViewId),
    }));
  }

  function removeAction(id: string): boolean {
    if (id === agentToggleId) suppliedAgentAction = false;
    return actions.removeAction(id);
  }

  const workbenchAction = (
    id: string,
    title: string,
    invoke: ActionHandler,
    group: number,
    order: number,
    status?: ActionAvailability,
    toolbar?: ActionDefinition["toolbar"],
  ) =>
    actions.registerAction(
      {
        id: "workbench.action." + id,
        title,
        category: message("View"),
        toolbar,
        placements: [{ surface: "menubar.view", group, order }],
      },
      "builtIn",
      invoke,
      status,
    );

  function panelChoice(checked: boolean, alignment = false) {
    const visible = !options.ownsDockLayout || (areaOpen("Panel") &&
      (!alignment || isHorizontalPanel(readLayout().panelPosition())));
    return { visible, enabled: visible && !blocked(), checked };
  }

  function registerCoreActions() {
    workbenchAction(
      "showCommands",
      message("Command Palette"),
      (ctx) => quickInput.openQuickAccess(">", ctx),
      0,
      0,
      () => ({ enabled: !blocked() }),
    );
    workbenchAction(
      "toggleSidebarVisibility",
      message("Toggle Primary Side Bar"),
      () => toggleArea("PrimarySideBar"),
      1,
      0,
      () => areaToggleStatus("PrimarySideBar"),
      { role: "toggle" },
    );
    workbenchAction(
      "toggleAuxiliaryBar",
      message("Toggle Secondary Side Bar"),
      () => toggleArea("SecondarySideBar"),
      1,
      1,
      () => areaToggleStatus("SecondarySideBar"),
      { role: "toggle" },
    );
    workbenchAction(
      "togglePanel",
      message("Toggle Panel"),
      () => toggleArea("Panel"),
      1,
      2,
      () => areaToggleStatus("Panel"),
      { role: "toggle" },
    );
    workbenchAction(
      "toggleActivityBarVisibility",
      message("Toggle Activity Bar"),
      () =>
        setActivityBarPosition(
          rawLayout().activityBarPosition() === "Hidden"
            ? rememberedActivityBar()
            : "Hidden",
        ),
      1,
      3,
      () => ({
        enabled: !docksLocked(),
        checked: readLayout().activityBarPosition() !== "Hidden",
      }),
      { role: "toggle" },
    );
    for (
      const [order, position] of (["Bottom", "Left", "Right", "Top"] as const)
        .entries()
    ) {
      workbenchAction(
        "positionPanel" + position,
        movePanelTitles[position],
        () => mutateLayout((layout) => layout.setPanelPosition(position)),
        2,
        order,
        () => panelChoice(readLayout().panelPosition() === position),
        { role: "choice", group: "workbench.panel.position" },
      );
    }
    for (const [order, alignment] of PANEL_ALIGNMENTS.entries()) {
      registerLocalAction(
        {
          id: "local.layout.align." + alignment,
          title: alignPanelTitles[alignment],
          category: message("View"),
          placements: options.ownsDockLayout
            ? [{ surface: "menubar.view", group: 2, order: order + 4 }]
            : [],
        },
        () => mutateLayout((current) => current.setPanelAlignment(alignment)),
        () => panelChoice(readLayout().panelAlignment() === alignment, true),
      );
    }
    if (!options.splitEditorActions) {
      workbenchAction(
        "splitEditorRight",
        message("Split Editor Right"),
        () => deps.editors().splitEditorGroup("horizontal"),
        3,
        0,
      );
      workbenchAction(
        "splitEditorDown",
        message("Split Editor Down"),
        () => deps.editors().splitEditorGroup("vertical"),
        3,
        1,
      );
    }
    workbenchAction("resetLayout", message("Reset Layout"), resetLayout, 4, 0);
  }

  function registerPickerActions() {
    registerLocalAction(
      {
        id: "local.openView",
        title: message("Open View..."),
        category: message("View"),
        placements: [{ surface: "menubar.view", group: 0, order: 2 }],
      },
      () =>
        viewOps.pickView(message("Open View"), (id) => {
          if (viewOps.revealView(id)) viewOps.focusView(id);
        }),
      () => ({ enabled: !blocked() }),
    );
    registerLocalAction(
      {
        id: "local.moveView",
        title: message("Move View..."),
        category: message("View"),
        placements: [{ surface: "menubar.view", group: 0, order: 3 }],
      },
      () => viewOps.showMoveView(),
      () => ({
        enabled: !blocked() &&
          readLayout().availableViews().some(viewOps.canShowMoveView),
      }),
    );
    registerLocalAction(
      {
        id: "local.moveFocusedView",
        title: message("Move Focused View..."),
        category: message("View"),
        placements: [],
      },
      (ctx) => viewOps.showMoveView(viewOps.viewTarget(ctx)),
      (ctx) => ({ enabled: viewOps.canShowMoveView(viewOps.viewTarget(ctx)) }),
    );
    registerLocalAction(
      {
        id: "local.resetViewLocation",
        title: message("Reset Location"),
        category: message("View"),
        keywords: message("Reset View Location"),
        placements: [],
      },
      (ctx) => {
        const id = viewOps.viewTarget(ctx);
        if (id) viewOps.resetViewLocation(id);
        else {
          viewOps.pickView(
            message("Reset Location"),
            viewOps.resetViewLocation,
            viewOps.canResetViewLocation,
          );
        }
      },
      (ctx) => {
        const id = viewOps.viewTarget(ctx);
        return {
          enabled: id
            ? viewOps.canResetViewLocation(id)
            : !blocked() &&
              readLayout().availableViews().some(viewOps.canResetViewLocation),
        };
      },
    );
    for (
      const [index, { prefix, title, shortcut }] of quickPickModes.entries()
    ) {
      registerLocalAction(
        {
          id: quickPickActions[prefix],
          title,
          shortcut,
          category: message("View"),
          placements: [{ surface: "menubar.view", group: 0, order: index + 2 }],
        },
        (ctx) => quickInput.openQuickAccess(prefix, ctx),
        () => quickInput.quickPickStatus(prefix),
      );
    }
  }

  return {
    agentAvailable,
    enableAgent,
    onReplaceLayout,
    addAction,
    removeAction,
    registerCoreActions,
    registerPickerActions,
  };
}
