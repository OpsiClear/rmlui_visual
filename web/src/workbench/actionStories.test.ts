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

interface Dispatch {
  do: string;
  by: ActionTrigger;
  set?: Record<string, unknown>;
  nested?: Dispatch[];
  throws?: boolean;
  refused?: boolean;
}

type Step = (Dispatch | { set: Record<string, unknown> } | { refresh: true } | { clear: true }) & {
  progress?: Record<string, Omit<ActionStoryProgress, "story">>;
};

const fixture = JSON.parse(Deno.readTextFileSync(
  new URL("../../../tests/parity/action_stories.json", import.meta.url),
)) as {
  catalog: unknown;
  commands: Record<ActionStoryHost, string[]>;
  sentences: Record<string, string>;
  lookups: { action: string; host: ActionStoryHost; stories: string[] }[];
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
    function handle() {
      const { set, nested = [], throws } = current;
      keys = { ...keys, ...set };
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
      if ("do" in step) {
        if (step.throws) assertThrows(() => run(step), Error, "handler failed");
        else run(step);
      } else if ("set" in step) keys = { ...keys, ...step.set };
      else if ("refresh" in step) recorder.refresh();
      else recorder.clear();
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

Deno.test("clearing from a handler abandons the running dispatch, and an action can remove itself", () => {
  const recorder = createActionRecorder(catalog, "desktop", () => ({ panelOpen: false }));
  const store = createWorkbenchStore();
  store.observeActions(recorder.perform);
  store.addAction({ id: "panel.toggle", title: "Toggle", placements: [] }, () => {
    store.removeAction("panel.toggle");
    recorder.clear();
  });
  assertEquals(store.invokeAction("panel.toggle", {}, "click"), true);
  assertEquals(recorder.records(), []);
  assertEquals(recorder.progress().map(({ state }) => state), ["idle", "idle", "idle", "idle"]);
  assertEquals(store.invokeAction("panel.toggle", {}, "click"), false);
  // Later dispatches are top-level again.
  recorder.perform("panel.toggle", "click", () => {});
  assertEquals(recorder.records(), [{
    sequence: 2, parent: 0, action: "panel.toggle", trigger: "click",
    matches: [{ story: "hide-panel", step: 0, state: "met" }],
  }]);
});
