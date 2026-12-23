import "../component-styles.css";
import "../index.css";

import { batch, createEffect, createMemo, createSignal, on, onCleanup, Show } from "solid-js";
import { render } from "solid-js/web";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { loadUiConfigThemeFile, resolveUiConfigTheme } from "../protocol/config/uiConfigLoader.ts";
import { ACTIVITY_BAR_POSITIONS } from "../protocol/generated/contracts.ts";
import { presetFor, themeMode } from "../theme/appearancePreferences.ts";
import { ThemeProvider, useTheme } from "../theme/ThemeProvider.tsx";
import { VSCODE_BUILTIN_THEMES } from "../theme/generated/vscodeBuiltinThemes.generated.ts";
import { findBuiltinColorTheme, vscodeThemePresets } from "../theme/themes/vscode/index.ts";
import type { ThemeContextValue, ThemeMode } from "../theme/types.ts";
import { layoutButtons } from "../workbench/components/chromeVisibility.ts";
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
import { useShellLayoutState } from "../workbench/layout/useShellLayoutState.ts";
import { addMessages, type MessageTable, t } from "../workbench/locale.ts";
import { quickPickActions, type QuickPickQuery } from "../workbench/quickPickProviders.ts";
import type {
  ActionContext,
  ActionStatus,
  LayoutButton,
  QuickPickPresentation,
  QuickPickPrompt,
} from "../workbench/types.ts";
import { installWorkbenchText } from "../workbench/typography/dom.ts";
import { accessibilityCommands } from "../workbench/ui/accessibilityHelp.ts";
import { dismissHover } from "../workbench/ui/HoverTooltip.tsx";
import { WorkbenchAccessibility } from "../workbench/ui/WorkbenchAccessibility.tsx";
import { useWorkbenchAppearance } from "../workbench/workbenchAppearance.ts";
import { previousThemeSetting, themeSetting } from "../workbench/workbenchPreferences.ts";
import { type SettingValue, validProfileTheme } from "../workbench/workbenchPreferencesData.ts";
import { type SettingsPage, WorkbenchSettings } from "../workbench/WorkbenchSettings.tsx";
import { ApplicationStatus, ApplicationToolbar } from "./CommandBars.tsx";
import { type ConfirmOptions, createConfirm } from "./confirm.tsx";
import {
  createWorkbenchController,
  layoutContextKeys,
  type WorkbenchController,
  type WorkbenchManifest,
} from "./controller.ts";
import "./application.css";

/** Slots are live DOM nodes, not templates. Docking preserves their state and event listeners. */
export interface WorkbenchSlots {
  root: HTMLElement;
  views: Readonly<Record<string, HTMLElement>>;
  toolbar?: HTMLElement;
  breadcrumbs?: HTMLElement;
  /** Keep a shared header on this editor instead of moving it with focus. */
  breadcrumbsFor?: string;
  status?: HTMLElement;
  commands?: Readonly<Record<string, (context: ActionContext) => void>>;
  /** Raw story document, validated before anything is mounted. */
  stories?: unknown;
  /** Initial palette and every applied color change, including within one mode. */
  onThemeChange?: (mode: ThemeMode, name: string) => void;
  /** Wrap the built-in color theme picker, for example to report its choice or dismissal. */
  colorThemePrompt?: (prompt: QuickPickPrompt) => QuickPickPrompt;
  /**
   * Slot IDs currently showing, on mount and when visibility or Zen mode changes. The control that opened a view
   * still has the focus then. After a mouse click it is marked `data-workbench-focus="pointer"`.
   */
  onShowingViews?: (views: ReadonlySet<string>, zen: boolean) => void;
  /** Save settings in this browser, apart from those of other workspaces. Without it they last until the page closes. */
  workspace?: string;
  /** Translations of the host's own text. They win over the workbench's for the same English text. */
  messages?: MessageTable;
  /** Every setting in effect by ID, on mount and after each change. */
  onSettingsChange?: (values: Readonly<Record<string, SettingValue>>) => void;
  /** Pages in the Settings panel after the settings, with their commands. All of them by default. */
  settingsPages?: readonly SettingsPage[];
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

export interface OpenEditorOptions {
  /** Place this editor in a separate group alongside the specified open editor. */
  beside?: string;
  direction?: "right" | "down";
  focus?: boolean;
}

type CommandStates = Readonly<Record<string, Partial<ActionStatus>>>;

export interface MountedWorkbench {
  controller: WorkbenchController;
  reveal(viewId: string, options?: RevealOptions): boolean;
  /** Open or reveal a registered custom editor, preserving its live DOM slot. */
  openEditor(viewId: string, options?: OpenEditorOptions): boolean;
  closeEditor(viewId: string): boolean;
  /** Includes parked tabs, unlike the currently visible set in onShowingViews. */
  isEditorOpen(viewId: string): boolean;
  setBadge(containerId: string, badge?: string, alert?: boolean): void;
  setViewTitle(viewId: string, title: string): void;
  /** Replace runtime enablement, visibility and check marks without re-registering commands. */
  setCommandStates(states: CommandStates): void;
  /** `Search`, the default, also matches scattered letters of a title. `Picker` needs every word as typed. */
  showQuickPick(prompt: Omit<QuickPickPrompt, "presentation"> & {
    presentation?: QuickPickPresentation;
    search?: QuickPickQuery;
  }): void;
  /** Ask before going on. False on Cancel or Escape, and when another dialog takes over. */
  confirm(options: ConfirmOptions): Promise<boolean>;
  /** Have screen readers say a text at their next pause. The focus stays where it is. */
  announce(text: string): void;
  /** Set the profile's built-in color theme. Unknown IDs leave it unchanged. */
  setBuiltinColorTheme(preset: string): boolean;
  showColorThemePicker(): void;
  /** The value in effect. A theme is "" while it follows the manifest, and a list is joined with commas. */
  setting(id: string): SettingValue | undefined;
  /** Save a value, or hold it for this session only. False when the ID is unknown or the value does not fit. */
  setSetting(id: string, value: SettingValue, options?: { session?: boolean }): boolean;
  /** Open the Settings panel, at a section or page title if given. False behind a dialog or without that title. */
  openSettings(section?: string): boolean;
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
  return {
    toggles, controls, activity, compactRail: manifest.layout?.compactRailAction,
    zen: enter && exit ? { enter, exit } : undefined,
  };
}

/** Mount the same action registry and layout that the headless controller exposes. */
export function mountWorkbench(manifest: WorkbenchManifest, slots: WorkbenchSlots): MountedWorkbench {
  const controller = createWorkbenchController(manifest, { commands: slots.commands, stories: slots.stories });
  const { store, ui } = controller;
  const { root, views } = slots;
  if (slots.messages) addMessages(slots.messages);
  const bindings = layoutBindings(manifest);
  const layoutMenu = slots.layoutControlPresentation === "menu";
  const help = manifest.layout?.toolHelp;
  const {
    themeAction, colorThemeAction, settingsAction, workspaceSettings, quickOpenAction, breadcrumbHeight,
    hideSingleEditorTab, compoundEditorHeader,
  } = manifest.layout ?? {};
  const interactions = new Set(
    controller.stories?.catalog.interactions.filter(({ hosts }) => hosts.includes("web")).map(({ id }) => id),
  );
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
  let theme!: ThemeContextValue;
  let openSettings!: MountedWorkbench["openSettings"];
  let announce!: MountedWorkbench["announce"];
  const { confirm, ConfirmDialog } = createConfirm(store);

  function setBuiltinColorTheme(preset: string) {
    const data = findBuiltinColorTheme(preset);
    if (!data) return false;
    theme.setThemePreset(data.preset);
    return true;
  }

  function showColorThemePicker() {
    const current = theme.themePreset();
    const items = Object.values(VSCODE_BUILTIN_THEMES).map(({ preset, label }) => ({
      id: preset, title: label, checked: preset === current,
    }));
    const prompt: QuickPickPrompt = {
      get title() { return t("Color Theme"); },
      get placeholder() { return t("Select Color Theme"); },
      get empty() { return t("No matching color themes"); },
      presentation: "Search", items, onAccept: setBuiltinColorTheme,
    };
    batch(() => {
      store.showQuickPick(slots.colorThemePrompt?.(prompt) ?? prompt);
      const index = items.findIndex((item) => item.checked);
      if (index >= 0) store.navigateQuickPick({ index });
    });
  }

  function reveal(viewId: string, options?: RevealOptions) {
    if (options?.allowDrawer === false && !store.viewShowing(viewId)) {
      const area = store.containerArea(store.viewContainer(viewId));
      if ((area === "PrimarySideBar" || area === "SecondarySideBar") && !canDock()) return false;
    }
    return controller.reveal(viewId, options?.focus);
  }

  function editorGroup(id: string) {
    for (const group of store.editorLeaves()) {
      const tab = group.tabs.find((item) => (item.viewId ?? item.id) === id);
      if (tab) return { group, tab };
    }
  }

  function openEditor(id: string, options: OpenEditorOptions = {}) {
    if (store.dialog()?.open || store.viewArea(id) !== "Editor" || !Object.hasOwn(views, id) ||
      ui.views?.[id]?.kind !== "custom" || options.beside === id) return false;
    const existing = editorGroup(id);
    const beside = options.beside === undefined ? undefined : editorGroup(options.beside);
    if (options.beside !== undefined && !beside) return false;
    batch(() => {
      if (store.panelExtent().maximized && !store.panelCollapsed()) store.setPanelMaximized(false);
      if (!existing) {
        const fixed = ui.contributions?.views?.find((view) => view.id === id)?.fixedContainer;
        store.openEditorTab({
          id, viewId: id, title: store.viewTitle(id), kind: "custom", closable: !fixed,
        }, beside?.group.id);
      } else {
        store.activateEditorTab(existing.group.id, existing.tab.id);
      }
      if (!beside) return;
      const orientation = options.direction === "down" ? "vertical" : "horizontal";
      if (!existing || existing.group.id === beside.group.id) {
        store.splitEditorGroup(orientation, beside.group.id, existing?.tab.id ?? id);
      } else if (options.direction) {
        store.orientEditorGroups(beside.group.id, existing.group.id, orientation);
      }
      // Removing a tab from the middle of a stack can reveal a different neighbor.
      const maximized = store.maximizedEditorGroupId();
      if (maximized) store.toggleMaximizedEditorGroup(maximized);
      if (store.editorLeaves().find((group) => group.id === beside.group.id)?.activeTabId !== beside.tab.id) {
        const target = store.activeEditorGroupId();
        store.activateEditorTab(beside.group.id, beside.tab.id);
        store.setActiveEditorGroup(target);
      }
    });
    if (options.focus) store.focusView(id);
    return true;
  }

  function closeEditor(id: string) {
    const existing = editorGroup(id);
    if (!existing || store.dialog()?.open || ui.views?.[id]?.kind !== "custom") return false;
    store.closeEditorTab(existing.group.id, existing.tab.id);
    return !editorGroup(id);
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
    let items = store.actionsAt(surface);
    // Explicit menus own their ordering. Unplaced local commands remain available
    // through the palette; panel layout choices are contributed by the controller.
    if (surfaces.has(surface)) {
      items = items.filter(({ definition: { id } }) => contributed.has(id) ||
        id.startsWith("workbench.action.positionPanel") || id.startsWith("local.layout.align."));
    }
    if (surface !== "menubar.help") return items;
    // Help is where people look for these, so a host's own items do not replace them.
    for (const id of [quickPickActions[">"], accessibilityCommands.help.id]) {
      const action = store.describeAction(id);
      if (!action?.status.visible || items.some(({ definition }) => definition.id === id)) continue;
      items.push({ ...action, group: Infinity });
    }
    return items;
  }

  function renderView(id: string) {
    if (!Object.hasOwn(views, id)) throw new Error(`Missing workbench view slot: ${id}`);
    return <div class="rvis-workbench-view" data-view-id={id}>{views[id]}</div>;
  }

  function Application() {
    theme = useTheme();
    if (ui.theme?.path) {
      const request = new AbortController();
      onCleanup(() => request.abort());
      const diagnostics: string[] = [];
      void loadUiConfigThemeFile(ui.theme.path, root.ownerDocument.baseURI, request.signal, diagnostics)
        .then((loadedTheme) => {
          if (request.signal.aborted) return;
          for (const diagnostic of diagnostics) console.warn(diagnostic);
          if (!loadedTheme) return;
          const resolved = resolveUiConfigTheme({ ...ui.theme, loadedTheme });
          controller.theme.themeJson = resolved.themeJson ?? null;
          theme.setServerDefaultVSCodeTheme(controller.theme.themeJson);
        });
    }
    useWorkbenchAppearance(store);
    if (store.splitEditorActions) {
      createEffect(on(store.editorGroups, () => dismissHover(root), { defer: true }));
    }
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
    canDock = () => layout.state().canDockSideBar;

    function SideBar(props: { area: "PrimarySideBar" | "SecondarySideBar" }) {
      const { area } = props;
      const primary = area === "PrimarySideBar";
      const tabs = createAreaTabs(store, area, slots.hiddenActivityBarFallback);
      const close = () => primary ? t("Close Primary Side Bar") : t("Close Secondary Side Bar");
      const toggle = bindings.toggles?.[area];
      const resize = primary ? layout.resizeLeftPanel : layout.resizeRightPanel;
      const reset = () => {
        const width = layout.state().workAreaWidthPx;
        store.resizeSideBar(area, width * defaultWidth[area], width);
      };
      return (
        <Panel
          expanded
          title={store.containerLabel(tabs.views.container())}
          headerContent={
            <>
              <Show when={primary && activity().inline}>
                <WorkbenchActivityBar store={store} toolHelp={help} inline />
              </Show>
              <SideBarTabs tabs={tabs} onReset={reset} />
            </>
          }
          onToggle={() => toggle ? store.invokeAction(toggle, {}, "click") : store.toggleArea(area)}
          toggleLabel={close()}
          toggleTooltip={close()}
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

    function activeEditor() {
      const { tabs, activeTabId } = store.activeEditorGroup();
      const tab = tabs.find((item) => item.id === activeTabId);
      return tab?.viewId ?? tab?.id;
    }

    function renderEditor(id: string) {
      const body = renderView(id);
      const content = views[id];
      onCleanup(store.bindViewFocus(id, () => {
        const target = content.tabIndex >= 0 || content.hasAttribute("tabindex") || content.isContentEditable
          ? content : content.closest<HTMLElement>(".workbench-editor-body");
        target?.focus({ preventScroll: true });
      }));
      const active = () => activeEditor() === id;
      return (
        <>
          <Show when={slots.breadcrumbs && (slots.breadcrumbsFor === undefined ? active() : slots.breadcrumbsFor === id)}>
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

    if (themeAction || colorThemeAction) onCleanup(store.onActionInvoke((id) => {
      if (id === colorThemeAction) return showColorThemePicker();
      if (id !== themeAction) return;
      const { setting, setSetting, saveOnce } = store.preferences;
      const mode = theme.mode() === "dark" ? "light" : "dark";
      const used = setting(themeSetting);
      const previous = setting(previousThemeSetting);
      // Without a theme to go back to, the manifest's own one leaves the setting unmodified.
      const target = validProfileTheme(previous) && themeMode(vscodeThemePresets[previous]) === mode ? previous
        : mode === theme.defaultTheme().mode ? "" : presetFor({ mode, vscodeThemeJson: null });
      saveOnce(() => {
        setSetting(themeSetting, target);
        // An imported theme has no name to go back to.
        setSetting(previousThemeSetting, used === "custom" ? "" : used);
      });
    }));
    createEffect(on([commandStates, theme.mode], ([states, mode]) => {
      store.setRemoteActionStatuses(themeAction
        ? { ...states, [themeAction]: { ...states[themeAction], checked: mode === "light" } }
        : states);
    }));
    createEffect(() => {
      const primary = !store.zenMode() && layout.primaryVisible();
      const secondary = !store.zenMode() && layout.secondaryVisible();
      const next = {
        ...layoutContextKeys(store, { PrimarySideBar: primary, SecondarySideBar: secondary, Panel: showPanel() }),
        centeredLayout: preferences().centeredLayout,
        inQuickOpen: !!store.quickPick(), modalOpen: !!store.dialog()?.open || commands.customizing(),
      };
      // Keep the host's own keys.
      store.setContextKeys((keys) => ({ ...keys, ...next }));
    });

    const notifyShowing = slots.onShowingViews;
    if (notifyShowing) {
      const ids = Object.keys(views);
      // Keep snapshots stable across layout changes that don't affect visibility.
      const showing = createMemo((previous: Set<string>) => {
        let next: Set<string> | undefined;
        for (const id of ids) {
          const visible = store.viewShowing(id) &&
            !(store.viewArea(id) === "Editor" && showPanel() && store.panelExtent().maximized);
          if (visible === previous.has(id)) continue;
          next ??= new Set(previous);
          if (visible) next.add(id);
          else next.delete(id);
        }
        return next ?? previous;
      }, new Set<string>());
      createEffect(on([showing, store.zenMode], ([current, zen]) => notifyShowing(current, zen)));
    }

    return (
      <>
        <AppShell
          class={store.editorToolbar() ? "app-shell--editor-toolbar" : undefined}
          zoom={preferences().zoom}
          centeredLayout={preferences().centeredLayout}
          zenMode={store.zenMode()}
          zenScope="workspace"
          onExitZen={commands.exitZen}
          onFocusEditor={() => store.focusView(activeEditor() ?? "")}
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
              <ApplicationToolbar store={store} actions={toolbar()} toolHelp={help}>{slots.toolbar}</ApplicationToolbar>
            </Show>
          }
          toolbarPanelHeight={!inEditor() && showToolbar() ? "auto" : "0px"}
          showActivityBar={activity().rail || activity().external}
          activityBarPosition={activity().position}
          activityBar={
            <WorkbenchActivityBar
              store={store}
              toolHelp={help}
              themeAction={settingsAction ? undefined : themeAction}
              settingsAction={settingsAction ?? "local.settings"}
            />
          }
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
                <ApplicationToolbar store={store} actions={toolbar()} toolHelp={help} editor>{slots.toolbar}</ApplicationToolbar>
              </Show>
              <WorkbenchEditorArea
                store={store}
                hideSingleEditorTab={hideSingleEditorTab}
                viewport={viewport ? renderEditor(viewport) : null}
                canRenderSecondary={() => false}
                renderTab={(tab) => (
                  <>
                    <Show when={editorActions || surfaces.has(`editor.${tab.viewId ?? tab.id}.close`)}>
                      <EditorToolbar label={t("Editor actions")} tools={[]} />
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
          action={settingsAction}
          host={root}
          workspaceSettings={workspaceSettings}
          pages={slots.settingsPages}
          interactions={interactions}
          onChange={slots.onSettingsChange}
          opener={(open) => { openSettings = open; }}
          widgetShortcut={(id, focused, key) => {
            if (!contributed.has(id) || !root.contains(focused)) return false;
            // A button or a list row has its own use for Enter, Space and the arrows, but not for Escape or a letter.
            if (key !== "Escape" && (key.length !== 1 || key === " ")) return false;
            return focused.matches(".rvis-collection .workbench-collection-row") ||
              !!focused.closest('button, [role="button"]');
          }}
        />
        <WorkbenchQuickPick store={store} />
        <ConfirmDialog />
        <WorkbenchAccessibility
          store={store} history={[]} notifications={[]}
          announcer={(say) => { announce = say; }}
        />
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
        onThemeChange={slots.onThemeChange}
      >
        <Application />
      </ThemeProvider>
    );
  }, root);
  return {
    controller, reveal, setBadge, setViewTitle, setCommandStates, dispose, confirm, announce,
    openEditor, closeEditor, isEditorOpen: (id) => !!editorGroup(id),
    setBuiltinColorTheme, showColorThemePicker, openSettings,
    setting: store.preferences.setting,
    setSetting: (id, value, options) =>
      store.preferences.setSetting(id, value, options?.session ? "session" : undefined),
    showQuickPick({ search, presentation = "Search", ...prompt }) {
      store.showQuickPick({ ...prompt, presentation }, search);
    },
  };
}
