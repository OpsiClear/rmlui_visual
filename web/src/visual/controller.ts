import { untrack } from "solid-js";
import { applyUiConfigToRuntime } from "../protocol/config/uiConfigLoader.ts";
import { parseUiConfig, type UiConfig } from "../protocol/config/uiConfigSchema.ts";
import { ACTIVITY_BAR_POSITIONS } from "../protocol/generated/contracts.ts";
import type { ColorCustomizations } from "../theme/colorResolver.ts";
import {
  type ActionRecorder,
  type ActionStoryCatalog,
  actionStoryProblems,
  createActionRecorder,
  parseActionStories,
} from "../workbench/actionStories.ts";
import { compactRailCommand } from "../workbench/layout/layoutCommands.ts";
import { normalizeShortcut } from "../workbench/shortcutKeys.ts";
import type {
  ActionContext,
  ActionTrigger,
  ActivityBarPosition,
  ActivityDestination,
  ViewArea,
} from "../workbench/types.ts";
import type { ViewLayout } from "../workbench/viewLayout.ts";
import type { ActionAvailability, ActionHandler } from "../workbench/workbenchActions.ts";
import {
  createWorkbenchStore,
  type WorkbenchSnapshot,
  type WorkbenchStore,
  type WorkbenchStoreOptions,
} from "../workbench/workbenchStore.ts";

export type { WorkbenchSnapshot };
export type {
  ActionInteraction,
  ActionRecord,
  ActionStepState,
  ActionStory,
  ActionStoryCatalog,
  ActionStoryHost,
  ActionStoryMatch,
  ActionStoryProgress,
  ActionStoryStep,
} from "../workbench/actionStories.ts";
export type { ActionTrigger };

type DockArea = "PrimarySideBar" | "SecondarySideBar" | "Panel";

interface LayoutDefaults {
  primaryFraction?: number;
  secondaryFraction?: number;
  panelFraction?: number;
  panelCollapsed?: boolean;
  primaryContainer?: string;
  stackFractions?: Readonly<Record<string, number>>;
  horizontalActivityBar?: string;
  /** Show destination titles under the icons on a noncompact side rail. */
  activityBarLabels?: boolean;
  /** Reuse the contributed menu item for the built-in compact rail preference. */
  compactRailAction?: string;
  /** Additional hover/focus help keyed by activity container or command ID. */
  toolHelp?: Readonly<Record<string, string>>;
  /** Report clicks on an activity icon as this action, keyed by container. The click itself is unchanged. */
  activityActions?: Readonly<Record<string, string>>;
  layoutControls?: readonly string[];
  quickOpenAction?: string;
  /** Use contributed commands instead of opening empty editor groups. */
  splitEditorActions?: WorkbenchStoreOptions["splitEditorActions"];
  themeAction?: string;
  /** Contributed command opening the built-in color theme picker. */
  colorThemeAction?: string;
  /** Contributed command opening the Settings panel. It replaces the built-in one, and takes the rail's gear. */
  settingsAction?: string;
  /** Always offer separate User and Workspace values. Otherwise only a saved workspace value does. */
  workspaceSettings?: boolean;
  breadcrumbHeight?: number;
  hideSingleEditorTab?: boolean;
  compoundEditorHeader?: boolean;
}

// JSON imports widen string literals. Resolve enum values and references once,
// at registration, before any command becomes available to the application.
interface LayoutCommand {
  id: string;
  label?: string;
  operation: string;
  area?: string;
  position?: string;
  container?: string;
}

export interface WorkbenchManifest {
  ui: unknown;
  layout?: LayoutDefaults;
  policy?: readonly LayoutCommand[];
}

export interface WorkbenchControllerOptions {
  commands?: Readonly<Record<string, ActionHandler>>;
  /** Raw story document. It must cover every contributed command and web interaction. */
  stories?: unknown;
}

/** Declared user stories and the progress of the one that the user follows. */
export interface WorkbenchStories extends ActionRecorder {
  readonly catalog: ActionStoryCatalog;
}

interface RegionPresentation {
  expanded: boolean;
  occupied: boolean;
  open: boolean;
  selected: string;
}

interface ActivityPresentation {
  position: ActivityBarPosition;
  items: readonly (ActivityDestination & { icon: string })[];
  rail: boolean;
  external: boolean;
  inline: boolean;
}

export interface WorkbenchPresentation {
  zen: boolean;
  activity: ActivityPresentation;
  regions: Record<DockArea, RegionPresentation>;
  containers: Record<string, {
    area: ViewArea | "Closed";
    eligible: boolean;
    button: boolean;
  }>;
  saved: {
    readonly activityBarPosition: ActivityBarPosition;
    readonly expanded: Readonly<Record<DockArea, boolean>>;
  };
  panelCloseVisible: boolean;
}

export interface WorkbenchController {
  readonly store: WorkbenchStore;
  readonly ui: UiConfig;
  readonly theme: { themeJson: string | null; colorCustomizations: ColorCustomizations };
  /** Present when the host declared stories. */
  readonly stories?: WorkbenchStories;
  dispatch(id: string, context?: ActionContext, trigger?: ActionTrigger): boolean;
  dispatch(id: string, trigger: ActionTrigger): boolean;
  reveal(viewId: string, focus?: boolean): boolean;
  /** Inputs for responsive layout, before that layout applies its visibility controls. */
  region(area: DockArea): RegionPresentation;
  activity(): ActivityPresentation;
  presentation(): WorkbenchPresentation;
  /** Checkpoints are local to this controller and do not change the host reset defaults. */
  snapshot(): WorkbenchSnapshot;
  restore(snapshot: WorkbenchSnapshot): void;
  key(): string;
}

interface Binding {
  invoke?: ActionHandler;
  status?: ActionAvailability;
}

const settingsShortcut = "Ctrl+,";

const areaCommands = {
  PrimarySideBar: "workbench.action.toggleSidebarVisibility",
  SecondarySideBar: "workbench.action.toggleAuxiliaryBar",
  Panel: "workbench.action.togglePanel",
};

const inactiveZen = Object.freeze({
  activityBarPosition: "Hidden" as const,
  expanded: Object.freeze({ PrimarySideBar: false, SecondarySideBar: false, Panel: false }),
});

function dockArea({ area, id }: LayoutCommand): DockArea {
  if (area === "PrimarySideBar" || area === "SecondarySideBar" || area === "Panel") return area;
  throw new Error("Invalid dock area for action " + id);
}

function bindCommand(store: WorkbenchStore, command: LayoutCommand): Binding {
  const { id, operation, container } = command;
  switch (operation) {
    case "activity": {
      const position = ACTIVITY_BAR_POSITIONS.find((value) => value === command.position);
      if (!position) throw new Error("Invalid activity bar position for action " + id);
      return {
        invoke: () => store.setActivityBarPosition(position),
        status: () => ({
          enabled: !store.zenMode() && !store.dialog()?.open,
          checked: store.activityBarPosition() === position,
        }),
      };
    }
    case "toggle": {
      const area = dockArea(command);
      // The contribution owns the menu entry, palette item and shortcut.
      store.removeAction(areaCommands[area]);
      return { invoke: () => store.toggleArea(area), status: () => store.areaToggleStatus(area) };
    }
    case "dock":
    case "close": {
      if (!container) throw new Error("Missing container for action " + id);
      if (operation === "close") {
        return {
          invoke: () => store.closeContainer(container),
          status: () => ({ enabled: store.canCloseContainer(container) }),
        };
      }
      const area = dockArea(command);
      return {
        invoke: () => store.dockContainer(container, area),
        status: () => ({ enabled: store.canDockContainer(container, area) }),
      };
    }
    case "enterZen":
    case "exitZen": {
      const enter = operation === "enterZen";
      return {
        invoke: () => store.setZenMode(enter),
        status: () => ({ visible: store.zenMode() !== enter, enabled: !store.dialog()?.open }),
      };
    }
    default:
      throw new Error("Unknown layout operation for action " + id + ": " + operation);
  }
}

function applyDefaults(layout: ViewLayout, defaults: LayoutDefaults, actions: ReadonlySet<string>) {
  const sizes = [
    ["PrimarySideBar", defaults.primaryFraction],
    ["SecondarySideBar", defaults.secondaryFraction],
    ["Panel", defaults.panelFraction],
  ] as const;
  for (const [area, fraction] of sizes) {
    if (fraction === undefined) continue;
    if (!Number.isFinite(fraction) || fraction < 0 || fraction > 1) {
      throw new RangeError("Invalid region fraction for " + area);
    }
    layout.setExtent(area, { fraction, maximized: false });
  }
  if (defaults.primaryContainer !== undefined &&
    !layout.selectContainer("PrimarySideBar", defaults.primaryContainer)) {
    throw new Error("Cannot select primary container " + defaults.primaryContainer);
  }
  if (defaults.panelCollapsed !== undefined) {
    if (typeof defaults.panelCollapsed !== "boolean") throw new Error("Invalid panelCollapsed");
    layout.setCollapsed("Panel", defaults.panelCollapsed);
  }
  for (const key of ["activityBarLabels", "hideSingleEditorTab", "compoundEditorHeader", "workspaceSettings"] as const) {
    if (defaults[key] !== undefined && typeof defaults[key] !== "boolean") throw new Error("Invalid " + key);
  }
  const help = defaults.toolHelp;
  if (help !== undefined && (!help || typeof help !== "object" || Array.isArray(help) ||
    Object.values(help).some((text) => typeof text !== "string"))) {
    throw new Error("Invalid toolHelp");
  }
  const reported = defaults.activityActions;
  if (reported !== undefined) {
    if (!reported || typeof reported !== "object" || Array.isArray(reported)) {
      throw new Error("activityActions must be an object");
    }
    for (const [container, action] of Object.entries(reported)) {
      if (typeof action !== "string" || !action) throw new Error("Invalid activityActions entry: " + container);
      if (!layout.containerArea(container)) throw new Error("Unknown activityActions container: " + container);
      if (!actions.has(action)) throw new Error("Unknown activityActions action: " + action);
    }
  }
  if (defaults.stackFractions) layout.setStackFractions(defaults.stackFractions);
}

/** Context keys that describe the layout. The caller decides visibility, which can depend on the window size. */
export function layoutContextKeys(store: WorkbenchStore, visible: Readonly<Record<DockArea, boolean>>) {
  const groups = store.editorLeaves().length;
  const selected = (area: DockArea) => visible[area] ? store.selectedContainer(area) : "";
  const keys: Record<string, unknown> = {
    inZenMode: store.zenMode(),
    sideBarVisible: visible.PrimarySideBar,
    auxiliaryBarVisible: visible.SecondarySideBar,
    panelVisible: visible.Panel,
    panelMaximized: store.panelExtent().maximized,
    panelPosition: store.panelPosition(),
    panelAlignment: store.panelAlignment(),
    activityBarPosition: store.activityBarPosition(),
    sideBarPosition: store.sideBarPosition(),
    activeViewlet: selected("PrimarySideBar"),
    activeAuxiliary: selected("SecondarySideBar"),
    activePanel: selected("Panel"),
    editorGroupCount: groups,
    multipleEditorGroups: groups > 1,
    editorHasDocument: !!store.activeEditorGroup().activeTabId,
  };
  for (const id of store.registeredContainers()) {
    keys[`viewContainer.${id}.location`] = store.containerAvailable(id) ? store.containerArea(id) : "";
  }
  return keys;
}

const ALLOWED_LAYOUT_KEYS = new Set([
  "primaryFraction", "secondaryFraction", "panelFraction", "panelCollapsed",
  "horizontalActivityBar", "primaryContainer", "stackFractions", "layoutControls",
  "themeAction", "quickOpenAction", "windowWidth", "windowHeight",
  "breadcrumbHeight", "fitPadding", "hideSingleEditorTab", "compoundEditorHeader",
  "colorThemeAction", "activityBarLabels", "toolHelp", "activityActions",
  "compactRailAction", "settingsAction", "workspaceSettings", "splitEditorActions",
]);
const ALLOWED_POLICY_KEYS = new Set(["id", "label", "operation", "area", "position", "container"]);

export function createWorkbenchController(
  manifest: WorkbenchManifest,
  { commands, stories: document }: WorkbenchControllerOptions = {},
): WorkbenchController {
  const { config: ui, error, diagnostics } = parseUiConfig(manifest.ui);
  if (!ui) throw new Error(error);
  if (diagnostics.length) throw new Error(diagnostics.join("\n"));
  const { policy = [], layout = {} } = manifest;
  if (!layout || typeof layout !== "object" || Array.isArray(layout)) {
    throw new Error("layout must be an object");
  }
  for (const key of Object.keys(layout)) {
    if (!ALLOWED_LAYOUT_KEYS.has(key)) throw new Error("Unknown layout key: " + key);
  }
  for (const command of policy) {
    if (!command || typeof command !== "object" || Array.isArray(command)) {
      throw new Error("policy entry must be an object");
    }
    for (const key of Object.keys(command)) {
      if (!ALLOWED_POLICY_KEYS.has(key)) throw new Error("Unknown policy key: " + key);
    }
  }
  const horizontal = layout.horizontalActivityBar ?? "ExternalStrip";
  if (horizontal !== "InlineHeader" && horizontal !== "ExternalStrip") {
    throw new Error("Invalid horizontal activity bar mode: " + horizontal);
  }
  const reservedShortcuts = new Set<string>();
  const actions = new Set<string>();
  for (const { id, shortcut } of ui.contributions?.actions ?? []) {
    actions.add(id);
    const key = shortcut && normalizeShortcut(shortcut);
    if (key) reservedShortcuts.add(key);
  }
  const settingsCommand = ui.contributions?.actions?.find(({ id }) => id === layout.settingsAction);
  if (settingsCommand && !settingsCommand.shortcut && !reservedShortcuts.has(normalizeShortcut(settingsShortcut)!)) {
    settingsCommand.shortcut = settingsShortcut;
  }
  const catalog = document === undefined ? undefined : parseActionStories(document);
  const problems = catalog && actionStoryProblems(catalog, actions, "web");
  if (problems?.length) throw new Error(problems.join("\n"));
  const split = layout.splitEditorActions;
  if (split !== undefined && (!split || split.right === split.down || !actions.has(split.right) || !actions.has(split.down))) {
    throw new Error("splitEditorActions requires distinct registered right and down commands");
  }
  const store = createWorkbenchStore({
    initialPrimaryViewport: false,
    splitEditorActions: split,
    activityActions: layout.activityActions,
    ownsDockLayout: true,
    activityBarLabels: layout.activityBarLabels,
    reservedShortcuts,
  });
  const actionBindings = new Map<string, Binding>();
  const activityChoices = new Set<string>();
  for (const command of policy) {
    if (!actions.has(command.id) || actionBindings.has(command.id)) {
      throw new Error("Unknown or repeated layout action " + command.id);
    }
    actionBindings.set(command.id, bindCommand(store, command));
    if (command.operation === "activity") activityChoices.add(command.id);
  }
  if (layout.compactRailAction !== undefined) {
    const id = layout.compactRailAction;
    if (!actions.has(id) || actionBindings.has(id)) throw new Error("Unknown or repeated layout action " + id);
    const side = policy.find((item) => item.operation === "activity" && item.position === "Side");
    const compact = compactRailCommand(store, side?.id);
    actionBindings.set(id, {
      invoke: compact.invoke,
      status: () => ({ checked: compact.checked(), enabled: !store.zenMode() && !store.dialog()?.open }),
    });
  }
  if (layout.settingsAction !== undefined) {
    const id = layout.settingsAction;
    if (!actions.has(id) || actionBindings.has(id)) throw new Error("Unknown or repeated settings action " + id);
    // The mounted panel listens for it. A headless controller only reports the command.
    actionBindings.set(id, { status: () => ({ enabled: !store.dialog()?.open }) });
  }
  if (commands) {
    for (const [id, invoke] of Object.entries(commands)) {
      if (!actions.has(id) || actionBindings.has(id) || typeof invoke !== "function") {
        throw new Error("Invalid or already bound command " + id);
      }
      actionBindings.set(id, { invoke });
    }
  }
  const theme: WorkbenchController["theme"] = { themeJson: null, colorCustomizations: {} };
  const applied = applyUiConfigToRuntime({
    config: ui,
    workbenchStore: store,
    configureLayout(current) {
      applyDefaults(current, layout, actions);
      for (const { id, container } of policy) {
        if (container && !current.containerArea(container)) {
          throw new Error("Unknown container for action " + id + ": " + container);
        }
      }
    },
    actionBindings,
    setServerDefaultVSCodeTheme(json) { theme.themeJson = json; },
    setColorCustomizations(colors) { theme.colorCustomizations = colors; },
  });
  if (diagnostics.length || applied.diagnostics.length) {
    throw new Error([...diagnostics, ...applied.diagnostics].join("\n"));
  }

  function dispatch(id: string, source?: ActionContext | ActionTrigger, trigger?: ActionTrigger) {
    const context = typeof source === "string" ? undefined : source;
    if (typeof source === "string") trigger = source;
    if (!activityChoices.has(id)) return store.invokeAction(id, context, trigger);
    // A checked radio item is still invokable, but does not move the bar.
    const before = store.activityBarPosition();
    return store.invokeAction(id, context, trigger) && before !== store.activityBarPosition();
  }

  function reveal(id: string, focus = false) {
    if (store.dialog()?.open) return false;
    if (store.viewArea(id) === "Editor") {
      for (const group of store.editorLeaves()) {
        const tab = group.tabs.find((tab) => tab.viewId === id);
        if (!tab) continue;
        store.activateEditorTab(group.id, tab.id);
        if (focus) store.focusView(id);
        return true;
      }
      return false;
    }
    if (!store.viewShowing(id) && !store.revealView(id, true)) return false;
    if (focus) store.focusView(id);
    return true;
  }

  const collapsed = {
    PrimarySideBar: store.primarySideBarCollapsed,
    SecondarySideBar: store.secondarySideBarCollapsed,
    Panel: store.panelCollapsed,
  };
  function region(area: DockArea, responsive = false): RegionPresentation {
    const selected = store.selectedContainer(area);
    const expanded = !store.zenMode() && !collapsed[area]();
    return {
      expanded,
      occupied: store.hasViews(area),
      open: responsive ? store.areaOpen(area) : expanded && !!selected,
      selected,
    };
  }

  function activityPlan(primaryOpen: boolean): ActivityPresentation {
    const position = store.zenMode() ? "Hidden" : store.activityBarPosition();
    const destinations = store.activityDestinations();
    const items = store.activityContainerIds().map((id) => ({
      ...destinations.find((item) => item.id === id),
      id,
      title: store.containerTitle(id),
      area: "PrimarySideBar" as const,
      icon: store.activityIcon(id),
    }));
    const strip = items.length > 0 && (position === "Top" || position === "Bottom");
    return {
      position,
      items,
      rail: items.length > 0 && position === "Side",
      external: strip && horizontal === "ExternalStrip",
      inline: strip && horizontal === "InlineHeader" && primaryOpen,
    };
  }

  function presentation(): WorkbenchPresentation {
    const regions = {
      PrimarySideBar: region("PrimarySideBar", true),
      SecondarySideBar: region("SecondarySideBar", true),
      Panel: region("Panel", true),
    };
    const activity = activityPlan(regions.PrimarySideBar.open);
    const containers: WorkbenchPresentation["containers"] = Object.create(null);
    for (const id of store.registeredContainers()) {
      containers[id] = {
        area: store.containerAvailable(id) ? store.containerArea(id)! : "Closed",
        eligible: false,
        button: false,
      };
    }
    for (const { id } of store.activityDestinations()) {
      if (containers[id]) containers[id].eligible = true;
    }
    for (const item of activity.items) containers[item.id].button = !!item.icon;
    return {
      zen: store.zenMode(),
      saved: store.zenSnapshot() ?? inactiveZen,
      activity,
      regions,
      containers,
      panelCloseVisible: regions.Panel.open,
    };
  }

  // Stories are shared with the desktop, so their conditions see its spelling of
  // these values. Command clauses on this host keep the one they were written for.
  function storyContext() {
    return {
      ...layoutContextKeys(store, {
        PrimarySideBar: region("PrimarySideBar", true).open,
        SecondarySideBar: region("SecondarySideBar", true).open,
        Panel: region("Panel", true).open,
      }),
      ...store.contextKeys(),
      panelPosition: store.panelPosition().toLowerCase(),
      panelAlignment: store.panelAlignment().replace("Width", "").toLowerCase(),
      activityBarPosition: store.activityBarPosition().toLowerCase(),
      sideBarPosition: store.sideBarPosition().toLowerCase(),
    };
  }
  let stories: WorkbenchStories | undefined;
  if (catalog) {
    // Effects publish context keys and can dispatch. They must not subscribe to what a story reads.
    const recorder = createActionRecorder(catalog, "web", () => untrack(storyContext));
    stories = { catalog, ...recorder };
    store.observeActions(recorder.perform);
    store.onContextChange(() => untrack(recorder.refresh));
  }

  return {
    store,
    ui,
    theme,
    stories,
    dispatch,
    reveal,
    region,
    activity: () => activityPlan(!!store.selectedContainer("PrimarySideBar")),
    presentation,
    snapshot: store.snapshotLayoutState,
    restore: store.restoreLayoutState,
    key: store.layoutStateKey,
  };
}
