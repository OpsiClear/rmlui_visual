import type { createSignal } from "solid-js";
import { language, message, t } from "./locale.ts";
import { quickPickActions, type QuickPickSearch } from "./quickPickProviders.ts";
import type {
  ActionContext,
  ActionDefinition,
  ActionPlacement,
  ActionPresentation,
  ActionStatus,
  ActionTrigger,
  QuickPickItem,
} from "./types.ts";
import { parseWhenClause } from "./whenClause.ts";
import type { WorkbenchPreferences } from "./workbenchPreferences.ts";

export type ActionListener = (id: string, ctx: ActionContext) => void;
export type ActionHandler = (ctx: ActionContext) => void;
export type ActionAvailability = (ctx: ActionContext) => Partial<ActionStatus>;
/** Wraps each accepted dispatch. `run` calls the handler and its listeners. */
export type ActionObserver = <Result>(id: string, trigger: ActionTrigger, run: () => Result) => Result;
type EditorActionTarget = (ctx: ActionContext) => ActionContext | undefined;
type ContextKeys = Readonly<Record<string, unknown>>;
type RemoteStatuses = Readonly<Record<string, Partial<ActionStatus>>>;
type Predicate = (keys: ContextKeys) => boolean;

interface ActionBinding {
  definition: ActionDefinition;
  local: boolean;
  builtIn: boolean;
  editorCloseOnly: boolean;
  inPalette: boolean;
  invoke?: ActionHandler;
  status?: ActionAvailability;
  when: Predicate;
  enablement: Predicate;
}

const commandLabels = new Intl.Collator(undefined, { sensitivity: "accent" });
const clearHistory = "local.clearCommandHistory";
const always = () => true;

/** Search text in the current language and in English. It is never shown. */
function bilingual(source: string | undefined) {
  const shown = source && t(source);
  return shown === source ? source : `${shown} ${source}`;
}

export function createWorkbenchActions(options: {
  signal: typeof createSignal;
  shortcut: WorkbenchPreferences["shortcut"];
  onActionInvoke?: ActionListener;
}) {
  const { signal, shortcut } = options;
  const actions = new Map<string, ActionBinding>();
  const editorTargets = new Map<string, EditorActionTarget>();
  const listeners = new Set<ActionListener>();
  if (options.onActionInvoke) listeners.add(options.onActionInvoke);
  const [actionsVersion, setActionsVersion] = signal(0);
  const changed = () => setActionsVersion((version) => version + 1);
  const [remoteStatuses, setRemoteStatuses] = signal<RemoteStatuses>({});
  const [localContextKeys, setContextKeys] = signal<ContextKeys>({});
  const [remoteContextKeys, setRemoteContextKeys] = signal<ContextKeys>({});
  let lastLocal: ContextKeys | undefined;
  let lastRemote: ContextKeys | undefined;
  let keys: ContextKeys = {};
  let observer: ActionObserver | undefined;
  let onContextChange: (() => void) | undefined;
  const contextChanged = () => onContextChange?.();

  // Reuse the merge, not the signal reads: a status callback may change the
  // context for the next action while this one still needs its original keys.
  function readContext() {
    const remote = remoteContextKeys();
    const local = localContextKeys();
    if (remote !== lastRemote || local !== lastLocal) {
      keys = { ...remote, ...local };
      lastRemote = remote;
      lastLocal = local;
    }
    return keys;
  }

  function changeContext<Args extends unknown[]>(set: (...args: Args) => unknown) {
    return (...args: Args) => {
      set(...args);
      contextChanged();
    };
  }

  function setRemoteActionStatuses(states: RemoteStatuses) {
    setRemoteStatuses(states);
    changed();
  }

  function registerAction(
    definition: ActionDefinition,
    origin: "local" | "contributed" | "builtIn",
    invoke?: ActionHandler,
    status?: ActionAvailability,
  ): ActionBinding {
    const { id, title, placements } = definition;
    const local = id.startsWith("local.");
    if (origin !== "builtIn" && local !== (origin === "local")) {
      throw new Error("Invalid action namespace: " + id);
    }
    if (!id || !title || actions.has(id)) {
      throw new Error("Invalid or duplicate action: " + id);
    }
    const surfaces = placements.length > 1 ? new Set<string>() : undefined;
    let editorCloseOnly = placements.length > 0;
    let inPalette = placements.length === 0;
    for (const { surface } of placements) {
      if (surface === "" || surfaces?.has(surface)) {
        throw new Error("Empty or duplicate action placement: " + id);
      }
      surfaces?.add(surface);
      if (!/^editor\..+\.close$/.test(surface)) editorCloseOnly = false;
      if (!surface.startsWith("quickOpen.") && !/^jobs\..+\.open$/.test(surface) &&
        !/^table\..+\.(sources|actions)$/.test(surface)) inPalette = true;
    }
    const when = definition.when ? parseWhenClause(definition.when) : always;
    const enablement = definition.enablement ? parseWhenClause(definition.enablement) : always;
    if (!when || !enablement) {
      throw new Error("Invalid action context expression: " + id);
    }
    const binding = {
      definition: structuredClone(definition),
      local,
      builtIn: origin === "builtIn",
      editorCloseOnly,
      inPalette: inPalette && id !== quickPickActions[">"],
      invoke,
      status,
      when,
      enablement,
    };
    actions.set(id, binding);
    changed();
    return binding;
  }

  function removeAction(id: string, owner?: ActionBinding): boolean {
    const binding = actions.get(id);
    if (!binding || (owner ? binding !== owner : binding.local)) return false;
    actions.delete(id);
    changed();
    return true;
  }

  function registerLocalAction(
    definition: ActionDefinition,
    invoke: ActionHandler,
    status?: ActionAvailability,
  ): () => void {
    const binding = registerAction(definition, "local", invoke, status);
    return () => {
      removeAction(binding.definition.id, binding);
    };
  }

  function actionStatus(binding: ActionBinding, ctx: ActionContext): ActionStatus {
    const context = readContext();
    const custom = binding.status?.(ctx);
    const remote = binding.local ? undefined : remoteStatuses()[binding.definition.id];
    const visible = (custom?.visible ?? true) && (remote?.visible ?? true) && binding.when(context);
    const enabled = visible && (custom?.enabled ?? true) && (remote?.enabled ?? true) && binding.enablement(context);
    return {
      visible,
      enabled,
      checked: custom?.checked ?? remote?.checked ?? false,
      disabledReason: custom?.disabledReason || remote?.disabledReason || undefined,
    };
  }

  function captureEnabled(id: string) {
    const binding = actions.get(id);
    return () => !!binding && actions.get(id) === binding && actionStatus(binding, {}).enabled;
  }

  function present(binding: ActionBinding, status: ActionStatus, group = 0): ActionPresentation {
    const label = shortcut(binding.definition.id, binding.definition.shortcut);
    const definition = label !== binding.definition.shortcut
      ? { ...binding.definition, shortcut: label }
      : binding.definition;
    return { definition, status, group };
  }

  function describeAction(id: string, ctx: ActionContext = {}): ActionPresentation | undefined {
    actionsVersion();
    const binding = actions.get(id);
    return binding && present(binding, actionStatus(binding, ctx));
  }

  function actionDefinitions(): ActionDefinition[] {
    actionsVersion();
    return Array.from(actions.values(), ({ definition }) => structuredClone(definition));
  }

  function visibleActions(ctx: ActionContext, surface?: string): ActionPresentation[] {
    actionsVersion();
    const result: ActionPresentation[] = [];
    function append(binding: ActionBinding, group?: number) {
      const status = actionStatus(binding, ctx);
      if (status.visible) result.push(present(binding, status, group));
    }
    // Snapshot before calling contributors, including when a status callback
    // removes or registers an action during enumeration.
    if (surface === undefined) {
      for (const binding of [...actions.values()]) append(binding);
    } else {
      const placed: { binding: ActionBinding; placement: ActionPlacement }[] = [];
      for (const binding of actions.values()) {
        const placement = binding.definition.placements.find((item) => item.surface === surface);
        if (placement) placed.push({ binding, placement });
      }
      placed.sort((a, b) =>
        a.placement.group - b.placement.group || a.placement.order - b.placement.order ||
        (a.binding.definition.id < b.binding.definition.id ? -1 : 1)
      );
      for (const { binding, placement } of placed) append(binding, placement.group);
    }
    return result;
  }

  // Palette commands, shortcuts and editor buttons must capture the same target.
  function bindEditorActionTarget(id: string, target: EditorActionTarget) {
    editorTargets.set(id, target);
    return () => {
      if (editorTargets.get(id) === target) editorTargets.delete(id);
    };
  }

  function bindEditorCloseTarget(id: string, context: ActionContext) {
    // Mixed placements retain their own routing. Explicit tab requests can target an inactive editor.
    if (!actions.get(id)?.editorCloseOnly) return;
    return bindEditorActionTarget(id, (ctx) => ctx.view ? ctx : context);
  }

  /** Report a control that performs an action without dispatching its command. */
  function performAction<Result>(id: string, trigger: ActionTrigger, run: () => Result): Result {
    return observer ? observer(id, trigger, run) : run();
  }

  function invokeAction(id: string, ctx: ActionContext = {}, trigger: ActionTrigger = "program"): boolean {
    const binding = actions.get(id);
    if (!binding || (binding.editorCloseOnly && !ctx.view && !editorTargets.has(id))) return false;
    if (!actionStatus(binding, ctx).enabled || actions.get(id) !== binding) return false;
    const target = editorTargets.get(id);
    if (target) {
      const resolved = target(ctx);
      if (!resolved) return false;
      ctx = resolved;
    }
    performAction(id, trigger, () => {
      binding.invoke?.(ctx);
      if (!binding.local && listeners.size) {
        for (const listener of [...listeners]) listener(id, ctx);
      }
    });
    return true;
  }

  function onActionInvoke(listener: ActionListener): () => void {
    listeners.add(listener);
    return () => listeners.delete(listener);
  }

  const [commandHistory, setCommandHistory] = signal<readonly string[]>([]);
  registerAction({
    id: clearHistory, title: message("Clear Command History"), category: message("View"), placements: [],
  }, "builtIn", () => setCommandHistory([]), () => ({ visible: commandHistory().length > 0 }));

  function commandItem(binding: ActionBinding, status: ActionStatus): QuickPickItem {
    const { id, title, shortcut: label } = binding.definition;
    const { enabled, disabledReason } = status;
    const item: QuickPickItem = {
      id, title: t(title), shortcut: shortcut(id, label), enabled, disabledReason: disabledReason && t(disabledReason),
    };
    if (item.title !== title) item.alias = title;
    return item;
  }

  function providerItem(id: string) {
    actionsVersion();
    const binding = actions.get(id);
    if (!binding) return;
    const status = actionStatus(binding, {});
    if (status.visible) return commandItem(binding, status);
  }

  function commandPrompt(ctx: ActionContext): QuickPickSearch {
    // Only IDs survive dismissal. Never let a replacement binding inherit an open row's target.
    const offered = new Map(actions);
    const targets = new Map(editorTargets);
    function current(id: string) {
      const binding = offered.get(id);
      if (binding && actions.get(id) === binding && editorTargets.get(id) === targets.get(id)) return binding;
    }
    let items: QuickPickItem[] = [];
    let filtered: boolean | undefined;
    let revision = -1;
    let shown = "";
    return {
      get placeholder() { return t("Type a command"); },
      get empty() { return t("No matching commands"); },
      presentation: "Search",
      get priorityGroups() { return [t("Recently Used"), t("Other Commands")] as const; },
      items,
      resolve(query, refresh) {
        const searching = !!query.trim();
        const version = actionsVersion();
        const locale = language();
        if (!refresh && searching === filtered && revision === version && shown === locale) return { items };
        shown = locale;
        revision = version;
        filtered = searching;
        items = [];
        const history = commandHistory();
        for (const [id, binding] of offered) {
          if (!binding.inPalette || !current(id) || (binding.editorCloseOnly && !targets.has(id))) continue;
          const status = actionStatus(binding, ctx);
          if (!status.visible || (!searching && !status.enabled)) continue;
          const item = commandItem(binding, status);
          const { category, keywords } = binding.definition;
          item.category = category && t(category);
          item.keywords = bilingual(keywords);
          if (item.category !== category) item.keywords = `${item.keywords ?? ""} ${category}`;
          if (status.disabledReason) item.keywords = `${item.keywords ?? ""} ${bilingual(status.disabledReason)}`;
          item.checked = status.checked;
          // Positive priorities belong exclusively to history. On an empty query show
          // contributed commands before workbench controls, not close-only callbacks.
          const recent = searching ? -1 : history.indexOf(id);
          item.priority = searching ? 0
            : recent >= 0 ? history.length - recent
            : id === clearHistory || binding.editorCloseOnly ? -2
            : binding.local || binding.builtIn ? -1 : 0;
          items.push(item);
        }
        if (!searching) {
          items.sort((a, b) => commandLabels.compare(a.category ?? "", b.category ?? "") ||
            commandLabels.compare(a.title, b.title));
        }
        return { items };
      },
      validate([id]) {
        const binding = current(id);
        const status = binding && actionStatus(binding, ctx);
        if (!status?.enabled) return t(status?.disabledReason || message("This command is no longer available."));
      },
      onAccept(id) {
        if (!current(id) || !invokeAction(id, ctx, "palette") || id === clearHistory || commandHistory()[0] === id) return;
        setCommandHistory((history) => {
          const next = history.filter((previous) => previous !== id);
          if (next.length === 5) next.pop();
          next.unshift(id);
          return next;
        });
      },
    };
  }

  return {
    registerAction, removeAction, captureEnabled, commandPrompt, providerItem, remoteContextKeys, contextChanged,
    hasAction: (id: string) => actions.has(id),
    api: {
      contextKeys: () => ({ ...readContext() }),
      setContextKeys: changeContext(setContextKeys),
      setContextKey: changeContext((key: string, value: unknown) =>
        setContextKeys((keys) => Object.hasOwn(keys, key) && keys[key] === value ? keys : { ...keys, [key]: value })),
      setRemoteContextKeys: changeContext(setRemoteContextKeys),
      /** Called after context keys or the layout change. */
      onContextChange: (listener?: () => void) => { onContextChange = listener; },
      setRemoteActionStatuses,
      clearRemoteActionStatuses: () => setRemoteActionStatuses({}),
      actionsVersion,
      registerLocalAction,
      actionDefinitions,
      actionsAt: (surface: string, ctx: ActionContext = {}) => visibleActions(ctx, surface),
      allActions: (ctx: ActionContext = {}) => visibleActions(ctx),
      describeAction,
      bindEditorActionTarget,
      bindEditorCloseTarget,
      invokeAction,
      performAction,
      observeActions: (next?: ActionObserver) => { observer = next; },
      isBuiltInAction: (id: string) => actions.get(id)?.builtIn ?? false,
      onActionInvoke,
    },
  };
}
