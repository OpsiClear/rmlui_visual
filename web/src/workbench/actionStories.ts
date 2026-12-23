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
  /** What to do, where the first action's own name does not say it. */
  title?: string;
  /** Alternatives. Any one of them performs the step. */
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
  /** Heading in the list of stories. */
  group?: string;
  role: string;
  want: string;
  benefit: string;
  /** What to do before the story can start, as an instruction. */
  given?: string;
  /** When-clause that holds while the story can start. */
  when?: string;
  /** More words to find the story by. */
  keywords?: string;
  hosts: readonly ActionStoryHost[];
  steps: readonly ActionStoryStep[];
}

export interface ActionStoryCatalog {
  interactions: readonly ActionInteraction[];
  stories: readonly ActionStory[];
}

/** `pending` means the step's action ran and its result has not been seen yet, not that it failed. */
export type ActionStepState = "idle" | "pending" | "met";

export interface ActionStoryProgress {
  story: string;
  /** Completed once every step that is not optional is met. */
  state: "idle" | "active" | "completed";
  /** A met step stays met until the story is started over. */
  steps: ActionStepState[];
  /** The step to do next, unless the story is completed. */
  current?: number;
}

export interface ActionStoryMatch {
  story: string;
  step: number;
  /** `idle` once the wait for the result has ended without it. */
  state: ActionStepState;
}

export interface ActionRecord {
  sequence: number;
  /** The enclosing dispatch, or 0. */
  parent: number;
  action: string;
  trigger: ActionTrigger;
  /** The step it counts for, in the story that was followed when it started. */
  match?: ActionStoryMatch;
}

export interface ActionRecorder {
  /** Record an action around `run`. Only its synchronous part is observed. */
  perform<Result>(id: string, trigger: ActionTrigger, run: () => Result): Result;
  /** Look for results in the current context keys. */
  refresh(): void;
  /** Follow this story, or none. Only the followed story advances, and the others keep their progress. */
  follow(story?: string): void;
  followed(): string | undefined;
  /** Forget the progress of one story. */
  restart(story: string): void;
  /** Whether the story can start now. */
  available(story: string): boolean;
  progress(): ActionStoryProgress[];
  /** Oldest first. */
  records(): ActionRecord[];
  /** Records lost to the capacity limit. */
  dropped(): number;
  /** Forget records and progress, and follow nothing. */
  clear(): void;
  /** Called after each action the user started, and when the followed story or its progress changes. */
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

  function optionalText(input: Fields, key: string, where: string): string | undefined {
    return input[key] === undefined ? undefined : text(input, key, where);
  }

  function clause(input: Fields, key: string, where: string): string | undefined {
    const source = optionalText(input, key, where);
    if (source && !parseWhenClause(source)) report(where, `invalid ${key} clause`);
    return source;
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

  function readStep(value: unknown, where: string): ActionStoryStep[] {
    const input = fields(value, where, ["title", "actions", "triggers", "result", "expect", "changes", "optional"]);
    if (!input) return [];
    const { expect, changes, optional } = input;
    if (expect === undefined && changes === undefined) report(where, "needs expect or changes");
    if (optional !== undefined && typeof optional !== "boolean") report(where, "optional must be true or false");
    return [{
      title: optionalText(input, "title", where),
      actions: texts(input, "actions", where),
      triggers: choices(input, "triggers", where, "trigger", triggers, userTriggers),
      result: text(input, "result", where),
      expect: clause(input, "expect", where),
      changes: changes === undefined ? undefined : texts(input, "changes", where),
      optional: optional === true,
    }];
  }

  function readSteps({ steps }: Fields, where: string): ActionStoryStep[] {
    if (!Array.isArray(steps) || !steps.length) {
      report(where, "steps must be a nonempty list");
      return [];
    }
    const read = steps.flatMap((step, index) => readStep(step, `${where} step ${index + 1}`));
    if (read.length && read.every(({ optional }) => optional)) report(where, "needs a step that is not optional");
    return read;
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
    const known = ["id", "group", "role", "want", "benefit", "given", "when", "keywords", "hosts", "steps"];
    catalog.stories = items(input, "stories", "story", known, (entry, where) => {
      if (entry.when !== undefined && entry.given === undefined) report(where, "when needs given");
      return {
        id: text(entry, "id", where),
        group: optionalText(entry, "group", where),
        role: text(entry, "role", where),
        want: text(entry, "want", where),
        benefit: text(entry, "benefit", where),
        given: optionalText(entry, "given", where),
        when: clause(entry, "when", where),
        keywords: optionalText(entry, "keywords", where),
        hosts: choices(entry, "hosts", where, "host", hosts, hosts),
        steps: readSteps(entry, where),
      };
    });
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
type Condition = (context: ContextKeys) => boolean;

interface Tracked {
  story: ActionStory;
  when?: Condition;
  expects: (Condition | undefined)[];
  /** Steps without `changes`. They are met whenever their result holds. */
  lasting: number[];
  steps: ActionStepState[];
  /** The step that an action finished most recently. */
  last: number;
}

/** An action of a story whose result has not been seen, because its handler still runs or the result is late. */
interface Attempt {
  entry: Tracked;
  /** Every step that names the action, or the one that waits. */
  candidates: number[];
  before: ContextKeys;
  record: ActionRecord;
}

function storyProgress({ story, steps, last }: Tracked): ActionStoryProgress {
  const missing = steps.findIndex((state, index) => state !== "met" && !story.steps[index].optional);
  const progress: ActionStoryProgress = { story: story.id, state: "completed", steps: [...steps] };
  if (missing < 0) return progress;
  progress.state = steps.every((state) => state === "idle") ? "idle" : "active";
  // Only an action moves the user on. A step whose result held anyway may come long before its turn.
  const next = steps.findIndex((state, index) => index > last && state !== "met");
  progress.current = next < 0 ? missing : next;
  return progress;
}

/**
 * Follow the user through one story at a time, in memory only. Records and progress keep IDs and states: no titles,
 * parameters or context values. `context` must return a value that later changes leave alone.
 */
export function createActionRecorder(
  catalog: ActionStoryCatalog,
  host: ActionStoryHost,
  context: () => ContextKeys,
  capacity = 256,
): ActionRecorder {
  const tracked = catalog.stories.filter((story) => story.hosts.includes(host)).map((story): Tracked => ({
    story,
    when: story.when ? parseWhenClause(story.when)! : undefined,
    expects: story.steps.map(({ expect }) => expect ? parseWhenClause(expect)! : undefined),
    lasting: story.steps.flatMap(({ changes }, index) => changes ? [] : [index]),
    steps: story.steps.map(() => "idle"),
    last: -1,
  }));
  const listeners = new Set<() => void>();
  const running: number[] = [];
  let followed: Tracked | undefined;
  let attempt: Attempt | undefined;
  let entries: ActionRecord[] = [];
  let lost = 0;
  let sequence = 0;

  function find(id: string): Tracked {
    const entry = tracked.find(({ story }) => story.id === id);
    if (!entry) throw new Error(`Unknown story on ${host}: ${id}`);
    return entry;
  }

  // The user's action reports once, after its handler and everything the handler called.
  function changed() {
    if (running.length) return;
    for (const listener of [...listeners]) listener();
  }

  function drop() {
    if (!attempt) return;
    const { entry: { steps }, candidates: [step], record: { match } } = attempt;
    if (steps[step] === "pending") steps[step] = "idle";
    if (match) match.state = "idle";
    attempt = undefined;
  }

  function judge(current: Attempt, keys: ContextKeys): boolean {
    const { entry, candidates, before, record } = current;
    const { story, steps, expects } = entry;
    // An unfinished step goes first even if it has to wait. The host may publish its keys after the handler, so the
    // result of a finished step can still seem to hold.
    const unfinished = candidates.filter((step) => steps[step] !== "met");
    const eligible = unfinished.length ? unfinished : candidates;
    const done = eligible.find((step) => {
      const { changes } = story.steps[step];
      return expects[step]?.(keys) !== false && (!changes || changes.some((key) => keys[key] !== before[key]));
    });
    if (done !== undefined) {
      steps[done] = "met";
      entry.last = done;
      record.match = { story: story.id, step: done, state: "met" };
      attempt = undefined;
      return true;
    }
    if (record.match) return false;
    // The handler may have opened another story. Nothing waits in one that is not followed.
    const [step] = eligible;
    const waits = entry === followed;
    record.match = { story: story.id, step, state: waits ? "pending" : "idle" };
    if (!waits) attempt = undefined;
    else {
      current.candidates = [step];
      if (steps[step] !== "met") steps[step] = "pending";
    }
    return false;
  }

  // A handler can pass through states the user never sees, so nothing looks while one runs.
  function look(): boolean {
    let keys: ContextKeys | undefined;
    let found = !!attempt && judge(attempt, keys = context());
    if (!followed) return found;
    const { steps, expects, lasting } = followed;
    for (const step of lasting) {
      if (steps[step] === "met" || !expects[step]!(keys ??= context())) continue;
      steps[step] = "met";
      found = true;
    }
    return found;
  }

  function refresh() {
    if (!running.length && look()) changed();
  }

  function perform<Result>(action: string, trigger: ActionTrigger, run: () => Result): Result {
    const parent = running.at(-1) ?? 0;
    const record: ActionRecord = { sequence: ++sequence, parent, action, trigger: parent ? "program" : trigger };
    if (!parent) {
      // A result that arrived since the last look still counts for the step that asked for it.
      look();
      const candidates = followed?.story.steps.flatMap(({ actions, triggers }, index) =>
        actions.includes(action) && triggers.includes(trigger) ? [index] : []
      );
      if (candidates?.length) {
        drop();
        attempt = { entry: followed!, candidates, before: context(), record };
      }
    }
    entries.push(record);
    if (entries.length > capacity) {
      entries.shift();
      lost++;
    }
    running.push(record.sequence);
    try {
      return run();
    } finally {
      running.pop();
      if (!parent) look();
      changed();
    }
  }

  return {
    perform,
    refresh,
    follow(id) {
      const next = id === undefined ? undefined : find(id);
      // An action still running counts for the story it started in. One that waits does not.
      if (next !== followed && attempt?.record.match) drop();
      followed = next;
      if (!running.length) look();
      changed();
    },
    followed: () => followed?.story.id,
    restart(id) {
      const entry = find(id);
      if (attempt?.entry === entry) drop();
      entry.steps.fill("idle");
      entry.last = -1;
      if (!running.length) look();
      changed();
    },
    available: (id) => find(id).when?.(context()) ?? true,
    progress: () => tracked.map(storyProgress),
    records: () => structuredClone(entries),
    dropped: () => lost,
    clear() {
      entries = [];
      followed = undefined;
      attempt = undefined;
      lost = 0;
      for (const entry of tracked) {
        entry.steps.fill("idle");
        entry.last = -1;
      }
      changed();
    },
    subscribe(listener) {
      listeners.add(listener);
      return () => listeners.delete(listener);
    },
  };
}
