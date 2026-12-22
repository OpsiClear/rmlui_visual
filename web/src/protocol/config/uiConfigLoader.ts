import { batch } from "solid-js";
import { stripIcons } from "../../icons/iconNames.ts";
import type { ColorCustomizations } from "../../theme/colorResolver.ts";
import { VSCODE_BUILTIN_THEMES } from "../../theme/generated/vscodeBuiltinThemes.generated.ts";
import { fetchVSCodeThemeWithIncludes } from "../../theme/VSCodeTheme.ts";
import { listEditorGroups, type PrimaryViewportView } from "../../workbench/editorGroups.ts";
import type {
  ActionContext,
  CollectionSnapshot,
  EditorTabItem,
  PropertyField,
} from "../../workbench/types.ts";
import { ViewLayout } from "../../workbench/viewLayout.ts";
import type { ActionAvailability, ActionHandler } from "../../workbench/workbenchActions.ts";
import type { WorkbenchStore } from "../../workbench/workbenchStore.ts";
import type { DocumentStore } from "../documentStore.ts";
import {
  parseUiConfig,
  resolveUiConfigContributions,
  type UiBuiltinThemeId,
  type UiConfig,
  type UiThemeConfig,
  uiThemeColorReader,
} from "./uiConfigSchema.ts";

export function buildViewLayoutFromUiConfig(
  config: UiConfig,
  configureLayout?: (layout: ViewLayout) => void,
): {
  layout: ViewLayout;
  diagnostics: string[];
} {
  const { views, containers } = resolveUiConfigContributions(config);
  const layout = new ViewLayout(views, containers);
  const workbench = config.workbench;
  layout.setActivityBarPosition(workbench?.activityBarPosition ?? "Side");
  layout.setSideBarPosition(workbench?.sideBarPosition ?? "Left");
  layout.setPanelPosition(workbench?.panelPosition ?? "Bottom");
  layout.setPanelAlignment(workbench?.panelAlignment ?? "FullWidth");
  configureLayout?.(layout);
  const diagnostics: string[] = [];
  if (workbench?.layoutSnapshot && !layout.restore(workbench.layoutSnapshot)) {
    diagnostics.push("Could not restore workbench.layoutSnapshot");
  }
  return { layout, diagnostics };
}

const builtinKeys = Object.fromEntries(
  Object.entries(VSCODE_BUILTIN_THEMES).map(([key, data]) => [data.builtin, key]),
) as Record<UiBuiltinThemeId, keyof typeof VSCODE_BUILTIN_THEMES>;
const builtinByType = {
  dark: "dark2026",
  light: "light2026",
  hc: "highContrastDark",
  hcLight: "highContrastLight",
} as const;

export function resolveUiConfigTheme(themeConfig: UiThemeConfig): {
  builtinKey?: keyof typeof VSCODE_BUILTIN_THEMES;
  themeJson?: string;
  colorCustomizations: ColorCustomizations;
} {
  const builtinKey = themeConfig.builtin
    ? builtinKeys[themeConfig.builtin]
    : builtinByType[themeConfig.type ?? "dark"];
  const builtin = VSCODE_BUILTIN_THEMES[builtinKey];
  const file = themeConfig.loadedTheme;
  const colors = file?.colors ?? builtin.colors;
  // A successfully loaded VS Code file replaces the built-in, not the registry
  // defaults. Inline config and user customizations apply to either source.
  return {
    builtinKey: file ? undefined : builtinKey,
    themeJson: JSON.stringify({
      name: file?.name ?? builtin.label,
      preset: file ? undefined : builtin.preset,
      type: file ? themeConfig.type ?? file.type : builtin.type,
      colors: themeConfig.themeJson?.colors || themeConfig.inlineColors
        ? { ...colors, ...themeConfig.themeJson?.colors, ...themeConfig.inlineColors }
        : colors,
    }),
    colorCustomizations: Object.fromEntries(
      Object.entries(themeConfig.colorCustomizations ?? {}).map((
        [id, color],
      ) => [id, color === "default" ? null : color]),
    ),
  };
}

interface ApplyUiConfigOptions {
  config: UiConfig | null;
  documentStore?: DocumentStore;
  setServerDefaultVSCodeTheme: (json: string | null) => void;
  setColorCustomizations: (customizations: ColorCustomizations) => void;
  workbenchStore: WorkbenchStore;
  configureLayout?: (layout: ViewLayout) => void;
  /** Without `invoke`, the action reaches the store's `onActionInvoke` listeners only. */
  actionBindings?: ReadonlyMap<string, { invoke?: ActionHandler; status?: ActionAvailability }>;
  onAction?: (id: string, context: ActionContext) => void;
}

const configActions = new WeakMap<WorkbenchStore, string[]>();
const configTabs = new WeakMap<WorkbenchStore, Set<string>>();

export function syncPrimaryViewport(
  store: WorkbenchStore,
  documentStore?: DocumentStore,
  view?: PrimaryViewportView | null,
) {
  // A host editor session owns its entire tab set, including an empty one.
  if (store.parkedEditorLeaves().length) return;
  const kinds = store.viewKinds();
  let enabled: boolean | undefined;
  for (const id in kinds) {
    if (kinds[id] === "viewport3d") {
      enabled = true;
      break;
    }
    if (kinds[id] === "viewport2d") enabled = false;
  }
  // Older scene producers send documents without declaring any viewport.
  enabled ??= documentStore?.hasScene() ?? false;
  // Documents only change availability. A new config replaces the title and view context, even with null.
  if (view !== undefined || enabled !== store.primaryViewportEnabled()) {
    store.setPrimaryViewportEnabled(enabled, view);
  }
}

export function applyUiConfigToRuntime({
  config,
  documentStore,
  setServerDefaultVSCodeTheme,
  setColorCustomizations,
  workbenchStore: store,
  configureLayout,
  actionBindings,
  onAction,
}: ApplyUiConfigOptions): { diagnostics: string[] } {
  const { layout, diagnostics } = config
    ? buildViewLayoutFromUiConfig(config, configureLayout)
    : { layout: new ViewLayout(), diagnostics: [] as string[] };
  const workbench = config?.workbench;
  const titleBar = workbench?.titleBar;
  const contributions = config?.contributions;
  const bindings = Object.entries(config?.views ?? {});
  const toolbarTools: Record<string, readonly string[]> = Object.create(null);
  const collections: [string, CollectionSnapshot][] = [];
  const propertyPanels: [string, readonly PropertyField[]][] = [];
  const logs: [string, readonly string[]][] = [];
  const tabs: EditorTabItem[] = [];
  let primary: PrimaryViewportView | null = null;
  for (const [id, binding] of bindings) {
    if (binding.toolbarTools !== undefined) toolbarTools[id] = binding.toolbarTools;
    switch (binding.kind) {
      case "collection":
        collections.push([
          id,
          binding.collection ??
            { id, label: binding.title ?? id, state: "Empty", rows: [] },
        ]);
        break;
      case "table":
      case "jobs":
        if (binding.collection) collections.push([id, binding.collection]);
        break;
      case "propertyPanel":
        propertyPanels.push([id, binding.fields ?? []]);
        break;
      case "log":
        logs.push([id, binding.lines ?? []]);
        break;
    }
    if (!layout.hasView(id) || layout.area(id) !== "Editor" || !layout.open(id)) continue;
    const contribution = contributions?.views?.find((view) => view.id === id);
    const closable = !contribution?.fixedContainer;
    if (binding.kind === "viewport3d") {
      // An unnamed fixed canvas keeps the legacy tab-free layout.
      if (!primary && (closable || contribution?.title || binding.title)) {
        primary = { viewId: id, title: layout.viewTitle(id), closable };
      }
      continue;
    }
    tabs.push({ id, viewId: id, title: layout.viewTitle(id), kind: binding.kind, closable });
  }
  const nextTabs = new Set(tabs.map((tab) => tab.id));
  const viewBindings = Object.fromEntries(
    bindings.flatMap(([id, binding]) => {
      const target = binding.tableBinding ?? binding.jobsBinding ??
        binding.viewport2dBinding;
      return target ? [[id, target]] : [];
    }),
  );

  batch(() => {
    // Picker entries are snapshots; their IDs can be reused by the next config.
    store.dismissQuickPick();
    store.setViewKinds(Object.fromEntries(bindings.map(([id, binding]) => [id, binding.kind])));
    store.setViewBindings(viewBindings);
    store.setToolbarTools(toolbarTools);
    if (config) {
      const theme = resolveUiConfigTheme(config.theme ?? {});
      setServerDefaultVSCodeTheme(theme.themeJson ?? null);
      setColorCustomizations(theme.colorCustomizations);
    }
    store.setTitleBarHeightDp(workbench?.titleBarHeightDp ?? 0);
    store.setStatusBarHeightDp(workbench?.statusBarHeightDp ?? 0);
    store.setMenuControls(workbench?.menuControls ?? false);
    store.setInsetSidebars(workbench?.insetSidebars ?? false);
    store.setQuickOpenCollection(workbench?.quickOpenCollection ?? "");
    store.setEditorToolbar(workbench?.editorToolbar ?? false);
    store.setProductTitle(config?.title ?? "");
    store.setTitleBar({
      visible: titleBar?.visible ?? true,
      appIcon: titleBar?.appIcon ?? "",
      title: titleBar?.title ?? config?.title ?? "",
      commandCenter: titleBar?.commandCenter ?? true,
      layoutControls: titleBar?.layoutControls ?? true,
      menus: titleBar?.menus ?? [],
    });
    store.setActivityDestinations(
      (contributions?.containers ?? []).flatMap((container) =>
        container.activityIcon !== undefined
          ? [{
            id: container.id,
            title: layout.containerTitle(container.id),
            area: layout.containerArea(container.id) ?? container.defaultArea,
            icon: container.activityIcon,
            activityGroup: container.activityGroup ?? "",
          }]
          : []
      ),
    );
    store.setStatusBarItems((contributions?.statusBar ?? []).map((item) => ({
      ...item,
      alignment: item.alignment ?? "left",
    })));
    store.preferences.setCatalog({
      title: stripIcons(config?.title ?? "").trim(),
      // A connected host applies its own settings. This page has no way to send it a change.
      settings: documentStore ? [] : contributions?.settings ?? [],
      framework: workbench?.settings,
    });
    store.setCollections(Object.fromEntries(collections));
    store.setPropertyPanels(Object.fromEntries(propertyPanels));
    store.setLogs(Object.fromEntries(logs));
    for (const id of configActions.get(store) ?? []) store.removeAction(id);
    const registered: string[] = [];
    for (const action of contributions?.actions ?? []) {
      try {
        const binding = actionBindings?.get(action.id);
        store.addAction({
          ...action,
          placements: (action.placements ?? []).map((
            { surface, group = 0, order = 0 },
          ) => ({
            surface,
            group,
            order,
          })),
        }, binding?.invoke ?? (onAction && ((context) => onAction(action.id, context))), binding?.status);
        registered.push(action.id);
      } catch (error) {
        diagnostics.push(String(error));
      }
    }
    configActions.set(store, registered);

    const previousTabs = configTabs.get(store);
    const groups = listEditorGroups(store.editorGroups());
    for (const group of groups) {
      for (const tab of group.tabs) {
        if (previousTabs?.has(tab.id) && !nextTabs.has(tab.id)) {
          store.closeEditorTab(group.id, tab.id, "unregister");
        }
      }
    }
    const registeredTabs = new Set<string>();
    for (const tab of tabs) {
      const group = groups.find((group) =>
        group.tabs.some((item) => item.id === tab.id)
      );
      if (!group) store.openEditorTab(tab);
      else if (previousTabs?.has(tab.id)) store.updateEditorTab(group.id, tab);
      else {
        diagnostics.push(
          "Config editor tab conflicts with an existing tab: " + tab.id,
        );
        continue;
      }
      registeredTabs.add(tab.id);
    }
    configTabs.set(store, registeredTabs);
    syncPrimaryViewport(store, config ? documentStore : undefined, primary);
    store.replaceLayout(layout);
  });

  return { diagnostics };
}

export interface StandaloneDefaults {
  configUrl: string;
  offline: UiConfig;
}

export interface StandaloneBootConfig {
  standalone: boolean;
  defaults: StandaloneDefaults;
  configUrl?: string;
  inlineConfig?: UiConfig;
  diagnostics: string[];
}

export function detectStandaloneBootConfig(options: {
  defaults: StandaloneDefaults;
  search: string;
  embeddedJsonText?: string | null;
  globalConfig?: unknown;
}): StandaloneBootConfig {
  const { defaults } = options;
  const query = new URLSearchParams(options.search);
  const diagnostics: string[] = [];
  const forced = query.get("standalone") === "1";
  if (query.has("websocket") && !forced) {
    return { standalone: false, defaults, diagnostics };
  }

  const configUrl = query.get("config") || undefined;
  let inlineConfig: UiConfig | undefined;
  if (options.embeddedJsonText != null) {
    try {
      const result = parseUiConfig(JSON.parse(options.embeddedJsonText));
      inlineConfig = result.config;
      diagnostics.push(...result.diagnostics);
      if (result.error) diagnostics.push(result.error);
    } catch {
      diagnostics.push("Invalid JSON in the rmlui-ui-config script");
    }
  }
  if (!inlineConfig && options.globalConfig !== undefined) {
    const result = parseUiConfig(options.globalConfig);
    inlineConfig = result.config;
    diagnostics.push(...result.diagnostics);
    if (result.error) diagnostics.push(result.error);
  }

  const explicitStandalone = forced || query.get("mode") === "standalone";
  const standalone = explicitStandalone || configUrl !== undefined ||
    inlineConfig !== undefined;
  return {
    standalone,
    defaults,
    inlineConfig,
    configUrl: configUrl ?? (explicitStandalone ? defaults.configUrl : undefined),
    diagnostics,
  };
}

/** Resolve relative to the config that supplied the path, not the page URL. */
export async function loadUiConfigThemeFile(
  path: string,
  baseUrl: string,
  signal: AbortSignal,
  diagnostics: string[],
) {
  try {
    const file = await fetchVSCodeThemeWithIncludes(new URL(path, baseUrl).href, signal);
    file.colors = uiThemeColorReader(diagnostics)(file.colors, "UI config.theme.path.colors");
    return file;
  } catch (error) {
    if (!signal.aborted) diagnostics.push("Could not load UI theme: " + String(error));
  }
}

/** Resolve browser-hosted config and optional external theme before the shell mounts. */
export async function loadStandaloneUiConfig(
  boot: StandaloneBootConfig,
  baseUrl: string,
  signal: AbortSignal,
): Promise<{ config: UiConfig; diagnostics: string[] }> {
  const diagnostics = [...boot.diagnostics];
  let config = boot.inlineConfig;
  let configUrl = baseUrl;
  if (!config) {
    try {
      configUrl = new URL(boot.configUrl ?? boot.defaults.configUrl, baseUrl).href;
      const response = await fetch(configUrl, { signal });
      if (!response.ok) throw new Error("HTTP " + response.status);
      configUrl = response.url || configUrl;
      const parsed = parseUiConfig(await response.json());
      diagnostics.push(...parsed.diagnostics);
      if (!parsed.config) throw new Error(parsed.error);
      config = parsed.config;
    } catch (error) {
      diagnostics.push("Could not load UI config: " + String(error));
      return { config: boot.defaults.offline, diagnostics };
    }
  }
  if (config.theme?.path) {
    const loadedTheme = await loadUiConfigThemeFile(config.theme.path, configUrl, signal, diagnostics);
    if (loadedTheme) config = { ...config, theme: { ...config.theme, loadedTheme } };
  }
  return { config, diagnostics };
}
