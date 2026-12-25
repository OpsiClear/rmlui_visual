import {
  ACTIVITY_BAR_POSITIONS,
  COLLECTION_STATES,
  COLLECTION_THUMBNAIL_LIMIT,
  COLLECTION_THUMBNAIL_MAX_EXTENT,
  PANEL_ALIGNMENTS,
  PANEL_POSITIONS,
  PROPERTY_IMAGE_LIMIT,
  PROPERTY_IMAGE_MAX_HEIGHT,
  PROPERTY_IMAGE_MAX_WIDTH,
  PROPERTY_KEY_STATES,
  PROPERTY_KINDS,
  SIDE_BAR_POSITIONS,
  STATUS_BAR_ALIGNMENTS,
  STATUS_BAR_MIN_HEIGHT_DP,
  TITLE_BAR_MIN_HEIGHT_DP,
  TOOLBAR_ROLES,
  UI_BUILTIN_THEMES,
  UI_CONFIG_SCHEMA_VERSION,
  UI_DEPLOYMENT_MODES,
  UI_THEME_TYPES,
  UI_VIEW_KINDS,
  VIEW_AREAS,
  WORKBENCH_BAR_MAX_HEIGHT_DP,
} from "../generated/contracts.ts";
import { record as isRecord } from "../record.ts";
import type {
  ActionDefinition,
  ActionPlacement,
  ActivityBarPosition,
  CollectionSnapshot,
  CollectionThumbnail,
  ContainerContribution,
  PanelAlignment,
  PanelPosition,
  PropertyField,
  SideBarPosition,
  StatusBarItem,
  TitleBarConfig,
  ToolbarPresentation,
  ViewContribution,
} from "../../workbench/types.ts";
import { isValidIconName } from "../../icons/iconNames.ts";
import type { VSCodeTheme } from "../../theme/types.ts";
import { frameworkSettings } from "../../workbench/generated/settingsContract.ts";
import { fitsSetting, type SettingDefinition } from "../../workbench/workbenchPreferencesData.ts";

export type UiDeploymentMode = "native" | "web" | "headless" | "hybrid";
export type UiBuiltinThemeId = typeof UI_BUILTIN_THEMES[number];
export interface UiThemeConfig {
  builtin?: UiBuiltinThemeId;
  path?: string;
  type?: VSCodeTheme["type"];
  /** Resolved at browser load time. Not part of the serialized UI contract. */
  loadedTheme?: VSCodeTheme;
  themeJson?: { colors?: Record<string, string> };
  inlineColors?: Record<string, string>;
  colorCustomizations?: Record<string, string | null>;
}
export type UiTitleBarConfig = Partial<TitleBarConfig>;
export interface UiWorkbenchConfig {
  titleBar?: UiTitleBarConfig;
  titleBarHeightDp?: number;
  statusBarHeightDp?: number;
  activityBarPosition?: ActivityBarPosition;
  sideBarPosition?: SideBarPosition;
  panelPosition?: PanelPosition;
  panelAlignment?: PanelAlignment;
  layoutSnapshot?: string;
  menuControls?: boolean;
  insetSidebars?: boolean;
  quickOpenCollection?: string;
  editorToolbar?: boolean;
  /** IDs of the optional framework settings to offer. All of them when omitted. */
  settings?: string[];
}
export interface UiContainerConfig
  extends Omit<ContainerContribution, "views"> {
  views?: string[];
  activityIcon?: string;
  activityGroup?: string;
}
export interface UiViewConfig extends ViewContribution {
  container?: string;
}
export type UiStatusBarItemConfig =
  & Omit<StatusBarItem, "alignment">
  & Partial<Pick<StatusBarItem, "alignment">>;
export type UiActionConfig = Omit<ActionDefinition, "placements"> & {
  placements?: (Pick<ActionPlacement, "surface"> & Partial<ActionPlacement>)[];
};
export type UiViewKind = typeof UI_VIEW_KINDS[number];
export type UiViewBinding =
  & {
    title?: string;
    tableBinding?: string;
    jobsBinding?: string;
    viewport2dBinding?: string;
    toolbarTools?: string[];
  }
  & (
    | { kind: "collection" | "table" | "jobs"; collection?: CollectionSnapshot }
    | { kind: "propertyPanel"; fields?: PropertyField[] }
    | { kind: "log"; lines?: string[] }
    | { kind: Exclude<UiViewKind, "collection" | "table" | "jobs" | "propertyPanel" | "log"> }
  );
export interface UiConfig {
  schemaVersion: 1;
  title?: string;
  mode?: UiDeploymentMode;
  theme?: UiThemeConfig;
  workbench?: UiWorkbenchConfig;
  contributions?: {
    containers?: UiContainerConfig[];
    views?: UiViewConfig[];
    actions?: UiActionConfig[];
    statusBar?: UiStatusBarItemConfig[];
    settings?: SettingDefinition[];
  };
  views?: Record<string, UiViewBinding>;
}

type Read<T> = (value: unknown, path: string) => T;
type Shape = Record<string, Read<unknown>>;
type Output<T extends Shape> =
  & {
    [K in keyof T as undefined extends ReturnType<T[K]> ? never : K]:
      ReturnType<T[K]>;
  }
  & {
    [K in keyof T as undefined extends ReturnType<T[K]> ? K : never]?: Exclude<
      ReturnType<T[K]>,
      undefined
    >;
  };

function invalid(path: string, expected: string): never {
  throw new Error(path + " must be " + expected);
}

function record(value: unknown, path: string): Record<string, unknown> {
  if (!isRecord(value)) invalid(path, "an object");
  return value;
}

function object<T extends Shape>(
  shape: T,
  rejectUnknown = false,
): Read<Output<T>> {
  return (value, path) => {
    const input = record(value, path);
    if (rejectUnknown) {
      const unknownField = Reflect.ownKeys(input).find((key) =>
        !Object.hasOwn(shape, key)
      );
      if (unknownField !== undefined) {
        throw new Error(
          path + "." + String(unknownField) + " is an unknown field",
        );
      }
    }
    return Object.fromEntries(
      Object.entries(shape).flatMap(([key, read]) => {
        const field = read(
          Object.hasOwn(input, key) ? input[key] : undefined,
          path + "." + key,
        );
        return field === undefined ? [] : [[key, field]];
      }),
    ) as Output<T>;
  };
}

function optional<T>(read: Read<T>): Read<T | undefined> {
  return (value, path) => value === undefined ? undefined : read(value, path);
}

function defaulted<T>(read: Read<T>, fallback: T): Read<T> {
  return (value, path) => value === undefined ? fallback : read(value, path);
}

function array<T>(read: Read<T>, limit = Infinity): Read<T[]> {
  return (value, path) => {
    if (!Array.isArray(value)) invalid(path, "an array");
    if (value.length > limit) invalid(path, `at most ${limit} items`);
    return Array.from(
      value,
      (item, index) => read(item, path + "[" + index + "]"),
    );
  };
}

function dictionary<T>(
  read: Read<T>,
): Read<Record<string, Exclude<T, undefined>>> {
  return (value, path) =>
    Object.fromEntries(
      Object.entries(record(value, path)).flatMap(([key, item]) => {
        const result = read(item, path + "." + key);
        return result === undefined
          ? []
          : [[key, result as Exclude<T, undefined>]];
      }),
    );
}

function oneOf<const T extends readonly (string | number)[]>(
  ...values: T
): Read<T[number]> {
  return (value, path) =>
    values.includes(value as T[number])
      ? value as T[number]
      : invalid(path, values.join(" or "));
}

const string: Read<string> = (value, path) =>
  typeof value === "string" ? value : invalid(path, "a string");
const id: Read<string> = (value, path) =>
  string(value, path).length
    ? value as string
    : invalid(path, "a nonempty string");
const bool: Read<boolean> = (value, path) =>
  typeof value === "boolean" ? value : invalid(path, "a boolean");
const number: Read<number> = (value, path) =>
  typeof value === "number" && Number.isFinite(value)
    ? value
    : invalid(path, "a finite number");
const integer: Read<number> = (value, path) =>
  Number.isSafeInteger(value) ? value as number : invalid(path, "an integer");
const count: Read<number> = (value, path) =>
  integer(value, path) >= 0
    ? value as number
    : invalid(path, "a nonnegative integer");

function barHeight(minimum: number): Read<number | undefined> {
  return optional((value, path) => {
    const dp = number(value, path);
    if (dp !== 0 && (dp < minimum || dp > WORKBENCH_BAR_MAX_HEIGHT_DP)) {
      invalid(path, `0 or between ${minimum} and ${WORKBENCH_BAR_MAX_HEIGHT_DP} dp`);
    }
    return dp;
  });
}

function validateToolbarTools(value: unknown, path: string): asserts value is string[] {
  if (!Array.isArray(value)) invalid(path, "an array");
  const seen = new Set<string>();
  for (let i = 0; i < value.length; i++) {
    const tool = id(value[i], `${path}[${i}]`);
    if (seen.has(tool)) invalid(path, "a list of unique tool IDs");
    seen.add(tool);
  }
}

const toolbarRole = oneOf(...TOOLBAR_ROLES);
const readToolbar: Read<ToolbarPresentation> = (value, path) => {
  const item = record(value, path);
  const role = toolbarRole(item.role, `${path}.role`);
  if (role !== "choice" && item.group !== undefined) invalid(`${path}.group`, "omitted for non-choices");
  if (item.uncheckedIcon !== undefined) {
    const icon = id(item.uncheckedIcon, `${path}.uncheckedIcon`);
    if (role !== "toggle" || !isValidIconName(icon)) {
      invalid(`${path}.uncheckedIcon`, "a toggle's Material Symbol");
    }
    return { role, uncheckedIcon: icon };
  }
  return role === "choice" ? { role, group: id(item.group, `${path}.group`) } : { role };
};

const titleBarHeight = barHeight(TITLE_BAR_MIN_HEIGHT_DP);
const statusBarHeight = barHeight(STATUS_BAR_MIN_HEIGHT_DP);
const text = optional(string);
const flag = optional(bool);
const area = oneOf(...VIEW_AREAS);
const propertyKey = optional(oneOf(...PROPERTY_KEY_STATES));
const hex = /^#(?:[0-9a-f]{3,4}|[0-9a-f]{6}|[0-9a-f]{8})$/i;

function stringPair(key: Read<string>): Read<[string, string]> {
  return (value, path) => {
    if (!Array.isArray(value) || value.length !== 2) {
      invalid(path, "a pair of strings");
    }
    return [key(value[0], path + "[0]"), string(value[1], path + "[1]")];
  };
}

function imageExtent(value: unknown, path: string, maximum: number) {
  const extent = integer(value, path);
  if (extent < 1 || extent > maximum) invalid(path, `between 1 and ${maximum}`);
  return extent;
}

function imageBytes(pixels: unknown, path: string, size: number) {
  if (
    (!(pixels instanceof Uint8Array) && !Array.isArray(pixels)) ||
    pixels.length !== size
  ) invalid(path, `${size} bytes`);
  // MessagePack already supplies a byte view. Only JSON arrays need conversion.
  if (pixels instanceof Uint8Array) return pixels;
  const result = new Uint8Array(size);
  for (let i = 0; i < size; i++) {
    const byte = pixels[i];
    if (!Number.isInteger(byte) || byte < 0 || byte > 255) {
      invalid(`${path}[${i}]`, "a byte");
    }
    result[i] = byte;
  }
  return result;
}

const thumbnail: Read<CollectionThumbnail> = (value, path) => {
  const image = record(value, path);
  const row = id(image.row, path + ".row");
  const width = imageExtent(image.width, path + ".width", COLLECTION_THUMBNAIL_MAX_EXTENT);
  const height = imageExtent(image.height, path + ".height", COLLECTION_THUMBNAIL_MAX_EXTENT);
  const rgba = imageBytes(image.rgba, path + ".rgba", width * height * 4);
  return { row, width, height, rgba };
};

function readPropertyImage(field: PropertyField, value: unknown, path: string, count: number) {
  if (field.kind !== "ImagePreview") invalid(path, "omitted for non-image fields");
  if (count >= PROPERTY_IMAGE_LIMIT) invalid(path, `at most ${PROPERTY_IMAGE_LIMIT} previews per panel`);
  if (field.enabled || (field.key && field.key !== "None")) invalid(path, "read-only");
  const image = record(value, path);
  const width = imageExtent(image.width, path + ".width", PROPERTY_IMAGE_MAX_WIDTH);
  const height = imageExtent(image.height, path + ".height", PROPERTY_IMAGE_MAX_HEIGHT);
  const alt = string(image.alt, path + ".alt");
  if (!/[^ \t\r\n\f\v]/.test(alt)) invalid(path + ".alt", "nonblank alternative text");
  const rgb = imageBytes(image.rgb, path + ".rgb", width * height * 3);
  return { width, height, rgb, alt };
}

const statusBarItemShape = {
  id,
  text: string,
  tooltip: text,
  command: text,
  priority: optional(integer),
  alignment: optional(oneOf(...STATUS_BAR_ALIGNMENTS)),
  warning: flag,
};
const readStatusBarItems = array(object(statusBarItemShape));
const readStrictStatusBarItems = array(object(statusBarItemShape, true));

const label: Read<string> = (value, path) =>
  /\S/.test(string(value, path)) ? value as string : invalid(path, "nonblank text");
const frameworkPrefix = /^(?:appearance|accessibility|workbench|editor|notifications|extension|local)\./;
const settingFields = object({
  id,
  title: label,
  description: text,
  section: label,
  default: (value, path): SettingDefinition["default"] =>
    typeof value === "boolean" || typeof value === "string" ? value
      : typeof value === "number" ? number(value, path)
      : invalid(path, "a boolean, number or string"),
  choices: optional(array(object({ value: string, label }, true))),
  minimum: optional(number),
  maximum: optional(number),
  step: optional(number),
  unit: text,
  keywords: text,
}, true);

const readSetting: Read<SettingDefinition> = (value, path) => {
  const name = id(record(value, path).id, `${path}.id`);
  const where = `Setting "${name}"`;
  if (frameworkPrefix.test(name)) throw new Error(`${where} uses a prefix reserved for the framework`);
  const setting = settingFields(value, where);
  const { choices, minimum = -Infinity, maximum = Infinity, step } = setting;
  if (choices) {
    if (typeof setting.default !== "string") invalid(`${where}.choices`, "omitted unless the default is a string");
    if (!choices.length || new Set(choices.map((choice) => choice.value)).size !== choices.length) {
      invalid(`${where}.choices`, "a nonempty list of unique values");
    }
    // Without its choices, a value only has to be text that can be stored.
    if (!choices.every((choice) => fitsSetting({ default: "" }, choice.value))) {
      invalid(`${where}.choices`, "a list of values of at most 1024 bytes");
    }
  }
  for (const field of ["minimum", "maximum", "step", "unit"] as const) {
    if (setting[field] !== undefined && typeof setting.default !== "number") {
      invalid(`${where}.${field}`, "omitted unless the default is a number");
    }
  }
  if (minimum > maximum) invalid(`${where}.minimum`, "at most the maximum");
  if (step !== undefined && step <= 0) invalid(`${where}.step`, "above 0");
  if (!fitsSetting(setting, setting.default)) {
    invalid(`${where}.default`, choices ? "one of its choices" : "within the setting's limits");
  }
  return setting;
};

const readSettings: Read<SettingDefinition[]> = (value, path) => {
  const seen = new Set<string>();
  return array((item, entry) => {
    const setting = readSetting(item, entry);
    if (seen.has(setting.id)) throw new Error(`Setting "${setting.id}" is declared twice`);
    seen.add(setting.id);
    return setting;
  })(value, path);
};

const optionalSettings = new Set<string>(
  Object.values(frameworkSettings).flatMap((setting) => setting.kind === "optional" ? [setting.id] : []),
);
const readFrameworkSettings: Read<string[]> = (value, path) => {
  const ids = array(id)(value, path);
  for (const name of ids) {
    if (!optionalSettings.has(name)) invalid(path, `optional framework settings, not "${name}"`);
  }
  if (new Set(ids).size !== ids.length) invalid(path, "a list of unique IDs");
  return ids;
};

function readColor(value: unknown, path: string, diagnostics: string[]) {
  const raw = string(value, path);
  if (hex.test(raw)) return raw.toLowerCase();
  diagnostics.push(path + " contains an invalid hex color");
}

export function uiThemeColorReader(diagnostics: string[]) {
  return dictionary((value, path) => readColor(value, path, diagnostics));
}

function bindingReader(diagnostics: string[]): Read<UiViewBinding> {
  const rowColor: Read<string | undefined> = (value, path) => {
    const raw = readColor(value, path, diagnostics);
    if (raw === undefined) return;
    if (raw.length > 5) return raw.slice(0, 7);
    return "#" +
      Array.from(raw.slice(1, 4), (digit) => digit.repeat(2)).join("");
  };

  const bindingShape = {
    title: text,
    kind: oneOf(...UI_VIEW_KINDS),
    tableBinding: optional(string),
    jobsBinding: optional(string),
    viewport2dBinding: optional(string),
    toolbarTools: optional((value, path) => {
      validateToolbarTools(value, path);
      return [...value];
    }),
  };
  const collection = object({
    id,
    label: string,
    state: defaulted(oneOf(...COLLECTION_STATES), "Empty"),
    rows: defaulted(
      array(object({
        id,
        title: string,
        detail: text,
        parent: text,
        badge: text,
        disabledReason: optional(string),
        layout: optional(oneOf("Inline", "Stacked", "Wrapped")),
        icon: text,
        iconLabel: text,
        separated: flag,
        depth: defaulted(count, 0),
        expanded: flag,
        color: optional(rowColor),
        progress: optional(
          object({
            completed: defaulted(count, 0),
            total: defaulted(count, 0),
          }),
        ),
      })),
      [],
    ),
    message: text,
    scope: text,
    tree: flag,
    filtering: flag,
    multiple: flag,
    rowActions: flag,
    rowActivation: flag,
    emptyAction: optional(
      object({ id, label: string, enabled: defaulted(bool, true) }),
    ),
    selectedIds: optional(array(string)),
    primaryId: text,
    gallery: optional(object({
      title: defaulted(string, ""),
      filterHint: defaulted(string, ""),
      section: defaulted(string, ""),
      detailsTitle: defaulted(string, ""),
      details: defaulted(array(stringPair(string)), []),
      thumbnails: defaulted(array(thumbnail, COLLECTION_THUMBNAIL_LIMIT), []),
      search: defaulted(array(stringPair(id)), []),
    })),
    activityBadge: text,
    activityBadgeAlert: flag,
  });
  const field = object({
    id,
    label: string,
    draft: string,
    kind: oneOf(...PROPERTY_KINDS),
    value: optional(readJson),
    min: optional(number),
    max: optional(number),
    placeholder: text,
    key: propertyKey,
    enabled: flag,
    choices: optional(array(object({ value: string, label: string }))),
    components: optional(array(object({
      suffix: string,
      label: string,
      draft: string,
      placeholder: text,
      key: propertyKey,
    }))),
  });
  const fields: Read<PropertyField[]> = (value, path) => {
    let previews = 0;
    return array((item, entry) => {
      const result: PropertyField = field(item, entry);
      if (result.kind === "ImagePreview" || Object.hasOwn(item as object, "image")) {
        result.image = readPropertyImage(result, record(item, entry).image, entry + ".image", previews++);
        result.enabled = false;
      }
      return result;
    })(value, path);
  };
  return (value, path) => {
    switch (record(value, path).kind) {
      case "collection":
      case "table":
      case "jobs":
        return object({
          ...bindingShape,
          kind: oneOf("collection", "table", "jobs"),
          collection: optional(collection),
        })(value, path);
      case "propertyPanel":
        return object({
          ...bindingShape,
          kind: oneOf("propertyPanel"),
          fields: optional(fields),
        })(value, path);
      case "log":
        return object({
          ...bindingShape,
          kind: oneOf("log"),
          lines: optional(array(string)),
        })(value, path);
      default:
        return object(bindingShape)(value, path);
    }
  };
}

function warnUnknownKeys(
  value: unknown,
  path: string,
  allowed: readonly string[],
  diagnostics: string[],
) {
  if (!isRecord(value)) return;
  for (const key of Object.keys(value)) {
    if (!allowed.includes(key)) {
      diagnostics.push(`${path}.${key} is an unknown field.`);
    }
  }
}

function checkActivityIcon(
  containerId: string,
  icon: string | undefined,
  diagnostics: string[],
) {
  if (!icon) return;
  const path = `contributions.containers[${containerId}].activityIcon`;
  if (icon.startsWith("$(") && icon.endsWith(")") && icon.length >= 3) {
    const inner = icon.slice(2, -1);
    diagnostics.push(`${path} must use a bare Material Symbol name (e.g. "${inner}"), not "${icon}".`);
    return;
  }
  if (!isValidIconName(icon)) {
    diagnostics.push(`Unknown Material Symbol icon in ${path}: ${icon}.`);
  }
}

function checkIconTokens(
  path: string,
  text: string | undefined,
  diagnostics: string[],
) {
  if (!text) return;
  for (let i = 0; i < text.length; i++) {
    if (text[i] === "\\" && text.startsWith("\\$(", i)) {
      i += 2;
      continue;
    }
    if (text[i] === "$" && text[i + 1] === "(") {
      const close = text.indexOf(")", i + 2);
      if (close < 0) break;
      const name = text.slice(i + 2, close);
      if (name && !isValidIconName(name)) {
        diagnostics.push(`Unknown Material Symbol icon in ${path}: $(${name}).`);
      }
      i = close;
    }
  }
}

function readConfig(input: unknown, diagnostics: string[]): UiConfig {
  const colors = uiThemeColorReader(diagnostics);
  const raw = record(input, "UI config");
  warnUnknownKeys(
    raw,
    "UI config",
    ["$schema", "schemaVersion", "title", "mode", "theme", "workbench", "contributions", "views"],
    diagnostics,
  );
  if (raw.theme !== undefined) {
    warnUnknownKeys(
      raw.theme,
      "theme",
      ["builtin", "path", "type", "themeJson", "inlineColors", "colorCustomizations"],
      diagnostics,
    );
  }
  if (raw.workbench !== undefined) {
    warnUnknownKeys(
      raw.workbench,
      "workbench",
      [
        "titleBar", "titleBarHeightDp", "statusBarHeightDp", "activityBarPosition",
        "sideBarPosition", "panelPosition", "panelAlignment", "layoutSnapshot",
        "menuControls", "insetSidebars", "quickOpenCollection", "editorToolbar", "settings",
      ],
      diagnostics,
    );
    if (isRecord(raw.workbench) && raw.workbench.titleBar !== undefined) {
      warnUnknownKeys(
        raw.workbench.titleBar,
        "workbench.titleBar",
        ["visible", "appIcon", "title", "commandCenter", "layoutControls", "menus"],
        diagnostics,
      );
    }
  }
  if (raw.contributions !== undefined) {
    warnUnknownKeys(
      raw.contributions,
      "contributions",
      ["containers", "views", "actions", "statusBar", "settings"],
      diagnostics,
    );
    if (isRecord(raw.contributions)) {
      if (Array.isArray(raw.contributions.containers)) {
        for (const item of raw.contributions.containers) {
          warnUnknownKeys(
            item,
            "contributions.containers[]",
            ["id", "defaultArea", "views", "title", "activityIcon", "activityGroup", "stacked", "policy"],
            diagnostics,
          );
          if (isRecord(item) && item.policy !== undefined) {
            warnUnknownKeys(
              item.policy,
              "contributions.containers[].policy",
              ["fixedArea", "privateViews", "explicitMembers", "sidebarsOnly", "hostManaged"],
              diagnostics,
            );
          }
        }
      }
      if (Array.isArray(raw.contributions.views)) {
        for (const item of raw.contributions.views) {
          warnUnknownKeys(
            item,
            "contributions.views[]",
            ["id", "defaultArea", "openByDefault", "title", "container", "moveTargets", "fixedContainer"],
            diagnostics,
          );
        }
      }
      if (Array.isArray(raw.contributions.actions)) {
        for (const item of raw.contributions.actions) {
          warnUnknownKeys(
            item,
            "contributions.actions[]",
            ["id", "title", "category", "shortcut", "keywords", "placements", "when", "enablement", "toolbar"],
            diagnostics,
          );
          if (isRecord(item)) {
            if (Array.isArray(item.placements)) {
              for (const placement of item.placements) {
                warnUnknownKeys(
                  placement,
                  "contributions.actions[].placements[]",
                  ["surface", "group", "order"],
                  diagnostics,
                );
              }
            }
            if (item.toolbar !== undefined) {
              warnUnknownKeys(
                item.toolbar,
                "contributions.actions[].toolbar",
                ["role", "group", "uncheckedIcon"],
                diagnostics,
              );
            }
          }
        }
      }
      if (Array.isArray(raw.contributions.statusBar)) {
        for (const item of raw.contributions.statusBar) {
          warnUnknownKeys(
            item,
            "contributions.statusBar[]",
            ["id", "text", "tooltip", "command", "priority", "alignment", "warning"],
            diagnostics,
          );
        }
      }
    }
  }
  if (isRecord(raw.views)) {
    for (const [viewId, binding] of Object.entries(raw.views)) {
      warnUnknownKeys(
        binding,
        `views.${viewId}`,
        [
          "kind", "title", "collection", "fields", "lines",
          "tableBinding", "jobsBinding", "viewport2dBinding", "toolbarTools",
        ],
        diagnostics,
      );
    }
  }
  const config = object({
    schemaVersion: oneOf(UI_CONFIG_SCHEMA_VERSION),
    title: text,
    mode: defaulted(oneOf(...UI_DEPLOYMENT_MODES), "hybrid"),
    theme: optional(object({
      builtin: optional(oneOf(...UI_BUILTIN_THEMES)),
      path: text,
      type: optional(oneOf(...UI_THEME_TYPES)),
      themeJson: optional(object({ colors: optional(colors) })),
      inlineColors: optional(colors),
      colorCustomizations: optional(
        dictionary((value, path) =>
          value === null || value === "default" ? null : readColor(value, path, diagnostics)
        ),
      ),
    })),
    workbench: optional(object({
      titleBar: optional(object({
        visible: flag,
        appIcon: text,
        title: text,
        commandCenter: flag,
        layoutControls: flag,
        menus: optional(array(object({ id, title: string, surface: id }))),
      })),
      titleBarHeightDp: titleBarHeight,
      statusBarHeightDp: statusBarHeight,
      activityBarPosition: optional(oneOf(...ACTIVITY_BAR_POSITIONS)),
      sideBarPosition: optional(oneOf(...SIDE_BAR_POSITIONS)),
      panelPosition: optional(oneOf(...PANEL_POSITIONS)),
      panelAlignment: optional(oneOf(...PANEL_ALIGNMENTS)),
      layoutSnapshot: text,
      menuControls: flag,
      insetSidebars: flag,
      quickOpenCollection: text,
      editorToolbar: flag,
      settings: optional(readFrameworkSettings),
    })),
    contributions: optional(object({
      containers: optional(array(object({
        id,
        defaultArea: area,
        views: optional(array(id)),
        title: text,
        activityIcon: text,
        activityGroup: text,
        stacked: flag,
        policy: optional(
          object({
            fixedArea: flag,
            privateViews: flag,
            explicitMembers: flag,
            sidebarsOnly: flag,
            hostManaged: flag,
          }),
        ),
      }))),
      views: optional(array(object({
        id,
        defaultArea: area,
        openByDefault: flag,
        title: text,
        container: text,
        moveTargets: optional(array(id)),
        fixedContainer: flag,
      }))),
      actions: optional(array(object({
        id,
        title: id,
        category: text,
        shortcut: text,
        keywords: text,
        when: text,
        enablement: text,
        toolbar: optional(readToolbar),
        placements: optional(
          array(
            object({
              surface: id,
              group: optional(integer),
              order: optional(integer),
            }),
          ),
        ),
      }))),
      statusBar: optional(readStatusBarItems),
      settings: optional(readSettings),
    })),
    views: optional(dictionary(bindingReader(diagnostics))),
  })(input, "UI config");
  checkIconTokens("workbench.titleBar.appIcon", config.workbench?.titleBar?.appIcon, diagnostics);
  const assignedViews = new Set<string>();
  for (const container of config.contributions?.containers ?? []) {
    checkActivityIcon(container.id, container.activityIcon, diagnostics);
    for (const member of container.views ?? []) assignedViews.add(member);
  }
  for (const view of config.contributions?.views ?? []) {
    if (view.defaultArea === "Editor" && (view.container || assignedViews.has(view.id))) {
      diagnostics.push(`Editor view "${view.id}" must not belong to a container.`);
    }
  }
  for (const item of config.contributions?.statusBar ?? []) {
    checkIconTokens(`contributions.statusBar[${item.id}].text`, item.text, diagnostics);
  }
  return config;
}

function readJson(value: unknown, path: string): unknown {
  if (
    value === null || typeof value === "string" || typeof value === "boolean"
  ) return value;
  if (typeof value === "number") return number(value, path);
  if (Array.isArray(value)) return array(readJson)(value, path);
  return dictionary(readJson)(value, path);
}

/** Resolve container membership in native layout order and reject ambiguous IDs. */
export function resolveUiConfigContributions(config: UiConfig) {
  const bindings = new Map(Object.entries(config.views ?? {}));
  const views = (config.contributions?.views ?? []).map((view) => ({
    ...view,
    title: view.title || bindings.get(view.id)?.title,
  }));
  const containers = (config.contributions?.containers ?? []).map((
    container,
  ) => ({
    ...container,
    views: [...(container.views ?? [])],
  }));
  const viewIds = new Set(views.map((view) => view.id));
  const groups = new Map(
    containers.map((container) => [container.id, container]),
  );
  if (viewIds.size !== views.length) throw new Error("Duplicate view ID");
  if (groups.size !== containers.length) {
    throw new Error("Duplicate container ID");
  }
  const homes = new Map<string, string>();
  for (const container of containers) {
    if (container.policy?.sidebarsOnly && container.defaultArea !== "PrimarySideBar" &&
      container.defaultArea !== "SecondarySideBar") {
      throw new Error("Sidebar container needs a sidebar home: " + container.id);
    }
    for (const member of container.views) {
      if (!viewIds.has(member) || homes.has(member)) {
        throw new Error("Unknown or multiply assigned view: " + member);
      }
      homes.set(member, container.id);
    }
  }
  for (const view of views) {
    const home = homes.get(view.id);
    if (view.container) {
      const group = groups.get(view.container);
      if (!group || (home && home !== group.id)) {
        throw new Error(
          "Unknown or conflicting container for view: " + view.id,
        );
      }
      if (!home) group.views.push(view.id);
    } else if (!home && groups.has(view.id)) {
      throw new Error("Loose view shares a container ID: " + view.id);
    }
  }
  return { views, containers };
}

export function parseUiConfig(input: unknown): {
  config?: UiConfig;
  error?: string;
  diagnostics: string[];
} {
  const diagnostics: string[] = [];
  try {
    const config = readConfig(input, diagnostics);
    resolveUiConfigContributions(config);
    return { config, diagnostics };
  } catch (error) {
    return {
      error: error instanceof Error ? error.message : "Invalid UI config",
      diagnostics,
    };
  }
}

export function parseUiViewBinding(input: unknown, viewId: string): {
  binding?: UiViewBinding;
  error?: string;
  diagnostics: string[];
} {
  const diagnostics: string[] = [];
  try {
    const binding = bindingReader(diagnostics)(input, "UI config.views." + viewId);
    return { binding, diagnostics };
  } catch (error) {
    return {
      error: error instanceof Error ? error.message : "Invalid UI config",
      diagnostics,
    };
  }
}

export function parseUiStatusBarItems(input: unknown, path = "statusBar"): {
  items?: UiStatusBarItemConfig[];
  diagnostics: string[];
  error?: string;
} {
  try {
    return { items: readStrictStatusBarItems(input, path), diagnostics: [] };
  } catch (error) {
    return {
      error: error instanceof Error
        ? error.message
        : "Invalid status bar items",
      diagnostics: [],
    };
  }
}

export function serializeUiConfig(config: UiConfig): string {
  if (config.theme?.loadedTheme) {
    config = { ...config, theme: { ...config.theme, loadedTheme: undefined } };
  }
  const containers = config.contributions?.containers;
  if (containers?.some(({ policy }) => policy?.sidebarsOnly === false || policy?.hostManaged === false)) {
    config = {
      ...config,
      contributions: {
        ...config.contributions,
        containers: containers.map((group) => {
          const policy = group.policy;
          if (!policy || (policy.sidebarsOnly !== false && policy.hostManaged !== false)) return group;
          return {
            ...group,
            policy: {
              ...policy,
              sidebarsOnly: policy.sidebarsOnly || undefined,
              hostManaged: policy.hostManaged || undefined,
            },
          };
        }),
      },
    };
  }
  config.contributions?.actions?.forEach((action, index) => {
    if (action.toolbar !== undefined) readToolbar(action.toolbar, `contributions.actions[${index}].toolbar`);
  });
  optional(readSettings)(config.contributions?.settings, "contributions.settings");
  optional(readFrameworkSettings)(config.workbench?.settings, "workbench.settings");
  const workbench = config.workbench;
  if (workbench) {
    titleBarHeight(workbench.titleBarHeightDp, "workbench.titleBarHeightDp");
    statusBarHeight(workbench.statusBarHeightDp, "workbench.statusBarHeightDp");
    flag(workbench.menuControls, "workbench.menuControls");
    flag(workbench.insetSidebars, "workbench.insetSidebars");
    text(workbench.quickOpenCollection, "workbench.quickOpenCollection");
    flag(workbench.editorToolbar, "workbench.editorToolbar");
    if (
      workbench.menuControls === false || workbench.insetSidebars === false ||
      workbench.quickOpenCollection === "" || workbench.editorToolbar === false
    ) {
      config = {
        ...config,
        workbench: {
          ...workbench,
          menuControls: workbench.menuControls || undefined,
          insetSidebars: workbench.insetSidebars || undefined,
          quickOpenCollection: workbench.quickOpenCollection || undefined,
          editorToolbar: workbench.editorToolbar || undefined,
        },
      };
    }
  }
  if (config.views) {
    for (const [view, binding] of Object.entries(config.views)) {
      if (binding.toolbarTools !== undefined) {
        validateToolbarTools(binding.toolbarTools, `views.${view}.toolbarTools`);
      }
      if ("collection" in binding && binding.collection) {
        flag(binding.collection.rowActivation, `views.${view}.collection.rowActivation`);
      }
      if (binding.kind === "propertyPanel" && binding.fields) {
        let previews = 0;
        binding.fields.forEach((field, index) => {
          if (field.kind === "ImagePreview" || field.image !== undefined) {
            readPropertyImage(field, field.image, `views.${view}.fields[${index}].image`, previews++);
          }
        });
      }
    }
  }
  return JSON.stringify(
    config,
    (key, value: unknown) =>
      (key === "rgba" || key === "rgb") && value instanceof Uint8Array ? Array.from(value) : value,
    2,
  );
}
