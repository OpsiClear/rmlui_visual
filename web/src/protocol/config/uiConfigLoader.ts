import { batch } from "solid-js";
import type { ColorCustomizations } from "../../theme/colorResolver.ts";
import { VSCODE_BUILTIN_THEMES } from "../../theme/generated/vscodeBuiltinThemes.generated.ts";
import { listEditorGroups } from "../../workbench/editorGroups.ts";
import type {
  ActionContext,
  CollectionSnapshot,
  EditorTabItem,
  PropertyField,
} from "../../workbench/types.ts";
import { ViewLayout } from "../../workbench/viewLayout.ts";
import type { WorkbenchStore } from "../../workbench/workbenchStore.ts";
import {
  parseUiConfig,
  resolveUiConfigContributions,
  type UiConfig,
  type UiThemeConfig,
} from "./uiConfigSchema.ts";

export function buildViewLayoutFromUiConfig(config: UiConfig): {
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
  const diagnostics: string[] = [];
  if (workbench?.layoutSnapshot && !layout.restore(workbench.layoutSnapshot)) {
    diagnostics.push("Could not restore workbench.layoutSnapshot");
  }
  return { layout, diagnostics };
}

const builtinKeys = {
  Dark2026: "dark2026",
  Light2026: "light2026",
  HighContrastDark: "highContrastDark",
  HighContrastLight: "highContrastLight",
} as const;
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
  const base = VSCODE_BUILTIN_THEMES[builtinKey];
  return {
    builtinKey,
    themeJson: JSON.stringify({
      name: base.label,
      type: base.type,
      colors: {
        ...base.colors,
        ...themeConfig.themeJson?.colors,
        ...themeConfig.inlineColors,
      },
    }),
    colorCustomizations: Object.fromEntries(
      Object.entries(themeConfig.colorCustomizations ?? {}).map((
        [id, color],
      ) => [id, color === "default" ? null : color]),
    ),
  };
}

interface ApplyUiConfigOptions {
  config: UiConfig;
  setServerDefaultVSCodeTheme: (json: string | null) => void;
  setColorCustomizations: (customizations: ColorCustomizations) => void;
  workbenchStore: WorkbenchStore;
  onAction?: (id: string, context: ActionContext) => void;
}

const configActions = new WeakMap<WorkbenchStore, string[]>();
const configTabs = new WeakMap<WorkbenchStore, Set<string>>();

export function applyUiConfigToRuntime({
  config,
  setServerDefaultVSCodeTheme,
  setColorCustomizations,
  workbenchStore: store,
  onAction,
}: ApplyUiConfigOptions): { diagnostics: string[] } {
  const { layout, diagnostics } = buildViewLayoutFromUiConfig(config);
  const theme = resolveUiConfigTheme(config.theme ?? {});
  const titleBar = config.workbench?.titleBar;
  const contributions = config.contributions;
  const bindings = Object.entries(config.views ?? {});
  const collections: [string, CollectionSnapshot][] = [];
  const propertyPanels: [string, readonly PropertyField[]][] = [];
  const logs: [string, readonly string[]][] = [];
  const tabs: EditorTabItem[] = [];
  for (const [id, binding] of bindings) {
    switch (binding.kind) {
      case "collection":
        collections.push([
          id,
          binding.collection ??
            { id, label: binding.title ?? id, state: "Empty", rows: [] },
        ]);
        break;
      case "propertyPanel":
        propertyPanels.push([id, binding.fields ?? []]);
        break;
      case "log":
        logs.push([id, binding.lines ?? []]);
        break;
    }
    if (
      binding.kind !== "viewport3d" && layout.hasView(id) &&
      layout.area(id) === "Editor" && layout.open(id)
    ) {
      tabs.push({
        id,
        viewId: id,
        title: layout.viewTitle(id),
        kind: binding.kind,
      });
    }
  }
  const nextTabs = new Set(tabs.map((tab) => tab.id));

  batch(() => {
    store.setViewKinds(Object.fromEntries(bindings.map(([id, binding]) => [id, binding.kind])));
    setServerDefaultVSCodeTheme(theme.themeJson ?? null);
    setColorCustomizations(theme.colorCustomizations);
    store.setTitleBar({
      visible: titleBar?.visible ?? true,
      appIcon: titleBar?.appIcon ?? "",
      title: titleBar?.title ?? config.title ?? "",
      commandCenter: titleBar?.commandCenter ?? true,
      layoutControls: titleBar?.layoutControls ?? true,
      menus: titleBar?.menus ?? [],
    });
    store.setActivityDestinations(
      (contributions?.containers ?? []).flatMap((container) =>
        container.activityIcon
          ? [{
            id: container.id,
            title: layout.containerTitle(container.id),
            area: layout.containerArea(container.id) ?? container.defaultArea,
            icon: container.activityIcon,
          }]
          : []
      ),
    );
    store.setStatusBarItems((contributions?.statusBar ?? []).map((item) => ({
      ...item,
      alignment: item.alignment ?? "left",
    })));
    store.setCollections(Object.fromEntries(collections));
    store.setPropertyPanels(Object.fromEntries(propertyPanels));
    store.setLogs(Object.fromEntries(logs));
    for (const id of configActions.get(store) ?? []) store.removeAction(id);
    const registered: string[] = [];
    for (const action of contributions?.actions ?? []) {
      try {
        store.addAction({
          ...action,
          placements: (action.placements ?? []).map((
            { surface, group = 0, order = 0 },
          ) => ({
            surface,
            group,
            order,
          })),
        }, (context) => onAction?.(action.id, context));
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
          store.closeEditorTab(group.id, tab.id);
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
    store.setPrimaryViewportEnabled(
      !bindings.some(([, binding]) => binding.kind === "viewport2d") ||
        bindings.some(([, binding]) => binding.kind === "viewport3d"),
    );
    store.replaceLayout(layout);
  });

  return { diagnostics };
}

export const DEFAULT_STANDALONE_CONFIG_URL = "./configs/studio_workbench.json";

// Keep offline boot usable without bundling a second copy of the studio fixture.
export const DEFAULT_STANDALONE_CONFIG: UiConfig = {
  schemaVersion: 1,
  title: "Studio Workbench",
  mode: "web",
  theme: { builtin: "Dark2026" },
  contributions: {
    views: [
      { id: "scene.tree", title: "Scene", defaultArea: "PrimarySideBar" },
      {
        id: "inspector.properties",
        title: "Properties",
        defaultArea: "SecondarySideBar",
      },
      { id: "output.log", title: "Output", defaultArea: "Panel" },
    ],
  },
  views: {
    "scene.tree": { kind: "collection" },
    "inspector.properties": { kind: "propertyPanel" },
    "output.log": {
      kind: "log",
      lines: ["Studio started with the offline configuration."],
    },
  },
};

export interface StandaloneBootConfig {
  standalone: boolean;
  configUrl?: string;
  inlineConfig?: UiConfig;
  diagnostics: string[];
}

export function detectStandaloneBootConfig(options: {
  search: string;
  embeddedJsonText?: string | null;
  globalConfig?: unknown;
}): StandaloneBootConfig {
  const query = new URLSearchParams(options.search);
  const diagnostics: string[] = [];
  const forced = query.get("standalone") === "1";
  if (query.has("websocket") && !forced) {
    return { standalone: false, diagnostics };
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
    inlineConfig,
    configUrl: configUrl ??
      (explicitStandalone ? DEFAULT_STANDALONE_CONFIG_URL : undefined),
    diagnostics,
  };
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
      configUrl =
        new URL(boot.configUrl ?? DEFAULT_STANDALONE_CONFIG_URL, baseUrl).href;
      const response = await fetch(configUrl, { signal });
      if (!response.ok) throw new Error("HTTP " + response.status);
      configUrl = response.url || configUrl;
      const parsed = parseUiConfig(await response.json());
      diagnostics.push(...parsed.diagnostics);
      if (!parsed.config) throw new Error(parsed.error);
      config = parsed.config;
    } catch (error) {
      diagnostics.push("Could not load UI config: " + String(error));
      return { config: DEFAULT_STANDALONE_CONFIG, diagnostics };
    }
  }
  if (config.theme?.path) {
    try {
      const response = await fetch(new URL(config.theme.path, configUrl), {
        signal,
      });
      if (!response.ok) throw new Error("HTTP " + response.status);
      const parsed = parseUiConfig({
        schemaVersion: 1,
        theme: { themeJson: await response.json() },
      });
      diagnostics.push(...parsed.diagnostics);
      if (!parsed.config) throw new Error(parsed.error);
      config = {
        ...config,
        theme: {
          ...config.theme,
          themeJson: {
            colors: {
              ...parsed.config.theme?.themeJson?.colors,
              ...config.theme.themeJson?.colors,
            },
          },
        },
      };
    } catch (error) {
      diagnostics.push("Could not load UI theme: " + String(error));
    }
  }
  return { config, diagnostics };
}
