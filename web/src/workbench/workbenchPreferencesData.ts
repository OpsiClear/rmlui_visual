import { appearanceSettings } from "../theme/generated/appearanceContract.ts";
import { canRecordShortcut, normalizeShortcut } from "./shortcutKeys.ts";
import type { PreferenceValues } from "./workbenchPreferences.ts";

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

export const maxUserDataBytes = 1024 * 1024;
const format = "rmlui_visual.user-data";
const utf8 = new TextEncoder();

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
    throw new Error("Invalid or unsupported user data fields.");
  }
}

function checkBytes(json: string) {
  if (json.length > maxUserDataBytes || utf8.encode(json).length > maxUserDataBytes) {
    throw new Error("User data files must not exceed 1 MiB.");
  }
}

type SettingValidator = (key: keyof PreferenceValues, value: unknown) => boolean;

export function readUserData(json: string, validSetting: SettingValidator): UserData {
  checkBytes(json);
  let data: unknown;
  try {
    data = JSON.parse(json);
  } catch {
    throw new Error("Invalid user data JSON.");
  }
  object(data, ["format", "version", "active", "profiles"]);
  if (data.format !== format || data.version !== 1 || !Array.isArray(data.profiles)) {
    throw new Error("Expected a workbench user data file (version 1).");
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
    if (!validProfileName(name) || names.has(name)) throw new Error("Invalid or duplicate profile name.");
    names.add(name);
    object(user);
    object(bindings);
    const profile: UserProfile = { name, user: {}, bindings: {} };
    if (theme !== undefined) {
      if (!validProfileTheme(theme)) throw new Error("Unsupported color theme.");
      profile.theme = theme;
    }
    for (const field of Object.keys(user).sort()) {
      const key = (importing && field === "quickInputPosition" ? "quickInput" : field) as keyof PreferenceValues;
      const value = user[field];
      if ((importing && field === "quickInput") || !validSetting(key, value) ||
        (Array.isArray(value) && (new Set(value).size !== value.length || !value.every((id) => identifier(id))))) {
        throw new Error("Unsupported user setting or invalid setting value.");
      }
      (profile.user as Record<string, unknown>)[key] = value;
    }
    profile.bindings = Object.fromEntries(Object.keys(bindings).sort().map((id) => {
      const label = bindings[id];
      const key = typeof label === "string" && identifier(label) && normalizeShortcut(label);
      if (!identifier(id) || (label !== null && (!key || !canRecordShortcut(key)))) {
        throw new Error("Invalid or reserved keyboard shortcut.");
      }
      return [id, key || null];
    }));
    profiles.push(profile);
  }
  if (!names.has("Default") || typeof active !== "string" || !names.has(active)) {
    throw new Error("The Default and active profiles must both be present.");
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
