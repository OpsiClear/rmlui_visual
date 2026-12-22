import { t } from "./locale.ts";
import type { ActionTrigger } from "./types.ts";
import { parseWhenClause } from "./whenClause.ts";

const hosts = ["desktop", "web"] as const;
const triggers = ["click", "shortcut", "menu", "palette", "gesture", "agent", "program"] as const satisfies
  readonly ActionTrigger[];
const userTriggers = triggers.filter((trigger) => trigger !== "program");

export type ActionStoryHost = (typeof hosts)[number];

/** A user action that is not a registered command, such as picking a graph node. */
export interface ActionInteraction {
  id: string;
  title: string;
  hosts: readonly ActionStoryHost[];
}

export interface ActionStoryStep {
  /** Alternatives. Any one of them satisfies the step. */
  actions: readonly string[];
  /** Every user trigger when the document omits them. */
  triggers: readonly ActionTrigger[];
  result: string;
  expect?: string;
  changes?: readonly string[];
  optional: boolean;
}

export interface ActionStory {
  id: string;
  role: string;
  want: string;
  benefit: string;
  given?: string;
  hosts: readonly ActionStoryHost[];
  steps: readonly ActionStoryStep[];
}

export interface ActionStoryCatalog {
  interactions: readonly ActionInteraction[];
  stories: readonly ActionStory[];
}

/** `pending` means the declared result has not been seen yet, not that it failed. */
export type ActionStepState = "idle" | "pending" | "met" | "unmet";

export interface ActionStoryProgress {
  story: string;
  state: "idle" | "active" | "completed" | "unmet";
  steps: ActionStepState[];
}

export interface ActionRecord {
  sequence: number;
  /** The enclosing dispatch, or 0. */
  parent: number;
  action: string;
  trigger: ActionTrigger;
  matches: { story: string; step: number; state: ActionStepState }[];
}

export interface ActionRecorder {
  /** Record an action around `run`. Only its synchronous part is observed. */
  perform<Result>(id: string, trigger: ActionTrigger, run: () => Result): Result;
  /** Check pending results against the current context keys. */
  refresh(): void;
  progress(): ActionStoryProgress[];
  /** Oldest first. */
  records(): ActionRecord[];
  /** Records lost to the capacity limit. */
  dropped(): number;
  clear(): void;
  subscribe(listener: () => void): () => void;
}

type Fields = Record<string, unknown>;

function isText(value: unknown): value is string {
  return typeof value === "string" && /[^ \t\r\n]/.test(value);
}

/** Read a raw story document, filling in omitted hosts and triggers. Throws with every problem, one per line. */
export function parseActionStories(document: unknown): ActionStoryCatalog {
  const problems: string[] = [];
  function report(where: string, problem: string) {
    problems.push(`${where}: ${problem}`);
  }

  function fields(value: unknown, where: string, known: readonly string[]): Fields | undefined {
    if (value === null || typeof value !== "object" || Array.isArray(value)) {
      report(where, "must be an object");
      return;
    }
    for (const key of Object.keys(value)) {
      if (!known.includes(key)) report(where, `unknown key "${key}"`);
    }
    return value as Fields;
  }

  function text(input: Fields, key: string, where: string): string {
    const value = input[key];
    if (isText(value)) return value;
    report(where, key + " must be nonempty text");
    return "";
  }

  function texts(input: Fields, key: string, where: string): string[] {
    const value = input[key];
    if (!Array.isArray(value) || !value.length || !value.every(isText)) {
      report(where, key + " must be a nonempty list of text");
      return [];
    }
    const seen = new Set<string>();
    for (const entry of value) {
      if (seen.has(entry)) report(where, `duplicate ${key} entry "${entry}"`);
      seen.add(entry);
    }
    return value;
  }

  function choices<T extends string>(
    input: Fields, key: string, where: string, noun: string, allowed: readonly T[], omitted: readonly T[],
  ): readonly T[] {
    if (input[key] === undefined) return omitted;
    const entries = texts(input, key, where);
    for (const entry of entries) {
      if (!(allowed as readonly string[]).includes(entry)) report(where, `unknown ${noun} "${entry}"`);
    }
    return entries as T[];
  }

  function items<T>(
    input: Fields, key: string, kind: string, known: readonly string[], read: (entry: Fields, where: string) => T,
  ): T[] {
    const value = input[key];
    if (!Array.isArray(value) || !value.length) {
      report("document", key + " must be a nonempty list");
      return [];
    }
    const seen = new Set<string>();
    return value.flatMap((item, index) => {
      const id: unknown = item?.id;
      const where = isText(id) ? `${kind} ${id}` : `${key}[${index}]`;
      const entry = fields(item, where, known);
      if (!entry) return [];
      if (isText(id)) {
        if (seen.has(id)) report(where, "duplicate ID");
        seen.add(id);
      }
      return [read(entry, where)];
    });
  }

  function readStep(value: unknown, where: string, end: boolean): ActionStoryStep[] {
    const input = fields(value, where, ["actions", "triggers", "result", "expect", "changes", "optional"]);
    if (!input) return [];
    const { expect, changes, optional } = input;
    const step: ActionStoryStep = {
      actions: texts(input, "actions", where),
      triggers: choices(input, "triggers", where, "trigger", triggers, userTriggers),
      result: text(input, "result", where),
      optional: optional === true,
    };
    if (expect !== undefined) {
      step.expect = text(input, "expect", where);
      if (step.expect && !parseWhenClause(step.expect)) report(where, "invalid expect clause");
    }
    if (changes !== undefined) step.changes = texts(input, "changes", where);
    if (expect === undefined && changes === undefined) report(where, "needs expect or changes");
    if (optional !== undefined && typeof optional !== "boolean") report(where, "optional must be true or false");
    if (step.optional && end) report(where, "the first and last steps cannot be optional");
    return [step];
  }

  function readSteps({ steps }: Fields, where: string): ActionStoryStep[] {
    if (Array.isArray(steps) && steps.length) {
      return steps.flatMap((step, index) =>
        readStep(step, `${where} step ${index + 1}`, index === 0 || index === steps.length - 1)
      );
    }
    report(where, "steps must be a nonempty list");
    return [];
  }

  const catalog: ActionStoryCatalog = { interactions: [], stories: [] };
  const input = fields(document, "document", ["interactions", "stories"]);
  if (input) {
    if (input.interactions !== undefined) {
      catalog.interactions = items(input, "interactions", "interaction", ["id", "title", "hosts"], (entry, where) => ({
        id: text(entry, "id", where),
        title: text(entry, "title", where),
        hosts: choices(entry, "hosts", where, "host", hosts, hosts),
      }));
    }
    const known = ["id", "role", "want", "benefit", "given", "hosts", "steps"];
    catalog.stories = items(input, "stories", "story", known, (entry, where) => ({
      id: text(entry, "id", where),
      role: text(entry, "role", where),
      want: text(entry, "want", where),
      benefit: text(entry, "benefit", where),
      given: entry.given === undefined ? undefined : text(entry, "given", where),
      hosts: choices(entry, "hosts", where, "host", hosts, hosts),
      steps: readSteps(entry, where),
    }));
  }
  if (problems.length) throw new Error(problems.join("\n"));
  return catalog;
}

/** Compare the stories with one host's commands. Returns every problem, not only the first. */
export function actionStoryProblems(
  { interactions, stories }: ActionStoryCatalog,
  commands: Iterable<string>,
  host: ActionStoryHost,
): string[] {
  const problems: string[] = [];
  const available = new Map<string, string>();
  for (const id of commands) available.set(id, "command");
  for (const { id, hosts } of interactions) {
    if (available.get(id) === "command") problems.push(`interaction ${id}: reuses a command ID`);
    else if (hosts.includes(host)) available.set(id, "interaction");
  }
  const covered = new Set<string>();
  for (const story of stories) {
    if (!story.hosts.includes(host)) continue;
    story.steps.forEach((step, index) => {
      for (const id of step.actions) {
        covered.add(id);
        if (!available.has(id)) problems.push(`story ${story.id} step ${index + 1}: unknown action "${id}" on ${host}`);
      }
    });
  }
  for (const [id, kind] of available) {
    if (!covered.has(id)) problems.push(`${kind} ${id}: no story on ${host}`);
  }
  return problems;
}

export function actionStorySentence({ role, want, benefit }: ActionStory): string {
  const parts = { role: t(role), want: t(want), benefit: t(benefit) };
  // The article follows the English role. Other languages can translate both sentences alike.
  return /^[aeiou]/i.test(role)
    ? t("As an {role}, I want to {want}, so that {benefit}.", parts)
    : t("As a {role}, I want to {want}, so that {benefit}.", parts);
}

/** Stories on this host with a step that names the action. */
export function storiesForAction(catalog: ActionStoryCatalog, id: string, host: ActionStoryHost): ActionStory[] {
  return catalog.stories.filter((story) =>
    story.hosts.includes(host) && story.steps.some((step) => step.actions.includes(id))
  );
}

type ContextKeys = Readonly<Record<string, unknown>>;

interface Tracked {
  story: ActionStory;
  expects: (((context: ContextKeys) => boolean) | undefined)[];
  steps: ActionStepState[];
  /** The last matched step, or -1. Only this step can be pending. */
  cursor: number;
  /** Values of that step's `changes` keys before its latest action. */
  before?: unknown[];
}

function storyState({ story, steps, cursor }: Tracked): ActionStoryProgress["state"] {
  if (cursor < 0) return "idle";
  if (steps.some((state, index) => state === "unmet" && !story.steps[index].optional)) return "unmet";
  return steps.at(-1) === "met" ? "completed" : "active";
}

function nextStep(entry: Tracked, id: string, trigger: ActionTrigger): number {
  const { story: { steps }, cursor } = entry;
  const matches = (index: number) => steps[index].actions.includes(id) && steps[index].triggers.includes(trigger);
  // One action can both end a story and start it, as a toggle does. A completed story starts over.
  if (matches(0) && storyState(entry) === "completed") return 0;
  // Optional steps can be skipped, up to and including the next required one.
  for (let index = cursor + 1; index < steps.length; index++) {
    if (matches(index)) return index;
    if (!steps[index].optional) break;
  }
  if (cursor >= 0 && matches(cursor)) return cursor;
  return matches(0) ? 0 : -1;
}

/** Follow the host's stories as actions run. Keeps IDs only, in memory: no titles, parameters or context values. */
export function createActionRecorder(
  catalog: ActionStoryCatalog,
  host: ActionStoryHost,
  context: () => ContextKeys,
  capacity = 256,
): ActionRecorder {
  const tracked = catalog.stories.filter((story) => story.hosts.includes(host)).map((story): Tracked => ({
    story,
    expects: story.steps.map(({ expect }) => expect === undefined ? undefined : parseWhenClause(expect)!),
    steps: story.steps.map(() => "idle"),
    cursor: -1,
  }));
  const listeners = new Set<() => void>();
  const running: number[] = [];
  let matched: Tracked[] = [];
  let entries: ActionRecord[] = [];
  let lost = 0;
  let sequence = 0;
  let stale = false;

  function changed() {
    for (const listener of [...listeners]) listener();
  }

  // Repeats of a step share its verdict.
  function settle(entry: Tracked, state: ActionStepState) {
    entry.steps[entry.cursor] = state;
    for (const { matches } of entries) {
      for (const match of matches) {
        if (match.story === entry.story.id && match.state === "pending") match.state = state;
      }
    }
  }

  function begin(entry: Tracked, step: number, keys: ContextKeys) {
    if (step !== entry.cursor && entry.steps[entry.cursor] === "pending") settle(entry, "unmet");
    if (step < entry.cursor) entry.steps.fill("idle");
    entry.cursor = step;
    entry.steps[step] = "pending";
    entry.before = entry.story.steps[step].changes?.map((key) => keys[key]);
  }

  function check(candidates: readonly Tracked[]) {
    let keys: ContextKeys | undefined;
    let settled = false;
    for (const entry of candidates) {
      const { story, steps, cursor, expects, before } = entry;
      if (steps[cursor] !== "pending") continue;
      const now = keys ??= context();
      if (expects[cursor]?.(now) === false) continue;
      if (before && !story.steps[cursor].changes!.some((key, index) => now[key] !== before[index])) continue;
      settle(entry, "met");
      settled = true;
    }
    return settled;
  }

  function refresh() {
    // A handler can pass through states the user never sees. Look once it has finished.
    if (running.length) stale = true;
    else if (check(tracked)) changed();
  }

  function perform<Result>(action: string, trigger: ActionTrigger, run: () => Result): Result {
    const parent = running.at(-1) ?? 0;
    const matches: ActionRecord["matches"] = [];
    if (!parent) {
      // A result that arrived since the last check still counts for the step that asked for it.
      check(tracked);
      let keys: ContextKeys | undefined;
      for (const entry of tracked) {
        const step = nextStep(entry, action, trigger);
        if (step < 0) continue;
        begin(entry, step, keys ??= context());
        matched.push(entry);
        matches.push({ story: entry.story.id, step, state: "pending" });
      }
    }
    entries.push({ sequence: ++sequence, parent, action, trigger: parent ? "program" : trigger, matches });
    if (entries.length > capacity) {
      entries.shift();
      lost++;
    }
    running.push(sequence);
    try {
      return run();
    } finally {
      running.pop();
      if (!parent) {
        check(stale ? tracked : matched);
        matched = [];
        stale = false;
        changed();
      }
    }
  }

  return {
    perform,
    refresh,
    progress: () => tracked.map((entry) => ({ story: entry.story.id, state: storyState(entry), steps: [...entry.steps] })),
    records: () => entries.map((entry) => ({ ...entry, matches: entry.matches.map((match) => ({ ...match })) })),
    dropped: () => lost,
    clear() {
      entries = [];
      matched = [];
      lost = 0;
      for (const entry of tracked) {
        entry.steps.fill("idle");
        entry.cursor = -1;
      }
      changed();
    },
    subscribe(listener) {
      listeners.add(listener);
      return () => listeners.delete(listener);
    },
  };
}
