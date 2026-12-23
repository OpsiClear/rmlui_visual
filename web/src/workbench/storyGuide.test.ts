import { assert, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { createActionRecorder, parseActionStories } from "./actionStories.ts";
import { addMessages, type MessageTable, selectLanguage } from "./locale.ts";
import { filterQuickPickItems } from "./quickPickModel.ts";
import { createStoryGuide, type StoryGuideOptions } from "./storyGuide.ts";
import type { ActionStatus, ActionTrigger, CollectionRow, QuickPickItem } from "./types.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";

type Keys = Record<string, unknown>;
type Statuses = Record<string, Partial<ActionStatus>>;

interface Step {
  /** Every command's status from here on. The rest are available. */
  status?: Statuses;
  /** Applied in the action's handler if there is one, and followed by a refresh if not. */
  set?: Keys;
  open?: string;
  do?: string;
  by?: ActionTrigger;
  close?: true;
  select?: string;
  /** The command that `select` returns. */
  runs?: string;

  story?: string;
  focus?: string;
  /** Nothing is announced where it is absent. */
  announcement?: string;
  rows?: unknown[];
  /** `found` lists searches that offer the story. */
  items?: (Record<string, unknown> & { id: string; found?: string[] })[];
}

const fixture = JSON.parse(Deno.readTextFileSync(
  new URL("../../../tests/parity/story_guide.json", import.meta.url),
)) as {
  catalog: unknown;
  commands: { id: string; title: string; category?: string; shortcut?: string; placed: boolean }[];
  scenarios: {
    name: string;
    language?: string;
    messages?: MessageTable;
    keys: Keys;
    status?: Statuses;
    steps: Step[];
  }[];
};
const catalog = parseActionStories(fixture.catalog);

/** Empty text and an unchecked item are left out, as in the fixture. */
function compact(value: unknown) {
  return JSON.parse(JSON.stringify(value, (key, field) =>
    field === "" || (key === "checked" && !field) ? undefined : field
  ));
}

function mount(keys: Keys, options: Partial<StoryGuideOptions> = {}) {
  const store = createWorkbenchStore();
  store.setContextKeys(keys);
  const recorder = createActionRecorder(catalog, "web", store.contextKeys);
  store.observeActions(recorder.perform);
  let handle = () => {};
  for (const { placed, ...command } of fixture.commands) {
    const placements = placed ? [{ surface: "menubar.view", group: 0, order: 0 }] : [];
    store.addAction({ ...command, placements }, () => handle());
  }
  const heard: string[] = [];
  const guide = createStoryGuide({
    stories: { catalog, ...recorder }, store, colors: () => ({ done: "done", action: "action" }),
    announce: (text) => heard.push(text), onChange() {}, ...options,
  });
  const set = (values: Keys) => store.setContextKeys((current) => ({ ...current, ...values }));
  return {
    guide, store, recorder, heard, set,
    run(id: string, trigger: ActionTrigger, handler: () => void) {
      handle = handler;
      if (store.describeAction(id)) assert(store.invokeAction(id, {}, trigger), id);
      else recorder.perform(id, trigger, handler);
    },
  };
}

for (const { name, language, messages, keys, status = {}, steps } of fixture.scenarios) {
  Deno.test(`shared story guide: ${name}`, () => {
    if (messages) addMessages(messages);
    if (language) assert(selectLanguage(language));
    const { guide, store, recorder, heard, set, run } = mount(keys);
    store.setRemoteActionStatuses(status);
    steps.forEach((step, index) => {
      const where = (part: string) => `${part} after step ${index + 1}`;
      if (step.status) store.setRemoteActionStatuses(step.status);
      const change = () => {
        if (step.set) set(step.set);
        if (step.open) guide.open(step.open);
      };
      if (step.do) run(step.do, step.by!, change);
      else {
        change();
        if (step.set) recorder.refresh();
      }
      if (step.close) guide.close();
      if (step.select) assertEquals(guide.select(step.select), step.runs, where("command"));
      assertEquals(heard.splice(0), step.announcement === undefined ? [] : [step.announcement], where("announced"));
      if (step.story !== undefined) assertEquals(guide.story() ?? "", step.story, where("story"));
      if (step.focus) assertEquals(guide.focusRow(), step.focus, where("focus"));
      if (step.rows) assertEquals(compact(guide.rows()), compact(step.rows), where("rows"));
      if (!step.items) return;
      const items = guide.items();
      assertEquals(
        compact(items.map(({ alias: _, keywords: _words, ...item }: QuickPickItem) => item)),
        step.items.map(({ found: _, ...item }) => item), where("items"),
      );
      for (const { id, found = [] } of step.items) {
        for (const query of found) {
          const results = filterQuickPickItems(query, items, "Picker");
          assert(results.some(({ item }) => item.id === id), `"${query}" finds ${id}`);
        }
      }
    });
    guide.dispose();
    if (language) selectLanguage("en");
  });
}

Deno.test("an interaction this host cannot do says so, like a command that is unavailable", () => {
  const { guide, run, set } = mount({ page: "table", runs: 2, panelOpen: true }, {
    unavailable: (action) => action === "run.pick" ? "An exported page has one run." : undefined,
  });
  const detail = () => guide.rows().find(({ id }) => id === guide.focusRow())!.detail;
  guide.open("compare-runs");
  assertEquals(detail(), "The comparison is open");
  run("compare.open", "click", () => set({ page: "compare" }));
  assertEquals(detail(), "A is marked · Not available yet: An exported page has one run.");
});

Deno.test("rows take the colors of the moment, and a disposed guide says nothing more", () => {
  let done = "green";
  const { guide, recorder, run, set, heard } = mount({ page: "table", runs: 2 }, {
    colors: () => ({ done, action: "blue" }),
  });
  const colors = () => guide.rows().flatMap(({ color }: CollectionRow) => color ?? []);
  guide.open("compare-runs");
  assertEquals(colors(), ["blue"]);
  run("compare.open", "click", () => set({ page: "compare" }));
  assertEquals(colors(), ["green"]);
  done = "lime";
  assertEquals(colors(), ["lime"]);
  assertEquals(heard.length, 1);
  guide.dispose();
  run("run.pick", "click", () => set({ baseline: "a" }));
  assertEquals(recorder.progress()[0].steps, ["met", "met", "idle", "idle"]);
  assertEquals(heard.length, 1);
});
