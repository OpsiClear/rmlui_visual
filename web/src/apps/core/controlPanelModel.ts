import type {
  GuiActivityBarItemMessage,
  GuiButtonGroupMessage,
  GuiButtonMessage,
  GuiCheckboxMessage,
  GuiCloseModalMessage,
  GuiDateMessage,
  GuiDropdownMessage,
  GuiFileBrowserMessage,
  GuiFolderMessage,
  GuiHtmlMessage,
  GuiImageMessage,
  GuiLabelMessage,
  GuiListMessage,
  GuiLogMessage,
  GuiMarkdownMessage,
  GuiMenuMessage,
  GuiModalMessage,
  GuiMultiSliderMessage,
  GuiNumberMessage,
  GuiPlotlyMessage,
  GuiProgressBarMessage,
  GuiRadioMessage,
  GuiRemoveMessage,
  GuiRgbaMessage,
  GuiRgbMessage,
  GuiSeparatorMessage,
  GuiSliderMessage,
  GuiStatusMessage,
  GuiTabGroupMessage,
  GuiTableMessage,
  GuiTextMessage,
  GuiToggleButtonMessage,
  GuiToolbarContainerMessage,
  GuiToolbarDropdownMessage,
  GuiToolbarIconButtonMessage,
  GuiToolbarSeparatorMessage,
  GuiTreeMessage,
  GuiUpdateMessage,
  GuiUploadButtonMessage,
  GuiUplotMessage,
  GuiVector2Message,
  GuiVector3Message,
  SetGuiPanelLabelMessage,
  ThemeConfigurationMessage,
} from "../../WebsocketMessages.ts";

/**
 * Union type of GUI component messages rendered by the control panel.
 *
 * Toolbar buttons are intentionally excluded. They are routed to toolbarStore.
 */
export type GuiComponentMessage =
  | GuiFolderMessage
  | GuiMarkdownMessage
  | GuiHtmlMessage
  | GuiProgressBarMessage
  | GuiPlotlyMessage
  | GuiUplotMessage
  | GuiImageMessage
  | GuiTabGroupMessage
  | GuiButtonMessage
  | GuiUploadButtonMessage
  | GuiSliderMessage
  | GuiMultiSliderMessage
  | GuiNumberMessage
  | GuiRgbMessage
  | GuiRgbaMessage
  | GuiCheckboxMessage
  | GuiToggleButtonMessage
  | GuiListMessage
  | GuiTableMessage
  | GuiVector2Message
  | GuiVector3Message
  | GuiTextMessage
  | GuiDropdownMessage
  | GuiButtonGroupMessage
  | GuiMenuMessage
  | GuiActivityBarItemMessage
  | GuiRadioMessage
  | GuiDateMessage
  | GuiTreeMessage
  | GuiFileBrowserMessage
  | GuiLabelMessage
  | GuiLogMessage
  | GuiSeparatorMessage
  | GuiStatusMessage
  | GuiToolbarContainerMessage
  | GuiToolbarIconButtonMessage
  | GuiToolbarSeparatorMessage
  | GuiToolbarDropdownMessage;

type GuiComponentMessageWithValue = Extract<
  GuiComponentMessage,
  { value: unknown }
>;

function hasGuiComponentValue(
  config: GuiComponentMessage,
): config is GuiComponentMessageWithValue {
  return "value" in config;
}

function setObjectPropertyIfPresent(
  target: object,
  key: string,
  value: unknown,
): boolean {
  if (!(key in target)) {
    return false;
  }

  (target as Record<string, unknown>)[key] = value;
  return true;
}

/**
 * Client-owned control-panel UI state.
 *
 * These fields represent purely local panel preferences and selection state.
 * They are not authored by the backend and should not live in server state.
 */
export interface ControlPanelClientState {
  leftPanelActiveContainerUuid: string | null;
  leftPanelAutoHide: boolean;
  leftPanelVisible: boolean;
}

/**
 * Backend-authored chrome and layout configuration for the control panel shell.
 *
 * This is intentionally separate from local appearance preferences such as the
 * active VS Code theme JSON, which are owned by the frontend.
 */
export interface ControlPanelChromeConfig {
  titlebarContent: ThemeConfigurationMessage["titlebar_content"];
  showShareButton: boolean;
  leftPanelVisible: boolean;
  leftPanelWidth: ThemeConfigurationMessage["left_panel_width"];
  rightPanelVisible: boolean;
  rightPanelLayout: ThemeConfigurationMessage["right_panel_layout"];
  rightPanelWidth: ThemeConfigurationMessage["right_panel_width"];
  topPanelVisible: boolean;
  pageTitle: string;
  showHoverInfo: boolean;
}

/**
 * Server-provided appearance defaults.
 *
 * These seed the frontend theme provider, but the frontend owns persisted local
 * overrides after initial delivery.
 */
export interface ControlPanelAppearanceDefaults {
  vscodeThemeJson: string | null;
}

/**
 * Canonical frontend control-panel server state used by the app framework and
 * any deprecated compatibility shims.
 */
export interface ControlPanelServerState {
  guiConfigFromUuid: Record<string, GuiComponentMessage | undefined>;
  guiOrderFromUuid: Record<string, number>;
  guiUuidSetFromContainerUuid: Record<string, Record<string, true> | undefined>;
  containerVersion: Record<string, number>;
  modals: GuiModalMessage[];
  chrome: ControlPanelChromeConfig;
  appearanceDefaults: ControlPanelAppearanceDefaults;
  label: string;
}

export interface ControlPanelMutationLogger {
  missingComponent?: (uuid: string) => void;
  unknownProperty?: (uuid: string, key: string) => void;
}

export const DEFAULT_CONTROL_PANEL_CONTAINER_UUIDS = [
  "root",
  "left_panel",
  "context_menu",
  "top_panel_left",
  "top_panel_right",
  "status_bar",
  "activity_bar",
] as const;

function createDefaultContainerMap(): ControlPanelServerState[
  "guiUuidSetFromContainerUuid"
] {
  const containers: Record<string, Record<string, true>> = {};
  for (const containerUuid of DEFAULT_CONTROL_PANEL_CONTAINER_UUIDS) {
    containers[containerUuid] = {};
  }
  return containers;
}

function createDefaultContainerVersions(): ControlPanelServerState[
  "containerVersion"
] {
  const versions: Record<string, number> = {};
  for (const containerUuid of DEFAULT_CONTROL_PANEL_CONTAINER_UUIDS) {
    versions[containerUuid] = 0;
  }
  return versions;
}

export function createInitialControlPanelClientState(): ControlPanelClientState {
  return {
    leftPanelActiveContainerUuid: null,
    leftPanelAutoHide: false,
    leftPanelVisible: true,
  };
}

export function createDefaultControlPanelChromeConfig(): ControlPanelChromeConfig {
  return {
    titlebarContent: null,
    showShareButton: true,
    leftPanelVisible: true,
    leftPanelWidth: "large",
    rightPanelVisible: true,
    rightPanelLayout: "collapsible",
    rightPanelWidth: "large",
    topPanelVisible: false,
    pageTitle: "Viewer",
    showHoverInfo: true,
  };
}

export function createDefaultControlPanelAppearanceDefaults(): ControlPanelAppearanceDefaults {
  return {
    vscodeThemeJson: null,
  };
}

export function controlPanelChromeConfigFromThemeConfiguration(
  theme: ThemeConfigurationMessage,
): ControlPanelChromeConfig {
  return {
    titlebarContent: theme.titlebar_content,
    showShareButton: theme.show_share_button,
    leftPanelVisible: theme.left_panel_visible,
    leftPanelWidth: theme.left_panel_width,
    rightPanelVisible: theme.right_panel_visible,
    rightPanelLayout: theme.right_panel_layout,
    rightPanelWidth: theme.right_panel_width,
    topPanelVisible: theme.top_panel_visible,
    pageTitle: theme.page_title,
    showHoverInfo: theme.show_hover_info,
  };
}

export function controlPanelAppearanceDefaultsFromThemeConfiguration(
  theme: ThemeConfigurationMessage,
): ControlPanelAppearanceDefaults {
  return {
    vscodeThemeJson: theme.vscode_theme,
  };
}

export function createDefaultThemeConfiguration(): ThemeConfigurationMessage {
  const chrome = createDefaultControlPanelChromeConfig();
  const appearanceDefaults = createDefaultControlPanelAppearanceDefaults();
  return {
    type: "ThemeConfigurationMessage",
    titlebar_content: chrome.titlebarContent,
    show_share_button: chrome.showShareButton,
    left_panel_visible: chrome.leftPanelVisible,
    left_panel_width: chrome.leftPanelWidth,
    right_panel_visible: chrome.rightPanelVisible,
    right_panel_layout: chrome.rightPanelLayout,
    right_panel_width: chrome.rightPanelWidth,
    top_panel_visible: chrome.topPanelVisible,
    vscode_theme: appearanceDefaults.vscodeThemeJson,
    page_title: chrome.pageTitle,
    show_hover_info: chrome.showHoverInfo,
  };
}

export function createInitialControlPanelServerState(): ControlPanelServerState {
  return {
    guiConfigFromUuid: {},
    guiOrderFromUuid: {},
    guiUuidSetFromContainerUuid: createDefaultContainerMap(),
    containerVersion: createDefaultContainerVersions(),
    modals: [],
    chrome: createDefaultControlPanelChromeConfig(),
    appearanceDefaults: createDefaultControlPanelAppearanceDefaults(),
    label: "",
  };
}

/**
 * @deprecated Use createInitialControlPanelServerState() for explicit ownership.
 */
export function createInitialControlPanelState(): ControlPanelServerState {
  return createInitialControlPanelServerState();
}

export function ensureGuiContainer(
  state: ControlPanelServerState,
  containerUuid: string,
): void {
  if (state.guiUuidSetFromContainerUuid[containerUuid] === undefined) {
    state.guiUuidSetFromContainerUuid[containerUuid] = {};
  }
  if (state.containerVersion[containerUuid] === undefined) {
    state.containerVersion[containerUuid] = 0;
  }
}

export function addGuiComponent(
  state: ControlPanelServerState,
  msg: GuiComponentMessage,
): void {
  const containerUuid = msg.container_uuid;
  ensureGuiContainer(state, containerUuid);

  state.guiConfigFromUuid[msg.uuid] = msg;
  state.guiOrderFromUuid[msg.uuid] = msg.props.order;
  state.guiUuidSetFromContainerUuid[containerUuid]![msg.uuid] = true;
  state.containerVersion[containerUuid] =
    (state.containerVersion[containerUuid] ?? 0) + 1;
}

export function batchAddGuiComponents(
  state: ControlPanelServerState,
  configs: readonly GuiComponentMessage[],
): void {
  if (configs.length === 0) return;

  const affectedContainers = new Set<string>();
  for (const config of configs) {
    const containerUuid = config.container_uuid;
    ensureGuiContainer(state, containerUuid);

    state.guiConfigFromUuid[config.uuid] = config;
    state.guiOrderFromUuid[config.uuid] = config.props.order;
    state.guiUuidSetFromContainerUuid[containerUuid]![config.uuid] = true;
    affectedContainers.add(containerUuid);
  }

  for (const containerUuid of affectedContainers) {
    state.containerVersion[containerUuid] =
      (state.containerVersion[containerUuid] ?? 0) + 1;
  }
}

export function updateGuiComponentProps(
  state: ControlPanelServerState,
  uuid: string,
  updates: Record<string, unknown>,
  logger?: ControlPanelMutationLogger,
): boolean {
  const config = state.guiConfigFromUuid[uuid];
  if (config === undefined) {
    logger?.missingComponent?.(uuid);
    return false;
  }

  for (const [key, value] of Object.entries(updates)) {
    if (key === "value") {
      if (hasGuiComponentValue(config)) {
        config.value = value as GuiComponentMessageWithValue["value"];
        continue;
      }

      logger?.unknownProperty?.(uuid, key);
      continue;
    }

    if (setObjectPropertyIfPresent(config.props, key, value)) {
      continue;
    }

    logger?.unknownProperty?.(uuid, key);
  }

  return true;
}

export function removeGuiComponent(
  state: ControlPanelServerState,
  uuid: string,
): boolean {
  const config = state.guiConfigFromUuid[uuid];
  if (config === undefined) {
    return false;
  }

  const containerUuid = config.container_uuid;
  const containerSet = state.guiUuidSetFromContainerUuid[containerUuid];
  if (containerSet !== undefined) {
    delete containerSet[uuid];
    if (Object.keys(containerSet).length === 0) {
      delete state.guiUuidSetFromContainerUuid[containerUuid];
    }
  }

  delete state.guiOrderFromUuid[uuid];
  delete state.guiConfigFromUuid[uuid];
  state.containerVersion[containerUuid] =
    (state.containerVersion[containerUuid] ?? 0) + 1;

  return true;
}

export function resetControlPanelState(
  state: ControlPanelServerState,
): void {
  const nextState = createInitialControlPanelServerState();
  for (const containerUuid of DEFAULT_CONTROL_PANEL_CONTAINER_UUIDS) {
    nextState.containerVersion[containerUuid] =
      (state.containerVersion[containerUuid] ?? 0) + 1;
  }

  state.guiConfigFromUuid = nextState.guiConfigFromUuid;
  state.guiOrderFromUuid = nextState.guiOrderFromUuid;
  state.guiUuidSetFromContainerUuid = nextState.guiUuidSetFromContainerUuid;
  state.containerVersion = nextState.containerVersion;
  state.modals = nextState.modals;
}

export type {
  GuiCloseModalMessage,
  GuiModalMessage,
  GuiRemoveMessage,
  GuiUpdateMessage,
  SetGuiPanelLabelMessage,
  ThemeConfigurationMessage,
};
