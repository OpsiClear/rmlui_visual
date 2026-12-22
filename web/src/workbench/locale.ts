import { createSignal, untrack } from "solid-js";
import { localeCatalogs } from "./generated/locales.ts";

/** One row per English text, with a translation for each listed language. Null is not translated yet. */
export interface MessageTable {
  readonly languages: readonly string[];
  readonly messages: Readonly<Record<string, readonly (string | null)[]>>;
}

export interface LocaleInfo {
  /** Language tag, and the `appearance.language` value that selects it. */
  readonly locale: string;
  /** The language's own name. */
  readonly name: string;
  readonly english: string;
}

const english = "en";

/** Languages the SDK ships. English is the source text, so it has no catalog. */
export const locales: readonly LocaleInfo[] = [
  { locale: english, name: "English", english: "English" },
  ...localeCatalogs,
];

interface Selection {
  readonly locale: string;
  readonly messages?: Pick<ReadonlyMap<string, string>, "get">;
}

const [selection, setSelection] = createSignal<Selection>({ locale: english });
const hostTables = new Set<MessageTable>();
let catalog: Map<string, string> | undefined;

function addTable(messages: Map<string, string>, table: MessageTable, locale: string) {
  const column = table.languages.indexOf(locale);
  if (column < 0) return;
  for (const [source, row] of Object.entries(table.messages)) {
    const text = row[column];
    if (text) messages.set(source, text);
  }
}

function matchLocale(tag: string) {
  const wanted = tag.toLowerCase().replaceAll("_", "-");
  const base = (locale: string) => locale.toLowerCase().split("-", 1)[0];
  const exact = locales.find(({ locale }) => locale.toLowerCase() === wanted);
  if (exact) return exact.locale;
  // Readers of Hong Kong and Macau share the Traditional script with Taiwan.
  if (base(wanted) === "zh") return /-hant\b|^zh-(?:hk|mo)$/.test(wanted) ? "zh-TW" : "zh-CN";
  return locales.find(({ locale }) => base(locale) === base(wanted))?.locale;
}

function systemLocale() {
  for (const tag of navigator.languages) {
    const locale = matchLocale(tag);
    if (locale) return locale;
  }
  return english;
}

/** The language on screen, after `auto` is resolved. */
export function language(): string {
  return selection().locale;
}

/** Apply an `appearance.language` value. False leaves the language unchanged. */
export function selectLanguage(setting: string): boolean {
  const locale = setting === "auto" ? systemLocale() : setting;
  if (locale === untrack(language)) return true;
  const shipped = localeCatalogs.find((item) => item.locale === locale);
  if (!shipped && locale !== english) return false;
  catalog = shipped && new Map(Object.entries(shipped.load()));
  if (catalog) {
    for (const table of hostTables) addTable(catalog, table, locale);
  }
  setSelection({ locale, messages: catalog });
  return true;
}

/** Add an application's translations. Its rows win over the SDK's. */
export function addMessages(table: MessageTable): void {
  hostTables.add(table);
  if (!catalog) return;
  const { locale } = untrack(selection);
  addTable(catalog, table, locale);
  setSelection({ locale, messages: catalog });
}

/** Tests only: pass translated text through `mark`, to expose text that bypasses `t`. Omit it for English. */
export function selectPseudoLocale(mark?: (source: string) => string): void {
  catalog = undefined;
  setSelection(mark ? { locale: "qps-ploc", messages: { get: mark } } : { locale: english });
}

/** Write the first letter of translated text in upper case, by the rules of the language on screen. */
export function capitalize(text: string): string {
  const [first = ""] = text;
  return first.toLocaleUpperCase(language()) + text.slice(first.length);
}

/** Mark English text that is stored as data. The code that shows it calls `t`. */
export function message<T extends string>(source: T): T {
  return source;
}

/**
 * Translate interface text for display. Text without an entry stays English, so the result is
 * never a key to compare or look up. A `verb|Open` key separates two uses of one English text.
 */
export function t(source: string, values?: Readonly<Record<string, string | number>>): string {
  const text = selection().messages?.get(source) ?? source.replace(/^[a-z][a-z0-9-]*\|(?=\S)/, "");
  if (!values) return text;
  return text.replace(/\{(\w+)\}/g, (field, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : field
  );
}
