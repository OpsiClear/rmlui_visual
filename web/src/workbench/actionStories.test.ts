import { assertEquals, assertThrows } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  type ActionRecord,
  actionStoryProblems,
  type ActionStoryHost,
  type ActionStoryProgress,
  actionStorySentence,
  createActionRecorder,
  parseActionStories,
  storiesForAction,
} from "./actionStories.ts";
import type { ActionTrigger } from "./types.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";

/** What the host does, in this order. The parts of a dispatch run in its handler. */
interface Changes {
  set?: Record<string, unknown>;
  /** An empty ID follows nothing. */
  follow?: string;
  restart?: string;
  clear?: true;
  refresh?: true;
}

interface Dispatch extends Changes {
  do: string;
  by: ActionTrigger;
  nested?: Dispatch[];
  throws?: boolean;
  refused?: boolean;
}

type Step = (Dispatch | Changes) & {
  followed?: string;
  progress?: Record<string, Omit<ActionStoryProgress, "story">>;
};

const fixture = JSON.parse(Deno.readTextFileSync(
  new URL("../../../tests/parity/action_stories.json", import.meta.url),
)) as {
  catalog: unknown;
  commands: Record<ActionStoryHost, string[]>;
  sentences: Record<string, string>;
  lookups: { action: string; host: ActionStoryHost; stories: string[] }[];
  availability: { story: string; keys: Record<string, unknown>; available: boolean }[];
  invalid: { name: string; document: unknown; problems: string[] }[];
  coverage: { name: string; host: ActionStoryHost; commands?: string[]; document?: unknown; problems: string[] }[];
  traces: {
    name: string;
    host: ActionStoryHost;
    capacity?: number;
    keys: Record<string, unknown>;
    steps: Step[];
    records: ActionRecord[];
    dropped?: number;
    progress?: ActionStoryProgress[];
  }[];
};
const catalog = parseActionStories(fixture.catalog);

Deno.test("shared stories: sentences and lookup", () => {
  for (const [id, sentence] of Object.entries(fixture.sentences)) {
    assertEquals(actionStorySentence(catalog.stories.find((story) => story.id === id)!), sentence);
  }
  for (const { action, host, stories } of fixture.lookups) {
    assertEquals(storiesForAction(catalog, action, host).map(({ id }) => id), stories, `${action} on ${host}`);
  }
});

Deno.test("shared stories: whether a story can start", () => {
  for (const { story, keys, available } of fixture.availability) {
    assertEquals(createActionRecorder(catalog, "web", () => keys).available(story), available, story);
  }
});

Deno.test("shared stories: every malformed field is reported", () => {
  for (const { name, document, problems } of fixture.invalid) {
    const error = assertThrows(() => parseActionStories(document), Error, undefined, name);
    assertEquals(error.message.split("\n").sort(), problems.toSorted(), name);
  }
});

Deno.test("shared stories: coverage of each host's commands", () => {
  for (const { name, host, commands, document, problems } of fixture.coverage) {
    const stories = document === undefined ? catalog : parseActionStories(document);
    assertEquals(
      actionStoryProblems(stories, commands ?? fixture.commands[host], host).sort(), problems.toSorted(), name,
    );
  }
});

for (const trace of fixture.traces) {
  Deno.test(`shared stories: ${trace.name}`, () => {
    const { host, capacity } = trace;
    let keys = trace.keys;
    const recorder = createActionRecorder(catalog, host, () => keys, capacity);
    const store = createWorkbenchStore();
    store.observeActions(recorder.perform);
    let current!: Dispatch;
    function apply({ set, follow, restart, clear, refresh }: Changes) {
      if (set) keys = { ...keys, ...set };
      if (follow !== undefined) recorder.follow(follow || undefined);
      if (restart) recorder.restart(restart);
      if (clear) recorder.clear();
      if (refresh) recorder.refresh();
    }
    function handle() {
      const { nested = [], throws } = current;
      apply(current);
      nested.forEach(run);
      if (throws) throw new Error("handler failed");
    }
    for (const id of fixture.commands[host]) store.addAction({ id, title: id, placements: [] }, handle);

    function run(step: Dispatch) {
      current = step;
      if (!fixture.commands[host].includes(step.do)) return recorder.perform(step.do, step.by, handle);
      if (step.refused) store.setRemoteActionStatuses({ [step.do]: { enabled: false } });
      assertEquals(store.invokeAction(step.do, {}, step.by), !step.refused, step.do);
      store.clearRemoteActionStatuses();
    }

    trace.steps.forEach((step, index) => {
      if (!("do" in step)) apply(step);
      else if (step.throws) assertThrows(() => run(step), Error, "handler failed");
      else run(step);
      if (step.followed !== undefined) {
        assertEquals(recorder.followed() ?? "", step.followed, `followed after step ${index + 1}`);
      }
      const progress = new Map(recorder.progress().map(({ story, ...state }) => [story, state]));
      for (const [story, state] of Object.entries(step.progress ?? {})) {
        assertEquals(progress.get(story), state, `${story} after step ${index + 1}`);
      }
    });
    assertEquals(recorder.records(), trace.records);
    assertEquals(recorder.dropped(), trace.dropped ?? 0);
    if (trace.progress) assertEquals(recorder.progress(), trace.progress);
  });
}

Deno.test("an action can remove itself", () => {
  let panelOpen = true;
  const recorder = createActionRecorder(catalog, "desktop", () => ({ panelOpen }));
  const store = createWorkbenchStore();
  store.observeActions(recorder.perform);
  store.addAction({ id: "panel.toggle", title: "Toggle", placements: [] }, () => {
    store.removeAction("panel.toggle");
    panelOpen = false;
  });
  recorder.follow("hide-panel");
  assertEquals(store.invokeAction("panel.toggle", {}, "click"), true);
  assertEquals(recorder.progress()[1].steps, ["met", "idle"]);
  assertEquals(store.invokeAction("panel.toggle", {}, "click"), false);
  // Later dispatches are top-level again.
  recorder.perform("panel.toggle", "click", () => {
    panelOpen = true;
  });
  assertEquals(recorder.records().at(-1), {
    sequence: 2, parent: 0, action: "panel.toggle", trigger: "click",
    match: { story: "hide-panel", step: 1, state: "met" },
  });
});

Deno.test("listeners hear of an action once, after its handler, and of every other change of progress", () => {
  let keys: Record<string, unknown> = { page: "table", rows: 1 };
  const recorder = createActionRecorder(catalog, "web", () => keys);
  const seen: string[] = [];
  recorder.subscribe(() => seen.push(recorder.progress()[0].steps.join(" ")));
  recorder.perform("story.choose", "click", () => {
    recorder.follow("review-report");
    recorder.perform("report.open", "click", () => {
      keys = { ...keys, page: "report" };
    });
    assertEquals(seen, []);
  });
  assertEquals(seen.splice(0), ["idle idle met idle"]);
  recorder.refresh();
  assertEquals(seen, []);
  recorder.restart("review-report");
  recorder.follow();
  recorder.clear();
  assertEquals(seen, ["idle idle met idle", "idle idle met idle", "idle idle idle idle"]);
});

Deno.test("an unknown story or one of the other host is refused", () => {
  const recorder = createActionRecorder(catalog, "web", () => ({}));
  for (const id of ["missing", "pin-window"]) {
    assertThrows(() => recorder.follow(id), Error, `Unknown story on web: ${id}`);
  }
  assertEquals(recorder.followed(), undefined);
});
