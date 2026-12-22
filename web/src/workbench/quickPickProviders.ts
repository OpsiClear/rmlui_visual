import type { createSignal } from "solid-js";
import { language, message, t } from "./locale.ts";
import {
  filterQuickPickItems,
  initialQuickPickSelection,
  moveQuickPickSelection,
  type QuickPickCandidate,
  type QuickPickNavigation,
} from "./quickPickModel.ts";
import type { ActionContext, ActionStatus, QuickPickItem, QuickPickPrompt } from "./types.ts";
import type { WorkbenchQuickPick } from "./workbenchStore.ts";

export const quickPickActions = {
  "": "local.quickOpen",
  ">": "workbench.action.showCommands",
  "@": "local.quickOpen.objects",
  "#": "local.quickOpen.workspace",
  ":": "local.quickOpen.location",
  "?": "local.quickOpen.help",
} as const;

export type QuickPickPrefix = keyof typeof quickPickActions;
type HostPrefix = Exclude<QuickPickPrefix, ">" | "?">;
export type QuickPickOperation = "open" | "multi" | "side";
/** The provider returns the complete result page, including matches outside the initial items. */
export type QuickPickQuery = (query: string, signal: AbortSignal) => Promise<QuickPickItem[]>;

/** The palette shows a prompt as given. Getters keep an open one in the current language. */
export interface QuickPickSearch extends QuickPickPrompt {
  /** Group prioritized and ordinary results instead of inserting category separators. */
  priorityGroups?: readonly [string, string];
  resolve?: (query: string, refresh?: boolean) => { items: QuickPickCandidate[]; empty?: string };
  canSelect?: (id: string) => boolean;
  onAcceptMany?: (ids: readonly string[]) => void;
  onAcceptSide?: (id: string) => void;
  validate?: (ids: readonly string[], operation: QuickPickOperation) => string | undefined;
}

export interface QuickPickProvider {
  status?: () => Partial<ActionStatus>;
  open: (editors: () => QuickPickPrompt) => QuickPickSearch;
}

export const quickPickModes = [
  { prefix: "@", title: message("Go to Object"), shortcut: "Ctrl+Shift+O" },
  { prefix: "#", title: message("Search Workspace"), shortcut: "Ctrl+T" },
  { prefix: ":", title: message("Go to Location"), shortcut: "Ctrl+Alt+G" },
  { prefix: "?", title: message("Quick Open Help"), shortcut: "Ctrl+Shift+/" },
] as const;

interface QuickInputOptions {
  signal: typeof createSignal;
  blocked: () => boolean;
  editors: () => QuickPickPrompt;
  commands: (ctx: ActionContext) => QuickPickSearch;
  providerItem: (id: string) => QuickPickItem | undefined;
}

interface SearchScope {
  prompt: QuickPickSearch;
  marked?: Set<string>;
  cursor?: string;
}

export function createQuickInput(options: QuickInputOptions) {
  const [quickPick, setQuickPick] = options.signal<WorkbenchQuickPick | null>(null);
  const [providers, setProviders] = options.signal<Partial<Record<HostPrefix, QuickPickProvider>>>({});
  const scopes = new Map<QuickPickPrefix, SearchScope>();
  let context: ActionContext = {};
  let title: string | undefined;
  let implicit: QuickPickPrefix = "";
  let remote: { prompt: QuickPickPrompt; query: QuickPickQuery; request?: AbortController } | undefined;

  function registerQuickPickProvider(prefix: HostPrefix, provider: QuickPickProvider) {
    if (providers()[prefix]) throw new Error(`Duplicate Quick Open provider: ${prefix}`);
    setProviders((previous) => ({ ...previous, [prefix]: provider }));
    return () => {
      if (providers()[prefix] !== provider) return;
      setProviders((previous) => ({ ...previous, [prefix]: undefined }));
      if (scopes.has(prefix)) dismissQuickPick();
    };
  }

  function quickPickStatus(prefix: QuickPickPrefix): Partial<ActionStatus> {
    if (!prefix || prefix === ">" || prefix === "?") return { enabled: !options.blocked() };
    const source = providers()[prefix];
    if (!source) return { visible: false };
    const status = source.status?.();
    return { ...status, enabled: !options.blocked() && status?.enabled !== false };
  }

  function help(): QuickPickSearch {
    let items: QuickPickItem[] = [];
    let shown: string | undefined;
    return {
      get placeholder() { return t("Search Quick Open providers"); },
      get empty() { return t("No matching providers"); },
      presentation: "Search", items,
      resolve() {
        if (shown === language()) return { items };
        shown = language();
        items = [];
        for (const [prefix, id] of Object.entries(quickPickActions)) {
          if (prefix === "?") continue;
          const item = options.providerItem(id);
          if (!item) continue;
          if (prefix) item.title = `${prefix} ${item.title}`;
          items.push(item);
        }
        return { items };
      },
      onAccept: (id) => {
        for (const [prefix, action] of Object.entries(quickPickActions)) {
          if (action === id) switchQuickPick(prefix as QuickPickPrefix);
        }
      },
    };
  }

  function openScope(prefix: QuickPickPrefix): QuickPickSearch {
    if (prefix === ">") return options.commands(context);
    if (prefix === "?") return help();
    const source = providers()[prefix];
    const status = source?.status?.();
    if (prefix === "") {
      const prompt = source && status?.visible !== false && status?.enabled !== false
        ? source.open(options.editors) : options.editors();
      return title ? { ...prompt, title, placeholder: title } : prompt;
    }
    if (source && status?.visible !== false && status?.enabled !== false) return source.open(options.editors);
    const { title: label } = quickPickModes.find((mode) => mode.prefix === prefix)!;
    const reason = status?.disabledReason;
    return {
      get placeholder() { return t(label); },
      presentation: "Search", items: [],
      get empty() {
        return reason ? t(reason) : t("{search} is unavailable. Type ? for available providers.", { search: t(label) });
      },
      onAccept: () => switchQuickPick("?"),
    };
  }

  function search(query: string, refresh?: WorkbenchQuickPick) {
    const value = query.trim();
    const first = value[0];
    const prefix = first && Object.hasOwn(quickPickActions, first) ? first as QuickPickPrefix : "";
    const text = prefix ? value.slice(1).trimStart() : value;
    // Capture targets once per provider, not once per keystroke. A live refresh
    // must never reinterpret a selected row index in another document.
    let scope = scopes.get(prefix);
    if (!scope) {
      scope = { prompt: openScope(prefix) };
      if (scope.prompt.onAcceptMany) scope.marked = new Set();
      scopes.set(prefix, scope);
    }
    const source = scope.prompt;
    const prompt = source.resolve ? { ...source, ...source.resolve(text, !!refresh) } : source;
    if (refresh && prompt.items === refresh.prompt.items && prompt.empty === refresh.prompt.empty) return;
    const results = filterQuickPickItems(text, prompt.items, prompt.presentation);
    const cursor = scope.cursor ?? (refresh?.selectedIndex == null ? undefined
      : refresh.prompt.items[refresh.selectedIndex].id);
    const selected = cursor === undefined ? undefined
      : results.find(({ item }) => item.id === cursor && item.enabled !== false);
    const selectedIndex = selected?.index ?? initialQuickPickSelection(results);
    setQuickPick({ prompt, query, results, selectedIndex, prefix, marked: scope.marked });
  }

  function clearSearch() {
    scopes.clear();
    context = {};
    title = undefined;
    implicit = "";
    const request = remote?.request;
    remote = undefined;
    request?.abort();
  }

  function openQuickAccess(prefix: QuickPickPrefix = "", ctx: ActionContext = {}, label?: string) {
    if (options.blocked()) return;
    clearSearch();
    context = ctx;
    title = label;
    if (prefix === ">") implicit = ">";
    search(prefix);
  }

  function switchQuickPick(prefix: QuickPickPrefix) {
    if (quickPick()?.prefix === undefined) return;
    implicit = "";
    search(prefix);
  }

  function presentPage(prompt: QuickPickPrompt, query: string) {
    // Providers can search fields not present in the returned page.
    const results = filterQuickPickItems("", prompt.items, prompt.presentation);
    setQuickPick({ prompt, query, results, selectedIndex: initialQuickPickSelection(results) });
  }

  function showQuickPick(prompt: QuickPickPrompt, query?: QuickPickQuery) {
    if (options.blocked()) return;
    clearSearch();
    if (query) remote = { prompt, query };
    presentPage(prompt, "");
  }

  async function loadPage(source: NonNullable<typeof remote>, query: string) {
    source.request?.abort();
    const { prompt } = source;
    if (!query.trim()) {
      source.request = undefined;
      presentPage(prompt, query);
      return;
    }

    const request = source.request = new AbortController();
    const pending = { ...prompt, items: [], empty: t("Searching…") };
    setQuickPick({ prompt: pending, query, results: [], selectedIndex: null });
    let items: QuickPickItem[];
    try {
      items = await source.query(query, request.signal);
    } catch (error) {
      if (!request.signal.aborted) {
        presentPage({ ...pending, empty: error instanceof Error ? error.message : String(error) }, query);
      }
      return;
    }
    // Providers need not be cancellable. An earlier query must never regain
    // selection after another keystroke, dismissal or replacement dialog.
    if (!request.signal.aborted) presentPage({ ...prompt, items }, query);
  }

  function setQuickPickQuery(query: string, source: "api" | "input" = "api") {
    const current = quickPick();
    if (!current) return;
    // Programmatic palette searches can omit the command prefix. Editing the
    // field, including replacing its entire value, is always literal.
    if (implicit) {
      const first = query.trimStart()[0];
      if (source === "input" || (first && Object.hasOwn(quickPickActions, first))) implicit = "";
      else query = implicit + query;
    }
    if (current.query === query) return;
    if (current.prefix !== undefined) return search(query);
    if (remote) return void loadPage(remote, query);
    const results = filterQuickPickItems(query, current.prompt.items, current.prompt.presentation);
    setQuickPick({ ...current, query, results, selectedIndex: initialQuickPickSelection(results) });
  }

  function refreshQuickPick() {
    const current = quickPick();
    if (!current?.prompt.resolve || current.prefix === undefined) return;
    search(current.query, current);
  }

  function navigateQuickPick(direction: QuickPickNavigation) {
    const current = quickPick();
    if (!current) return;
    const selectedIndex = moveQuickPickSelection(current.selectedIndex, direction, current.results);
    if (selectedIndex === current.selectedIndex) return;
    if (current.prefix !== undefined && selectedIndex !== null) {
      scopes.get(current.prefix)!.cursor = current.prompt.items[selectedIndex].id;
    }
    setQuickPick({ ...current, selectedIndex });
  }

  function toggleQuickPickMark(index = quickPick()?.selectedIndex) {
    const current = quickPick();
    if (!current?.marked || current.prefix === undefined) return false;
    const entry = current.results.find((entry) => entry.index === index);
    if (!entry || entry.item.enabled === false || current.prompt.canSelect?.(entry.item.id) === false) return false;
    const marked = new Set(current.marked);
    if (!marked.delete(entry.item.id)) marked.add(entry.item.id);
    const scope = scopes.get(current.prefix)!;
    scope.marked = marked;
    scope.cursor = entry.item.id;
    setQuickPick({ ...current, marked, selectedIndex: entry.index, error: undefined });
    return true;
  }

  function clearQuickPickMarks() {
    const current = quickPick();
    if (!current?.marked?.size || current.prefix === undefined) return;
    const marked = new Set<string>();
    scopes.get(current.prefix)!.marked = marked;
    setQuickPick({ ...current, marked, error: undefined });
  }

  function acceptQuickPick(index?: number | null, side = false): boolean {
    const current = quickPick();
    if (!current) return false;
    const { prompt, marked, prefix } = current;
    let ids: string[];
    let operation: QuickPickOperation;
    if (index === undefined && !side && marked?.size) {
      ids = [...marked];
      operation = "multi";
    } else {
      const selected = index === undefined ? current.selectedIndex : index;
      const item = current.results.find((entry) => entry.index === selected)?.item;
      if (!item || item.enabled === false) return false;
      if (side && (!prompt.onAcceptSide || prompt.canSelect?.(item.id) === false)) return false;
      ids = [item.id];
      operation = side ? "side" : "open";
    }
    const status = prefix ? quickPickStatus(prefix) : undefined;
    const error = status?.enabled === false || status?.visible === false
      ? t(status.disabledReason || message("This search is no longer available."))
      : prompt.validate?.(ids, operation);
    if (error) {
      setQuickPick({ ...current, error });
      return false;
    }
    if (current.prefix !== "?") {
      clearSearch();
      setQuickPick(null);
    }
    if (operation === "multi") prompt.onAcceptMany!(ids);
    else if (operation === "side") prompt.onAcceptSide!(ids[0]);
    else prompt.onAccept(ids[0]);
    return true;
  }

  function dismissQuickPick() {
    const current = quickPick();
    if (!current) return;
    clearSearch();
    setQuickPick(null);
    current.prompt.onDismiss?.();
  }

  return {
    quickPick, showQuickPick, setQuickPickQuery, navigateQuickPick, acceptQuickPick, dismissQuickPick,
    openQuickAccess, registerQuickPickProvider, quickPickStatus, switchQuickPick, refreshQuickPick,
    toggleQuickPickMark, clearQuickPickMarks,
  };
}
