import { createSignal, untrack } from "solid-js";
import { getLoadedLocale, loadLocale, localeCatalogs } from "./generated/locales.ts";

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
const lazyMessageLoader = Symbol.for("rmlui_visual.lazyMessageLoader");

type LazyMessageLoader = (locale: string) => Promise<Record<string, string> | undefined>;

function getLazyLoader(table: MessageTable): LazyMessageLoader | undefined {
  const loader = Reflect.get(table, lazyMessageLoader);
  return typeof loader === "function" ? (loader as LazyMessageLoader) : undefined;
}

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
const lazyTableCache = new Map<MessageTable, Map<string, Record<string, string>>>();
let catalog: Map<string, string> | undefined;
let selectionVersion = 0;

function addTable(messages: Map<string, string>, table: MessageTable, locale: string) {
  const lazy = lazyTableCache.get(table)?.get(locale);
  if (lazy) {
    for (const [source, text] of Object.entries(lazy)) {
      messages.set(source, text);
    }
    return;
  }
  const column = table.languages.indexOf(locale);
  if (column < 0) return;
  for (const [source, row] of Object.entries(table.messages)) {
    const text = row[column];
    if (text) messages.set(source, text);
  }
}

function buildCatalog(locale: string): Map<string, string> | undefined {
  if (locale === english) return undefined;
  const messages = new Map<string, string>();
  const shipped = getLoadedLocale(locale);
  if (shipped) {
    for (const [source, text] of Object.entries(shipped)) {
      messages.set(source, text);
    }
  }
  for (const table of hostTables) addTable(messages, table, locale);
  return messages;
}

function collectPendingLoads(locale: string): Promise<void>[] {
  const pending: Promise<void>[] = [];
  if (!getLoadedLocale(locale)) {
    pending.push(loadLocale(locale).then(() => {}));
  }
  for (const table of hostTables) {
    const loader = getLazyLoader(table);
    if (!loader || !table.languages.includes(locale)) continue;
    let cache = lazyTableCache.get(table);
    if (cache?.has(locale)) continue;
    if (!cache) {
      cache = new Map();
      lazyTableCache.set(table, cache);
    }
    const target = cache;
    pending.push(
      loader(locale).then((messages) => {
        if (messages) target.set(locale, messages);
      }),
    );
  }
  return pending;
}

function refreshActiveLocale(locale: string, version: number, pending: Promise<void>[]): Promise<void> {
  return Promise.all(pending).then(() => {
    if (version !== selectionVersion || untrack(language) !== locale) return;
    catalog = buildCatalog(locale);
    setSelection({ locale, messages: catalog });
  });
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
  const version = ++selectionVersion;
  catalog = buildCatalog(locale);
  setSelection({ locale, messages: catalog });
  if (locale !== english) {
    const pending = collectPendingLoads(locale);
    if (pending.length) {
      void refreshActiveLocale(locale, version, pending).catch((error) => {
        console.error(`Failed to load locale "${locale}"`, error);
      });
    }
  }
  return true;
}

/** Apply an `appearance.language` value and wait until its lazy translation chunks have loaded. */
export async function loadLanguage(setting: string): Promise<boolean> {
  const locale = setting === "auto" ? systemLocale() : setting;
  const shipped = localeCatalogs.find((item) => item.locale === locale);
  if (!shipped && locale !== english) return false;
  if (locale !== untrack(language)) {
    selectionVersion++;
    catalog = buildCatalog(locale);
    setSelection({ locale, messages: catalog });
  }
  if (locale !== english) {
    const pending = collectPendingLoads(locale);
    if (pending.length) {
      await refreshActiveLocale(locale, selectionVersion, pending);
    } else {
      catalog = buildCatalog(locale);
      setSelection({ locale, messages: catalog });
    }
  }
  return true;
}

/** Add an application's translations. Its rows win over the SDK's. */
export function addMessages(table: MessageTable): void {
  hostTables.add(table);
  const { locale } = untrack(selection);
  if (locale === english || !catalog) return;
  const loader = getLazyLoader(table);
  if (loader && table.languages.includes(locale) && !lazyTableCache.get(table)?.has(locale)) {
    const pending = collectPendingLoads(locale);
    if (pending.length) {
      void refreshActiveLocale(locale, selectionVersion, pending).catch((error) => {
        console.error(`Failed to load locale "${locale}"`, error);
      });
    }
    return;
  }
  addTable(catalog, table, locale);
  setSelection({ locale, messages: catalog });
}

/** Tests only: pass translated text through `mark`, to expose text that bypasses `t`. Omit it for English. */
export function selectPseudoLocale(mark?: (source: string) => string): void {
  selectionVersion++;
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
