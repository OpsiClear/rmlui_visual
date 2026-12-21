import "../component-styles.css";
import "../index.css";

import { batch, createEffect, createMemo, createSignal, on, onCleanup, Show } from "solid-js";
import { render } from "solid-js/web";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { ACTIVITY_BAR_POSITIONS } from "../protocol/generated/contracts.ts";
import { ThemeProvider, useTheme } from "../theme/ThemeProvider.tsx";
import type { ThemeMode } from "../theme/types.ts";
import { layoutButtons, type LayoutButton } from "../workbench/components/chromeVisibility.ts";
import { EditorToolbar } from "../workbench/components/EditorToolbar.tsx";
import Panel from "../workbench/components/Panel.tsx";
import { WorkbenchActivityBar } from "../workbench/components/WorkbenchActivityBar.tsx";
import { WorkbenchEditorArea } from "../workbench/components/WorkbenchEditorArea.tsx";
import { WorkbenchPanelArea } from "../workbench/components/WorkbenchPanelArea.tsx";
import { WorkbenchQuickPick } from "../workbench/components/WorkbenchQuickPick.tsx";
import { WorkbenchTitleBar } from "../workbench/components/WorkbenchTitleBar.tsx";
import {
  createAreaTabs,
  SideBarTabs,
  WorkbenchViewContainer,
} from "../workbench/components/WorkbenchViewContainer.tsx";
import { onEditorDocument } from "../workbench/editorDocuments.ts";
import AppShell from "../workbench/layout/AppShell.tsx";
import { CustomizeLayout } from "../workbench/layout/CustomizeLayout.tsx";
import { type LayoutCommandBindings, useLayoutCommands } from "../workbench/layout/layoutCommands.ts";
import { sideBarsFit } from "../workbench/layout/responsiveLayout.ts";
import { useShellLayoutState } from "../workbench/layout/useShellLayoutState.ts";
import type { QuickPickQuery } from "../workbench/quickPickProviders.ts";
import type { ActionContext, ActionStatus, QuickPickPrompt } from "../workbench/types.ts";
import { installWorkbenchText } from "../workbench/typography/dom.ts";
import { WorkbenchAccessibility } from "../workbench/ui/WorkbenchAccessibility.tsx";
import { useWorkbenchAppearance } from "../workbench/workbenchAppearance.ts";
import { WorkbenchSettings } from "../workbench/WorkbenchSettings.tsx";
import { ApplicationStatus, ApplicationToolbar } from "./CommandBars.tsx";
import { createWorkbenchController, type WorkbenchController, type WorkbenchManifest } from "./controller.ts";
import "./application.css";

/** Slots are live DOM nodes, not templates. Docking preserves their state and event listeners. */
export interface WorkbenchSlots {
  root: HTMLElement;
  views: Readonly<Record<string, HTMLElement>>;
  toolbar?: HTMLElement;
  breadcrumbs?: HTMLElement;
  status?: HTMLElement;
  commands?: Readonly<Record<string, (context: ActionContext) => void>>;
  onThemeChange?: (mode: ThemeMode) => void;
  /** Scope saved preferences to a particular workspace. */
  workspace?: string;
  /** Use the browser's own text rasterizer in hosts without the workbench WASM runtime. */
  textRendering?: "workbench" | "browser";
  /** Group the title bar's dock toggles in a Layout menu instead of individual icons. */
  layoutControlPresentation?: "menu" | "icons";
  /** With a hidden rail, the primary heading's layout menu can switch containers instead of tabs. */
  hiddenActivityBarFallback?: "tabs" | "title";
}

export interface RevealOptions {
  focus?: boolean;
  /** Disable when an overlay would interrupt a live edit in the source control. */
  allowDrawer?: boolean;
}

type CommandStates = Readonly<Record<string, Partial<ActionStatus>>>;

export interface MountedWorkbench {
  controller: WorkbenchController;
  reveal(viewId: string, options?: RevealOptions): boolean;
  setBadge(containerId: string, badge?: string, alert?: boolean): void;
  setViewTitle(viewId: string, title: string): void;
  /** Replace runtime enablement, visibility and check marks without re-registering commands. */
  setCommandStates(states: CommandStates): void;
  showQuickPick(prompt: Omit<QuickPickPrompt, "presentation"> & { search?: QuickPickQuery }): void;
  dispose(): void;
}

function layoutBindings(manifest: WorkbenchManifest): LayoutCommandBindings {
  const toggles: Partial<Record<LayoutButton["area"], string>> = {};
  const activity: NonNullable<LayoutCommandBindings["activity"]> = {};
  let enter: string | undefined;
  let exit: string | undefined;
  for (const command of manifest.policy ?? []) {
    switch (command.operation) {
      case "toggle": {
        const button = layoutButtons.find(({ area }) => area === command.area);
        if (button) toggles[button.area] = command.id;
        break;
      }
      case "activity": {
        const position = ACTIVITY_BAR_POSITIONS.find((value) => value === command.position);
        if (position) activity[position] = command.id;
        break;
      }
      case "enterZen": enter = command.id; break;
      case "exitZen": exit = command.id; break;
    }
  }
  const buttons = layoutButtons.map((button) => ({ ...button, id: toggles[button.area] ?? button.id }));
  const controls = manifest.layout?.layoutControls?.map((id) => {
    const control = buttons.find((button) => button.id === id);
    if (!control) throw new Error(`Unknown layout control: ${id}`);
    return control;
  }) ?? buttons;
  return { toggles, controls, activity, zen: enter && exit ? { enter, exit } : undefined };
}

/** Mount the same action registry and layout that the headless controller exposes. */
export function mountWorkbench(manifest: WorkbenchManifest, slots: WorkbenchSlots): MountedWorkbench {
  const controller = createWorkbenchController(manifest, { commands: slots.commands });
  const { store, ui } = controller;
  const { root, views } = slots;
  const bindings = layoutBindings(manifest);
  const layoutMenu = slots.layoutControlPresentation === "menu";
  const { themeAction, quickOpenAction, breadcrumbHeight, hideSingleEditorTab, compoundEditorHeader } = manifest.layout ?? {};
  const actions = ui.contributions?.actions ?? [];
  const contributed = new Set(actions.map(({ id }) => id));
  const surfaces = new Set<string>();
  for (const action of actions) {
    for (const placement of action.placements ?? []) surfaces.add(placement.surface);
  }
  const [commandStates, setCommandStates] = createSignal<CommandStates>({});
  const preferences = store.preferences.values;
  const defaultWidth = {
    PrimarySideBar: store.primarySideBarWidthPx(1),
    SecondarySideBar: store.secondarySideBarWidthPx(1),
  };
  let canDock!: () => boolean;

  function reveal(viewId: string, options?: RevealOptions) {
    if (options?.allowDrawer === false && !store.viewShowing(viewId)) {
      const area = store.containerArea(store.viewContainer(viewId));
      if ((area === "PrimarySideBar" || area === "SecondarySideBar") && !canDock()) return false;
    }
    return controller.reveal(viewId, options?.focus);
  }

  function setBadge(id: string, badge?: string, alert = false) {
    const destinations = store.activityDestinations();
    const index = destinations.findIndex((entry) => entry.id === id);
    if (index < 0) {
      const area = store.containerArea(id);
      if (area && badge) {
        store.setActivityDestinations([...destinations, { id, area, title: store.containerTitle(id), badge, alert }]);
      }
      return;
    }
    const current = destinations[index];
    if (current.badge === badge && !!current.alert === alert) return;
    store.setActivityDestinations(destinations.toSpliced(index, 1, { ...current, badge, alert }));
  }

  function setViewTitle(id: string, title: string) {
    batch(() => {
      store.setViewTitle(id, title);
      for (const group of store.editorLeaves()) {
        for (const tab of group.tabs) {
          if ((tab.viewId ?? tab.id) === id && tab.title !== title) {
            store.updateEditorTab(group.id, { ...tab, title });
          }
        }
      }
    });
  }

  function menuActions(surface: string) {
    const items = store.actionsAt(surface);
    // Explicit menus own their ordering. Unplaced local commands remain available
    // through the palette; panel layout choices are contributed by the controller.
    if (!surfaces.has(surface)) return items;
    return items.filter(({ definition: { id } }) => contributed.has(id) ||
      id.startsWith("workbench.action.positionPanel") || id.startsWith("local.layout.align."));
  }

  function renderView(id: string) {
    if (!Object.hasOwn(views, id)) throw new Error(`Missing workbench view slot: ${id}`);
    return <div class="rvis-workbench-view" data-view-id={id}>{views[id]}</div>;
  }

  function Application() {
    const theme = useTheme();
    useWorkbenchAppearance(store);
    if (slots.textRendering !== "browser") onCleanup(onEditorDocument(store, installWorkbenchText));
    const commands = useLayoutCommands(store, bindings);
    const activity = createMemo(controller.activity);
    const showPanel = createMemo(() => controller.region("Panel").open);
    const layout = useShellLayoutState({
      store, container: root, messageSource: "standalone",
      hasSideRail: () => activity().rail,
      primaryAvailable: () => controller.region("PrimarySideBar").occupied,
      secondaryAvailable: () => controller.region("SecondarySideBar").occupied,
      hasFallbackControls: () => false,
      showPanel,
    });
    canDock = () => {
      const { workAreaWidthPx, sidePanelWidthPx, presentation } = layout.state();
      return sideBarsFit(workAreaWidthPx - sidePanelWidthPx, presentation.minimumCanvasWidthPx,
        preferences().zoom, layout.sideBarSashPx());
    };

    function SideBar(props: { area: "PrimarySideBar" | "SecondarySideBar" }) {
      const { area } = props;
      const primary = area === "PrimarySideBar";
      const tabs = createAreaTabs(store, area, slots.hiddenActivityBarFallback);
      const close = primary ? "Close Primary Side Bar" : "Close Secondary Side Bar";
      const toggle = bindings.toggles?.[area];
      const resize = primary ? layout.resizeLeftPanel : layout.resizeRightPanel;
      const reset = () => {
        const width = layout.state().workAreaWidthPx;
        store.resizeSideBar(area, width * defaultWidth[area], width);
      };
      return (
        <Panel
          expanded
          title={store.containerTitle(tabs.views.container())}
          headerContent={
            <>
              <Show when={primary && activity().inline}>
                <WorkbenchActivityBar store={store} inline />
              </Show>
              <SideBarTabs tabs={tabs} onReset={reset} />
            </>
          }
          onToggle={() => toggle ? store.invokeAction(toggle) : store.toggleArea(area)}
          toggleLabel={close}
          toggleTooltip={close}
          collapseIcon={<WorkbenchIcon name="close" />}
          resizeEdge={primary === (store.sideBarPosition() === "Left") ? "right" : "left"}
          width={primary ? layout.state().presentation.leftPanelWidthPx : layout.state().presentation.rightPanelWidthPx}
          minWidth={primary ? layout.state().minLeftWidthPx : layout.state().minRightWidthPx}
          maxWidth={primary ? layout.state().maxLeftWidthPx : layout.state().maxRightWidthPx}
          onReset={reset}
          onResize={layout.drawer() ? undefined : resize}
        >
          <WorkbenchViewContainer tabs={tabs} renderView={renderView} />
        </Panel>
      );
    }

    const compact = createMemo(() => layout.state().presentation.viewportMode === "mobile");
    const toolbar = createMemo(() => store.actionsAt("toolbar"));
    const showToolbar = createMemo(() => !!slots.toolbar || toolbar().length > 0);
    const showStatus = createMemo(() => preferences().statusBarVisible && (!!slots.status || store.statusBarItems().length > 0));
    const inEditor = createMemo(() => store.editorToolbar() && !(showPanel() && store.panelExtent().maximized));
    const viewport = Object.keys(ui.views ?? {}).find((id) => ui.views?.[id].kind === "viewport3d");
    const editorActions = surfaces.has("editor.title") || surfaces.has("editor.breadcrumb");

    function renderEditor(id: string) {
      const body = renderView(id);
      const content = views[id];
      onCleanup(store.bindViewFocus(id, () => {
        const target = content.tabIndex >= 0 || content.hasAttribute("tabindex") || content.isContentEditable
          ? content : content.closest<HTMLElement>(".workbench-editor-body");
        target?.focus({ preventScroll: true });
      }));
      const active = () => {
        const group = store.activeEditorGroup();
        const tab = group.tabs.find((item) => item.id === group.activeTabId);
        return (tab?.viewId ?? tab?.id) === id;
      };
      return (
        <>
          <Show when={slots.breadcrumbs && active()}>
            <div
              class="workbench-breadcrumbs"
              classList={{ "rvis-editor-header": compoundEditorHeader }}
              style={{ height: breadcrumbHeight ? `${Math.round(breadcrumbHeight * preferences().zoom)}px` : undefined }}
            >
              {slots.breadcrumbs}
            </div>
          </Show>
          {body}
        </>
      );
    }

    if (themeAction) onCleanup(store.onActionInvoke((id) => {
      if (id !== themeAction) return;
      const next = theme.mode() === "dark" ? "light" : "dark";
      batch(() => {
        if (theme.retainedAppearance().vscodeThemeJson) theme.clearVSCodeTheme();
        theme.setMode(next);
      });
    }));
    createEffect(on([commandStates, theme.mode], ([states, mode]) => {
      store.setRemoteActionStatuses(themeAction
        ? { ...states, [themeAction]: { ...states[themeAction], checked: mode === "light" } }
        : states);
    }));
    if (slots.onThemeChange) createEffect(on(theme.mode, slots.onThemeChange));
    createEffect(() => {
      const primary = !store.zenMode() && layout.primaryVisible();
      const secondary = !store.zenMode() && layout.secondaryVisible();
      const count = store.editorLeaves().length;
      store.setContextKeys({
        inZenMode: store.zenMode(), centeredLayout: preferences().centeredLayout,
        sideBarVisible: primary, auxiliaryBarVisible: secondary, panelVisible: showPanel(),
        panelMaximized: store.panelExtent().maximized, panelPosition: store.panelPosition(),
        panelAlignment: store.panelAlignment(), activityBarPosition: store.activityBarPosition(),
        sideBarPosition: store.sideBarPosition(),
        activeViewlet: primary ? store.selectedContainer("PrimarySideBar") : "",
        activeAuxiliary: secondary ? store.selectedContainer("SecondarySideBar") : "",
        activePanel: showPanel() ? store.selectedContainer("Panel") : "",
        editorGroupCount: count, multipleEditorGroups: count > 1,
        editorHasDocument: !!store.activeEditorGroup().activeTabId,
        inQuickOpen: !!store.quickPick(), modalOpen: !!store.dialog()?.open || commands.customizing(),
      });
    });

    return (
      <>
        <AppShell
          class={store.editorToolbar() ? "app-shell--editor-toolbar" : undefined}
          zoom={preferences().zoom}
          centeredLayout={preferences().centeredLayout}
          zenMode={store.zenMode()}
          zenScope="workspace"
          onExitZen={commands.exitZen}
          topBar={
            <Show when={store.titleBar().visible}>
              <WorkbenchTitleBar
                store={store}
                compact={compact()}
                menuControls={store.menuControls()}
                menuActions={menuActions}
                layoutControls={bindings.controls}
                layoutMenu={layoutMenu}
                quickOpenAction={quickOpenAction ? store.describeAction(quickOpenAction) : undefined}
                quickOpenCaption={store.titleBar().title}
              />
            </Show>
          }
          toolbarPanel={
            <Show when={!inEditor() && showToolbar()}>
              <ApplicationToolbar store={store} actions={toolbar()}>{slots.toolbar}</ApplicationToolbar>
            </Show>
          }
          toolbarPanelHeight={!inEditor() && showToolbar() ? "auto" : "0px"}
          showActivityBar={activity().rail || activity().external}
          activityBarPosition={activity().position}
          activityBar={<WorkbenchActivityBar store={store} themeAction={themeAction} settingsAction="local.settings" />}
          sideBarPosition={store.sideBarPosition()}
          sideBarSashPx={layout.sideBarSashPx()}
          leftPanelWidth={`round(up, ${layout.leftPanelWidth()}, var(--border-width))`}
          rightPanelWidth={`round(up, ${layout.rightPanelWidth()}, var(--border-width))`}
          drawer={layout.drawer()}
          onCloseDrawer={layout.closeDrawer}
          leftPanel={<Show when={layout.primaryVisible()}><SideBar area="PrimarySideBar" /></Show>}
          rightPanel={<Show when={layout.secondaryVisible()}><SideBar area="SecondarySideBar" /></Show>}
          panel={
            <WorkbenchPanelArea
              store={store}
              closeAction={bindings.toggles?.Panel}
              renderView={renderView}
              workAreaWidth={layout.state().workAreaWidthPx}
            />
          }
          panelSize={showPanel() ? layout.panelSize() : "0px"}
          panelPosition={store.panelPosition()}
          panelAlignment={store.panelAlignment()}
          panelMaximized={store.panelExtent().maximized}
          canvasBackground="var(--vscode-editor-background)"
          canvas={
            <>
              <Show when={inEditor() && showToolbar()}>
                <ApplicationToolbar store={store} actions={toolbar()} editor>{slots.toolbar}</ApplicationToolbar>
              </Show>
              <WorkbenchEditorArea
                store={store}
                hideSingleEditorTab={hideSingleEditorTab}
                viewport={viewport ? renderEditor(viewport) : null}
                canRenderSecondary={() => false}
                renderTab={(tab) => (
                  <>
                    <Show when={editorActions || surfaces.has(`editor.${tab.viewId ?? tab.id}.close`)}>
                      <EditorToolbar label="Editor actions" tools={[]} />
                    </Show>
                    {renderEditor(tab.viewId ?? tab.id)}
                  </>
                )}
              />
            </>
          }
          statusBarHeight={showStatus() ? "var(--workbench-statusbar-height, var(--size-divided-row))" : "0px"}
          statusBar={<Show when={showStatus()}><ApplicationStatus store={store}>{slots.status}</ApplicationStatus></Show>}
        />
        <CustomizeLayout
          store={store} bindings={bindings} layoutMenu={layoutMenu}
          open={commands.customizing()} onOpenChange={commands.setCustomizing}
        />
        <WorkbenchSettings
          store={store}
          widgetShortcut={(id, focused, key) => {
            if (!contributed.has(id) || !root.contains(focused)) return false;
            // Collections own navigation and activation, but not Escape.
            if (key === "Escape" && focused.matches(".rvis-collection .workbench-collection-row")) return true;
            // A toolbar press should not eat the next printable command.
            return (key === "Escape" || (key.length === 1 && key !== " ")) &&
              !!focused.closest('button, [role="button"]');
          }}
        />
        <WorkbenchQuickPick store={store} />
        <WorkbenchAccessibility store={store} history={[]} notifications={[]} />
      </>
    );
  }

  root.replaceChildren();
  root.classList.add("rvis-workbench-host");
  const dispose = render(() => {
    onCleanup(() => root.classList.remove("rvis-workbench-host"));
    onCleanup(store.dismissQuickPick);
    return (
      <ThemeProvider
        appearanceStorageScope={slots.workspace}
        persistAppearance={!!slots.workspace}
        initialVSCodeTheme={controller.theme.themeJson ?? undefined}
        colorCustomizations={controller.theme.colorCustomizations}
      >
        <Application />
      </ThemeProvider>
    );
  }, root);
  return {
    controller, reveal, setBadge, setViewTitle, setCommandStates, dispose,
    showQuickPick({ search, ...prompt }) {
      store.showQuickPick({ ...prompt, presentation: "Search" }, search);
    },
  };
}
