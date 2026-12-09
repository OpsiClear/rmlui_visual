import {
  ACTIVITY_BAR_POSITIONS,
  COLLECTION_STATES,
  PANEL_ALIGNMENTS,
  PANEL_POSITIONS,
  PROPERTY_KEY_STATES,
  PROPERTY_KINDS,
  SIDE_BAR_POSITIONS,
  STATUS_BAR_ALIGNMENTS,
  UI_BUILTIN_THEMES,
  UI_CONFIG_SCHEMA_VERSION,
  UI_DEPLOYMENT_MODES,
  UI_THEME_TYPES,
  UI_VIEW_KINDS,
  VIEW_AREAS,
} from "../generated/contracts.ts";
import type {
  ActionDefinition,
  ActionPlacement,
  ActivityBarPosition,
  CollectionSnapshot,
  ContainerContribution,
  PanelAlignment,
  PanelPosition,
  PropertyField,
  SideBarPosition,
  StatusBarItem,
  TitleBarConfig,
  ViewContribution,
} from "../../workbench/types.ts";

export type UiDeploymentMode = "native" | "web" | "headless" | "hybrid";
export type UiBuiltinThemeId =
  | "Dark2026"
  | "Light2026"
  | "HighContrastDark"
  | "HighContrastLight";
export interface UiThemeConfig {
  builtin?: UiBuiltinThemeId;
  path?: string;
  type?: "dark" | "light" | "hc" | "hcLight";
  themeJson?: { colors?: Record<string, string> };
  inlineColors?: Record<string, string>;
  colorCustomizations?: Record<string, string | null>;
}
export type UiTitleBarConfig = Partial<TitleBarConfig>;
export interface UiWorkbenchConfig {
  titleBar?: UiTitleBarConfig;
  activityBarPosition?: ActivityBarPosition;
  sideBarPosition?: SideBarPosition;
  panelPosition?: PanelPosition;
  panelAlignment?: PanelAlignment;
  layoutSnapshot?: string;
}
export interface UiContainerConfig
  extends Omit<ContainerContribution, "views"> {
  views?: string[];
  activityIcon?: string;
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
  & { title?: string; tableBinding?: string; jobsBinding?: string; viewport2dBinding?: string }
  & (
    | { kind: "collection"; collection?: CollectionSnapshot }
    | { kind: "propertyPanel"; fields?: PropertyField[] }
    | { kind: "log"; lines?: string[] }
    | { kind: Exclude<UiViewKind, "collection" | "propertyPanel" | "log"> }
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
  if (value === null || typeof value !== "object") {
    invalid(path, "an object");
  }
  const prototype = Object.getPrototypeOf(value);
  if (prototype !== Object.prototype && prototype !== null) {
    invalid(path, "an object");
  }
  return value as Record<string, unknown>;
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

function array<T>(read: Read<T>): Read<T[]> {
  return (value, path) => {
    if (!Array.isArray(value)) invalid(path, "an array");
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

const text = optional(string);
const flag = optional(bool);
const area = oneOf(...VIEW_AREAS);
const propertyKey = optional(oneOf(...PROPERTY_KEY_STATES));
const hex = /^#(?:[0-9a-f]{3,4}|[0-9a-f]{6}|[0-9a-f]{8})$/i;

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

function readConfig(input: unknown, diagnostics: string[]): UiConfig {
  const color: Read<string | undefined> = (value, path) => {
    const raw = string(value, path);
    if (hex.test(raw)) return raw.toLowerCase();
    diagnostics.push(path + " contains an invalid hex color");
  };
  const rowColor: Read<string | undefined> = (value, path) => {
    const raw = color(value, path);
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
    emptyAction: optional(
      object({ id, label: string, enabled: defaulted(bool, true) }),
    ),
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
  const binding: Read<UiViewBinding> = (value, path) => {
    const base = object(bindingShape)(value, path);
    switch (base.kind) {
      case "collection":
        return object({
          ...bindingShape,
          kind: oneOf("collection"),
          collection: optional(collection),
        })(value, path);
      case "propertyPanel":
        return object({
          ...bindingShape,
          kind: oneOf("propertyPanel"),
          fields: optional(array(field)),
        })(value, path);
      case "log":
        return object({
          ...bindingShape,
          kind: oneOf("log"),
          lines: optional(array(string)),
        })(value, path);
      default:
        return { ...base, kind: base.kind };
    }
  };
  return object({
    schemaVersion: oneOf(UI_CONFIG_SCHEMA_VERSION),
    title: text,
    mode: defaulted(oneOf(...UI_DEPLOYMENT_MODES), "hybrid"),
    theme: optional(object({
      builtin: optional(oneOf(...UI_BUILTIN_THEMES)),
      path: text,
      type: optional(oneOf(...UI_THEME_TYPES)),
      themeJson: optional(object({ colors: optional(dictionary(color)) })),
      inlineColors: optional(dictionary(color)),
      colorCustomizations: optional(
        dictionary((value, path) =>
          value === null || value === "default" ? null : color(value, path)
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
      activityBarPosition: optional(oneOf(...ACTIVITY_BAR_POSITIONS)),
      sideBarPosition: optional(oneOf(...SIDE_BAR_POSITIONS)),
      panelPosition: optional(oneOf(...PANEL_POSITIONS)),
      panelAlignment: optional(oneOf(...PANEL_ALIGNMENTS)),
      layoutSnapshot: text,
    })),
    contributions: optional(object({
      containers: optional(array(object({
        id,
        defaultArea: area,
        views: optional(array(id)),
        title: text,
        activityIcon: text,
        stacked: flag,
        policy: optional(
          object({
            fixedArea: flag,
            privateViews: flag,
            explicitMembers: flag,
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
    })),
    views: optional(dictionary(binding)),
  })(input, "UI config");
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
  return JSON.stringify(config, null, 2);
}
