import { appearanceSettings } from "../theme/generated/appearanceContract.ts";
import { message } from "./locale.ts";
import { canRecordShortcut, normalizeShortcut } from "./shortcutKeys.ts";
import type { PreferenceValues } from "./workbenchPreferences.ts";

export type SettingValue = string | number | boolean;

/** A setting an application declares. The type of `default` decides its control. */
export interface SettingDefinition {
  id: string;
  title: string;
  description?: string;
  section: string;
  default: SettingValue;
  /** Turns text into a list. */
  choices?: { value: string; label: string }[];
  minimum?: number;
  maximum?: number;
  /** Increment of the number field. Values between steps are valid. */
  step?: number;
  /** Shown after the number. */
  unit?: string;
  keywords?: string;
}

export interface SettingsCatalog {
  /** Heading for the application's sections. */
  title: string;
  settings: readonly SettingDefinition[];
  /** Optional framework settings to offer, or all of them when omitted. */
  framework?: readonly string[];
}

export type ProfileTheme = typeof appearanceSettings.theme.presets[number];
export interface UserProfile {
  name: string;
  user: Partial<PreferenceValues>;
  bindings: Record<string, string | null>;
  theme?: ProfileTheme;
}
export interface UserData {
  profiles: UserProfile[];
  active: string;
}

/** A problem to show the user. The text stays in English until then. */
export class UserDataError extends Error {
  constructor(source: string, readonly values?: Readonly<Record<string, string>>) {
    super(source);
  }
}

export const maxUserDataBytes = 1024 * 1024;
const maxSettingBytes = 1024;
const format = "rmlui_visual.user-data";
const utf8 = new TextEncoder();

interface SettingLimits {
  default: unknown;
  choices?: readonly { value: unknown }[];
  minimum?: number;
  maximum?: number;
}

/** Whether a value has the setting's type and stays within its choices, range or length. */
export function fitsSetting(limits: SettingLimits, value: unknown): value is SettingValue {
  const { choices, minimum = -Infinity, maximum = Infinity } = limits;
  if (typeof value !== typeof limits.default) return false;
  if (choices) return choices.some((choice) => choice.value === value);
  if (typeof value === "number") return Number.isFinite(value) && value >= minimum && value <= maximum;
  return typeof value !== "string" ||
    (value.length <= maxSettingBytes && value.isWellFormed() && utf8.encode(value).length <= maxSettingBytes);
}

function identifier(value: unknown, maxBytes = 512): value is string {
  if (typeof value !== "string" || !value || value.length > maxBytes ||
    value !== value.trim() || !value.isWellFormed()) return false;
  for (let i = 0; i < value.length; ++i) {
    const code = value.charCodeAt(i);
    if (code < 32 || code === 127) return false;
  }
  return value.length * 3 <= maxBytes || utf8.encode(value).length <= maxBytes;
}

export const validProfileName = (value: unknown): value is string => identifier(value, 128);
export const validProfileTheme = (value: unknown): value is ProfileTheme =>
  (appearanceSettings.theme.presets as readonly unknown[]).includes(value);

function object(value: unknown, fields?: readonly string[]): asserts value is Record<string, unknown> {
  if (value === null || typeof value !== "object" || Array.isArray(value) ||
    (fields && Object.keys(value).some((key) => !fields.includes(key)))) {
    throw new UserDataError(message("Invalid or unsupported user data fields."));
  }
}

function checkBytes(json: string) {
  if (json.length > maxUserDataBytes || utf8.encode(json).length > maxUserDataBytes) {
    throw new UserDataError(message("User data files must not exceed 1 MiB."));
  }
}

type SettingValidator = (key: keyof PreferenceValues, value: unknown) => boolean;

export function readUserData(json: string, validSetting: SettingValidator): UserData {
  checkBytes(json);
  let data: unknown;
  try {
    data = JSON.parse(json);
  } catch {
    throw new UserDataError(message("Invalid user data JSON."));
  }
  object(data, ["format", "version", "active", "profiles"]);
  if (data.format !== format || data.version !== 1 || !Array.isArray(data.profiles)) {
    throw new UserDataError(message("Expected a workbench user data file (version 1)."));
  }
  return checkedProfiles(data.profiles, data.active, validSetting, true);
}

function checkedProfiles(
  items: unknown[], active: unknown, validSetting: SettingValidator, importing: boolean,
): UserData {
  const names = new Set<string>();
  const profiles: UserProfile[] = [];
  for (const item of items) {
    object(item, ["name", "user", "bindings", "theme"]);
    const { name, user, bindings, theme } = item;
    if (!validProfileName(name) || names.has(name)) {
      throw new UserDataError(message("Invalid or duplicate profile name."));
    }
    names.add(name);
    object(user);
    object(bindings);
    const profile: UserProfile = { name, user: {}, bindings: {} };
    if (theme !== undefined) {
      if (!validProfileTheme(theme)) throw new UserDataError(message("Unsupported color theme."));
      profile.theme = theme;
    }
    for (const field of Object.keys(user).sort()) {
      const key = (importing && field === "quickInputPosition" ? "quickInput" : field) as keyof PreferenceValues;
      const value = user[field];
      if ((importing && field === "quickInput") || !validSetting(key, value) ||
        (Array.isArray(value) && (new Set(value).size !== value.length || !value.every((id) => identifier(id))))) {
        throw new UserDataError(message("Unsupported user setting or invalid setting value."));
      }
      (profile.user as Record<string, unknown>)[key] = value;
    }
    profile.bindings = Object.fromEntries(Object.keys(bindings).sort().map((id) => {
      const label = bindings[id];
      const key = typeof label === "string" && identifier(label) && normalizeShortcut(label);
      if (!identifier(id) || (label !== null && (!key || !canRecordShortcut(key)))) {
        throw new UserDataError(message("Invalid or reserved keyboard shortcut."));
      }
      return [id, key || null];
    }));
    profiles.push(profile);
  }
  if (!names.has("Default") || typeof active !== "string" || !names.has(active)) {
    throw new UserDataError(message("The Default and active profiles must both be present."));
  }
  return { profiles, active };
}

export function writeUserData(data: UserData, validSetting?: SettingValidator): string {
  if (validSetting) data = checkedProfiles(data.profiles, data.active, validSetting, false);
  // Deliberately project user-owned fields only. A workspace snapshot is never portable.
  const profiles = data.profiles.map(({ name, user, bindings, theme }) => {
    const { quickInput, ...rest } = user;
    return { name, user: { ...rest, quickInputPosition: quickInput }, bindings, theme };
  });
  const json = JSON.stringify({ format, version: 1, active: data.active, profiles });
  checkBytes(json);
  return json;
}
